"""UT-50, the training half: unpacking a recording, the marks, what is trained on, and that
train.py treats a picture as SimRacingXR does.

    python -m unittest discover -s tools/body-model -p "test_*.py"

Needs Python, and numpy for the colours. Made-up pictures only. Drawing the outlines, training
and the finished model are tested on the PC (IT-25).
"""

import importlib.util
import json
import re
import tempfile
import unittest
from pathlib import Path

import frames
import outline
import prepare
import train
from marks import read_marks

REPO = Path(__file__).parent.parent.parent
ON_ME = [{"frame": 0, "x": 0.5, "y": 0.8, "body": True}]


class WithFolder(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder, self.work = Path(temporary.name) / "recordings", Path(temporary.name) / "work"
        self.folder.mkdir()
        self.work.mkdir()

    def mark(self, clips):
        (self.work / "marks.json").write_text(json.dumps({"version": 1, "clips": clips}), encoding="utf-8")


class FramesTest(WithFolder):
    def record(self, name, frames_there=90, **change):
        folder = self.folder / name
        folder.mkdir()
        about = {"version": 1, "width": 4, "height": 2, "fps": 90, "pixels": "gray8", "frames": 90, **change}
        (folder / "recording.json").write_text(json.dumps(about), encoding="utf-8")
        for eye in frames.EYES:
            (folder / f"{eye}.raw").write_bytes(b"".join(bytes([i]) * 8 for i in range(frames_there)))

    def test_ten_pictures_a_second_of_each_eye(self):
        self.record("evening")
        kept = []
        clips = frames.unpack(self.folder, self.work, lambda data, about, target: (kept.append(data[0]), target.write_bytes(data)))
        self.assertEqual(["evening_left", "evening_right"], clips)
        self.assertEqual([0, 9, 18, 27, 36, 45, 54, 63, 72, 81] * 2, kept)
        self.assertTrue((self.work / "clips/evening_right/00009.jpg").is_file())
        frames.unpack(self.folder, self.work, lambda *_: self.fail("the same clip isn't unpacked twice"))
        self.assertEqual([0, 1, 2], frames.chosen(3, 5), "a slow recording keeps every picture")

    def test_a_broken_recording_is_refused(self):
        with self.assertRaisesRegex(SystemExit, "no recording"):
            frames.unpack(self.folder, self.work)
        for name, change, why in (("a", {"frames_there": 89}, "cut off"), ("b", {"pixels": "jpeg"}, "isn't one"), ("c", {"width": 0}, "isn't one"),
                                  ("d", {"height": "x"}, "can't be used"), ("e", {"pixels": "nv12", "height": 3}, "even"), ("f g", {}, "Rename")):
            self.record(name, **change)
            with self.assertRaisesRegex(SystemExit, why):
                frames.unpack(self.folder, self.work, lambda *_: None)
            for file in (self.folder / name).iterdir():
                file.unlink()
            (self.folder / name).rmdir()

    @unittest.skipUnless(importlib.util.find_spec("numpy"), "needs numpy")
    def test_colours(self):
        about = {"width": 2, "height": 2, "pixels": "nv12"}
        self.assertEqual([[[100, 100, 100]] * 2] * 2, frames.to_rgb(bytes([100] * 4 + [128, 128]), about).tolist())
        red = frames.to_rgb(bytes([76] * 4 + [85, 255]), about)[0, 0].tolist()
        self.assertTrue(red[0] > 250 and max(red[1:]) < 5, red)
        self.assertEqual([[[1, 2, 3], [4, 5, 6]]], frames.to_rgb(bytes([1, 2, 3, 4, 5, 6]), {"width": 2, "height": 1, "pixels": "rgb8"}).tolist())


class MarksTest(WithFolder):
    def test_wrong_marks_are_refused(self):
        with self.assertRaisesRegex(SystemExit, "no marks.json"):
            read_marks(self.work)
        for clips, why in (({"../x": {}}, "wrong clip"), ({"a_left": {"points": [{"frame": 0}]}}, "wrong entry"),
                           ({"a_left": {"points": [{**ON_ME[0], "x": 1.5}]}}, "outside"), ({"a_left": {"nobody": True, "points": ON_ME}}, "without you")):
            self.mark(clips)
            with self.assertRaisesRegex(SystemExit, why):
                read_marks(self.work)


class PrepareTest(WithFolder):
    def clips(self, recordings, empty=()):
        marks = {}
        for name in (*recordings, *empty):
            for eye in frames.EYES:
                clip = f"{name}_{eye}"
                marks[clip] = {"nobody": True} if name in empty else {"points": ON_ME, "drop": [2]}
                for folder, ending in ((self.work / "clips" / clip, ".jpg"), (self.work / "outlines" / clip, ".png")):
                    folder.mkdir(parents=True)
                    for i in range(4):
                        (folder / f"{i:05}{ending}").write_bytes(b"")
                (self.work / "clips" / clip / "done").write_text("")
        self.mark(marks)
        for clip, mark in read_marks(self.work).items():
            (self.work / "outlines" / clip / "made-from.json").write_text(outline.fingerprint(mark), encoding="utf-8")
        return marks

    def test_whole_recordings_are_set_aside(self):
        self.clips([f"r{i}" for i in range(10)], empty=("room1", "room2"))
        train_on, check_with = prepare.examples(self.work)
        names = [{prepare.recording_of(p.parent.name) for p, _ in half} for half in (train_on, check_with)]
        self.assertFalse(names[0] & names[1], "no recording is in both")
        self.assertEqual((8, 2), tuple(len([n for n in half if n.startswith("r") and not n.startswith("room")]) for half in names))
        self.assertEqual((1, 1), tuple(len([n for n in half if n.startswith("room")]) for half in names))
        self.assertEqual(10 * 2 * 3 + 2 * 2 * 4, len(train_on) + len(check_with), "the dropped pictures are left out")
        self.assertTrue(all((o is None) == p.parent.name.startswith("room") for p, o in train_on + check_with))
        self.assertEqual((train_on, check_with), tuple(prepare.examples(self.work)))

    def test_what_isnt_ready_is_refused(self):
        marks = self.clips(["a", "b"])
        with self.assertRaisesRegex(SystemExit, "too few"):
            prepare.examples(self.work)
        marks["a_left"]["points"] = ON_ME + [{"frame": 3, "x": 0.1, "y": 0.1, "body": False}]
        self.mark(marks)
        self.assertEqual(["a_left"], outline.waiting(self.work, read_marks(self.work)))
        with self.assertRaisesRegex(SystemExit, "newest points"):
            prepare.examples(self.work)


class SameAsTheAppTest(unittest.TestCase):
    def test_the_numbers_agree(self):
        code = (REPO / "src/detection/BodyOutline/BodyOutline.cpp").read_text(encoding="utf-8")
        head = (REPO / "src/detection/BodyOutline/BodyOutline.h").read_text(encoding="utf-8")
        for name, ours in (("kMean", train.MEAN), ("kSpread", train.SPREAD)):
            theirs = re.search(name + r" = \{([^}]*)\}", code).group(1)
            self.assertEqual(ours, tuple(float(v.strip().rstrip("f")) for v in theirs.split(",")))
        for name, ours in (("kBodyModelWidth", train.WIDTH), ("kBodyModelHeight", train.HEIGHT), ("kBodyModelEyes", train.EYES)):
            self.assertEqual(ours, int(re.search(name + r" = (\d+);", head).group(1)))

    def test_only_a_good_model_is_used(self):
        overlap, ghost = train.result([(90, 100, 95, 95, 1000), (100, 100, 100, 100, 1000), (0, 20, 20, 0, 1000)])
        self.assertAlmostEqual(0.95, overlap)
        self.assertAlmostEqual(0.02, ghost)
        self.assertFalse(train.good(overlap, ghost))
        self.assertTrue(train.good(0.95, 0.0))
        self.assertFalse(train.good(*train.result([])), "nothing to check with")


if __name__ == "__main__":
    unittest.main()
