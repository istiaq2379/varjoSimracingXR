"""python3 -m unittest discover tools/perf"""
import contextlib
import io
import tempfile
import unittest
from pathlib import Path

import report


class Report(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.dir = Path(self.tmp.name)

    def csv(self, name, on, cpu, per_hour=600, gpu=4000, hook=0.1, mask=0.2, missed=0, tail=""):
        rows = [",".join(report.HEADER)]
        for s in range(1, 1501):
            rows.append(f"{s}.000,abc1234,iRacing,{on},{cpu + per_hour * s / 3600:.3f},1500,{gpu},3.0,{hook},{mask},{missed if s % 100 == 0 else 0}")
        path = self.dir / name
        path.write_text("\n".join(rows) + "\n" + tail)
        return str(path)

    def run_report(self, *args):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = report.main([*args, "--out", str(self.dir / "out")])
        return code, out.getvalue(), err.getvalue()

    def test_within_budget(self):
        code, out, _ = self.run_report("--on", self.csv("on.csv", 1, 1040, gpu=4100, missed=1, tail="1501.0,abc"), "--off", self.csv("off.csv", 0, 1000, mask="", missed=1))
        self.assertEqual(0, code, out)
        self.assertIn("| CPU memory added | 40.0 MB | ≤ 100.0 MB | Pass |", out)
        self.assertIn("| VRAM added | 100.0 MB | ≤ 256.0 MB | Pass |", out)
        self.assertEqual(7, out.count("| Pass |"))
        self.assertEqual(5, len(list((self.dir / "out").glob("*.svg"))))

    def test_over_budget(self):
        code, out, _ = self.run_report("--on", self.csv("on.csv", 1, 1150, per_hour=700, gpu=4300, hook=0.31, mask=0.6, missed=3), "--off", self.csv("off.csv", 0, 1000))
        self.assertEqual(1, code)
        self.assertEqual(6, out.count("| Fail |"), out)

    def test_without_the_other_run_memory_is_not_judged(self):
        code, out, _ = self.run_report("--on", self.csv("on.csv", 1, 1000))
        self.assertEqual(0, code)
        self.assertEqual(5, out.count("| Not run |"), out)

    def test_bad_input(self):
        (self.dir / "x.csv").write_text("a,b\n1,2\n")
        self.assertEqual(2, self.run_report("--on", str(self.dir / "x.csv"))[0])
        self.assertEqual(2, self.run_report("--on", self.csv("off.csv", 0, 1000))[0])
        self.assertEqual(2, self.run_report("--on", self.csv("on.csv", 1, 1000), "--warmup-s", "9999")[0])


if __name__ == "__main__":
    unittest.main()
