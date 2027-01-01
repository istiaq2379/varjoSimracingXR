#!/usr/bin/env python3
"""The performance report from diagnostics CSVs, against the budgets (SR-07, SR-08; ST-05, ST-06).

    python3 tools/perf/report.py --on <csv> [--off <csv>] [--warmup-s 300] [--out reports/perf]

--on is the run with masks, --off the same run with the layer mode passthrough. Writes
<date>-<commit>.md and the charts beside it, prints the table. Exit 0: no metric failed, 1: one
failed, 2: bad input. Python 3.9 or newer, nothing to install.
"""
import argparse
import csv
import datetime
import statistics
import sys
from pathlib import Path

HEADER = ("time_s,commit,game,layer_on,cpu_private_mb,cpu_working_set_mb,gpu_dedicated_mb,"
          "gpu_layer_alloc_mb,hook_cpu_ms,mask_gpu_ms,missed_frames").split(",")
TEXT = ("commit", "game")


class BadInput(Exception):
    pass


def read(path, warmup_s):
    """The rows after the warm-up; an empty field is None."""
    with open(path, newline="", encoding="utf-8") as f:
        lines = list(csv.reader(f))
    if not lines or lines[0] != HEADER:
        raise BadInput(f"{path}: not a diagnostics CSV (the header differs)")
    if len(lines) > 1 and len(lines[-1]) != len(HEADER):
        lines.pop()  # the game stopped in the middle of a row
    rows = []
    for number, line in enumerate(lines[1:], 2):
        try:
            if len(line) != len(HEADER):
                raise ValueError("wrong number of columns")
            row = {k: v if k in TEXT else float(v) if v else None for k, v in zip(HEADER, line)}
        except ValueError as e:
            raise BadInput(f"{path} line {number}: {e}") from e
        if row["time_s"] is not None and row["time_s"] >= warmup_s:
            rows.append(row)
    if not rows:
        raise BadInput(f"{path}: no rows after the {warmup_s:g} s warm-up")
    return rows


def column(rows, name):
    return [r[name] for r in rows if r[name] is not None]


def percentile(values, p):
    """Nearest rank, as in the layer."""
    return sorted(values)[max(0, -(-len(values) * p // 100) - 1)] if values else None


def slope_per_hour(rows, name):
    points = [(r["time_s"], r[name]) for r in rows if r[name] is not None]
    if len(points) < 2 or points[-1][0] - points[0][0] < 60:
        return None
    mt, mv = (statistics.fmean(p[i] for p in points) for i in (0, 1))
    spread = sum((t - mt) ** 2 for t, _ in points)
    return sum((t - mt) * (v - mv) for t, v in points) / spread * 3600


def missed_per_10_min(rows):
    minutes = (rows[-1]["time_s"] - rows[0]["time_s"]) / 60
    return sum(column(rows, "missed_frames")) / minutes * 10 if minutes >= 1 else None


def metrics(on, off):
    """(name, measured, budget, unit, baseline). Measured None: not measured."""
    def added(name):
        a, b = column(on, name), column(off, name) if off else []
        return statistics.median(a) - statistics.median(b) if a and b else None

    def growth(name):
        a, b = slope_per_hour(on, name), slope_per_hour(off, name) if off else None
        return a - b if a is not None and b is not None else None

    return [
        ("CPU memory added", added("cpu_private_mb"), 100, "MB"),
        ("CPU memory growth", growth("cpu_private_mb"), 2, "MB/h"),
        ("VRAM added", added("gpu_dedicated_mb"), 256, "MB"),
        ("VRAM growth", growth("gpu_dedicated_mb"), 0, "MB/h"),
        ("Hook CPU time, p99", percentile(column(on, "hook_cpu_ms"), 99), 0.3, "ms"),
        ("Mask GPU time, p99", percentile(column(on, "mask_gpu_ms"), 99), 0.5, "ms"),
        ("Missed frames in 10 min", missed_per_10_min(on), missed_per_10_min(off) if off else None, ""),
    ]


def verdict(measured, budget, unit):
    if measured is None or budget is None:
        return "Not run"
    # Memory in whole MB: the last digits are the game's own coming and going.
    return "Pass" if (round(measured) if unit.startswith("MB") else measured) <= budget else "Fail"


def chart(path, title, unit, series):
    """Lines over time as an SVG. series: [(label, colour, [(seconds, value)])]."""
    points = [p for _, _, ps in series for p in ps]
    if not points:
        return False
    w, h, left, top, right, bottom = 860, 300, 70, 40, 20, 40
    t0, t1 = min(p[0] for p in points), max(p[0] for p in points)
    v0, v1 = min(p[1] for p in points), max(p[1] for p in points)
    pad = (v1 - v0) * 0.08 or max(abs(v1) * 0.05, 0.01)
    v0, v1 = max(0, v0 - pad), v1 + pad
    x = lambda t: left + (t - t0) / ((t1 - t0) or 1) * (w - left - right)
    y = lambda v: h - bottom - (v - v0) / (v1 - v0) * (h - top - bottom)
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" font-family="sans-serif" font-size="12">',
           f'<rect width="{w}" height="{h}" fill="#fff"/><text x="{left}" y="20" font-size="14">{title} ({unit})</text>']
    for i in range(5):
        v, t = v0 + (v1 - v0) * i / 4, t0 + (t1 - t0) * i / 4
        out.append(f'<line x1="{left}" x2="{w - right}" y1="{y(v):.1f}" y2="{y(v):.1f}" stroke="#ddd"/>'
                   f'<text x="{left - 6}" y="{y(v) + 4:.1f}" text-anchor="end">{v:.4g}</text>'
                   f'<text x="{x(t):.1f}" y="{h - 18}" text-anchor="middle">{t / 60:.1f} min</text>')
    for i, (label, colour, ps) in enumerate(series):
        out.append(f'<polyline fill="none" stroke="{colour}" stroke-width="1.5" points="{" ".join(f"{x(t):.1f},{y(v):.1f}" for t, v in ps)}"/>'
                   f'<text x="{w - right - 130 * (len(series) - i)}" y="20" fill="{colour}">{label}</text>')
    path.write_text("\n".join(out) + "\n</svg>\n", encoding="utf-8")
    return True


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--on", required=True, type=Path)
    parser.add_argument("--off", type=Path)
    parser.add_argument("--warmup-s", type=float, default=300)
    parser.add_argument("--out", type=Path, default=Path("reports/perf"))
    args = parser.parse_args(argv)
    try:
        on = read(args.on, args.warmup_s)
        off = read(args.off, args.warmup_s) if args.off else None
        if on[0]["layer_on"] != 1 or (off and off[0]["layer_on"] != 0):
            raise BadInput("--on needs a run with masks (layer_on 1), --off one without (layer_on 0)")
    except (BadInput, OSError) as e:
        print(f"report: {e}", file=sys.stderr)
        return 2

    commit, game = on[0]["commit"], on[0]["game"]
    date = datetime.date.fromtimestamp(args.on.stat().st_mtime).isoformat()
    table = ["| Metric | Measured | Budget | Status |", "| --- | --- | --- | --- |"]
    failed = False
    for name, measured, budget, unit in metrics(on, off):
        status = verdict(measured, budget, unit)
        failed |= status == "Fail"
        digits = 3 if unit == "ms" else 1
        show = lambda v: "" if v is None else f"{v:.{digits}f} {unit}".strip()
        table.append(f"| {name} | {show(measured)} | {'≤ ' + show(budget) if budget is not None else 'the run without masks'} | {status} |")

    args.out.mkdir(parents=True, exist_ok=True)
    stem = f"{date}-{commit}"
    charts = []
    for name, title, unit in (("cpu_private_mb", "CPU memory of the game", "MB"), ("gpu_dedicated_mb", "VRAM of the game", "MB"),
                              ("hook_cpu_ms", "Hook CPU time, p99 of each second", "ms"), ("mask_gpu_ms", "Mask GPU time, p99 of each second", "ms"),
                              ("missed_frames", "Missed frames in each second", "frames")):
        series = [(label, colour, [(r["time_s"], r[name]) for r in rows if r[name] is not None])
                  for label, colour, rows in (("masks on", "#c2410c", on), ("masks off", "#1d4ed8", off or []))]
        if chart(args.out / f"{stem}-{name}.svg", title, unit, [s for s in series if s[2]]):
            charts.append(f"![{title}]({stem}-{name}.svg)")
    lines = [f"# Performance report {date}, {commit}", "", f"Game: {game}. Warm-up left out: {args.warmup_s:g} s.", "",
             f"- Masks on: `{args.on.name}`, {len(on)} rows", f"- Masks off: `{args.off.name}`, {len(off)} rows" if off else "- Masks off: no run given, so memory and missed frames are not judged", ""]
    lines += table + [""]
    for c in charts:
        lines += [c, ""]
    report = args.out / f"{stem}.md"
    report.write_text("\n".join(lines), encoding="utf-8")
    print("\n".join(table))
    print(f"\n{report}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
