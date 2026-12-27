# IT-05 and IT-18: the rig's centre and the headset menu (milestone M5, one session)

**Nothing here has been run yet.** Every result below is empty until the driver sends one.

| | |
| --- | --- |
| IT-05 (IF-04) | "Centre key pressed, then recentre in Varjo Base. Pass when: mask doesn't move" |
| IT-18 (IF-12) | "In an iRacing test session, open the menu with Shift+Down, switch a mask, recenter, move one mask and then all of them, then close it; type in chat; check that the menu key does nothing in the game; close the launcher with the menu open. Pass when: each action shows in the headset; the other masks stay put when one is moved; the game doesn't react to the menu key; frame budget held; the game carries on when the launcher stops" |
| Also checks | SR-04 (centre kept after a restart, 5 mm), SR-19 (menu), SR-07 (frame time), SR-11 (the game goes on after a fault) |
| Not covered | ST-04 (headset off and on is only recorded here), and whether the centre survives a restart of Varjo Base or the PC |
| Status | Not run |
| Checklist | integration-tester, written 2026-12-27 against branch `varjo-xr4-integration-dev/m5-rig-anchor-and-menu`, updated the same day for moving each mask by itself; I check the log lines again against the build you test |
| Run by | The driver, on PC gunner2379 (Varjo XR-4) |
| Time | About 60 minutes |

## Good to know

- **Two different recentres.** *Our recenter* is `Ctrl+Alt+Home`: it puts the masks in front of you. *Varjo's recentre* is the one in Varjo Base: it moves the game, and the masks should stay on your real wheel.
- **The menu needs the launcher.** Leave it open; minimised is fine.
- **The keys work only while iRacing's window is in front.** Click into iRacing first.
- **The layer log is replaced each time the sim starts**, so copy it after every session. Its times are seconds since the sim started.
- **Screenshots:** Varjo Base's mirror view and Win+Shift+S, or a phone photo through one lens.
- If a pass criterion looks wrong, write why and keep the result as it is.

## Part A: set up (once)

1. **Close** iRacing (also its tray icon), the bench, Varjo Lab Tools and any open launcher.
2. **Install the M5 build** in `C:\SimRacingXR\rig`: the `simracingxr-rig` download of the M5 pull request, or a local build in the same layout. Write down the commit (`VERSION.txt`). For a download, unblock it:

   ```powershell
   Get-ChildItem C:\SimRacingXR\rig -Recurse | Unblock-File
   ```

3. In PowerShell (**keep this window open** for the whole session; later commands use its `$c`, `$t` and `$l`): **back up your settings, and start from the default masks and no saved centre.** Your own masks may cover too much of the view to tell the three groups apart.

   ```powershell
   $c = "$env:LOCALAPPDATA\SimRacingXR\config"
   $t = "C:\SimRacingXR\m5"
   New-Item -ItemType Directory -Force "$t\backup", "$t\s1", "$t\s2", "$t\s3", "$t\s4", "$t\shots" | Out-Null
   Copy-Item "$c\*" "$t\backup"
   Remove-Item "$c\rig-anchor.json", "$c\mask-switches.cfg" -ErrorAction SilentlyContinue
   Copy-Item C:\SimRacingXR\rig\config\rig.json "$c\rig.json"
   Get-ChildItem Env:SRXR_MASK_*
   ```

   The last line must list nothing.
4. **Start** `SimRacingXR_Launcher.exe` and check:
   - **Register layer** pressed; the path is the new folder.
   - **Layer mode**: `mask`.
   - **Masks (rig.json)**: `test_box`, `rim` and `buttons` all ticked. (Cabin is `test_box`, wheel is `rim`, button box is `buttons`.)
   - **Masks in games**: Cabin, Wheel and Button box all ticked.
   - **Headset menu**: `Key: Shift+Down`, no red line. Screenshot this section.

## At every start

1. Varjo Base running, headset connected.
2. Launcher open or minimised.
3. In PowerShell in `C:\SimRacingXR\rig`: `.\srxr.exe launch iracing`
4. Join a **test session**, same car and track each time. Sit in your driving position, headset on, before the car loads.

## Part B: session 1, the centre (IT-05)

5. **First recenter.** Look straight ahead and press `Ctrl+Alt+Home`. The hole to the real world moves in front of you.

   If there are no masks before this and the menu opens by itself, the headset offers no fixed place in the room. Write that down and carry on; "The log lines" says which steps to skip.
6. **Pick a reference.** Look at the edge of the hole. Remember which part of your real wheel or desk it touches. Screenshot: `01-before.png`.
7. **Varjo's recentre, on purpose off centre.** Turn your head about 30° to the left, lean about 10 cm, and recentre in Varjo Base. The game's cockpit moves. **The hole must stay on the same part of your real wheel or desk**, to within about half a centimetre. Screenshot from your normal position: `02-after-varjo.png`.
8. **Varjo's recentre, sitting normally.** The cockpit comes back, and the hole still hasn't moved. Write down how you did the recentre (button, menu or shortcut).
9. **Recorded only:** use iRacing's own recentre once, then take the headset off and put it back on. Did the hole move? About how far?

## Part C: session 1, the menu (IT-18)

Stay stationary in the pits, **engine running**, in neutral.

10. **The menu key.** Press `Shift+Down` (the Down arrow). A panel opens in front of you, a little below eye height, with **Cabin mask**, the first line, selected. **Nothing else in iRacing may react.** Press `Shift+Down` again: the panel closes. Do this three times, once letting go of Shift before Down: the first line must still be selected. If iRacing reacts, write down what it does and go on.
11. **Choose lines.** Open the menu. Up and Down move through Cabin mask, Wheel mask, Button box mask, Recenter, Mask to move, Left / right, Down / up, Forward / back and Close. Turn your head: the panel stays where it opened. Screenshot: `03-menu.png`.
12. **Masks off, one at a time.** The ring on the wheel is inside the big box, so turn the box off first.
    - Cabin mask, Enter: the big box goes; the ring and the button box patch stay.
    - Wheel mask, Left: the ring goes.
    - Button box mask, Enter: all masks are gone, the game is whole, and the menu is still there.
    - Turn all three back on: Right for one, Enter for the others. Each comes back.
13. **Recenter from the menu.** Go to Recenter, sit normally, look straight ahead, Enter. The masks move in front of you and the menu says `Recenter sent at ...`.
14. **Move each mask by itself.** Turn the Cabin mask off first, so the big box doesn't cover the other two.
    - On **Mask to move**, press Right until it says `Wheel rim`. On Left / right, press Right five times: **only the ring** moves, 5 cm to the right, 1 cm a press. The button box patch stays put. Press Left five times: back.
    - On Down / up, press Right three times: the ring goes 3 cm up. **Leave it like that.**
    - Choose `Button box` on Mask to move. On Left / right, press Left twice: only the patch moves, 2 cm to the left. **Leave it like that.**
    - Hold Left or Right for a moment on Forward / back. The mask follows in small jumps. Write down whether that is good enough, then put it back at the number it had.
    - Turn the Cabin mask back on and choose `Hands and wheel (the M3 test box)`. Move it one step and back: only the big box moves.
    - Choose `All masks`, the last choice. Move one step and back: all three move together.
15. **Do the keys also reach iRacing while the menu is open?** Write down anything in iRacing that reacted to the arrows or Enter.
16. **Menu closed: the keys belong to the game again.** Close it with the Close line. Open iRacing's text chat, type `test`, move with Left and Right, and send with Enter: all must work.
17. **Outside iRacing.** Alt+Tab to Notepad with the sim still running, type two lines of text, and press `Shift+Down` on the first. It must select text as usual and open no menu. Do the same in a search box of the iRacing UI.

### Frame time

Stay stationary and look at one spot. `Ctrl+Shift+3` switches the button box mask, and is used here to mark the times in the log.

18. Do these three blocks of 30 seconds. Press `Ctrl+Shift+3` at the start and at the end of each. Write down the fps and any stutter.
    - Block 1: menu closed.
    - Block 2: menu open, hands off the keys.
    - Block 3: menu open, pressing Up and Down all the time.
19. **Leave for the restart:** the ring still 3 cm up and the button box patch 2 cm to the left. Choose each mask in turn on Mask to move and note its three position numbers. Then turn the Button box mask **off**. Screenshots of the masks (`04-end.png`) and the menu (`05-end-menu.png`), then close the menu. The mask picture is taken with the button box mask off.
20. **Quit** the session normally and close the iRacing UI. Then:

    ```powershell
    $l = "$env:LOCALAPPDATA\SimRacingXR\logs"
    Copy-Item "$l\SimRacingXR_Layer.log", "$l\srxr-launch.log", "$c\rig.json", "$c\mask-switches.cfg", "$c\rig-anchor.json" "$t\s1"
    ```

    If it says `rig-anchor.json` isn't there, write that down.

## Part D: session 2, restart without touching anything

Don't restart Varjo Base. Leave the launcher as it is.

21. **Start again** (see "At every start"). **Press no recenter of any kind.**
22. **The masks must appear at the same place on your real wheel** as in `04-end.png`, straight away and nowhere else first. The button box mask is still off. The launcher's **Recenter** section says `Centre: restored from the last time.` Screenshot: `06-restart.png`.
23. Open the menu: Button box mask is Off, and each mask on Mask to move has the three position numbers of step 19. Turn the Button box mask on for a moment: the patch is where you moved it, 2 cm to the left. Turn it off again.
24. **Close the launcher with the menu open.** Alt+Tab to the launcher, leaving the menu open, and close its window. The panel goes; the game and the masks carry on.
25. **The same after a crash.** Start the launcher, click into iRacing, and press `Shift+Down` to open the menu. End `SimRacingXR_Launcher.exe` in Task Manager (Details, End task). The panel goes; the game and the masks carry on. Drive one lap.
26. Quit iRacing, then: `Copy-Item "$l\SimRacingXR_Layer.log" "$t\s2"`. Start the launcher again.

## Part E: sessions 3 and 4, a damaged and a missing centre

Change the file only while iRacing is fully closed.

27. **Damage it** (the good one is safe in `s1`):

    ```powershell
    Set-Content "$c\rig-anchor.json" "damaged"
    ```

28. Start iRacing and join. **No masks anywhere, and the menu opens by itself** on the Recenter line, asking you to sit in your driving position and press `Ctrl+Alt+Home`. Screenshot: `07-needed.png`.
29. Press `Ctrl+Alt+Home`. The masks appear in front of you and the menu closes by itself. Quit, then: `Copy-Item "$l\SimRacingXR_Layer.log" "$t\s3"`.
30. **Remove it:**

    ```powershell
    Remove-Item "$c\rig-anchor.json"
    ```

31. Start iRacing and join. A missing file counts as "never set up", so this is **different from a damaged one**: the masks show at their default place, the menu does **not** open by itself, and the launcher says `Centre: none saved yet.` Quit, then: `Copy-Item "$l\SimRacingXR_Layer.log" "$t\s4"`.
32. **Run log** of session 1. Fill in the commit:

    ```powershell
    .\srxr_runlog.exe --layer-log "$t\s1\SimRacingXR_Layer.log" --console "$t\s1\srxr-launch.log" --target iRacing --branch varjo-xr4-integration-dev/m5-rig-anchor-and-menu --commit <commit> --out "$t\varjo-xr4-integration-dev-m5-rig-anchor-and-menu.log"
    ```

33. **Put your own settings back** (iRacing and launcher closed). The centre from this test is removed, so press `Ctrl+Alt+Home` once at your next start.

    ```powershell
    Remove-Item "$c\rig-anchor.json", "$c\mask-switches.cfg" -ErrorAction SilentlyContinue
    Copy-Item "$t\backup\*" $c -Force
    ```

## The log lines

You only need to send the logs; I check these. Numbers and paths are shown as `...`.

**Is STAGE offered?** STAGE is the headset's fixed place in the room. Session 1, near the top:

| Line | Means |
| --- | --- |
| `Reference spaces the runtime offers: VIEW, LOCAL, STAGE` and `Rig centre: held in STAGE, not set yet` | Yes. The centre can be kept |
| The first line without STAGE, and `Rig centre: held in the game's space, because the layer has no STAGE space; ...` | No. The centre can't be kept: every session starts without masks, and the menu asks for a recenter. Do Parts B, C and D, pressing `Ctrl+Alt+Home` once after you have written down step 22, and skip steps 27 to 31. Criterion 2 has then failed |
| `Rig centre: STAGE could not be created (XrResult ...)` | Offered, but it failed. Treat as No |

**Did STAGE move on Varjo's recentre?** Steps 7 and 8:

| Line | Means |
| --- | --- |
| `Reference space change: LOCAL (type 2), new origin in the old one ... \| STAGE in the game's space: before ..., after ...` | The game's space moved. STAGE stayed if before and after differ by exactly the new origin (I work it out), and the hole stayed on your wheel |
| `Reference space change: STAGE (type 3), ...` | STAGE itself was moved |
| `STAGE jumped in the game's space without a reference space change event: before ..., after ...` | Something moved without the headset saying so. The hole on your wheel tells which |
| `Reference space change: LOCAL moved, new origin in the old one ...; the rig's centre was moved back by as much` | Only without STAGE: the layer corrected for it |
| `Rig centre lost: the game's space moved, and how far isn't known; no masks until the recenter key` | Only without STAGE: it could not correct, so there are no masks until you press it |
| `Rig centre: STAGE moved, new origin in the old one ...; the centre was moved back by as much and is saved` | STAGE itself was moved, and the layer corrected for it |
| `Rig centre: STAGE moved, and how far isn't known; the centre may be off, press the recenter key` | STAGE itself was moved, and the layer could not correct |
| None of these | Write down whether the cockpit moved at all |

**The rest:**

| When | Line |
| --- | --- |
| Start of sessions 1 and 4 | `Rig centre: none saved yet (...rig-anchor.json); the recenter key sets it` |
| Start of every session | `Headset menu on: ...` and `Headset menu ready: the runtime takes ... layers` |
| Each of our recenters | `Recenter request ... received; ...`, `Masks recentered on the driver: position ... in the game's space, held in STAGE`, `Rig centre saved to ...` |
| A recenter while the headset has lost the room | The same line ending in `held there and not saved: STAGE isn't located; press the recenter key again once it is`. Do that |
| Each mask switch | `Mask switches: cabin ..., wheel ..., button box ... (from ...)` and `Mask switches now cabin ..., wheel ..., button box ...: ... of 3 rig.json masks hidden` |
| Each move (at most one group a second) | `Rig masks now (live): ...` |
| Start of session 2 | `Rig centre: read from ...` and `Rig centre: held in STAGE, the saved one at ...` |
| Step 24 (launcher closed normally) | No line |
| Step 25 (launcher ended) | `Headset menu hidden: the launcher (process ...) stopped with the menu open` |
| Start of session 3 | `Rig centre: ...rig-anchor.json refused (...); it is left as it is until the recenter key sets a new centre`, `No masks until the recenter key is pressed: The saved rig centre can't be read.`, and `centre_needed` in `unmasked because` |
| Once per session, with the launcher open | `Headset menu thread check: same thread`. If it says `other thread`, the menu can't be shown safely in this game and stays off; if `unknown`, watch the picture for glitches while the menu is open |
| Each time the menu opens and closes | `Headset menu shown (opening ... of this session)`, `Headset menu closed (opening ... of this session)` |
| End of every session | `Headset menu session ended: shown in ... frames, ...`, `Masking session ended (...)`, `OpenXR instance destroyed (ok); layer idle` |
| Must not appear | `Masking off for this session`, `Headset menu off for this session`, `Headset menu left out`, `Headset menu hidden until the launcher makes a new picture`, `Caught an exception`, `Rig centre not saved` |

**Frame time (step 18).** For each block I take the once-a-second lines: `layer ms per frame ... p99` plus `draw cpu ms ... max` against 0.3 ms, `gpu ms ... max` against 0.5 ms, and `missed`. The log has no GPU time for the menu itself, so its GPU cost shows only in fps and missed frames.

## Pass criteria

**IT-05 passes when:**

1. Varjo's recentre doesn't move the masks: the hole stays on the same part of the real wheel or desk, within about 5 mm by eye (steps 7, 8).
2. After a restart with no key pressed, the masks are at the same place (step 22).
3. With a damaged file no mask is shown until the recenter key, the menu asks for it by itself, and one press fixes it (steps 28, 29).

**IT-18 passes when:**

4. The menu opens and closes with Shift+Down, and each action shows in the headset: every group off and on, recenter, and moving one mask while the others stay put (steps 10 to 14).
5. iRacing doesn't react to Shift+Down, and opening never moves the selection (step 10).
6. With the menu closed, arrows and Enter work in iRacing; outside iRacing, Shift+Down works as usual (steps 16, 17).
7. The switches and the position of each mask are kept after the restart (step 23).
8. The launcher closing or crashing with the menu open takes away only the panel (steps 24, 25).
9. The frame budget holds in all three blocks: CPU at most 0.3 ms, GPU at most 0.5 ms, 90 fps, and no more missed frames with the menu open than closed (step 18).

**Recorded, not pass or fail:** iRacing's own recentre and the headset off and on (step 9), keys that also reach iRacing (step 15), the missing file (step 31), and the run log's result and `hook_cpu_ms_p99`.

**When something fails:**

- The masks move, aren't kept, or show in a wrong place; the panel is missing while the launcher says the menu is open; frames are too slow: **varjo-xr4-integration-dev**, with the layer log and screenshots.
- A key does nothing or the wrong thing, a key isn't given back, the menu shows a wrong value, or it doesn't open by itself: **frontend-dev**, with the launcher's screenshot and the log.
- iRacing reacts to Shift+Down: first look for a binding on Down or Shift+Down in iRacing's options. If there is none, frontend-dev.

## What to send back

1. The folder `C:\SimRacingXR\m5`: layer logs in `s1` to `s4`, the copied files, the screenshots and the run log. For the pull request, `03-menu.png` and `02-after-varjo.png` matter most.
2. The table below, filled in.

| Item | Value |
| --- | --- |
| Date, commit, Varjo Base version | |
| Car, track; foveation or quad views on? | |
| How you recentred in Varjo Base; did the cockpit move? (7, 8) | |
| Did the hole move? About how far? (7, 8) | |
| iRacing's own recentre; headset off and on: did the hole move? (9) | |
| Did iRacing react to Shift+Down? First line still selected? (10) | |
| Cabin, Wheel, Button box: each off and on? (12) | |
| Recenter from the menu; X, Y, Z moved the right way? (13, 14) | |
| Did iRacing react to arrows or Enter with the menu open? (15) | |
| Menu closed: arrows and Enter in chat? Letter i? (16) | |
| Shift+Down in Notepad and in the iRacing UI (17) | |
| fps and stutter: closed / open / open with keys (18) | |
| Position numbers at the end, and after the restart (19, 23) | |
| Restart: masks at the same place, no key pressed? (22) | |
| Launcher closed, then ended: panel gone, game fine? (24, 25) | |
| Damaged file: no masks, menu by itself, fixed with one press? (28, 29) | |
| Missing file: what you saw (31) | |
| Run log: result, hook_cpu_ms_p99 (32) | |
| Anything unexpected | |

## Results (filled in from what you send)

| Criterion | Result |
| --- | --- |
| IT-05: 1. Varjo's recentre | not run |
| IT-05: 2. Restart | not run |
| IT-05: 3. Damaged file | not run |
| IT-18: 4. Menu actions | not run |
| IT-18: 5. The menu key in the game | not run |
| IT-18: 6. Keys given back | not run |
| IT-18: 7. Settings kept | not run |
| IT-18: 8. Launcher stops | not run |
| IT-18: 9. Frame budget | not run |

After the run I add one row for IT-05 and one for IT-18 to `tests/results/integration.csv`. The run log goes to `tests/results/runs/varjo-xr4-integration-dev-m5-rig-anchor-and-menu.log` with the pull request.
