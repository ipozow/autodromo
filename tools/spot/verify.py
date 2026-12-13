#!/usr/bin/env python3
"""Check our three share files locally. No API call or upload."""
from collections import deque
from fractions import Fraction
from pathlib import Path
import json
import re
import shutil
import subprocess
import sys
import unicodedata

ROOT = Path(__file__).resolve().parents[2]
DEST = ROOT / "out" / "X"
FILMS = {
    "4x5": (1080, 1350, 27),
    "16x9": (1920, 1080, 27),
    "15s": (1080, 1350, 15),
}

def check(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def probe(movie, *flags):
    args = ["ffprobe", "-hide_banner", "-v", "error", "-print_format", "json", *flags, movie]
    return json.loads(subprocess.check_output(args))


def boxes(movie):
    tags = []
    with movie.open("rb") as stream:
        while header := stream.read(8):
            check(len(header) == 8, "Damaged MP4 header")
            length = int.from_bytes(header[:4], "big")
            tags.append(header[4:])
            if length == 0:
                break
            if length == 1:
                length = int.from_bytes(stream.read(8), "big") - 8
            check(length >= 8, "Damaged MP4 box")
            stream.seek(length - 8, 1)
    return tags


def verify(edition):
    width, height, seconds = FILMS[edition]
    movie = DEST / f"Autodromo-X-{edition}.mp4"
    container = probe(movie, "-show_streams", "-show_format")
    video, audio = container["streams"]
    if shutil.which("avmediainfo"):
        native = subprocess.run(["avmediainfo", movie, "--formatextensions"], capture_output=True,
                                check=True, text=True).stdout
        check(native.count("System support for decoding this track: Yes") == 2, "macOS cannot decode both tracks")
        check(native.count("ITU_R_709_2") >= 3, "Native color interpretation")
    tags = boxes(movie)
    check(tags.index(b"moov") < tags.index(b"mdat"), "Missing fast start")
    check(movie.stat().st_size < 512_000_000, "Upload too large")
    check((video["width"], video["height"]) == (width, height), "Wrong dimensions")
    check(video["codec_name"] == "h264" and video["profile"] == "High", "H.264 profile")
    check(video["pix_fmt"] == "yuv420p" and video["field_order"] == "progressive", "Pixel layout")
    check(video["sample_aspect_ratio"] == "1:1", "Non-square pixels")
    check(all(video[k] == "bt709" for k in ("color_space", "color_primaries", "color_transfer")), "Colour tags")
    check(all(Fraction(video[k]) == 30 for k in ("r_frame_rate", "avg_frame_rate")), "Frame rate")
    check(int(video["nb_frames"]) == 30 * seconds, "Wrong cut length")
    check(audio["codec_name"] == "aac" and audio["profile"] == "LC", "Audio codec")
    check(int(audio["sample_rate"]) == 48000 and audio["channels"] == 2, "Stereo audio")
    for stream in video, audio:
        check(abs(float(stream["duration"]) - seconds) < .001, "A/V duration")
        check(abs(float(stream["start_time"])) < .001, "A/V start")
    packets = probe(movie, "-show_packets", "-show_entries", "packet=stream_index,pts_time,dts_time,size,flags")["packets"]
    timestamps = sorted(float(p["pts_time"]) for p in packets if p["stream_index"] == 0)
    check(len(timestamps) == 30 * seconds, "Missing video packet")
    check(all(abs(val - i / 30) < 1.e-5 for i, val in enumerate(timestamps)), "Dropped or duplicate presentation time")
    keys = sorted(round(float(p["pts_time"]) * 30) for p in packets if p["stream_index"] == 0 and "K" in p["flags"])
    check(keys[0] == 0 and max(b - a for a, b in zip(keys, keys[1:] + [30 * seconds])) <= 60, "Keyframe interval")
    run, peak_bps = 0, 0
    window = deque()
    for dts, nbytes in sorted((round(float(p["dts_time"]) * 1e6), int(p["size"])) for p in packets):
        while window and dts - window[0][0] >= 1_000_000:
            run -= window.popleft()[1]
        window.append((dts, nbytes))
        run += nbytes
        peak_bps = max(peak_bps, 8 * run)
    check(peak_bps < 25_000_000, "Peak rolling bit rate")
    # Decode every frame and every audio packet. No video re-encoding.
    decode = subprocess.run([
        "ffmpeg", "-hide_banner", "-nostats", "-xerror", "-i", movie,
        "-vf", "blackdetect=d=0.033:pix_th=0.04,freezedetect=n=-58dB:d=0.25",
        "-af", "silencedetect=n=-60dB:d=0.25,ebur128=peak=true:framelog=verbose",
        "-f", "null", "-"
    ], text=True, stderr=subprocess.PIPE)
    log = decode.stderr
    check(decode.returncode == 0, log[-600:])
    for event in ("black_start:", "freeze_start:", "silence_start:"):
        check(event not in log, f"Unexpected {event} in {movie}")
    loudness = float(re.findall(r"I:\s+([-.\d]+) LUFS", log)[-1])
    peak = float(re.findall(r"Peak:\s+([-.\d]+) dBFS", log)[-1])
    check(-16 <= loudness <= -12 and peak <= -1, "Master level")
    print(f"{movie.name}  {width}×{height}  {len(timestamps)}f  {seconds}s  "
          f"{movie.stat().st_size / 1.e6:.2f} MB  peak(1s) {peak_bps / 1.e6:.2f} Mbps  "
          f"{loudness:g} LUFS  {peak:g} dBTP")


if __name__ == "__main__":
    post = (DEST / "Post-EN.txt").read_text(encoding="utf-8").strip()
    check(post == (ROOT / "tools/spot/Post-EN.txt").read_text(encoding="utf-8").strip(), "Copy mismatch")
    # Only Latin letters, ASCII punctuation, whitespace and a curly apostrophe.
    text = unicodedata.normalize("NFC", post)
    check(all(ord(c) <= 0x10ff or c == "’" for c in text), "Review X character weights")
    check(0 < len(text) <= 280 and "://" not in text, "Post length")
    print(f"English post  {len(text)} characters")
    for edition in sys.argv[1:] or FILMS:
        verify(edition)
