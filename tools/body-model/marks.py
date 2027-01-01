"""marks.json, what mark.html saves: where you are in the clips (M22, SR-24).

    {"version": 1, "clips": {"evening_left": {"nobody": false, "drop": [12],
        "points": [{"frame": 0, "x": 0.5, "y": 0.8, "body": true}]}}}

x and y are shares of the picture. nobody: you are in none of the clip's pictures. drop: pictures
whose outline is wrong, which aren't trained on.
"""

import json
import re


def read_marks(folder):
    try:
        data = json.loads((folder / "marks.json").read_text(encoding="utf-8"))
    except FileNotFoundError:
        raise SystemExit(f"There is no marks.json in {folder}. Mark the clips with mark.html and save it there.")
    except ValueError as error:
        raise SystemExit(f"marks.json can't be read: {error}")
    if not isinstance(data, dict) or data.get("version") != 1 or not isinstance(data.get("clips"), dict):
        raise SystemExit("marks.json isn't one from mark.html.")
    marks = {}
    for name, clip in data["clips"].items():
        if not re.fullmatch(r"[A-Za-z0-9_-]+", name):
            raise SystemExit(f"marks.json names a wrong clip: {name}")
        try:
            points = [(int(p["frame"]), float(p["x"]), float(p["y"]), p["body"] is True) for p in clip.get("points", [])]
            marks[name] = {"nobody": clip.get("nobody") is True, "drop": {int(d) for d in clip.get("drop", [])}, "points": points}
        except (AttributeError, KeyError, TypeError, ValueError) as error:
            raise SystemExit(f"marks.json has a wrong entry for {name}: {error!r}")
        if any(f < 0 or not (0 <= x <= 1 and 0 <= y <= 1) for f, x, y, _ in points):
            raise SystemExit(f"marks.json has a point outside the pictures of {name}.")
        if marks[name]["nobody"] and points:
            raise SystemExit(f"{name} is marked as without you, and has points on you.")
    return marks
