#!/usr/bin/env python3
"""Build a portable Pulso Drum bank from 1–8 authorized PCM WAV files, no dependencies."""
import argparse
import array
import os
from pathlib import Path
import struct
import sys
import tempfile
import wave
import zlib

MODES = {"layer": 0, "round-robin": 1, "velocity": 2}
MAGIC = b"PULSOBK1"
MAX_BYTES = 32 * 1024 * 1024
MAX_FRAMES = 480000

def pcm_as_floats(raw: bytes, width: int, channels: int, frames: int):
    if len(raw) != frames * width * channels:
        raise ValueError("truncated WAV")
    out = [array.array("f") for _ in range(channels)]
    denom = float(1 << (width * 8 - 1))
    stride = width * channels
    for offset in range(0, len(raw), stride):
        for c in range(channels):
            start = offset + c * width
            value = raw[start] - 128 if width == 1 else int.from_bytes(raw[start:start + width], "little", signed=True)
            out[c].append(value / denom)
    for channel in out:
        if sys.byteorder != "little":
            channel.byteswap()
    return out

def load_slot(path: Path):
    # This independent converter uses Python's PCM WAV reader; AIFF, FLAC and float WAV
    # are handled by the compiled plugin, not this script.
    if path.suffix.lower() not in (".wav", ".wave"):
        raise ValueError(f"{path.name}: the command-line converter accepts PCM WAV only")
    name = path.stem
    if not name or len(name) > 160 or any(ord(c) < 32 or ord(c) == 127 for c in name):
        raise ValueError(f"{path.name}: invalid or too long sample name")
    name_utf8 = name.encode("utf-8")
    if len(name_utf8) > 640:
        raise ValueError(f"{path.name}: sample name too long")
    with wave.open(str(path), "rb") as wav:
        channels, width, rate, frames, compression, _ = wav.getparams()
        if (compression != "NONE" or channels not in (1, 2) or width not in (1, 2, 3, 4)
                or not 8000 <= rate <= 192000 or not 1 <= frames <= MAX_FRAMES or frames > rate * 10):
            raise ValueError(f"{path.name}: use mono/stereo PCM WAV, 8–192 kHz, <=10 s, <=480000 frames")
        data = pcm_as_floats(wav.readframes(frames), width, channels, frames)
    slot = bytearray(struct.pack("<IIdI", frames, channels, float(rate), len(name_utf8)))
    slot.extend(name_utf8)
    for channel in data:
        slot.extend(channel.tobytes())
    return slot

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inputs", nargs="+", type=Path, help="1–8 WAV files in desired slot order")
    parser.add_argument("-o", "--output", required=True, type=Path, help="New .pulso file")
    parser.add_argument("--mode", choices=MODES, default="round-robin")
    parser.add_argument("--force", action="store_true", help="Replace an existing .pulso file")
    args = parser.parse_args()
    if not 1 <= len(args.inputs) <= 8:
        parser.error("Choose between 1 and 8 WAV files")
    if args.output.suffix.lower() != ".pulso":
        parser.error("Output must have the .pulso extension")
    if args.output.exists() and not args.force:
        parser.error("Output exists; choose a different name or pass --force")
    tmp = None
    try:
        # Validate all inputs before publishing anything.
        bank = bytearray(MAGIC)
        bank.extend(struct.pack("<II", MODES[args.mode], 8))
        for path in args.inputs:
            bank.extend(load_slot(path))
        bank.extend(struct.pack("<I", 0) * (8 - len(args.inputs)))
        bank.extend(struct.pack("<I", zlib.crc32(bank)))
        if len(bank) > MAX_BYTES:
            raise ValueError("bank too large")
        with tempfile.NamedTemporaryFile(dir=args.output.parent, delete=False) as handle:
            tmp = Path(handle.name)
            handle.write(bank)
            handle.flush()
            os.fsync(handle.fileno())
        # Atomic publication; no-overwrite public creation unless user passed --force.
        if args.force:
            os.replace(tmp, args.output)
        else:
            os.link(tmp, args.output)
            tmp.unlink()
        tmp = None
        print(f"Saved {args.output} ({len(args.inputs)} slots, {args.mode})")
        return 0
    except (OSError, EOFError, ValueError, wave.Error) as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1
    finally:
        if tmp is not None:
            tmp.unlink(missing_ok=True)

if __name__ == "__main__":
    sys.exit(main())
