use crate::{check_cancel, reply};
use anyhow::{Result, ensure};
use serde_json::json;
use sha2::{Digest, Sha256};
use std::{
    fs::File,
    io::{Read, Write},
    path::Path,
    sync::atomic::AtomicBool,
    time::Duration,
};

// Pinned revision and LFS SHA-256 values from ggerganov/whisper.cpp.
const REV: &str = "5359861c739e955e79d9a303bcbc70fb988958b1";
pub const BASE: &str = "ggml-base-q5_1.bin";
pub fn metadata(name: &str) -> Option<(u64, &'static str)> {
    Some(match name {
        "ggml-tiny-q5_1.bin" => (
            32152673,
            "818710568da3ca15689e31a743197b520007872ff9576237bda97bd1b469c3d7",
        ),
        BASE => (
            59707625,
            "422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898",
        ),
        "ggml-small-q5_1.bin" => (
            190085487,
            "ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb",
        ),
        "ggml-medium-q5_0.bin" => (
            539212467,
            "19fea4b380c3a618ec4723c3eef2eb785ffba0d0538cf43f8f235e7b3b34220f",
        ),
        "ggml-large-v3-turbo-q5_0.bin" => (
            574041195,
            "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2",
        ),
        _ => return None,
    })
}

fn verified_copy(
    mut input: impl Read,
    mut output: impl Write,
    size: u64,
    hash: &str,
    cancel: &AtomicBool,
    id: Option<&str>,
) -> Result<()> {
    let mut data = [0u8; 65536];
    let mut sha = Sha256::new();
    let mut total = 0;
    let mut step = 0;
    loop {
        check_cancel(cancel)?;
        let n = input.read(&mut data)?;
        if n == 0 {
            break;
        }
        total += n as u64;
        ensure!(total <= size, "Model exceeds expected length");
        output.write_all(&data[..n])?;
        sha.update(&data[..n]);
        if let Some(id) = id
            && 100 * total / size > step
        {
            step = 100 * total / size;
            reply(
                id,
                "progress",
                json!({"progress":total as f64/size as f64}),
                None,
            )?;
        }
    }
    ensure!(
        total == size && format!("{:x}", sha.finalize()) == hash,
        "Model verification failed"
    );
    Ok(())
}

pub fn download(directory: &Path, name: &str, cancel: &AtomicBool, id: &str) -> Result<()> {
    let (size, hash) = metadata(name).ok_or_else(|| anyhow::anyhow!("Unsupported model"))?;
    let path = directory.join(name);
    ensure!(
        !path.is_symlink() && !directory.is_symlink(),
        "Model links are unsupported"
    );
    if let Ok(existing) = File::open(&path)
        && existing.metadata()?.len() == size
        && verified_copy(existing, std::io::sink(), size, hash, cancel, None).is_ok()
    {
        return Ok(());
    }
    check_cancel(cancel)?;
    // Use the same portable provider on x86-64 with and without AVX.
    #[allow(deprecated)]
    let _ = rustls::crypto::ring::default_provider().install_default();
    let agent = ureq::Agent::config_builder()
        .https_only(true)
        .timeout_connect(Some(Duration::from_secs(15)))
        .timeout_recv_response(Some(Duration::from_secs(60)))
        .timeout_global(Some(Duration::from_secs(1200)))
        .build()
        .new_agent();
    let url = format!("https://huggingface.co/ggerganov/whisper.cpp/resolve/{REV}/{name}");
    let response = agent
        .get(url)
        .call()
        .map_err(|_| anyhow::anyhow!("Cannot download model over HTTPS"))?;
    let mut temp = tempfile::Builder::new()
        .prefix("senda-")
        .suffix(".partial")
        .tempfile_in(directory)?;
    verified_copy(
        response.into_body().into_reader(),
        &mut temp,
        size,
        hash,
        cancel,
        Some(id),
    )?;
    temp.as_file().sync_all()?;
    check_cancel(cancel)?;
    temp.persist(path)?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn verify_size_hash_and_cancel() {
        let hash = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        let valid = |bytes: &[u8], cancel| {
            verified_copy(
                bytes,
                std::io::sink(),
                3,
                hash,
                &AtomicBool::new(cancel),
                None,
            )
            .is_ok()
        };
        assert!(valid(b"abc", false));
        assert!(!valid(b"abcd", false));
        assert!(!valid(b"ab", false));
        assert!(!valid(b"abd", false));
        assert!(!valid(b"abc", true));
        assert!(metadata("../ggml-small-q5_1.bin").is_none());
    }
}
