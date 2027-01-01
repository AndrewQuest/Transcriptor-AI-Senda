//! Senda native worker. The only data channel is an inherited pair of anonymous pipes.
mod download;
mod whisper;

use anyhow::{Context, Result, ensure};
use serde_json::{Value, json};
use std::{
    io::{self, Read, Write},
    path::{Path, PathBuf},
    sync::{
        Arc, Mutex,
        atomic::{AtomicBool, Ordering},
        mpsc::{RecvTimeoutError, SyncSender, sync_channel},
    },
    time::{Duration, Instant},
};
use zeroize::Zeroizing;

const MAX_AUDIO: usize = 3_840_044;
const MAX_HEADER: usize = 65_536;

fn reply(id: &str, kind: &str, data: Value, error: Option<&str>) -> Result<()> {
    let message = json!({"version":1,"id":id,"kind":kind,"data":data,"error":error});
    let mut bytes = serde_json::to_vec(&message)?;
    if bytes.len() > MAX_HEADER {
        bytes = serde_json::to_vec(
            &json!({"version":1,"id":id,"kind":"error","error":"Transcript exceeds protocol limit"}),
        )?;
    }
    let mut output = io::stdout().lock();
    output.write_all(&(bytes.len() as u32).to_le_bytes())?;
    output.write_all(&bytes)?;
    output.flush()?;
    Ok(())
}

struct Frame {
    id: String,
    command: Value,
    audio: Zeroizing<Vec<u8>>,
}
impl Frame {
    fn read(input: &mut impl Read) -> Result<Option<Self>> {
        let mut size = [0; 4];
        if input.read(&mut size[..1])? == 0 {
            return Ok(None);
        }
        input.read_exact(&mut size[1..])?;
        let len = u32::from_le_bytes(size) as usize;
        ensure!((2..=MAX_HEADER).contains(&len), "Invalid header length");
        let mut bytes = vec![0; len];
        input.read_exact(&mut bytes)?;
        let command: Value = serde_json::from_slice(&bytes)?;
        let id = command["id"]
            .as_str()
            .context("Invalid request ID")?
            .to_owned();
        let operation = command["operation"].as_str().context("Invalid operation")?;
        let count = command
            .get("audioBytes")
            .map_or(Some(0), Value::as_u64)
            .context("Invalid length")? as usize;
        ensure!(
            command["version"] == 1
                && (1..=80).contains(&id.len())
                && (1..=32).contains(&operation.len())
                && count <= MAX_AUDIO
                && (count == 0 || operation == "transcribe"),
            "Invalid frame"
        );
        let mut audio = Zeroizing::new(vec![0; count]);
        input.read_exact(&mut audio)?;
        Ok(Some(Self { id, command, audio }))
    }
}

fn decode(wave: &[u8]) -> Result<Zeroizing<Vec<f32>>> {
    ensure!(
        wave.len() >= 44
            && wave.len() <= MAX_AUDIO
            && wave.len().is_multiple_of(2)
            && &wave[..4] == b"RIFF"
            && &wave[8..16] == b"WAVEfmt "
            && wave[16..20] == 16_u32.to_le_bytes()
            && wave[20..24] == [1, 0, 1, 0]
            && wave[24..28] == 16_000_u32.to_le_bytes()
            && wave[34..36] == 16_u16.to_le_bytes()
            && &wave[36..40] == b"data"
            && wave[40..44] == ((wave.len() - 44) as u32).to_le_bytes(),
        "Expected bounded mono 16 kHz PCM16 WAV"
    );
    let pcm: Zeroizing<Vec<f32>> = Zeroizing::new(
        wave[44..]
            .chunks_exact(2)
            .map(|sample| i16::from_le_bytes([sample[0], sample[1]]) as f32 / 32768.0)
            .collect(),
    );
    ensure!(
        pcm.len() >= 4_000 && pcm.iter().any(|sample| sample.abs() >= 0.003),
        "No speech detected."
    );
    Ok(pcm)
}

struct Settings {
    language: String,
    threads: i32,
    idle: Duration,
    vulkan: bool,
    punctuation: bool,
    path: PathBuf,
}
impl Settings {
    fn parse(directory: &Path, command: &Value) -> Result<Self> {
        let settings = &command["settings"];
        let get = |key: &str| {
            settings
                .as_object()
                .and_then(|m| m.iter().find(|(k, _)| k.eq_ignore_ascii_case(key)))
                .map(|(_, v)| v)
                .unwrap_or(&Value::Null)
        };
        let requested = get("modelPath").as_str().unwrap_or("");
        let path = if cfg!(windows) && !requested.is_empty() {
            let path = PathBuf::from(requested);
            ensure!(
                path.is_absolute()
                    && path
                        .extension()
                        .is_some_and(|ext| ext.eq_ignore_ascii_case("bin")),
                "Expected an absolute .bin model path"
            );
            path
        } else {
            let name = command["model"].as_str().unwrap_or(download::BASE);
            ensure!(download::metadata(name).is_some(), "Unsupported model");
            directory.join(name)
        };
        let cores = std::thread::available_parallelism().map_or(1, usize::from) as u64;
        let language = match get("language").as_str() {
            Some("es") => "es",
            Some("en") => "en",
            _ => "auto",
        };
        Ok(Self {
            path,
            language: language.into(),
            threads: get("cpuThreads")
                .as_u64()
                .unwrap_or((cores / 2).clamp(1, 4))
                .clamp(1, cores) as i32,
            idle: Duration::from_secs(
                60 * get("unloadAfterMinutes")
                    .as_u64()
                    .unwrap_or(5)
                    .clamp(1, 1440),
            ),
            vulkan: cfg!(windows) && get("acceleration") == "vulkan",
            punctuation: get("usePunctuationPrompt") == true,
        })
    }
}

fn check_cancel(cancel: &AtomicBool) -> Result<()> {
    ensure!(!cancel.load(Ordering::Relaxed), "Cancelled");
    Ok(())
}

struct Engine {
    directory: PathBuf,
    settings: Settings,
    model: Option<whisper::Whisper>,
}

impl Engine {
    fn execute(&mut self, frame: &Frame, cancel: &AtomicBool) -> Result<(&'static str, Value)> {
        check_cancel(cancel)?;
        let command = &frame.command;
        let model = |s: &Settings| {
            s.path
                .file_name()
                .unwrap_or_default()
                .to_string_lossy()
                .into_owned()
        };
        match command["operation"].as_str().unwrap_or_default() {
            "configure" => {
                let next = Settings::parse(&self.directory, command)?;
                if next.path != self.settings.path || next.vulkan != self.settings.vulkan {
                    self.model = None;
                }
                self.settings = next;
                Ok(("configured", json!({"model":model(&self.settings)})))
            }
            "download" => {
                let name = command["model"].as_str().unwrap_or(download::BASE);
                if self.settings.path == self.directory.join(name) {
                    self.model = None;
                }
                download::download(&self.directory, name, cancel, &frame.id)?;
                Ok(("downloaded", json!({"model":name})))
            }
            "unload" => {
                self.model = None;
                Ok(("unloaded", Value::Null))
            }
            "transcribe" => {
                let pcm = decode(&frame.audio)?;
                let start = Instant::now();
                let mut load = 0.;
                if self.model.is_none() {
                    let model = whisper::Whisper::load(&self.settings)?;
                    check_cancel(cancel)?;
                    self.model = Some(model);
                    load = start.elapsed().as_secs_f64();
                }
                let engine = self.model.as_mut().context("No model loaded")?;
                check_cancel(cancel)?;
                let text = engine.transcribe(&self.settings, &pcm, cancel)?;
                Ok((
                    "transcript",
                    json!({"text":text,"audioSeconds":pcm.len() as f64 / 16000.0,
                    "processingSeconds":start.elapsed().as_secs_f64(),"loadSeconds":load,
                    "engine":engine.engine,"model":model(&self.settings)}),
                ))
            }
            _ => anyhow::bail!("Unknown operation"),
        }
    }
}

type Active = Arc<Mutex<Option<Arc<AtomicBool>>>>;
type Job = (Frame, Arc<AtomicBool>);

fn receive(sender: SyncSender<Job>, active: &Active) -> Result<()> {
    let mut input = io::stdin().lock();
    while let Some(frame) = Frame::read(&mut input)? {
        match frame.command["operation"].as_str() {
            Some("shutdown") => break,
            Some("cancel") => {
                if let Some(flag) = active.lock().unwrap().as_ref() {
                    flag.store(true, Ordering::Relaxed);
                }
                reply(&frame.id, "cancel-requested", Value::Null, None)?;
            }
            _ => {
                let cancel = Arc::new(AtomicBool::new(false));
                let mut operation = active.lock().unwrap();
                if operation.is_some() {
                    drop(operation);
                    reply(&frame.id, "error", Value::Null, Some("Worker is busy."))?;
                    continue;
                }
                if matches!(
                    frame.command["operation"].as_str(),
                    Some("transcribe" | "download")
                ) {
                    *operation = Some(cancel.clone());
                }
                drop(operation);
                sender
                    .send((frame, cancel))
                    .map_err(|_| anyhow::anyhow!("Worker closed"))?;
            }
        }
    }
    Ok(())
}

fn main() -> Result<()> {
    let args: Vec<_> = std::env::args_os().collect();
    ensure!(
        args.len() == 3 && args[1] == "--data-directory",
        "Usage: Senda.Worker --data-directory PATH"
    );
    let directory = PathBuf::from(&args[2]).join("models");
    std::fs::create_dir_all(&directory)?;
    let settings = Settings::parse(&directory, &Value::Null)?;
    let mut engine = Engine {
        directory,
        settings,
        model: None,
    };
    let active = Active::default();
    let pending = active.clone();
    let (tx, rx) = sync_channel(4);
    reply(
        "hello",
        "ready",
        json!({"protocol":1,"maxAudioBytes":MAX_AUDIO,"backend":"cpu"}),
        None,
    )?;
    let reader = std::thread::spawn(move || {
        let result = receive(tx, &pending);
        if let Some(flag) = pending.lock().unwrap().as_ref() {
            flag.store(true, Ordering::Relaxed);
        }
        result
    });
    loop {
        let (frame, cancel) = match rx.recv_timeout(engine.settings.idle) {
            Ok(job) => job,
            Err(RecvTimeoutError::Timeout) => {
                engine.model = None;
                continue;
            }
            Err(RecvTimeoutError::Disconnected) => break,
        };
        let result = engine.execute(&frame, &cancel);
        let mut state = active.lock().unwrap();
        if state
            .as_ref()
            .is_some_and(|flag| Arc::ptr_eq(flag, &cancel))
        {
            *state = None;
        }
        if cancel.load(Ordering::Relaxed) {
            engine.model = None;
            reply(&frame.id, "cancelled", Value::Null, None)?;
        } else {
            match result {
                Ok((kind, data)) => reply(&frame.id, kind, data, None)?,
                Err(e) => reply(&frame.id, "error", Value::Null, Some(&e.to_string()))?,
            }
        }
    }
    reader
        .join()
        .map_err(|_| anyhow::anyhow!("Reader failed"))?
}
