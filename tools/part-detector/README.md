# Training the detector for the steering wheel and the button box (M7b)

The launcher's "Find in a picture" finds both parts on any background once a model has been trained on pictures of them. Until then it searches by outline, which needs a picture of one part alone on a plain background.

Everything runs on your PC. The pictures aren't uploaded, aren't added to the repository and aren't in the installer.

## 1. Take the pictures

About 200 pictures, half an hour with a phone. Twenty are enough to see that everything works, but not for a model you can rely on.

| How many | What |
| --- | --- |
| 120 | The rig with the wheel and the button box both in view |
| 30 | The wheel alone. If you have several wheels, 30 of each |
| 30 | The button box alone |
| 20 | Neither: the room, the desk, the pedals, the seat, a keyboard. They teach the model what isn't a part |

In the first 150, vary these as much as you can:

- **Place**: mostly from the driver's seat at eye height, and also from the left, the right, above and standing behind the seat.
- **Distance**: from the whole rig down to one part that fills the picture.
- **Light**: daylight, lamps, and the dim light you race in, with the button lights on and off.
- **The wheel's turn**: straight, and turned to several angles.
- **Hands**: in a third of them, hold the wheel or press buttons, with gloves if you wear them.

Save them as JPEG. On an iPhone, set Camera > Formats to Most Compatible. Take single pictures and not a burst, because pictures that are nearly the same teach nothing new. Put them all into one folder outside the repository.

## 2. Mark the parts

Open `label.html` in Edge or Chrome and open the folder. Drag a box around each wheel and each button box, and press 0 where neither is in the picture. It takes a few seconds per picture. Save `labels.json` into the same folder.

## 3. Train

You need Windows with an NVIDIA graphics card, [Python 3.12](https://www.python.org/downloads/) and about 15 GB of free disk. Training uses the whole graphics card, so start it when you don't race. In PowerShell, in this folder:

```powershell
.\train.ps1 -Pictures D:\rig-pictures
```

The first time it downloads PyTorch, RF-DETR and RF-DETR's start file. If the card runs out of memory, add `-Batch 4`.

One picture in five isn't trained on. At the end the model is tried on those, and only when it finds at least 80 % of their parts does it go to `%LOCALAPPDATA%\SimRacingXR\models\parts.onnx`, where the launcher picks it up by itself. Delete that file to go back to the outline search.

## Files

| File | What it does |
| --- | --- |
| `label.html` | Marks the parts in the pictures; writes `labels.json` |
| `prepare.py` | Turns the pictures upright, makes them smaller, drops their camera data and splits them |
| `train.py` | Trains, exports to ONNX, checks the result and gives it to the launcher |
| `train.ps1` | Sets up Python and runs the two |
| `test_tools.py` | UT-48's tests of these scripts; needs only Python |

## Why RF-DETR

RF-DETR Nano (Roboflow) has both its code and its start file under [Apache 2.0](https://github.com/roboflow/rf-detr/tree/1.14.3#license), so a model trained from it may be used and given away with SimRacingXR. Ultralytics YOLO is under AGPL 3.0, which would put conditions on the whole app. RF-DETR's XL and 2XL sizes have another licence; don't switch to them.
