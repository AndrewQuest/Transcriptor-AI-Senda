//! ABI 1 from migration/blood/lib.blood. Only the GTK main thread drives a session.
#[link(name = "senda_blood")]
unsafe extern "C" {
    fn senda_abi() -> i32;
    fn senda_transition(state: i32, event: i32) -> i32;
    fn senda_audio(duration_ms: i32, peak: f32) -> i32;
    fn senda_enter(pasted: i32, enabled: i32, cancelled: i32, focused: i32) -> i32;
    fn senda_history(created: i64, cutoff: i64, retained: i32) -> i32;
    fn senda_model(size: i64, magic: u32) -> i32;
    fn blood_last_trap_code() -> i32;
}

fn checked(result: i32) -> Option<i32> {
    // Read the trap on this thread immediately after the call. Zero by itself can
    // also be a successful return (e.g. an accepted audio clip).
    (unsafe { blood_last_trap_code() } == 0).then_some(result)
}

pub fn compatible() -> bool {
    // ABI 1 passes only scalars across this boundary. No references are retained.
    unsafe {
        checked(senda_abi()) == Some(1)
            && checked(senda_transition(0, 0)) == Some(6)
            && checked(senda_audio(250, 0.)) == Some(2)
            && checked(senda_enter(1, 0, 0, 1)) == Some(0)
            && valid_model(1_000_000, *b"lmgg")
            && keep_history(0, 0, 499) == Some(true)
    }
}

pub fn valid_model(bytes: u64, magic: [u8; 4]) -> bool {
    let Ok(size) = i64::try_from(bytes) else {
        return false;
    };
    checked(unsafe { senda_model(size, u32::from_le_bytes(magic)) }) == Some(1)
}

pub fn keep_history(created: u64, cutoff: u64, retained: usize) -> Option<bool> {
    let created = i64::try_from(created).ok()?;
    let cutoff = i64::try_from(cutoff).ok()?;
    let retained = i32::try_from(retained).ok()?;
    match checked(unsafe { senda_history(created, cutoff, retained) })? {
        0 => Some(false),
        1 => Some(true),
        _ => None,
    }
}

#[derive(Default)]
pub struct Session(i32);

impl Session {
    fn advance(&mut self, event: i32, expected: i32) -> bool {
        if checked(unsafe { senda_transition(self.0, event) }) != Some(expected) {
            return false;
        }
        self.0 = expected;
        true
    }

    pub fn start(&mut self) -> bool {
        self.advance(0, 6)
    }

    pub fn ready(&mut self) -> bool {
        self.advance(1, 1)
    }

    pub fn stop(&mut self) -> bool {
        self.advance(2, 2)
    }

    pub fn complete(&mut self) -> bool {
        self.advance(3, 3)
    }

    pub fn abort(&mut self, cancelled: bool) {
        // Download and dictation share the worker. Downloads do not own a session.
        if matches!(self.0, 6 | 1 | 2) {
            if cancelled {
                self.advance(4, 4);
            } else {
                self.advance(5, 5);
            }
        }
    }
}

/// Only for audio::Capture's in-memory PCM16 mono 16 kHz WAV.
pub fn validate_audio(wav: &[u8]) -> Result<(), &'static str> {
    let pcm = wav.get(44..).unwrap_or_default();
    let peak = pcm
        .chunks_exact(2)
        .map(|b| i16::from_le_bytes([b[0], b[1]]).unsigned_abs())
        .max()
        .unwrap_or_default() as f32
        / 32768.;
    match checked(unsafe { senda_audio((pcm.len() / 32) as i32, peak) }) {
        Some(0) => Ok(()),
        Some(1) => Err("Dictado demasiado corto. Mantén el atajo mientras hablas."),
        Some(2) => Err("No se detectó voz. Acerca el micrófono e inténtalo otra vez."),
        _ => Err("No se pudo completar el dictado."),
    }
}

/// Called only after insertion and a fresh focus check. The host independently
/// checks modifier verification and the RemoteDesktop portal grant.
pub fn can_enter(enabled: bool, live: bool) -> bool {
    checked(unsafe { senda_enter(1, enabled.into(), (!live).into(), 1) }) == Some(3)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn native_session_rejects_duplicates_and_late_results() {
        assert!(compatible());
        let mut s = Session::default();
        assert!(s.start());
        assert!(!s.start());
        assert!(s.ready() && s.stop());
        assert!(!s.stop());
        s.abort(true);
        assert!(!s.complete());
        assert!(s.start());
        s.abort(false);
        assert!(s.start() && s.ready() && s.stop() && s.complete());
        assert!(!s.complete());
    }

    #[test]
    fn pcm_duration_and_peak_are_checked_before_inference() {
        let mut wav = vec![0; 44 + 8000];
        assert!(validate_audio(&wav).is_err());
        wav[44..46].copy_from_slice(&i16::MIN.to_le_bytes());
        assert!(validate_audio(&wav).is_ok());
        assert!(validate_audio(&wav[..8042]).is_err());
    }

    #[test]
    fn cancelled_or_disabled_enter_is_never_dispatched() {
        assert!(!can_enter(false, true));
        assert!(!can_enter(true, false));
        assert!(can_enter(true, true));
    }

    #[test]
    fn model_and_history_boundaries_match_the_legacy_formats() {
        assert!(valid_model(1_000_000, *b"lmgg"));
        assert!(!valid_model(999_999, *b"lmgg"));
        assert!(!valid_model(1_000_000, *b"ggml"));
        assert_eq!(keep_history(10, 10, 499), Some(true));
        assert_eq!(keep_history(9, 10, 0), Some(false));
        assert_eq!(keep_history(10, 10, 500), Some(false));
        assert_eq!(keep_history(u64::MAX, 10, 0), None);
    }
}
