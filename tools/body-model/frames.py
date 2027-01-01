"""Turns recordings from the headset's cameras into pictures to mark (M22, SR-24).

    python frames.py <folder with the recordings> <work folder>

A recording is a folder with recording.json and one file per eye, left.raw and right.raw: the
pictures one after the other, without anything between them. recording.json:

    {"version": 1, "width": 832, "height": 640, "fps": 90, "pixels": "nv12", "frames": 2700}

pixels is nv12, rgb8 or gray8. Each eye becomes a clip: a folder clips/<recording>_<eye> with
00000.jpg, 00001.jpg and so on, PICTURES_PER_SECOND of them.
"""

import argparse
import json
import re
import sys
from pathlib import Path

EYES = ("left", "right")
PICTURES_PER_SECOND = 10  # pictures closer together teach nothing new
BYTES = {"nv12": lambda w, h: w * h * 3 // 2, "rgb8": lambda w, h: w * h * 3, "gray8": lambda w, h: w * h}
LARGEST_SIDE = 8192


def read_recording(folder):
    """recording.json, checked against the files' sizes."""
    try:
        about = json.loads((folder / "recording.json").read_text(encoding="utf-8"))
        width, height, frames = (int(about[k]) for k in ("width", "height", "frames"))
        fps, pixels = float(about["fps"]), about["pixels"]
    except (ValueError, KeyError, TypeError) as error:
        raise SystemExit(f"{folder.name}: recording.json can't be used: {error!r}")
    if about.get("version") != 1 or pixels not in BYTES or not (0 < width <= LARGEST_SIDE and 0 < height <= LARGEST_SIDE and frames > 0 and fps > 0):
        raise SystemExit(f"{folder.name}: recording.json isn't one this tool knows.")
    if pixels == "nv12" and (width % 2 or height % 2):
        raise SystemExit(f"{folder.name}: an nv12 picture has an even width and height.")
    size = BYTES[pixels](width, height)
    for eye in EYES:
        there = (folder / f"{eye}.raw").stat().st_size if (folder / f"{eye}.raw").is_file() else 0
        if there != size * frames:
            raise SystemExit(f"{folder.name}: {eye}.raw has {there} bytes, and {frames} pictures need {size * frames}. Was the recording cut off?")
    return {"width": width, "height": height, "frames": frames, "fps": fps, "pixels": pixels, "size": size}


def chosen(frames, fps):
    """The numbers of the frames to keep, evenly spread."""
    step = max(1.0, fps / PICTURES_PER_SECOND)
    return [int(i * step) for i in range(int((frames - 1) / step) + 1)]


def to_rgb(data, about):
    """One picture's bytes as rows of red, green, blue."""
    import numpy as np

    width, height = about["width"], about["height"]
    raw = np.frombuffer(data, np.uint8)
    if about["pixels"] == "rgb8":
        return raw.reshape(height, width, 3)
    bright = raw[:width * height].reshape(height, width)
    if about["pixels"] == "gray8":
        return np.repeat(bright[:, :, None], 3, axis=2)
    colour = raw[width * height:].reshape(height // 2, width // 2, 2).repeat(2, axis=0).repeat(2, axis=1).astype(np.float32) - 128
    y, u, v = bright.astype(np.float32), colour[:, :, 0], colour[:, :, 1]  # full range, BT.601
    return np.clip(np.stack((y + 1.402 * v, y - 0.344136 * u - 0.714136 * v, y + 1.772 * u), axis=2) + 0.5, 0, 255).astype(np.uint8)


def save_picture(data, about, target):
    from PIL import Image

    Image.fromarray(to_rgb(data, about)).save(target, quality=95)


def unpack(recordings, work, save=save_picture):
    """Writes the clips that aren't there yet and returns the names of all."""
    folders = sorted(f for f in recordings.iterdir() if (f / "recording.json").is_file())
    if not folders:
        raise SystemExit(f"There is no recording in {recordings}.")
    clips = []
    for folder in folders:
        if not re.fullmatch(r"[A-Za-z0-9_-]+", folder.name):
            raise SystemExit(f"Rename the recording '{folder.name}': use only letters, digits, - and _.")
        about = read_recording(folder)
        for eye in EYES:
            clip = work / "clips" / f"{folder.name}_{eye}"
            clips.append(clip.name)
            if (clip / "done").is_file():
                continue
            clip.mkdir(parents=True, exist_ok=True)
            with open(folder / f"{eye}.raw", "rb") as raw:
                for i, frame in enumerate(chosen(about["frames"], about["fps"])):
                    raw.seek(frame * about["size"])
                    save(raw.read(about["size"]), about, clip / f"{i:05}.jpg")
            (clip / "done").write_text("", encoding="utf-8")
            print(f"{clip.name}: {len(list(clip.glob('*.jpg')))} pictures")
    return clips


if __name__ == "__main__":
    arguments = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    arguments.add_argument("recordings", type=Path)
    arguments.add_argument("work", type=Path)
    given = arguments.parse_args()
    unpack(given.recordings, given.work)
    sys.exit(0)
