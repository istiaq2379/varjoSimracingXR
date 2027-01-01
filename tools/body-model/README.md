# Our own body model (M22)

Finds you in the headset's camera pictures, so that your arms, body and legs show along their real outline (UR-18, SR-24). Ready-made models learned from photos of other people taken from the front. This one learns from your own seat: your arms from above, your gloves, your wheel.

**Skeleton.** Nothing has been recorded or trained. The scripts that need the graphics card haven't run yet, and SimRacingXR doesn't use the model yet.

Everything runs on your PC. The recordings aren't uploaded, aren't added to the repository and aren't in the installer. They show you and your room: delete the recordings and the work folder when the model is good.

**Why not Varjo's own?** Varjo Base 4.16 and later can show people in front of the game by themselves ([Using occlusion](https://support.varjo.com/hc/en-us/using-occlusion)), but that needs Varjo Base Pro. A headset bought before 25 March 2025 has the Legacy license, which covers the features up to 4.10 only.

## 1. Record

Only when you say so. The program that records from the headset cameras isn't in the repository yet; the one from the trial in December is on the PC and has to be fitted to the format in `frames.py`. It will record only while you run it.

Sit in the rig with the headset on. Twelve recordings of 30 seconds, each a different moment, are better than one long one:

| How many | What |
| --- | --- |
| 4 | Driving: hands on the wheel, turning it far both ways, shifting. Two in your usual light and two in dim light |
| 2 | Reaching for the button box, the shifter and the keyboard |
| 2 | Looking down at your legs and the pedals |
| 2 | In other clothes, one with long and one with short sleeves, and with and without gloves |
| 2 | Without you in view: look around the rig with your hands behind your back. They teach the model what isn't you |

Move your head as you do when you race. Nobody else should be in view. Ten pictures a second are enough, which is about 0.5 GB for 30 seconds.

## 2. Mark yourself

You need Windows with an NVIDIA graphics card, [Python 3.12](https://www.python.org/downloads/) and about 20 GB of free disk. In PowerShell, in this folder:

```powershell
.\body.ps1 frames -Recordings D:\body-recordings
```

The first time it downloads PyTorch and the other tools. It turns each recording into two clips, one per eye, in `%LOCALAPPDATA%\SimRacingXR\body-training`.

Open `mark.html` in Edge or Chrome and open that folder. Click on yourself in one picture of each clip, and press 0 for a clip without you. Save `marks.json` into the folder. Then:

```powershell
.\body.ps1 outline
```

SAM 2 draws your outline in all the other pictures; the first time it downloads SAM 2's file. Open the folder in `mark.html` again, look through the green outlines, click where one is wrong, and run the step again. Only clips whose points changed are done again.

## 3. Train

```powershell
.\body.ps1 train
```

Close the game first. One recording in five is set aside, and the model is tried on those at the end. It goes to `%LOCALAPPDATA%\SimRacingXR\models\body.onnx` only when its outlines overlap yours by at least 90 % and it takes at most 1 % of a picture without you for you. Those two limits are first guesses. If the card runs out of memory, add `-Batch 8`.

## Files

| File | What it does |
| --- | --- |
| `frames.py` | Turns a recording into pictures; describes the recording's format |
| `mark.html`, `marks.py` | Where you are in the clips: writes and reads `marks.json` |
| `outline.py` | Follows you through each clip with SAM 2 |
| `prepare.py` | Splits the recordings into those to train on and those to check with |
| `train.py` | Trains, checks, and exports to ONNX |
| `body.ps1` | Sets up Python and runs one step |
| `test_tools.py` | UT-50's tests of these scripts; no graphics card needed |

## Licences

| What | Licence | Where it ends up |
| --- | --- | --- |
| LR-ASPP with MobileNetV3, from torchvision | Code: BSD 3-Clause. Its start file was trained on COCO pictures; its terms still have to be checked before a model goes to anyone else | The trained model starts from it |
| SAM 2 | Apache 2.0, as far as known; check it in [its repository](https://github.com/facebookresearch/sam2) before the first download | Only draws the examples, on your PC |

The model is made for you, from pictures of you, so it isn't shipped with SimRacingXR.
