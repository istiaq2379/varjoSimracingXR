"""Turns labelled pictures into what RF-DETR trains on (M7b, SR-20).

    python prepare.py <folder with the pictures and labels.json> <output folder>

labels.json comes from label.html. Every picture is turned upright, made smaller and saved
without its camera data (place, time). One picture in five is set aside to check the model.
"""

import argparse
import hashlib
import json
import shutil
import sys
from pathlib import Path

# The order is the model's: PartDetector.h's PartKind.
PARTS = ("wheel", "button_box")
CHECK_SHARE = 5        # one picture in this many is for checking
LONGEST_SIDE = 1280    # pixels
FEWEST_PER_PART = 10   # below this there is nothing to learn from
GOOD_PER_PART = 150    # below this it is said that more would help


def read_labels(folder):
    """{picture name: [(part index, left, top, right, bottom)]}, each side a share of the picture."""
    try:
        data = json.loads((folder / "labels.json").read_text(encoding="utf-8"))
    except FileNotFoundError:
        raise SystemExit(f"There is no labels.json in {folder}. Label the pictures with label.html and save it there.")
    except ValueError as error:
        raise SystemExit(f"labels.json can't be read: {error}")
    if not isinstance(data, dict) or data.get("version") != 1 or not isinstance(data.get("pictures"), dict):
        raise SystemExit("labels.json isn't one from label.html.")
    labels = {}
    for name, boxes in data["pictures"].items():
        if name != Path(name).name or "/" in name or "\\" in name:
            raise SystemExit(f"labels.json names a file outside the folder: {name}")
        labels[name] = []
        for box in boxes:
            sides = [float(v) for v in box["box"]]
            left, top, right, bottom = (min(max(v, 0.0), 1.0) for v in sides)
            if box["part"] not in PARTS or not (left < right and top < bottom):
                raise SystemExit(f"labels.json has a wrong box for {name}: {box}")
            labels[name].append((PARTS.index(box["part"]), left, top, right, bottom))
    return labels


def split(labels):
    """(pictures to train on, pictures to check with). The same pictures give the same split,
    and each part is in both. The split goes by what a picture shows, so neither half lacks one."""
    train, check = [], []
    groups = {}
    for name, boxes in labels.items():
        groups.setdefault(tuple(sorted({b[0] for b in boxes})), []).append(name)
    for shown in sorted(groups):
        names = sorted(groups[shown], key=lambda n: hashlib.sha256(n.encode("utf-8")).hexdigest())
        count = max(1, round(len(names) / CHECK_SHARE)) if len(names) > 1 else 0
        check += names[:count]
        train += names[count:]
    return sorted(train), sorted(check)


def coco(names, labels, sizes):
    """RF-DETR reads COCO files. Categories are numbered from 1, in PARTS' order."""
    images, annotations = [], []
    for image_id, name in enumerate(names, 1):
        width, height = sizes[name]
        images.append({"id": image_id, "file_name": Path(name).stem + "_" + Path(name).suffix[1:].lower() + ".jpg", "width": width, "height": height})
        for part, left, top, right, bottom in labels[name]:
            box = [left * width, top * height, (right - left) * width, (bottom - top) * height]
            annotations.append({"id": len(annotations) + 1, "image_id": image_id, "category_id": part + 1,
                                "bbox": [round(v, 2) for v in box], "area": round(box[2] * box[3], 2), "iscrowd": 0})
    categories = [{"id": i, "name": name, "supercategory": "none"} for i, name in enumerate(PARTS, 1)]
    return {"images": images, "annotations": annotations, "categories": categories}


def save_picture(source, target):
    from PIL import Image, ImageOps  # comes with rfdetr

    with Image.open(source) as opened:
        picture = ImageOps.exif_transpose(opened).convert("RGB")
    picture.thumbnail((LONGEST_SIDE, LONGEST_SIDE))
    picture.save(target, quality=92)
    return picture.size


def prepare(pictures, output, save=save_picture):
    labels = read_labels(pictures)
    missing = [name for name in labels if not (pictures / name).is_file()]
    if missing:
        raise SystemExit(f"{len(missing)} labelled pictures aren't in the folder, the first is {missing[0]}.")
    for index, part in enumerate(PARTS):
        count = sum(any(b[0] == index for b in boxes) for boxes in labels.values())
        print(f"{part}: in {count} pictures")
        if count < FEWEST_PER_PART:
            raise SystemExit(f"Too few: at least {FEWEST_PER_PART} pictures must show the {part}, and {GOOD_PER_PART} or more are better.")
        if count < GOOD_PER_PART:
            print(f"  That is enough to try. {GOOD_PER_PART} or more make it much more certain.")
    if output.exists():
        if not (output / "train" / "_annotations.coco.json").is_file():
            raise SystemExit(f"{output} holds something else. Choose an empty or new folder.")
        shutil.rmtree(output)
    for folder, names in zip(("train", "valid"), split(labels)):
        (output / folder).mkdir(parents=True)
        targets = [i["file_name"] for i in coco(names, labels, {n: (1, 1) for n in names})["images"]]
        sizes = {name: save(pictures / name, output / folder / target) for name, target in zip(names, targets)}
        (output / folder / "_annotations.coco.json").write_text(json.dumps(coco(names, labels, sizes), indent=1), encoding="utf-8")
        print(f"{folder}: {len(names)} pictures")


if __name__ == "__main__":
    arguments = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    arguments.add_argument("pictures", type=Path)
    arguments.add_argument("output", type=Path)
    given = arguments.parse_args()
    sys.exit(prepare(given.pictures, given.output))
