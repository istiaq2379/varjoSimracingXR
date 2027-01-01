"""Chooses what the body model trains on and what it is checked with (M22, SR-24).

Used by train.py. Whole recordings are set aside for the check, both eyes together: pictures of
one recording are nearly the same, so a model checked on them would look better than it is.
"""

import hashlib

from frames import EYES
from marks import read_marks
from outline import waiting

CHECK_SHARE = 5        # one recording in this many is for checking
FEWEST_RECORDINGS = 3  # with you in them
GOOD_RECORDINGS = 10


def recording_of(clip):
    for eye in EYES:
        if clip.endswith("_" + eye):
            return clip[:-len(eye) - 1]
    raise SystemExit(f"{clip} isn't a clip from frames.py.")


def split(marks):
    """(recordings to train on, recordings to check with), the same for the same recordings."""
    with_you = {recording_of(c) for c, m in marks.items() if not m["nobody"]}
    train, check = set(), set()
    for group in (with_you, {recording_of(c) for c in marks} - with_you):
        names = sorted(group, key=lambda n: hashlib.sha256(n.encode("utf-8")).hexdigest())
        count = max(1, round(len(names) / CHECK_SHARE)) if len(names) > 1 else 0
        check |= set(names[:count])
        train |= set(names[count:])
    return train, check


def examples(work):
    """(to train on, to check with): lists of (picture, outline), outline None where you aren't there."""
    marks = {name: mark for name, mark in read_marks(work).items() if mark["nobody"] or mark["points"]}
    if late := waiting(work, marks):
        raise SystemExit(f"{late[0]} has no outlines for its newest points. Run outline.py first.")
    count = len({recording_of(c) for c, m in marks.items() if not m["nobody"]})
    if count < FEWEST_RECORDINGS:
        raise SystemExit(f"{count} marked recordings with you in them are too few: at least {FEWEST_RECORDINGS}, and {GOOD_RECORDINGS} or more are better.")
    if count < GOOD_RECORDINGS:
        print(f"{count} recordings with you are enough to try. {GOOD_RECORDINGS} or more make it much more certain.")
    halves = []
    for names in split(marks):
        half = []
        for clip, mark in sorted(marks.items()):
            if recording_of(clip) not in names:
                continue
            for picture in sorted((work / "clips" / clip).glob("*.jpg")):
                if int(picture.stem) in mark["drop"]:
                    continue
                outline = None if mark["nobody"] else work / "outlines" / clip / (picture.stem + ".png")
                if outline is not None and not outline.is_file():
                    raise SystemExit(f"{clip} has no outline for picture {picture.stem}. Run outline.py again.")
                half.append((picture, outline))
        halves.append(half)
    return halves
