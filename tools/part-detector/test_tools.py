"""UT-48, the training half: prepare.py, and that train.py treats a picture as the launcher does.

    python -m unittest discover -s tools/part-detector -p "test_*.py"

Needs only Python itself. Training and the finished model are tested on the PC (IT-23).
"""

import json
import re
import tempfile
import unittest
from pathlib import Path

import prepare
import train

HERE = Path(__file__).parent
REPO = HERE.parent.parent
WHEEL, BOX = {"part": "wheel", "box": [0.1, 0.2, 0.6, 0.7]}, {"part": "button_box", "box": [0.7, 0.5, 0.9, 0.8]}


class PrepareTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.pictures, self.output = Path(temporary.name) / "pictures", Path(temporary.name) / "data"
        self.pictures.mkdir()

    def label(self, pictures):
        for name in pictures:
            (self.pictures / name).write_bytes(b"picture")
        (self.pictures / "labels.json").write_text(json.dumps({"version": 1, "pictures": pictures}), encoding="utf-8")

    def run_it(self):
        def save(source, target):
            target.write_bytes(source.read_bytes())
            return 1000, 500
        prepare.prepare(self.pictures, self.output, save)
        return [json.loads((self.output / f / "_annotations.coco.json").read_text(encoding="utf-8")) for f in ("train", "valid")]

    def test_every_picture_once_and_each_part_in_both_halves(self):
        self.label({**{f"w{i}.jpg": [WHEEL] for i in range(20)}, **{f"b{i}.png": [BOX, WHEEL] for i in range(10)}, **{f"n{i}.jpg": [] for i in range(5)}, "b0.jpg": [BOX]})
        both = self.run_it()
        names = [i["file_name"] for half in both for i in half["images"]]
        self.assertEqual(36, len(set(names)), "b0.jpg and b0.png are two pictures")
        for half, folder in zip(both, ("train", "valid")):
            self.assertEqual({1, 2}, {a["category_id"] for a in half["annotations"]})
            self.assertEqual(["wheel", "button_box"], [c["name"] for c in half["categories"]])
            self.assertTrue(all((self.output / folder / i["file_name"]).is_file() for i in half["images"]))
        self.assertEqual(7, len(both[1]["images"]))
        wheel = next(a for a in both[0]["annotations"] if a["category_id"] == 1)
        self.assertEqual([100.0, 100.0, 500.0, 250.0], wheel["bbox"])
        self.assertEqual(both, self.run_it(), "the same again, over its own old output")

    def test_what_cant_be_used_is_refused(self):
        with self.assertRaisesRegex(SystemExit, "no labels.json"):
            self.run_it()
        for pictures, why in (({"a.jpg": [WHEEL]}, "Too few"), ({"../a.jpg": [WHEEL]}, "outside"),
                              ({"a.jpg": [{"part": "wheel", "box": [0.5, 0.2, 0.5, 0.7]}]}, "wrong box"), ({"a.jpg": [{"part": "pedal", "box": [0, 0, 1, 1]}]}, "wrong box")):
            (self.pictures / "labels.json").write_text(json.dumps({"version": 1, "pictures": pictures}), encoding="utf-8")
            (self.pictures / "a.jpg").write_bytes(b"picture")
            with self.assertRaisesRegex(SystemExit, why):
                self.run_it()
        self.label({f"{i}.jpg": [WHEEL, BOX] for i in range(20)})
        self.output.mkdir()
        (self.output / "holiday.jpg").write_bytes(b"mine")
        with self.assertRaisesRegex(SystemExit, "something else"):
            self.run_it()
        self.assertTrue((self.output / "holiday.jpg").is_file())


class SameAsTheLauncherTest(unittest.TestCase):
    def test_the_numbers_agree(self):
        code = (REPO / "src/detection/PartDetector/PartDetector.cpp").read_text(encoding="utf-8")
        for name, ours in (("kMean", train.MEAN), ("kSpread", train.SPREAD)):
            theirs = re.search(name + r" = \{([^}]*)\}", code).group(1)
            self.assertEqual(ours, tuple(float(v.strip().rstrip("f")) for v in theirs.split(",")))
        self.assertEqual(train.SAME_PLACE, float(re.search(r"kSamePlace = ([\d.]+)f", code).group(1)))
        settings = json.loads((REPO / "config/launcher.json").read_text(encoding="utf-8"))["pictureFinder"]
        self.assertEqual(train.MIN_SCORE, settings["minScore"])
        self.assertEqual(train.CLASSES, len(prepare.PARTS) + 1)
        kinds = re.search(r"enum class PartKind \{([^}]*)\}", (REPO / "src/detection/PartDetector/PartDetector.h").read_text(encoding="utf-8")).group(1)
        self.assertEqual(["Wheel=0", "ButtonBox=1"], [k.replace(" ", "") for k in kinds.split(",")])

    def test_overlap(self):
        self.assertEqual(1.0, train.overlap((0, 0, 2, 2), (0, 0, 2, 2)))
        self.assertAlmostEqual(1 / 7, train.overlap((0, 0, 2, 2), (1, 1, 3, 3)))
        self.assertEqual(0.0, train.overlap((0, 0, 1, 1), (2, 2, 3, 3)))


if __name__ == "__main__":
    unittest.main()
