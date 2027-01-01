"""Trains the detector for the steering wheel and the button box, checks it, and gives the
launcher the file it needs (M7b, SR-20).

    python train.py <folder from prepare.py> <work folder> <parts.onnx to write>

The model is RF-DETR Nano (Roboflow, Apache 2.0), which starts from what it learned on
ordinary pictures. Its start file is downloaded once; the pictures never leave the PC.
"""

import argparse
import json
import sys
from pathlib import Path

MEAN, SPREAD = (0.485, 0.456, 0.406), (0.229, 0.224, 0.225)  # as in PartDetector.cpp
CLASSES = 3         # wheel, button box, nothing
MIN_SCORE = 0.5     # launcher.json's pictureFinder.minScore
SAME_PLACE = 0.5
GOOD_SHARE = 0.8    # of the parts in the pictures set aside


def overlap(a, b):
    both = max(min(a[2], b[2]) - max(a[0], b[0]), 0) * max(min(a[3], b[3]) - max(a[1], b[1]), 0)
    together = (a[2] - a[0]) * (a[3] - a[1]) + (b[2] - b[0]) * (b[3] - b[1]) - both
    return both / together if together > 0 else 0.0


def parts_of(boxes, scores, width, height):
    """What PartDetector::partsFromOutput does: [(class, box)], the best first."""
    import numpy as np

    share = 1 / (1 + np.exp(-scores.astype(float)))
    found = [(share[g, k], k, g) for g in range(len(boxes)) for k in range(CLASSES - 1) if share[g, k] >= MIN_SCORE]
    parts = []
    for _, k, g in sorted(found, key=lambda f: -f[0]):
        x, y, w, h = (float(v) for v in boxes[g])
        box = ((x - w / 2) * width, (y - h / 2) * height, (x + w / 2) * width, (y + h / 2) * height)
        if all(overlap(box, other) <= SAME_PLACE for _, other in parts):
            parts.append((k, box))
    return parts


def check(model_file, folder):
    """(parts found, parts there, wrong ones) in the pictures that were set aside."""
    import numpy as np
    import onnxruntime
    from PIL import Image

    session = onnxruntime.InferenceSession(str(model_file), providers=["CPUExecutionProvider"])
    _, _, height, width = session.get_inputs()[0].shape
    truth = json.loads((folder / "_annotations.coco.json").read_text(encoding="utf-8"))
    found = there = wrong = 0
    for image in truth["images"]:
        picture = np.asarray(Image.open(folder / image["file_name"]).convert("RGB"), dtype=np.float32) / 255
        boxes, scores = session.run(["dets", "labels"], {"input": model_input(picture, width, height)})
        if scores.shape[2] != CLASSES:
            raise SystemExit(f"The trained model knows {scores.shape[2]} classes, not {CLASSES}; the launcher can't use it.")
        parts = parts_of(boxes[0], scores[0], image["width"], image["height"])
        for label in (a for a in truth["annotations"] if a["image_id"] == image["id"]):
            there += 1
            x, y, w, h = label["bbox"]
            hit = next((p for p in parts if p[0] == label["category_id"] - 1 and overlap(p[1], (x, y, x + w, y + h)) >= SAME_PLACE), None)
            if hit:
                parts.remove(hit)
                found += 1
        wrong += len(parts)
    return found, there, wrong


def model_input(picture, width, height):
    """What PartDetector::partModelInput does."""
    import numpy as np

    def places(to, size):
        at = np.clip((np.arange(to) + 0.5) * size / to - 0.5, 0, size - 1)
        first = at.astype(int)
        return first, np.minimum(first + 1, size - 1), (at - first).astype(np.float32)

    y0, y1, fy = places(height, picture.shape[0])
    x0, x1, fx = places(width, picture.shape[1])
    fx, fy = fx[None, :, None], fy[:, None, None]
    above = picture[y0][:, x0] * (1 - fx) + picture[y0][:, x1] * fx
    below = picture[y1][:, x0] * (1 - fx) + picture[y1][:, x1] * fx
    stretched = (above * (1 - fy) + below * fy - np.array(MEAN, np.float32)) / np.array(SPREAD, np.float32)
    return stretched.transpose(2, 0, 1)[None].astype(np.float32)


def train(data, work, epochs, batch):
    import torch
    from rfdetr import RFDETRNano

    if not torch.cuda.is_available():
        raise SystemExit("PyTorch finds no NVIDIA graphics card. Training on the processor would take days.")
    output = work / "run"
    RFDETRNano().train(dataset_dir=str(data), output_dir=str(output), epochs=epochs, batch_size=batch,
                       grad_accum_steps=max(1, 16 // batch), early_stopping=True, num_workers=2, run_test=False)
    best = output / "checkpoint_best_total.pth"
    return Path(RFDETRNano(pretrain_weights=str(best)).export(output_dir=str(work / "export"), format="onnx", verbose=False))


def main():
    arguments = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    arguments.add_argument("data", type=Path)
    arguments.add_argument("work", type=Path)
    arguments.add_argument("model", type=Path)
    arguments.add_argument("--epochs", type=int, default=60)
    arguments.add_argument("--batch", type=int, default=8, help="lower it when the card runs out of memory")
    given = arguments.parse_args()
    import onnx

    exported = train(given.data, given.work, given.epochs, given.batch)
    single = given.work / "parts.onnx"  # one file, whatever the export made of it
    onnx.save_model(onnx.load(str(exported)), str(single))
    found, there, wrong = check(single, given.data / "valid")
    print(f"In the pictures set aside it found {found} of {there} parts, and {wrong} that aren't there.")
    if there == 0 or found < GOOD_SHARE * there:
        raise SystemExit(f"That is too few, so the launcher keeps what it had. Add more pictures like the ones it missed and train again. The model is kept as {single}.")
    given.model.parent.mkdir(parents=True, exist_ok=True)
    given.model.write_bytes(single.read_bytes())
    print(f"The launcher uses it from now on: {given.model}")


if __name__ == "__main__":
    sys.exit(main())
