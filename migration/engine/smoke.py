"""Run protocol, cancellation, cache and inference checks on a local WAV fixture."""
import argparse
import io
import json
from pathlib import Path
import struct
import subprocess
import sys
import time
import wave


def request(worker, request_id, operation, audio=b"", **params):
    header = json.dumps(dict(version=1, id=request_id, operation=operation,
                             audioBytes=len(audio), **params)).encode()
    worker.stdin.write(struct.pack("<I", len(header)) + header + audio)
    worker.stdin.flush()


def response(worker):
    prefix = worker.stdout.read(4)
    if len(prefix) != 4:
        raise RuntimeError(f"Worker stopped, exit code {worker.poll()}")
    size = struct.unpack("<I", prefix)[0]
    if not 2 <= size <= 65536:
        raise RuntimeError("Malformed response")
    reply = json.loads(worker.stdout.read(size))
    if reply["version"] != 1 or reply["kind"] == "error":
        raise RuntimeError(reply.get("error", "Protocol mismatch"))
    return reply


def check(worker, kind):
    reply = response(worker)
    if reply["kind"] != kind:
        raise RuntimeError(f"Expected {kind}, received {reply['kind']}")
    return reply["data"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", required=True)
    parser.add_argument("--audio", required=True, type=Path)
    parser.add_argument("--model", required=True, type=Path)
    parser.add_argument("--language", choices=["es", "en", "auto"], required=True)
    parser.add_argument("--expect", required=True)
    parser.add_argument("--vulkan", action="store_true")
    parser.add_argument("--engine")
    parser.add_argument("--repeat", action="store_true")
    parser.add_argument("--cancel", action="store_true")
    args = parser.parse_args()
    buf = io.BytesIO()
    with wave.open(str(args.audio), "rb") as source, wave.open(buf, "wb") as target:
        target.setparams(source.getparams())
        target.writeframes(source.readframes(source.getnframes()))
    pcm = buf.getvalue()
    with subprocess.Popen([args.worker, "--data-directory", args.model.parent.parent],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as worker:
        try:
            check(worker, "ready")
            cfg = dict(cpuThreads=4, acceleration="vulkan" if args.vulkan else "cpu",
                       language=args.language)
            if sys.platform == "win32":
                cfg["modelPath"] = str(args.model.resolve())
                request(worker, "config", "configure", settings=cfg)
            else:
                request(worker, "config", "configure", settings=cfg, model=args.model.name)
            check(worker, "configured")
            if args.cancel:
                request(worker, "discard", "transcribe", pcm)
                time.sleep(.02)
                request(worker, "cancel", "cancel")
                events = {response(worker)["kind"], response(worker)["kind"]}
                if events != {"cancel-requested", "cancelled"}:
                    raise RuntimeError(f"Unexpected cancellation sequence {events}")
                print("Cancellation OK")
            for i in range(2 if args.repeat else 1):
                request(worker, str(i), "transcribe", pcm)
                result = check(worker, "transcript")
                if args.expect.casefold() not in result["text"].casefold():
                    raise RuntimeError("Unexpected transcription")
                if args.engine and args.engine not in result["engine"]:
                    raise RuntimeError(f"Unexpected backend {result['engine']}")
                if i and result["loadSeconds"] != 0:
                    raise RuntimeError("Model cache lost")
                print(args.language, result["model"], result["engine"], result["processingSeconds"], "OK")
            request(worker, "free", "unload")
            check(worker, "unloaded")
        finally:
            worker.stdin.close()
            try:
                worker.wait(timeout=10)
            except subprocess.TimeoutExpired:
                worker.kill()
                raise


if __name__ == "__main__":
    main()
