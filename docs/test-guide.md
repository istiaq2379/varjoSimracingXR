# SimRacingXR test guide

What to test at home and how, one section for every milestone from M0 to M19. Written on 1 January 2027 and extended as milestones are added. No headset or iRacing result is recorded yet for any milestone, so start at M1 and go down in order.

| Milestone | What it adds | State | Time |
| --- | --- | --- | --- |
| M0 | Builds and automatic tests | Done | 2 min |
| M1 | Our layer runs in the bench | Ready to test | 20 min |
| M2 | Our layer runs in iRacing | Ready to test | 30 min |
| M3 | First hole in iRacing | Ready to test | 15 min |
| M4 | Masks from a saved rig file | Ready to test | 30 min |
| M5 | Masks locked to the rig, menu in the headset | Ready to test | 60 min |
| M6 | Wheel rim measured and masked | Ready to test | 25 min |
| M7 | Masks turn with the wheel | Ready to test | 30 min |
| M7b | Wheel found from a picture | Partly built: one licence check | 5 min |
| M8 | Move, turn and resize masks by hand | Ready to test | 30 min |
| M8b | One-time setup, and rigs, wheels and masks of your own | Ready to test | 25 min |
| M8c | Wheel buttons, button box buttons and keys | Ready to test | 15 min |
| M8d | Start iRacing with a chosen rig and wheel | Partly built: the command, not the usual start | 10 min |
| M9 | Your hands show wherever they are | Ready to test | 20 min |
| M10 | Switch parts in a settings file | Ready to test | 15 min |
| M11 | The cost in numbers: time, memory, missed frames | Ready to test | 60 min |
| M12 to M19 | See the end of this guide | Not built yet | |

## Before every session

1. Start Varjo Base and wait until the headset is ready. Don't update Varjo Base in the middle of a test.
2. Close iRacing completely, including its tray icon. Also close Varjo Lab Tools, SimHub and Crew Chief, except where a test asks for them.
3. Use the same car, track and graphics settings each time, in a test session.
4. If something looks wrong, write down what you saw and carry on. Don't change the pass rule.

## Install the build (once per build)

The newest build contains every milestone up to M11, so one install covers all the tests below.

1. On GitHub, open the repository's **Actions** page and the newest green run of the branch `diagnostics-dev/m11-numbers`. Download `simracingxr-rig` at the bottom of that page. You have to be signed in to GitHub.
2. Unzip it to `C:\SimRacingXR\rig`.
3. Open PowerShell and unblock the files:

   ```powershell
   Get-ChildItem C:\SimRacingXR\rig -Recurse | Unblock-File
   ```

4. Back up your settings:

   ```powershell
   $c = "$env:LOCALAPPDATA\SimRacingXR\config"
   New-Item -ItemType Directory -Force C:\SimRacingXR\backup | Out-Null
   Copy-Item "$c\*" C:\SimRacingXR\backup -ErrorAction SilentlyContinue
   ```

5. Start `SimRacingXR_Launcher.exe` and click **Register layer**. It must say registered.
6. Write down the commit in `VERSION.txt`. It goes with every result.

To put your settings back later: `Copy-Item C:\SimRacingXR\backup\* $c -Force`.

## Start iRacing with the masks

Leave the launcher open, and type in PowerShell:

```powershell
cd C:\SimRacingXR\rig
.\srxr.exe launch iracing
```

If it says error 740, do the same in a PowerShell opened as administrator.

## M0: builds and automatic tests

**What:** every change is built on Windows and its automatic tests run.

1. Open the repository's **Actions** page on GitHub.

**Pass when:** the newest run of the branch you install is green.

## M1: our layer runs in the bench

**What:** the bench, our small test app, runs on the headset with the layer loaded.

1. In the launcher, click **Start with layer**. Put the headset on.
2. Solid shapes appear: the masks that are switched on. In a fresh install that is one box in front of you.
3. Click **All masks (M)**. The shapes become holes that show the real world, in a dark room.
4. Look around for two minutes.
5. Click the bench's black window and press `Esc`. In the launcher, click **Write run log**.

**Pass when:** the shapes show, the holes show the real world, nothing stutters or goes black, and the run log says PASS.

**Send:** a screenshot of the launcher, a picture of the holes, and the run log.

## M2: our layer runs in iRacing

**What:** iRacing starts with the layer and looks the same as always.

1. In the launcher, set **Layer mode** to `passthrough`. That leaves the picture alone.
2. Start iRacing with the masks command above. Drive two minutes, and write down the fps on a straight and in a slow corner (`Ctrl+F` shows it).
3. Quit normally, and copy `%LOCALAPPDATA%\SimRacingXR\logs\SimRacingXR_Layer.log`. It is replaced at the next start.
4. Start again without the layer: `.\srxr.exe launch iracing --no-layer`. Drive the same two minutes.

**Pass when:** the picture looks the same both times, the fps is the same within its normal wobble, and the log of the first run has one `frames ...` line about every second.

**Send:** the log and both fps numbers.

## M3: first hole in iRacing

**What:** your real hands show through a hole in the game. This decides whether the whole approach works, so do it before anything after it.

1. In the launcher, set **Layer mode** to `mask`. Under **Masks (rig.json)**, tick `test_box`.
2. Start iRacing and join a test session. Sit as you drive, look straight ahead and press `Ctrl+Alt+Home`.
3. Look at your hands on the wheel. Drive three laps.

**Pass when:** you see your real hands through the box while driving, the game shows everywhere else, and Varjo Base shows no licence message.

**If there is no hole:** switch foveated rendering off, try once more, and send the log either way. Stop here, because the next tests need the hole.

**Send:** a photo through one lens, and the log.

## M4: masks from a saved rig file

**What:** you change masks in the launcher and the game follows.

1. With iRacing running and the hole visible, open **Masks (rig.json)** in the launcher.
2. Change the size of `test_box`. The hole changes within about a quarter of a second.
3. Raise **Soft edge**. The edge of the hole fades into the game.
4. Lower **Real world blend**. The hole becomes half see-through.
5. Untick the mask, then tick it again. The hole goes and comes back.
6. Quit iRacing and start it again.

**Pass when:** each change shows in the game at once, and the last settings are still there after the restart.

**Send:** one photo with a hard edge, one with a soft edge.

## M5: masks locked to the rig, and the menu in the headset

**What:** the masks stay on your real wheel, and a menu opens in the headset.

**The centre**

1. Tick `test_box`, `rim` and `buttons` in the launcher. Start iRacing, sit as you drive, and press `Ctrl+Alt+Home`.
2. Note which part of your real wheel or desk the hole touches.
3. Turn your head 30 degrees, lean 10 cm, and recentre in Varjo Base. The game moves. The hole must not.
4. Quit iRacing and start it again. Press nothing.

**The menu** (stand still in the pits)

5. Press `Shift+Down`. The menu opens. iRacing must not react.
6. Switch each mask off and on with Up, Down and Enter.
7. On **Mask to move**, choose the rim. Move it with Left and Right. Only the rim moves.
8. Close the menu. Type a line in iRacing's chat: the arrows and Enter must work there as usual.
9. Open the menu and close the launcher. The menu goes, and the game and the masks carry on.

**Pass when:** the hole stays within about 5 mm on the real wheel in steps 3 and 4, every menu line does what it says, and the fps is the same with the menu open and closed.

**Send:** photos before and after step 3, one of the menu, and the log of each start. The long version, with the tests for a damaged file, is `tests/integration/IT-05-IT-18-rig-centre-and-headset-menu.md`.

## M6: the wheel rim, held straight

**What:** you measure your real rim once, and it shows through its own mask in the game.

You need a ruler. Do M5 steps 1 to 4 first, because the rim is saved relative to that centre.

1. In the launcher's **Bench** section, type `--use-hands` in the arguments. Start the bench and put the headset on. Keep the wheel straight.
2. Press `o`. Hold the rim still with the hand the bench names until a small cube appears. Do that at 8 or more places around the whole rim. `u` takes the last one back.
3. Write down the radius the bench prints. Measure the real rim with the ruler, from the middle of the grip to the middle of the grip, and halve it. Press Enter to save.
4. Close the bench. Switch the outline view on in the launcher (**Masks in games**), and start iRacing.

**Pass when:** the outline is within 10 mm of the real rim at the top, the bottom and both sides, in iRacing.

**Send:** both radius numbers, and photos of those four places.

## M7: the masks turn with the wheel

**What:** a mask on a spoke stays on it when you steer.

**Careful:** the wheel can turn by its own motor. Keep your fingers out of the spokes.

1. Look up the steering range in your wheel's own software. Enter the same number in the launcher under **Steering wheel**.
2. Turn the wheel by hand. The launcher shows the angle: positive to the right, about 0 when straight.
3. You need a mask on a spoke. Add one to `rig.json` as described in step 12 of `tests/integration/IT-04-IT-07-wheel-rim-and-steering.md`, and move it onto the spoke (M8 shows how).
4. In iRacing, in the pits, turn slowly to 90 degrees each way, then to full lock. If the mask goes the wrong way, tick **The masks turn the wrong way**.
5. Turn fast, back and forth. Then drive three laps.
6. Close the launcher while driving, and start it again.

**Pass when:** the mask stays on the spoke, within about 5 mm at the rim, without visible lag. Force feedback feels as always, and the game carries on when the launcher closes.

**Send:** how far it was off at full lock, a slow-motion clip if you can, and the log.

## M7b: the wheel found from a picture

**What:** the part that finds a wheel or button box in a picture is built and passes its tests on made-up pictures. Loading your own picture and using the headset's cameras are not built, because they depend on your licence.

1. In Varjo Base, look for anything that says the camera stream (also called raw camera data) is allowed or not allowed with your licence.

**Send:** a screenshot of what Varjo Base says about your licence and the cameras.

## M8: move, turn and resize masks by hand

**What:** you line up any mask on the bench, and it saves itself. The bench shows your real steering angle too, if the launcher is open.

Start the bench with `--use-hands` and the headset on. Click its black window before you press keys. `h` prints all keys.

**By keyboard**

1. `Tab` chooses the next mask. The window prints its name.
2. `g` is move. `x`, `y` and `z` choose left/right, up/down, and toward or away from you. `+` and `-` move it 5 mm a press. `[` and `]` make the steps smaller and bigger.
3. `r` is turn and `s` is resize, with the same `+` and `-`.
4. `n` switches the mask off and on.

**By hand**

5. Pinch a mask and move your hand. The mask follows.
6. Pinch one of the three cubes beside it. The mask moves in that one direction only.
7. Hold it with both hands and pull them apart. It grows. Make a fist while you hold it: it goes back.
8. Turn the real wheel 90 degrees and pinch the rim. It must be grabbed where you see it.

**Saving**

9. Press `m` to look through the masks at the real parts, and check the fit.
10. Press `Esc`, start the bench again, and then iRacing.

**Pass when:** each key and each pinch does what is written here, and the masks are in the same place after the restart and in iRacing.

**Good to know:** the old `w` key and `rig_calibration.txt` are gone. The bench now uses the same `rig.json` as the launcher and the game. Before a centre is saved in iRacing (M5, step 1), the bench puts the rig where you sit.

**Send:** photos of one mask before and after, on the bench and in iRacing, and anything that felt awkward.

## M8b: one-time setup, and rigs, wheels and masks of your own

**What:** you set everything up once, and the launcher says what is still missing. You can keep several wheels and add your own masks.

**The setup list**

1. Start the launcher and open **Setup** at the top. It lists the rig, wheel, button box, centre, wheel rim, mask switches and masking. The line **Next** says what to do.
2. Do what it says, one line after the other, until it reads "Everything is set up". M5, M6 and M8 show how each part is done.
3. Restart the PC and the headset. Start the launcher, then iRacing. Press nothing.

**Your own profiles** (in **Masks (rig.json)**)

4. Next to **Wheel fitted**, click **New...**, type a name, and start from a copy of your first wheel. The new wheel is fitted.
5. Change its rim size. Then pick the first wheel again: its size hasn't changed.
6. Under the list of masks, click **New...**. Add a mask that belongs to the rig, for a drink holder or your phone, and place it on the bench as in M8.
7. Rename it. Then delete the wheel you added in step 4.

**Pass when:** after the restart the masks are on the real parts with no key pressed, each wheel keeps its own size, and your own mask shows in iRacing.

**Good to know:** if the masks are off after the PC restart, press `Ctrl+Alt+Home` once and tell me. It means the headset forgets its place in the room.

**Send:** a screenshot of **Setup** when it is finished, a photo after the restart, and a photo of your own mask.

## M8c: wheel buttons, button box buttons and keys

**What:** a button on your wheel or button box, or a key, does something in SimRacingXR while you drive.

1. Start the launcher and open **Buttons and keys**.
2. Choose the action `recenter`, click **Add a button: click, then press it**, and press a wheel button you don't use in iRacing.
3. Add `cabin` on a button box button, and `next_wheel` on another button.
4. Type `Ctrl+F5` as the key for `all_masks` and click **Add this key**.
5. Try to add `Ctrl+Alt+Home` for `wheel`. The launcher refuses it in red, because it is the recenter key. Remove that row.
6. Start iRacing and drive. Press each button and key once, then hold one down.
7. Map one of them in iRacing as well, for example to the look-left control, and press it.
8. Unplug the button box, plug it back in, wait five seconds and press its button.

**Pass when:** each press does its action once within about half a second, holding does nothing more, iRacing still gets every press, and the button box works again after step 8.

**Not in yet:** taking a screenshot. How to get a picture out of the headset with the masks in it has to be tried on the rig first.

**Send:** a screenshot of **Buttons and keys**, and which button did nothing, if any.

## M8d: start iRacing with a chosen rig and wheel

**What:** one command, or one desktop shortcut, picks the rig, wheel, button box and masks and starts iRacing.

You need a second wheel in the launcher (M8b, step 4). Call it `GT`.

1. In PowerShell, type `cd C:\SimRacingXR\rig` and then `.\srxr.exe list`. Your rigs, wheels, button boxes and masks are listed. A star marks the ones in use.
2. Close iRacing. Type `.\srxr.exe launch iracing --wheel GT --mask cabin=off`. iRacing starts with that wheel's masks, and without the cabin masks.
3. Close iRacing. Type `.\srxr.exe launch iracing --wheel nothing`. srxr says which wheels there are, and iRacing doesn't start.
4. Right-click the desktop, choose **New**, **Shortcut**, and type `C:\SimRacingXR\rig\srxr.exe launch iracing --wheel 1 --mask cabin=on`. Double-click the shortcut.

**Pass when:** each start has the masks you asked for, and the launcher shows the same choice.

**Not in yet:** masks when you start iRacing the usual way, without srxr. The layer would then load in every OpenXR game, so the other games' anti-cheat has to be checked first.

**Send:** what `list` printed, and a photo of each start.

## M9: hands off the wheel

**What:** your real hands show in the game wherever they are, not only inside a mask.

Hand tracking must be on in Varjo Base. The layer is new to the game's start here: if iRacing doesn't start, switch **Layer mode** to off in the launcher, start it again and send the log.

1. In the launcher, under **Masks in games**, tick **Show my hands**.
2. Start iRacing and sit in the car. Lift both hands in front of you, away from the wheel. Both show, with the game around them.
3. Hold them still: the edges don't shake. Then reach fast for the shifter: the real hand stays inside its hole.
4. Hold the wheel for a minute of driving. Hands and rim show all the time.
5. Put one hand behind your back for 2 seconds. A wider ring shows around the wheel. Bring the hand back: the ring goes and the hand shows.
6. Untick **Show my hands** while you drive. Within a second only the masks are left. Tick it again.

**Pass when:** your hands show on and off the wheel, nothing flickers, and the game runs as smoothly as with the box unticked.

**If it isn't right:** hands cut off at the edge, or too much game hidden around them: tell me which, and by how much. The size, the soft edge and the smoothing are numbers in `rig.json` (`hands`), so that needs no new build.

**Send:** a photo through the lens of steps 2 and 5, and the layer's log. Its lines with `hands left` show how often each hand was seen and what it costs.

## M10: switch parts in a settings file

**What:** you choose where the steering angle comes from, and which masks are built, by changing one word in a file.

You need a mask that turns with the wheel (M7).

1. Copy `C:\SimRacingXR\rig\config\pipeline.json` to `%LOCALAPPDATA%\SimRacingXR\config`.
2. Open the copy in Notepad. Change `"directinput"` to `"iracing"` and save. Close the launcher and start it again.
3. Start iRacing and sit in the car. Under **Steering wheel** the launcher says it reads iRacing's telemetry. Turn the wheel: the angle is positive to the right, and the mask turns the same way as the wheel.
4. Change it to `"simhub"`, which doesn't exist, and start the launcher again. It names `angle_source` in red and reads the wheel itself as before.
5. Change it back to `"directinput"`. Remove `"hands"` from `mask_sources`, and the comma before it. Start the launcher and iRacing again: no hands outside the masks.
6. Delete the copy. Everything is as before.

**Pass when:** each change works after a restart, and the wrong word is named.

**If the mask turns the wrong way in step 3:** tell me. iRacing doesn't say which way it counts, so this is the first check of it.

**Good to know:** the angle from iRacing comes 60 times a second and a little later than from the wheel, so the masks lag more. It is meant for a wheel that Windows doesn't show.

**Send:** a screenshot of **Steering wheel** in steps 3 and 4.

## M11: the numbers of a run

**What:** the layer writes down every second what it costs: graphics time, processor time, memory and missed frames. Two runs, without and with masks, show what the masks add.

You need masks that work (M4 or later).

1. Copy `C:\SimRacingXR\rig\config\diagnostics.json` to `%LOCALAPPDATA%\SimRacingXR\config`. Open the copy in Notepad, change `"production"` to `"development"` and save.
2. In the launcher, set **Layer mode** to `passthrough`. Start iRacing and drive 25 minutes with the car, track and settings you always use. Close iRacing.
3. Set **Layer mode** to `mask` and do the same again.
4. Open `SimRacingXR_Health.txt` in `%LOCALAPPDATA%\SimRacingXR\logs`. Look at the lines `hook_cpu_ms_p99`, `mask_gpu_ms_p99` and `csv_rows`, and at the last line.
5. While you still drive, or in a short new session: change `"development"` to `"production"` in the file and save, wait ten seconds, and change it back. The picture doesn't stutter, and a second CSV starts.
6. Another day, if you can: one session of 65 minutes with masks, and one in `passthrough`, for the memory over an hour.
7. Delete the copy of `diagnostics.json` when you are done.

**Pass when:** the last line is `result=PASS`, and `csv_rows` says `gaps=0 PASS`. Memory and missed frames say `n/a` there, because one run alone can't show what the masks add. I compare the two CSV files and send you the report.

**Good to know:** everything stays on your PC. In normal use the file says `production`: a log and the summary, and no CSV.

**Send:** `SimRacingXR_Health.txt` and the files `SimRacingXR_Run_....csv`, and which one was without masks.

## M12 to M19: not built yet

There is nothing to test here yet. Each gets its steps when it is built. This is what each test will show.

| Milestone | What you will test |
| --- | --- |
| M12 A full race | Race with SimHub and Crew Chief running. The picture never goes black |
| M12b Desktop in the headset | Press a button while driving: your desktop opens as a panel, and closes again |
| M13 Le Mans Ultimate | M2, M3 and M5 again in Le Mans Ultimate |
| M14 Assetto Corsa EVO and EA Sports WRC | M2, M3 and M5 again in both games |
| M15 RaceRoom | M2, M3 and M5 again, with and without DXVK |
| M16 Installer | Install, drive, uninstall, and check that nothing stays behind |
| M17 Button box and footwell | Press a button: its mask lights up. Your legs and pedals show |
| M18 Editor and full menu | Change any setting on the desktop or in the headset, and see it in the game |
| M19 Release | A full race in each game, with every test above passed |

## What to send after each test

- The milestone, the date and the commit from `VERSION.txt`.
- Pass or fail, and what you saw. One sentence is enough.
- The photos and logs named in that section. The logs are in `%LOCALAPPDATA%\SimRacingXR\logs`. Copy `SimRacingXR_Layer.log` after every game. The next start renames it to `SimRacingXR_Layer.previous.log`, and the one after that replaces it.
