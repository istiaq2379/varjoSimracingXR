# IT-04 and IT-07: the wheel rim and its turning masks (milestones M6 and M7, one session)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| IT-04 (IF-03) | "Bench, wheel turned lock to lock. Pass when: mask rim stays on the real rim" |
| IT-07 (IF-06) | "Calibrate on the bench, then start iRacing. Pass when: same mask placement in the game" |
| Also checks | SR-02 (rim within 10 mm), SR-03 (angle within 2°, lag at most one frame), SR-07 (frame time), SR-11 (the game goes on when the launcher stops) |
| Status | Not run |
| Checklist | integration-tester, written 2027-01-01 against branch `varjo-xr4-integration-dev/m7-wheel-steering` |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 45 minutes |

## Good to know

- **The wheel turns under its own motor.** Keep fingers out of the spokes, and turn it by hand with the game closed in Part B.
- **Set the centre first.** The rim is saved relative to the rig centre, so press `Ctrl+Alt+Home` in the game before you judge anything (IT-05).
- A round rim looks the same turned. Only a mask on a spoke shows the turning, so Part C adds one.
- Measure a gap with a ruler held against the rim, and photograph it through one lens.

## Part A: set up (once)

1. **Close** iRacing, the bench and any open launcher.
2. **Install the M7 build** in `C:\SimRacingXR\rig`: the `simracingxr-rig` download of the branch's latest build, or a local build. Write down the commit (`VERSION.txt`).
3. In PowerShell, **back up your settings**:

   ```powershell
   $c = "$env:LOCALAPPDATA\SimRacingXR\config"
   $t = "C:\SimRacingXR\m7"
   New-Item -ItemType Directory -Force "$t\backup", "$t\shots" | Out-Null
   Copy-Item "$c\*" "$t\backup"
   ```

4. Start `SimRacingXR_Launcher.exe`. **Layer mode** is `mask`, the layer is registered from the new folder, and under **Masks (rig.json)** your wheel is the one under **Wheel fitted**.

## Part B: the rim (IT-07, SR-02)

5. In the launcher's **Bench** section, make sure the arguments include `--use-hands`, then start the bench. Headset on, sitting as you drive, wheel straight.
6. Press `o`. Passthrough comes on. Hold the rim with the hand the bench names, still, until a cube appears. Repeat around the rim, at least 8 places spread over the whole circle. `u` takes the last one back, `l` changes the hand, `p` takes a point at once.
7. Read the fit the bench prints: radius and error. Measure the real rim with a ruler, middle of the grip to middle of the grip, and halve it. Write down both. Press Enter to save.
8. Look at the rim with the outline view on (**Masks in games**). Is the line within 10 mm of the real rim all the way round? Photograph the top, both sides and the bottom: `01` to `04`.
9. Close the bench. Start iRacing (`.\srxr.exe launch iracing`), a test session, and press `Ctrl+Alt+Home`. **The rim mask must sit on the real rim as it did on the bench.** Photograph the same four places: `05` to `08`.

## Part C: turning (IT-04, SR-03)

10. In the wheel's own software, read the steering range. Enter the same number in the launcher under **Steering wheel**. Write it down.
11. The launcher shows your wheel's name. Turn the wheel: the angle follows, **positive to the right**, and reads about 0 when straight. At full lock it reads half the range on each side. Write down the three numbers.
12. Add a mask for the right spoke. The launcher can't add masks yet, so close it and open `$c\rig.json` in an editor. In your wheel's `"masks": [ ... ]`, put this after the rim's closing `}`, with a comma between them. Use the rim's own `rotation_deg`, and its `position_m` with 0.08 added to the first number:

    ```json
    {
      "id": "spoke",
      "name": "Right spoke",
      "enabled": true,
      "shape": "box",
      "position_m": [0.08, -0.3, -0.45],
      "rotation_deg": [0.0, 70.0, 0.0],
      "size_m": [0.10, 0.03, 0.03],
      "margin_m": 0.0,
      "turns_with_wheel": true
    }
    ```

    Open the launcher. Under **Masks (rig.json)** select it and move it onto the real spoke with the wheel straight.
13. In iRacing, stationary in the pits with the engine off: turn **slowly** to 90° left and right. The mask must stay on the spoke. If it goes the other way, tick **The masks turn the wrong way**.
14. Turn to full lock on both sides. How far is the mask off the spoke, in millimetres at the rim? (2° is about 5 mm at the rim.)
15. Turn quickly back and forth. Does the mask lag visibly behind the spoke? Film it through a lens in slow motion if you can.
16. Drive three laps. Force feedback must feel as always. Write down any stutter.
17. **Close the launcher while driving.** The game goes on and the mask keeps its last angle. Start the launcher again: the mask follows again within about two seconds.
18. **Unplug the wheel's USB cable** in the pits, then plug it in. The launcher says that the wheel stopped answering, and finds it again.

## The log

Copy `%LOCALAPPDATA%\SimRacingXR\logs\SimRacingXR_Layer.log` to `$t` after the session. It must have:

- one line `turns with the wheel` for the spoke;
- once a second, `wheel angle in N of M frames, age ms max X`, with N equal to M while the launcher runs and X below 11;
- `mesh upload` only when you changed a mask, never while you only steered;
- no `cause:`, and `gpu ms mean` at or below 0.5.

## Results

| Step | Result | Notes |
| --- | --- | --- |
| 7 (radius, measured and fitted) | | |
| 8 (gap on the bench, mm) | | |
| 9 (gap in iRacing, mm) | | |
| 11 (left, straight, right) | | |
| 14 (off at full lock, mm) | | |
| 15 (lag) | | |
| 16 (force feedback, stutter) | | |
| 17 (launcher closed) | | |
| 18 (wheel unplugged) | | |
| Log (age, GPU time) | | |

Put your settings back: `Copy-Item "$t\backup\*" $c`.
