"""Trains our own body model, checks it, and keeps it only when it is good enough (M22, SR-24).

    python train.py <work folder> <body.onnx to write>

The model is LR-ASPP with MobileNetV3 (torchvision, BSD 3-Clause), which starts from what it
learned on ordinary pictures and then learns what you look like from your own seat. It takes
both eyes in one call and answers with the share of "you" at each of its pixels.
"""

import argparse
import sys
from pathlib import Path

from prepare import examples

MEAN, SPREAD = (0.485, 0.456, 0.406), (0.229, 0.224, 0.225)  # as in BodyOutline.cpp
WIDTH, HEIGHT = 416, 320  # half the camera picture's 832 x 640
EYES = 2
MIN_SHARE = 0.5
GOOD_OVERLAP = 0.9        # of the outline and the model's, in the recordings set aside
MOST_GHOST = 0.01         # of the picture, taken for you where you aren't


def build():
    import torch
    from torchvision.models.segmentation import LRASPP_MobileNet_V3_Large_Weights, lraspp_mobilenet_v3_large

    class BodyModel(torch.nn.Module):
        def __init__(self):
            super().__init__()
            self.inner = lraspp_mobilenet_v3_large(weights=LRASPP_MobileNet_V3_Large_Weights.DEFAULT)
            head = self.inner.classifier  # one answer, "you", in place of the 21 it knows
            head.low_classifier = torch.nn.Conv2d(head.low_classifier.in_channels, 1, 1)
            head.high_classifier = torch.nn.Conv2d(head.high_classifier.in_channels, 1, 1)

        def forward(self, pictures):
            return self.inner(pictures)["out"]  # before the sigmoid

    return BodyModel()


def load(example):
    """(picture as the model takes it, outline), both WIDTH x HEIGHT."""
    import numpy as np
    import torch
    from PIL import Image

    picture, outline = example
    rgb = torch.from_numpy(np.array(Image.open(picture).convert("RGB"), np.float32) / 255).permute(2, 0, 1)[None]
    body = torch.zeros(1, 1, *rgb.shape[2:]) if outline is None else torch.from_numpy((np.array(Image.open(outline).convert("L")) > 127).astype(np.float32))[None, None]
    # As bodyModelInput: between the four nearest pixels, pixel middles on pixel middles.
    small = lambda t: torch.nn.functional.interpolate(t, (HEIGHT, WIDTH), mode="bilinear", align_corners=False, antialias=False)[0]
    return small(rgb), small(body)


def normalised(rgb):
    import torch

    return (rgb - torch.tensor(MEAN, device=rgb.device)[:, None, None]) / torch.tensor(SPREAD, device=rgb.device)[:, None, None]


def varied(rgb, body):
    """The same picture in another light, mirrored, shifted and with the camera's noise."""
    import torch

    if torch.rand(()) < 0.5:  # also turns a left eye into a right one
        rgb, body = rgb.flip(-1), body.flip(-1)
    scale = 1 + 0.25 * torch.rand(()).item()
    height, width = int(HEIGHT / scale), int(WIDTH / scale)
    top, left = (int(torch.randint(0, room + 1, ())) for room in (HEIGHT - height, WIDTH - width))
    cut = lambda t: torch.nn.functional.interpolate(t[None, :, top:top + height, left:left + width], (HEIGHT, WIDTH), mode="bilinear", align_corners=False)[0]
    rgb, body = cut(rgb), cut(body)
    rgb = rgb.clamp(0, 1) ** (0.6 + 1.0 * torch.rand(())) * (0.5 + 0.8 * torch.rand(())) * (0.9 + 0.2 * torch.rand(3, 1, 1))
    return (rgb + 0.03 * torch.rand(()) * torch.randn_like(rgb)).clamp(0, 1), body


def loss_of(scores, body):
    import torch

    share = scores.sigmoid()
    overlap = (2 * (share * body).sum((1, 2, 3)) + 1) / (share.sum((1, 2, 3)) + body.sum((1, 2, 3)) + 1)
    return torch.nn.functional.binary_cross_entropy_with_logits(scores, body) + (1 - overlap).mean()


def result(pairs):
    """(mean overlap where you are, mean share of the picture wrongly taken where you aren't) of
    (pixels in both, in either, in the model's, in the outline, in the picture)."""
    with_you = [both / either for both, either, _, body, _ in pairs if body > 0]
    without = [ours / size for _, _, ours, body, size in pairs if body == 0]
    return (sum(with_you) / len(with_you) if with_you else 0.0, sum(without) / len(without) if without else 0.0)


def good(overlap, ghost):
    return overlap >= GOOD_OVERLAP and ghost <= MOST_GHOST


def measure(answer, check_with):
    """result() of a function from EYES pictures to EYES outlines."""
    import torch

    pairs = []
    for start in range(0, len(check_with), EYES):
        some = [load(e) for e in check_with[start:start + EYES]]
        pictures = torch.stack([p for p, _ in some] + [some[0][0]] * (EYES - len(some)))
        for ours, (_, body) in zip(answer(normalised(pictures)), some):
            ours, body = ours[0] >= MIN_SHARE, body[0] >= 0.5
            pairs.append(tuple(float(v) for v in ((ours & body).sum(), (ours | body).sum(), ours.sum(), body.sum(), body.numel())))
    return result(pairs)


def train(train_on, check_with, work, epochs, batch):
    import torch

    if not torch.cuda.is_available():
        raise SystemExit("PyTorch finds no NVIDIA graphics card. Training on the processor would take days.")

    class Pictures(torch.utils.data.Dataset):
        def __len__(self):
            return len(train_on)

        def __getitem__(self, i):
            rgb, body = varied(*load(train_on[i]))
            return normalised(rgb), body

    model = build().cuda()
    steps = torch.utils.data.DataLoader(Pictures(), batch_size=batch, shuffle=True, drop_last=True)
    if len(steps) == 0:
        raise SystemExit(f"{len(train_on)} pictures don't fill one batch of {batch}.")
    optimiser = torch.optim.AdamW(model.parameters(), lr=3e-4, weight_decay=1e-4)
    pace = torch.optim.lr_scheduler.CosineAnnealingLR(optimiser, epochs * len(steps))
    best, best_file = None, work / "best.pth"

    def answer(pictures):
        with torch.inference_mode():
            return model(pictures.cuda()).sigmoid().cpu()

    for epoch in range(epochs):
        model.train()
        for pictures, body in steps:
            optimiser.zero_grad()
            loss_of(model(pictures.cuda()), body.cuda()).backward()
            optimiser.step()
            pace.step()
        model.eval()
        overlap, ghost = measure(answer, check_with)
        print(f"Round {epoch + 1} of {epochs}: overlap {overlap:.3f}, wrong where you aren't {ghost:.4f}")
        if best is None or overlap - ghost > best:
            best = overlap - ghost
            torch.save(model.state_dict(), best_file)
    model.load_state_dict(torch.load(best_file, weights_only=True))
    return model.eval().cpu()


def export(model, target):
    """One file that takes `pictures` (both eyes) and gives `outlines`, shares from 0 to 1."""
    import onnx
    import torch

    whole = torch.nn.Sequential(model, torch.nn.Sigmoid()).eval()
    parts = target.with_suffix(".export.onnx")
    torch.onnx.export(whole, (torch.zeros(EYES, 3, HEIGHT, WIDTH),), str(parts), input_names=["pictures"], output_names=["outlines"])
    onnx.save_model(onnx.load(str(parts)), str(target))


def main():
    arguments = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    arguments.add_argument("work", type=Path)
    arguments.add_argument("model", type=Path)
    arguments.add_argument("--epochs", type=int, default=40)
    arguments.add_argument("--batch", type=int, default=16, help="lower it when the card runs out of memory")
    given = arguments.parse_args()
    train_on, check_with = examples(given.work)
    print(f"{len(train_on)} pictures to train on, {len(check_with)} to check with.")
    import onnxruntime
    import torch

    finished = given.work / "body.onnx"
    export(train(train_on, check_with, given.work, given.epochs, given.batch), finished)
    session = onnxruntime.InferenceSession(str(finished), providers=["CPUExecutionProvider"])
    overlap, ghost = measure(lambda p: torch.from_numpy(session.run(["outlines"], {"pictures": p.numpy()})[0]), check_with)
    print(f"In the recordings set aside the outlines overlap by {overlap:.1%}, and {ghost:.2%} of a picture without you is taken for you.")
    if not good(overlap, ghost):
        raise SystemExit(f"That isn't good enough yet, so the model isn't put into use. Record more like the ones it got wrong and train again. It is kept as {finished}.")
    given.model.parent.mkdir(parents=True, exist_ok=True)
    given.model.write_bytes(finished.read_bytes())
    print(f"Ready: {given.model}")


if __name__ == "__main__":
    sys.exit(main())
