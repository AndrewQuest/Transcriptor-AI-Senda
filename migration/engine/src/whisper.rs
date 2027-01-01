//! Minimal C ABI for the checksum-pinned whisper.cpp 1.8.5 release (f24588a).
//! Keep layouts in sync with include/whisper.h when updating runtime.py.
//! All calls and destruction are serialized on one thread.
use crate::Settings;
use anyhow::{Context, Result, ensure};
use libloading::Library;
use std::{
    ffi::{CStr, c_char, c_void},
    fs::File,
    io::Read,
    path::Path,
    ptr,
    sync::{
        OnceLock,
        atomic::{AtomicBool, Ordering},
    },
};

type Pointer = *mut c_void;

#[repr(C)]
struct ContextParams {
    use_gpu: bool,
    flash_attn: bool,
    gpu_device: i32,
    dtw_token_timestamps: bool,
    dtw_aheads_preset: i32,
    dtw_n_top: i32,
    n_heads: usize,
    heads: Pointer,
    dtw_mem_size: usize,
}

#[repr(C)]
struct FullParams {
    strategy: i32,
    n_threads: i32,
    n_max_text_ctx: i32,
    offset_ms: i32,
    duration_ms: i32,
    translate: bool,
    no_context: bool,
    no_timestamps: bool,
    single_segment: bool,
    print_special: bool,
    print_progress: bool,
    print_realtime: bool,
    print_timestamps: bool,
    token_timestamps: bool,
    thold_pt: f32,
    thold_ptsum: f32,
    max_len: i32,
    split_on_word: bool,
    max_tokens: i32,
    debug_mode: bool,
    audio_ctx: i32,
    tdrz_enable: bool,
    suppress_regex: Pointer,
    initial_prompt: *const c_char,
    carry_initial_prompt: bool,
    prompt_tokens: Pointer,
    prompt_n_tokens: i32,
    language: *const c_char,
    detect_language: bool,
    suppress_blank: bool,
    suppress_nst: bool,
    temperatures_and_thresholds: [f32; 7],
    greedy_best_of: i32,
    beam_size: i32,
    patience: f32,
    segment_progress_encoder_callbacks_and_data: [Pointer; 6],
    abort_callback: Option<unsafe extern "C" fn(Pointer) -> bool>,
    abort_callback_user_data: Pointer,
    logits_filter_callback_and_data: [Pointer; 2],
    grammar_rules: Pointer,
    n_grammar_rules: usize,
    i_start_rule: usize,
    grammar_penalty: f32,
    vad: bool,
    vad_model_path: Pointer,
    vad_params: [u32; 6],
}

// Use the Rust file handle so Windows paths do not depend on an ANSI code page.
#[repr(C)]
struct Loader {
    context: Pointer,
    read: unsafe extern "C" fn(Pointer, Pointer, usize) -> usize,
    eof: unsafe extern "C" fn(Pointer) -> bool,
    close: unsafe extern "C" fn(Pointer),
}

struct Source {
    file: File,
    eof: bool,
    failed: bool,
}

unsafe extern "C" fn read_model(source: Pointer, dest: Pointer, len: usize) -> usize {
    if len == 0 || dest.is_null() || len > isize::MAX as usize {
        return 0;
    }
    // whisper_init_with_params makes synchronous reads and supplies len writable bytes.
    let source = unsafe { &mut *source.cast::<Source>() };
    let buf = unsafe { std::slice::from_raw_parts_mut(dest.cast(), len) };
    let mut read = 0;
    while read < len {
        match source.file.read(&mut buf[read..]) {
            Ok(0) => {
                source.eof = true;
                break;
            }
            Ok(n) => read += n,
            Err(e) if e.kind() == std::io::ErrorKind::Interrupted => continue,
            Err(_) => {
                source.eof = true;
                source.failed = true;
                break;
            }
        }
    }
    read
}
unsafe extern "C" fn eof(source: Pointer) -> bool {
    unsafe { (*source.cast::<Source>()).eof }
}
unsafe extern "C" fn close(_: Pointer) {} // Source drops on return from load.
unsafe extern "C" fn abort(data: Pointer) -> bool {
    unsafe { (*data.cast::<AtomicBool>()).load(Ordering::Relaxed) }
}

static GPU_ACTIVE: AtomicBool = AtomicBool::new(false);
unsafe extern "C" fn log(_: i32, message: *const c_char, _: Pointer) {
    if message.is_null() {
        return;
    }
    // Never forward logs or dictated text to stdout, stderr or files.
    if unsafe { CStr::from_ptr(message) }
        .to_bytes()
        .starts_with(b"whisper_backend_init_gpu: using Vulkan")
    {
        GPU_ACTIVE.store(true, Ordering::Relaxed);
    }
}

fn load_library(dir: &Path, name: &str) -> Result<Library> {
    #[cfg(windows)]
    {
        use libloading::os::windows::{
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR, LOAD_LIBRARY_SEARCH_SYSTEM32, Library as WinLibrary,
        };
        Ok(unsafe {
            WinLibrary::load_with_flags(
                dir.join(format!("{name}.dll")),
                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32,
            )?
        }
        .into())
    }
    #[cfg(target_os = "linux")]
    {
        Ok(unsafe { Library::new(dir.join(format!("lib{name}.so")))? })
    }
}

pub struct Whisper {
    ctx: Pointer,
    free: unsafe extern "C" fn(Pointer),
    whisper: &'static Library,
    pub engine: &'static str,
}

// GGML registers a process-wide exception handler during DLL initialization.
// Keep the code mapped until process exit, even when the model is released.
static RUNTIME: OnceLock<Runtime> = OnceLock::new();
struct Runtime {
    whisper: Library,
    backend: &'static str,
    // Dependency SONAMEs include .so.0 but package filenames end with .so.
    // Preload dependencies in order and keep them alive until libwhisper closes.
    _dependencies: Vec<Library>,
}

impl Drop for Whisper {
    fn drop(&mut self) {
        unsafe { (self.free)(self.ctx) }
    }
}

impl Runtime {
    fn load(settings: &Settings) -> Result<Self> {
        let root = std::env::current_exe()?
            .parent()
            .context("Missing worker directory")?
            .join("runtimes");
        let avx = std::is_x86_feature_detected!("avx2")
            && std::is_x86_feature_detected!("fma")
            && std::is_x86_feature_detected!("f16c");
        if avx {
            if settings.vulkan && cfg!(windows) {
                if let Ok(engine) = Self::open(&root, "vulkan") {
                    return Ok(engine);
                }
            }
            if let Ok(engine) = Self::open(&root, "cpu") {
                return Ok(engine);
            }
        }
        Self::open(&root, "noavx")
    }

    fn open(root: &Path, backend: &'static str) -> Result<Self> {
        let dir = root.join(backend);
        #[cfg(windows)]
        let dependencies = vec![];
        #[cfg(target_os = "linux")]
        let dependencies = ["ggml-base-whisper", "ggml-cpu-whisper", "ggml-whisper"]
            .into_iter()
            .map(|lib| load_library(&dir, lib))
            .collect::<Result<Vec<_>>>()?;
        let whisper = load_library(&dir, "whisper")?;
        Ok(Self {
            whisper,
            backend,
            _dependencies: dependencies,
        })
    }
}
impl Whisper {
    pub fn load(settings: &Settings) -> Result<Self> {
        let runtime = match RUNTIME.get() {
            Some(runtime) => runtime,
            None => RUNTIME.get_or_init({
                let runtime = Runtime::load(settings)?;
                || runtime
            }),
        };
        let whisper = &runtime.whisper;
        let backend = runtime.backend;
        let mut source = Source {
            file: File::open(&settings.path)?,
            eof: false,
            failed: false,
        };
        let mut loader = Loader {
            context: ptr::from_mut(&mut source).cast(),
            read: read_model,
            eof,
            close,
        };
        // Only load the version whose by-value parameter layouts match these definitions.
        unsafe {
            let version =
                whisper.get::<unsafe extern "C" fn() -> *const c_char>(b"whisper_version")?;
            ensure!(
                CStr::from_ptr(version()) == c"1.8.5",
                "Incompatible whisper.cpp ABI"
            );
            let free = *whisper.get::<unsafe extern "C" fn(Pointer)>(b"whisper_free")?;
            let set_log =
                whisper.get::<unsafe extern "C" fn(
                    unsafe extern "C" fn(i32, *const c_char, Pointer),
                    Pointer,
                )>(b"whisper_log_set")?;
            set_log(log, ptr::null_mut());
            let defaults = whisper.get::<unsafe extern "C" fn() -> ContextParams>(
                b"whisper_context_default_params",
            )?;
            let mut params = defaults();
            params.use_gpu = settings.vulkan && backend == "vulkan";
            let init = whisper.get::<unsafe extern "C" fn(*mut Loader, ContextParams) -> Pointer>(
                b"whisper_init_with_params",
            )?;
            GPU_ACTIVE.store(false, Ordering::Relaxed);
            let ctx = init(&mut loader, params);
            ensure!(!ctx.is_null(), "Could not load Whisper model");
            if source.failed {
                free(ctx);
                anyhow::bail!("Failed to read model");
            }
            let engine = match backend {
                "vulkan" if GPU_ACTIVE.load(Ordering::Relaxed) => "Whisper · GPU Vulkan",
                "noavx" => "Whisper · CPU (no AVX)",
                _ => "Whisper · CPU",
            };
            Ok(Self {
                ctx,
                free,
                whisper,
                engine,
            })
        }
    }

    pub fn transcribe(
        &mut self,
        settings: &Settings,
        pcm: &[f32],
        cancelled: &AtomicBool,
    ) -> Result<String> {
        // The library owns ctx and all returned text. Copy text before returning.
        // All input pointers are valid for the entire synchronous call only.
        unsafe {
            let defaults = self
                .whisper
                .get::<unsafe extern "C" fn(i32) -> FullParams>(b"whisper_full_default_params")?;
            let mut params = defaults(0);
            params.n_threads = settings.threads;
            params.no_context = true;
            params.print_progress = false;
            params.print_realtime = false;
            params.print_timestamps = false;
            params.language = match settings.language.as_str() {
                "es" => c"es",
                "en" => c"en",
                _ => c"auto",
            }
            .as_ptr();
            if settings.punctuation {
                params.initial_prompt = match settings.language.as_str() {
                    "es"=>c"Hola. ¿Cómo estás? Estoy bien, gracias. Podemos revisarlo mañana; hoy ya terminamos.".as_ptr(),
                    "en"=>c"Hello. How are you? I'm fine, thanks. We can review it tomorrow; we're finished today.".as_ptr(),
                    _=>ptr::null(),
                };
            }
            params.abort_callback = Some(abort);
            params.abort_callback_user_data = ptr::from_ref(cancelled).cast_mut().cast();
            let full =
                self.whisper
                    .get::<unsafe extern "C" fn(Pointer, FullParams, *const f32, i32) -> i32>(
                        b"whisper_full",
                    )?;
            ensure!(
                full(self.ctx, params, pcm.as_ptr(), pcm.len() as i32) == 0,
                "Whisper inference failed"
            );
            let count = self
                .whisper
                .get::<unsafe extern "C" fn(Pointer) -> i32>(b"whisper_full_n_segments")?;
            let segment = self
                .whisper
                .get::<unsafe extern "C" fn(Pointer, i32) -> *const c_char>(
                    b"whisper_full_get_segment_text",
                )?;
            let mut text = String::new();
            for i in 0..count(self.ctx) {
                let value = segment(self.ctx, i);
                ensure!(!value.is_null(), "Missing transcript segment");
                text.push_str(&CStr::from_ptr(value).to_string_lossy());
            }
            ensure!(!text.trim().is_empty(), "No speech recognized");
            Ok(text.trim().to_owned())
        }
    }
}
