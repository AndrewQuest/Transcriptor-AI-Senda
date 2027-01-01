"""Exercise the Blood ABI and the real Linux worker using a local WAV fixture."""
import argparse
import ctypes
import io
import json
from pathlib import Path
import struct
import subprocess
import wave


def load_audio(path):
    with wave.open(str(path), "rb") as source:
        if (source.getframerate(), source.getnchannels(), source.getsampwidth()) != (16000, 1, 2):
            raise ValueError("Expected mono 16 kHz PCM16")
        if source.getnframes() > 120 * 16000:
            raise ValueError("Audio exceeds two minutes")
        pcm = source.readframes(source.getnframes())
        buf = io.BytesIO()
        with wave.open(buf, "wb") as output:
            output.setparams(source.getparams())
            output.writeframes(pcm)
    peak = max(map(abs, memoryview(pcm).cast("h")), default=0) / 32768
    return buf.getvalue(), len(pcm) // 32, peak


def receive(pipe):
    length, = struct.unpack("<I", pipe.read(4))
    if not 2 <= length <= 65536:
        raise RuntimeError("Invalid header length")
    reply = json.loads(pipe.read(length))
    if reply["version"] != 1:
        raise RuntimeError("Wrong protocol")
    return reply


def call(process, request, operation, audio=b"", **options):
    header = json.dumps(dict(version=1, id=request, operation=operation,
                             audioBytes=len(audio), **options)).encode()
    process.stdin.write(struct.pack("<I", len(header)) + header + audio)
    process.stdin.flush()
    reply = receive(process.stdout)
    if reply["id"] != request or reply["kind"] == "error":
        raise RuntimeError(reply.get("error") or "Unexpected worker reply")
    return reply


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--library", default="artifacts/blood-linux/native/libsenda_blood.so")
    parser.add_argument("--worker", default="artifacts/native-engine/linux/Senda.Worker")
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--audio", type=Path, required=True)
    parser.add_argument("--language", choices=["es", "en"], required=True)
    parser.add_argument("--expect", required=True)
    args = parser.parse_args()
    if args.model.parent.name != "models" or not args.model.is_file():
        parser.error("Expected an installed GGML file inside a models directory")
    lib = ctypes.CDLL(str(Path(args.library).resolve()))

    def check(result, expected):
        if lib.blood_last_trap_code() != 0 or result != expected:
            raise RuntimeError("Unexpected Blood result")

    check(lib.senda_abi(), 1)
    audio, duration, peak = load_audio(args.audio)
    with subprocess.Popen([args.worker, "--data-directory", str(args.model.parent.parent)],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as worker:
        try:
            if receive(worker.stdout)["kind"] != "ready":
                raise RuntimeError("Worker did not start")
            config = call(worker, "1", "configure", model=args.model.name,
                          settings={"language": args.language, "cpuThreads": 4})
            if config["kind"] != "configured":
                raise RuntimeError("Configuration failed")
            state = 0
            for event, next_state in enumerate([6, 1, 2]):
                check(lib.senda_transition(state, event), next_state)
                state = next_state
            check(lib.senda_audio(duration, ctypes.c_float(peak)), 0)
            reply = call(worker, "2", "transcribe", audio)
            if reply["kind"] != "transcript" or args.expect.casefold() not in reply["data"]["text"].casefold():
                raise RuntimeError("Unexpected transcription")
            check(lib.senda_transition(state, 3), 3)
            print(args.language, args.model.name, "OK")
        finally:
            worker.stdin.close()
            try:
                worker.wait(timeout=10)
            except subprocess.TimeoutExpired:
                worker.kill()
                raise


if __name__ == "__main__":
    main()
