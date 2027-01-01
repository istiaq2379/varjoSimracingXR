"""Draws your outline in every picture of a clip, from the few points you clicked (M22, SR-24).

    python outline.py <work folder>

SAM 2 (Meta, Apache 2.0) follows you through the clip. It is far too slow for a game, so it
only makes the examples that the small model learns from. Its file is downloaded once; the
pictures never leave the PC. Look through the result in mark.html.
"""

import argparse
import json
import sys
from pathlib import Path

from marks import read_marks

TEACHER = "facebook/sam2.1-hiera-large"


def fingerprint(mark):
    """What an outline was made from. Dropping a picture doesn't change it."""
    return json.dumps([mark["nobody"], mark["points"]])


def waiting(work, marks):
    """The clips whose outlines are missing or were made from other points."""
    clips = []
    for name, mark in sorted(marks.items()):
        if not (work / "clips" / name / "done").is_file():
            raise SystemExit(f"marks.json names the clip {name}, which isn't there.")
        if not mark["nobody"] and not any(body for *_, body in mark["points"]):
            continue  # not marked yet
        made = work / "outlines" / name / "made-from.json"
        if not made.is_file() or made.read_text(encoding="utf-8") != fingerprint(mark):
            clips.append(name)
    return clips


def follow(predictor, clip, points):
    """{picture number: True where you are}, from the clicked pictures forwards and backwards."""
    import numpy as np
    import torch

    first = min(frame for frame, *_ in points)
    with torch.inference_mode(), torch.autocast("cuda", dtype=torch.bfloat16):
        state = predictor.init_state(video_path=str(clip))
        width, height = state["video_width"], state["video_height"]
        for frame in sorted({f for f, *_ in points}):
            here = [p for p in points if p[0] == frame]
            predictor.add_new_points_or_box(
                inference_state=state, frame_idx=frame, obj_id=1,
                points=np.array([(x * width, y * height) for _, x, y, _ in here], np.float32),
                labels=np.array([int(body) for *_, body in here], np.int32))
        masks = {}
        for reverse in (False, True):
            for frame, _, scores in predictor.propagate_in_video(state, start_frame_idx=first, reverse=reverse):
                masks[frame] = (scores[0, 0] > 0).cpu().numpy()
        predictor.reset_state(state)
    return masks


def main(work):
    marks = read_marks(work)
    clips = waiting(work, marks)
    print(f"{len(clips)} clips to outline.")
    predictor = None
    for name in clips:
        clip, target, mark = work / "clips" / name, work / "outlines" / name, marks[name]
        target.mkdir(parents=True, exist_ok=True)
        (target / "made-from.json").unlink(missing_ok=True)
        for old in target.glob("*.png"):
            old.unlink()
        if not mark["nobody"]:
            import numpy as np
            from PIL import Image

            pictures = len(list(clip.glob("*.jpg")))
            if max(f for f, *_ in mark["points"]) >= pictures:
                raise SystemExit(f"marks.json has a point after the last picture of {name}.")
            if predictor is None:
                from sam2.sam2_video_predictor import SAM2VideoPredictor

                predictor = SAM2VideoPredictor.from_pretrained(TEACHER)
            for frame, mask in follow(predictor, clip, mark["points"]).items():
                Image.fromarray(mask.astype(np.uint8) * 255).save(target / f"{frame:05}.png")
        (target / "made-from.json").write_text(fingerprint(mark), encoding="utf-8")
        print(f"{name}: done")
    print("Open the work folder in mark.html and look through the outlines.")


if __name__ == "__main__":
    arguments = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    arguments.add_argument("work", type=Path)
    sys.exit(main(arguments.parse_args().work))
