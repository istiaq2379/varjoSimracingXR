# SimRacingXR test guide

What to test at home and how, one section for every milestone from M0 to M24. Written on 1 January 2027 and extended as milestones are added. No headset or iRacing result is recorded yet for any milestone, so start at M1 and go down in order.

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
| M7b | Wheel and button box found in your pictures | Ready to test; the trained search needs your photos | 20 min, then 2 hours for the training |
| M8 | Move, turn and resize masks by hand | Ready to test | 30 min |
| M8b | One-time setup, and rigs, wheels and masks of your own | Ready to test | 25 min |
| M8c | Wheel buttons, button box buttons and keys | Ready to test | 15 min |
| M8d | Start iRacing with a chosen rig and wheel | Partly built: the command, not the usual start | 10 min |
| M9 | Your hands show wherever they are | Ready to test | 20 min |
| M10 | Switch parts in a settings file | Ready to test | 15 min |
| M11 | The cost in numbers: time, memory, missed frames | Ready to test | 60 min |
| M12 | A full race with SimHub and Crew Chief | Ready to test | 60 min |
| M12b | Your desktop as a panel in the game | Ready to test | 15 min |
| M13 | Le Mans Ultimate, and a switch for each game | Ready to test | 60 min |
| M14 | Assetto Corsa EVO and EA Sports WRC | Ready to test | 90 min |
| M15 | RaceRoom, with and without DXVK | Ready to test | 45 min |
| M16 | The installer, and Assetto Corsa | Ready to test | 90 min |
| M17 | Button box lights up, legs and pedals show | Ready to test | 45 min |
| M17b | Your body shows along its real outline | Planned, on hold | Nothing to test yet |
| M18 | Every setting on the desktop and in the headset | Ready to test | 40 min |
| M19 | Crash reports, and the tests that close the project | Ready to test | Several evenings |
| M20 | Counters, and where the time goes | Ready to test | 10 min, and 20 min if something feels slow |
| M21 | The masks follow the game's light | Ready to test | 30 min |
| M22 | Our own body model | The tools are there; waits for the recordings, with your OK | 2 hours |
| M23 | A key for every mask, and comfortable moving | Ready to test | 20 min |
| M24 | How far the masks look | Planned; one look at Varjo's own setting first | 10 min |

## Before every session

1. Start Varjo Base and wait until the headset is ready. Don't update Varjo Base in the middle of a test.
2. Close iRacing completely, including its tray icon. Also close Varjo Lab Tools, SimHub and Crew Chief, except where a test asks for them.
3. Use the same car, track and graphics settings each time, in a test session.
4. If something looks wrong, write down what you saw and carry on. Don't change the pass rule.

## Install the build (once per build)

The newest build contains every milestone up to M23, so one install covers all the tests below.

1. On GitHub, open the repository's **Actions** page and the newest green run of the branch `frontend-dev/m23-keys-and-axes`. Download `simracingxr-rig` at the bottom of that page. You have to be signed in to GitHub.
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

## M7b: the wheel and button box found in your pictures

**What:** the launcher opens a picture, marks the steering wheel and the button box in it, and gives their masks the right size. On any background this needs a model trained on your own photos. Without one, it finds a single part on a plain background.

**Part 1: without a model (10 min)**

1. Put the button box, or a wheel, alone on a plain sheet or table and photograph it from straight ahead. Copy the JPEG to the PC.
2. In the launcher, open **Find in a picture** and click **Open a picture...**. A box is drawn around the part, and its edge is followed.
3. Measure the part's width with a ruler, type it in, and click **Use this size**. In **Masks** the size has changed and the place hasn't. The height is at most 10 mm off the ruler's.
4. Open a picture with nothing in it. The launcher says that it found nothing, and no mask changes.

**Part 2: train it on your rig (2 hours, mostly waiting)**

1. Take about 200 photos: 120 with the wheel and the button box both in view, 30 of each wheel alone, 30 of the button box alone, and 20 with neither. Most of them from the driver's seat, in different light and at different distances, and a third with your hands on the wheel. Put them in one folder on the PC.
2. Mark the parts and train as `tools/part-detector/README.md` in the repository says. The photos stay on your PC.
3. Restart the launcher and open ten new photos that weren't used. Both parts are marked in at least nine of them, and nothing else is.

**Part 3: your licence, for the later search with the headset's cameras**

1. In Varjo Base, look for anything that says the camera stream (also called raw camera data) is allowed or not allowed with your licence.

**Send:** what the training printed at the end, a screenshot of one marked photo, and a screenshot of what Varjo Base says about the cameras.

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

## M12: a full race

**What:** a whole race with your usual programs running. Nothing crashes, and the game never goes black when tracking is lost. New here: the masks of your hands get wider while the car stands still or is in the pits.

You need M5, M7 and M9 to work.

1. Start the launcher, SimHub and Crew Chief, then iRacing. Sit in the car with the masks on.
2. Stand still on the track. Within half a second you see about 4 cm more around your hands. Drive off: it goes back.
3. Drive through the pit lane. Your hands stay wide until you leave it.
4. Race for 30 minutes. Use the button box, and listen whether Crew Chief and the SimHub screens work as always.
5. During a quiet moment, cover the headset's cameras with your hand for 5 seconds. The masks may go dark or away, but the game keeps running. Take your hand off: everything comes back without a key.
6. Put both hands behind your back for 5 seconds, then back on the wheel.
7. Take the headset off for 10 seconds and put it on again.

**Pass when:** there was no crash and no black or frozen game image, every button worked, and the masks were right again after steps 5 to 7.

**If step 2 or 3 does nothing:** tell me, and send the log. This is the first time the launcher reads the car's speed and the pit lane from iRacing. The launcher must be running. How much wider is the number `still_margin_m` under `hands` in `rig.json`; 0 switches it off.

**Send:** the layer's log, `SimRacingXR_Health.txt`, and what you saw in steps 2, 3 and 5.

## M12b: the desktop in the headset

**What:** one button shows your Windows desktop as a panel in the game, and hides it again.

You need the headset menu (M5) to work.

1. In the launcher, under **Buttons and keys**, choose the action `desktop`. Click **Add a button**, then press a button on your wheel that iRacing doesn't use.
2. Start iRacing, sit in the car and press that button. Your main monitor shows as a panel in front of you, with the mouse pointer on it.
3. Use the mouse and keyboard: open a web page and type something. Read a few lines of text.
4. Press the button again: the panel is gone.
5. Show it again and press Shift+Down twice. The menu covers the desktop, then the desktop is back. If nothing happens, click the iRacing window first.
6. Drive 5 minutes with the panel and 5 minutes without it, with diagnostics on `development` as in M11.
7. Close iRacing with the panel open, and start it again. The panel is not there until you press the button.

**Pass when:** you can read the text, the pointer is where you expect it, the button works every time, and there are no more missed frames than without the panel.

**If it isn't right:** the size, distance and number of pictures a second are under `desktopPanel` in `launcher.json`. If the panel doesn't show, the launcher says why in red under **Headset menu**.

**Send:** a photo through the lens, the CSV of step 6, and when you had the panel open.

## M13: Le Mans Ultimate, and a switch for each game

**What:** the masks work in Le Mans Ultimate, each game has its own switch, and every other program is left alone.

You need the masks right in iRacing first (M4 to M9).

1. First the anti-cheat. Start Steam. In the launcher, set **Layer mode** to `passthrough` and close the game if it runs. Open a command window in the folder of `srxr.exe` and type `srxr launch lmu`. Drive one lap. If the game refuses to start, stop here and tell me. We don't work around an anti-cheat.
2. While it runs, look in Task Manager, tab **Details**, for the game's file name. Write it down if it isn't `Le Mans Ultimate.exe`.
3. Open the layer's log. It has a line `Game: Le Mans Ultimate`. If the log is still iRacing's, the name or the launch option is wrong: send me what you wrote down.
4. Set **Layer mode** to `mask` and drive 10 minutes: the wheel, rim and hands show as in iRacing, with the same rig file.
5. Press the recenter key, and open the headset menu (M5).
6. In the launcher, under **Games**, switch Le Mans Ultimate off and start it again: no masks. Switch it on and start it again: they are back.
7. Only if steps 1 to 6 worked: open `layer\SimRacingXR_Layer.json` in Notepad, keep a copy of it, delete the line with `enable_environment` and save. Start Le Mans Ultimate from Steam, without `srxr`. The masks show. Do the same with iRacing.
8. Start another VR program that isn't under **Games**. It runs with no masks.
9. Put the copy of the file from step 7 back.

**Pass when:** steps 1 to 8 work, and one calibration is right in both games.

**Not in this build:** the wheel doesn't change by itself with the car.

**Send:** a photo from Le Mans Ultimate, the layer's log of steps 1, 4 and 7, and the file name from step 2.

## M14: Assetto Corsa EVO and EA Sports WRC

**What:** the same masks in two games that draw with Direct3D 12, which needed new code.

Do all of this in Assetto Corsa EVO first. EA Sports WRC is switched off in the launcher: players report that its anti-cheat closes the game when a program like ours is loaded. Decide yourself if you want to try it. If you do, switch it on under **Games** and do only step 1 first.

1. First the anti-cheat. Start Steam. Set **Layer mode** to `passthrough` and type `srxr launch ace` (or `srxr launch eawrc`) in the folder of `srxr.exe`. Drive one lap. If the game refuses to start, stop here and tell me. We don't work around an anti-cheat.
2. If the game starts without VR, tell me how you normally start it in OpenXR. Look in Task Manager, tab **Details**, for its file name and write it down.
3. Open the layer's log. It has a line `Game:` with the game's name.
4. Set **Layer mode** to `mask` and drive 10 minutes. Wheel, rim and hands show. The log says `Masking armed: D3D12 session`.
5. Look at the edges of the masks, left eye and right eye: no flicker, no shift between the eyes.
6. Press the recenter key, and open the headset menu.
7. Drive 10 minutes in `passthrough` and 10 in `mask` with diagnostics on `development`.

**Pass when:** each game starts, the masks look as they do in iRacing, and the health summary says `result=PASS`.

**Send:** a photo from each game, the logs, the CSVs and the file names from step 2.

## M15: RaceRoom, with and without DXVK

**What:** the masks work in RaceRoom, also with the DXVK launch option.

DXVK may make the game draw with Vulkan, which our masks can't do yet. Steps 1 to 3 find that out.

1. Start Steam. Set **Layer mode** to `passthrough`. In the folder of `srxr.exe`, type `srxr launch raceroom -- ` and then the VR options you use in Steam, without DXVK. Drive one lap and close the game. Save the layer's log.
2. Do the same with the DXVK option added, and save that log too.
3. Find the line `Session: the game gives OpenXR` in both logs. If it says `D3D11` or `D3D12`, go on. If it says `Vulkan`, skip that way of starting the game in the next steps and tell me: it needs new code.
4. If there is no such line, look in Task Manager, tab **Details**, for the game's file name and send it to me.
5. Set **Layer mode** to `mask` and drive 10 minutes without DXVK, then 10 minutes with it.
6. Do step 5 again with diagnostics on `development`.

**Pass when:** the masks are right both ways, and the health summary says `result=PASS`.

**Send:** both logs from steps 1 and 2, a photo, and the CSVs.

## M16: the installer, and Assetto Corsa

**What:** one installer puts everything in place, and removes everything again.

Back up your settings first, as in "Install the build".

1. Close your games and the launcher. In GitHub's run of the branch, download `simracingxr-setup` instead of `simracingxr-rig`, unzip it and start `SimRacingXR-Setup.exe`. Windows may warn about an unknown publisher, because the installer isn't signed yet: click **More info** and **Run anyway**. It should not ask for an administrator.
2. Start SimRacingXR from the Start menu. Your rigs, wheels and masks are still there, and the layer is registered. The test build in `C:\SimRacingXR\rig` isn't used any more.
3. Race 10 minutes in iRacing with SimHub and Crew Chief. Do the same in Le Mans Ultimate and Assetto Corsa EVO if they passed M13 and M14.
4. With a game running through SimRacingXR, start the installer again. It tells you to close the game first.
5. Close the game and the launcher, and install the same version again. Nothing changes.
6. Uninstall it in Windows' list of installed apps. It tells you where your settings are kept. Start iRacing: it runs with no masks and no error.
7. Look in the list of installed apps and in the Start menu: nothing is left.
8. Install it again for the next tests.
9. Only if you use Assetto Corsa with OpenComposite: start Steam, type `srxr launch ac` in `%LOCALAPPDATA%\Programs\SimRacingXR` and drive 10 minutes in `mask`. This one may come later.

**Pass when:** every step works, and after step 7 only your settings folder is left.

**Send:** screenshots of the installer's pages, and anything that stayed behind.

## M17: button box and footwell

**What:** a button's mask lights up while you hold that button, and your legs and pedals show.

"Lights up" means that the mask shows only the real world while the button is held. It doesn't glow in a colour. For that to be visible, the mask must normally be partly see-through.

1. Start the launcher. In **Masks (rig.json)**, choose your button box, or make one with **New...**, and line its mask up with the real one.
2. Add a small mask for one of its buttons with **New...**. Set its own real world blend to about 30 %.
3. Click **Light it with a button**, then press that button. The launcher shows its number. Do the same for two or three more buttons.
4. Sit in the car in iRacing, in `mask`, and leave the launcher open. Press each of those buttons. Each time, only its own mask turns clear, and the game still gets the press. Hold one for five seconds: it stays clear until you let go.
5. Tap a button as fast as you can: its mask still turns clear for a moment.
6. Close the launcher while you hold a button. The mask goes back to normal within about two seconds, and the game keeps running.
7. Start the launcher again and click **Show legs and pedals**. Move and size the two masks until they fit your footwell. Press each pedal: your foot stays in the picture. The masks stand still and don't follow your legs.
8. Switch both masks off and on in the launcher.
9. If you have a second button box: choose it, and check that its own masks are used.
10. Drive 10 minutes and press the buttons often. Watch for stutter.

**Pass when:** every button lights its own mask and no other, the legs and pedals show without much of the game's floor cut away around them, and nothing stutters.

**Send:** a photo of a lit button and one of the footwell, the diagnostics files, and a list of buttons that did nothing.

## M17b: body detection

**What:** your arms, body and legs show along their real outline, found in the headset's camera picture, instead of through fixed boxes.

Planned and on hold: nothing is built into SimRacingXR, so there is nothing to test yet. When you decide to start it, the first step is a 30-second recording from the headset cameras.

## M18: the full editor and headset menu

**What:** you can change every setting on the desktop and in the headset, and see it in the game.

Copy the folder `%LOCALAPPDATA%\SimRacingXR\config` first, so that you can go back.

1. With iRacing running in `mask`, open **All settings** in the launcher and choose **Rig and masks (rig.json)**. Open `rigs`, your rig, `masks` and one mask, make a value of its `size_m` bigger and click **Save**. The mask changes in the game within a second.
2. Open the headset menu and go down to **Settings of**. Left and Right choose the file, then **Part** the mask, **Setting** the same size, and **Value** changes it. The mask changes, and the launcher's window shows the new value.
3. In the menu, choose another wheel on **Wheel fitted**, and go back. Then switch a mask off and on, once in the menu and once in the launcher. Both places always show the same.
4. In **All settings**, type a negative size. The launcher names the field, and **Save** stays grey. Click **Undo changes**.
5. In **Masks (rig.json)**, click **Export...** beside your wheel and save the file. Delete the wheel with **Delete...**, then click **Import...** and choose the file. The mask is the same as before.
6. Measure the rim badly on purpose on the bench, as in M6. Then click **Undo the last rim measurement** beside the wheel. The old mask is back.
7. Drive 10 minutes and open the menu a few times.

Not every file counts at once. The launcher and the menu say for each file when a change counts. In the headset you can't change names and other texts.

**Pass when:** each change to a mask shows in the game without a restart, both places agree, and nothing is lost in steps 5 and 6.

**Send:** a screenshot of **All settings**, a photo of the menu with the settings lines, and `rig.json`.

## M19: release

**What:** crash reports, and then the tests that close the project: the sizes and angles measured, a full race in every game, and your own verdict.

The counters and a separate profiling layer (M20, below) are built too.

**Part 1: crash reports (30 min, not in an online race)**

The files are in `%LOCALAPPDATA%\SimRacingXR\logs`. They stay on your PC.

1. In PowerShell, run `C:\SimRacingXR\rig\bench\SimRacingXR.exe --crash-test`. The bench crashes on purpose. Two new files appear: `SimRacingXR_Crash_<time>_bench.txt` and one with the same name and `.dmp`.
2. From the same GitHub run, download `simracingxr-crash-test`. Copy the folder `C:\SimRacingXR\rig` to `C:\SimRacingXR\crash`, and replace the files in `C:\SimRacingXR\crash\layer` with the downloaded ones. Unblock them as you did with the build.
3. Close the launcher. Start the one in `C:\SimRacingXR\crash` and click **Register layer**. Start iRacing with that folder's `srxr.exe`, and drive alone on a track in `mask`.
4. Make the layer crash:

   ```powershell
   New-Item "$env:LOCALAPPDATA\SimRacingXR\config\crash-test"
   ```

   Within a few seconds the masks disappear. The picture may stop for a moment while the report is written, and then the game goes on without masks. The launcher says that the headset menu is off and why.
5. Drive on for five minutes and close iRacing. There is one new `.txt` and one new `.dmp`, with iRacing's name.
6. Close this launcher, start the normal one in `C:\SimRacingXR\rig` and click **Register layer** again. Delete the folder `C:\SimRacingXR\crash`.
7. In **All settings**, open **Diagnostics** and set `keep` under `crash` to 2. Run step 1 four times. Only the newest two crashes are left. Set it back to 10.

**Part 2: measure (45 min, parked in iRacing in `mask`)**

1. **Mask edge:** put eight small pieces of tape around the rim. Touch each one and look at how far the edge of the mask is from your fingertip. At most 10 mm.
2. **Steering:** turn the wheel slowly to 90, 180 and 360 degrees on both sides, then fast from lock to lock. The mask is at most 2 degrees off, and doesn't trail behind.
3. **Head:** note where a mask's edge meets a fixed point of the rig. Lean, turn your head, recenter the game, and take the headset off and on. The edge is at most 5 mm from where it was.

**Part 3: races (several evenings)**

1. **Long run:** 60 minutes in iRacing with diagnostics on `development`, as in M11.
2. **Every game:** a 30 minute race in iRacing, Le Mans Ultimate, Assetto Corsa EVO, Assetto Corsa and RaceRoom, each with its anti-cheat, and with SimHub and Crew Chief running. Add EA Sports WRC if you play it.
3. **License:** watch for a license message from Varjo Base during all of this. There must be none.
4. After an ordinary race, `SimRacingXR_Health.txt` says `crash=no`.

**Part 4: your verdict, after the races**

- My hands were visible on the wheel all race.
- The rim was visible and turned with me.
- One press of the recenter key was enough for the whole session.
- It felt as smooth as without SimRacingXR.
- The button box, legs and pedals were visible when I looked at them.
- I set it up once, and on later days I only started the game.

**Pass when:** every line passes, and every section above has a pass.

**Send:** the crash `.txt` files, the CSVs, one clip from each game, and your verdict. Send a `.dmp` file only if you are asked for it: it is a copy of part of the game's memory.

## M20: counters, and where the time goes

**What:** in development mode, a count of every call and a time for every frame are written down. A separate layer also shows live, in the Tracy program, where the layer's time goes. Part 2 is only needed when something feels slow.

**Part 1: counters (10 min)**

1. In **All settings**, open **Diagnostics** and set `mode` to `development`. Drive five minutes in iRacing and close it.
2. In `%LOCALAPPDATA%\SimRacingXR\logs` there is a new `SimRacingXR_Times_<time>.csv`. In `SimRacingXR_Health.txt`, the line with `mode=development` has a `frames_seen` above 20,000.
3. Set `mode` back to `production`, drive a minute and close the game. No new `Times` or diagnostics CSV appears.

**Part 2: the profiling layer (20 min, offline only)**

1. From the same GitHub run, download `simracingxr-profiling`. As in M19 step 2, copy the folder `C:\SimRacingXR\rig`, this time to `C:\SimRacingXR\profiling`, and replace the files in its `layer` folder. Register it from that folder's launcher.
2. Download the Tracy program 0.15.1 for Windows from its [releases page](https://github.com/wolfpld/tracy/releases/tag/v0.15.1). The version must match.
3. In **All settings**, set `mode` to `development` and `tracy` to true. Start iRacing and drive alone.
4. In Tracy, connect to `127.0.0.1`. Frames appear with `xrEndFrame`, `next layer or runtime` and `draw the masks` in them.
5. Set `tracy` to false and `mode` to `production`, and register the normal layer again. Never race online with the profiling layer.

**Pass when:** the counts and the file are there in development mode only, and Tracy shows the frames.

**Send:** `SimRacingXR_Health.txt`, and a screenshot of Tracy.

## M21: masks in the game's light

**What:** what you see through the masks gets darker in a tunnel or at night, and takes a little of the game's colour at dusk. It can only take light away, so it never gets brighter than the headset's cameras show. It is off until you switch it on.

Do this in a test session where you can set the time of day.

1. Start iRacing in `mask` in bright daylight. Your wheel and hands look as before.
2. In **All settings**, choose **Rig and masks (rig.json)** and open `rigs` and your rig. Click **Add** beside `light`: it is filled in, with `enabled` ticked. Click **Save**. In daylight, little or nothing changes.
3. Drive under a bridge or through a tunnel. What shows through the masks gets darker within about half a second, and lighter again outside. Both eyes look the same, and nothing flickers.
4. Start a session at dusk, and one at night. The rig looks darker, with a little of the game's colour. You can still see your hands and the wheel.
5. Look at the game's own picture, mostly along the edges of the masks. Away from the masks it looks the same as with the light off.
6. If the shade is too strong or too weak, change `strength` or `darkest` and save. If it starts at the wrong moment, change `dark_level` and `bright_level`. At the end of each `mask` line, `SimRacingXR_Layer.log` has the brightness it measured.
7. Drive 10 minutes and watch for stutter. Then switch `enabled` off: the rig looks as in step 1.

**Pass when:** the shade follows the game smoothly and alike in both eyes, your hands and wheel stay visible, and the game's own picture doesn't change.

**Send:** `SimRacingXR_Layer.log`, the values you ended with, and a photo through the headset by day and at night.

## M22: our own body model

**What:** a model that finds your arms, body and legs in the headset's camera picture, trained on recordings of you in your rig.

The tools are written, but nothing has been recorded or trained, and the program that records still has to be fitted to them. Nothing switches the cameras on by itself. Do Part 1 of M24 first: if Varjo's own setting is good enough, you don't need this.

We record together when you are at the PC and have said OK: twelve recordings of 30 seconds, about 6 GB. `tools/body-model/README.md` in the repository lists them. Have ready:

- your usual light, and the dim light you race in
- your gloves, and one top with long and one with short sleeves
- an empty room: nobody else in view

After that you click on yourself in one picture of each clip, and the PC does the rest. The recordings stay on your PC.

**Pass when:** the check at the end of the training says that the outlines overlap by at least 90 %, and that at most 1 % of a picture without you is taken for you.

**Send:** the last lines of the training. No pictures are needed.

## M23: a key for every mask, and comfortable moving

**What:** each mask can have a key or a button of its own, and you can move and turn a mask on all six axes, on the desktop and in the headset.

1. In the launcher, open **Masks (rig.json)** and click a mask. Under its name, click **Add** beside **Key or button**, then press a wheel button you don't use in iRacing. The button shows beside the mask in the list.
2. Use the six rows below it: Left / right, Down / up, Forward / back, Turn, Tilt, Lean. Try the slider, a click on **+**, and holding **+**.
3. Start iRacing in `mask`. Press the button: that mask goes, and no other. Press it again: it is back.
4. Open the headset menu and go to **Mask to move**. Choose another mask, then go down to **Turn (yaw)**, **Tilt (pitch)** and **Lean (roll)**. Each press turns it half a degree, and holding the key goes on.
5. Go to **Key for this mask** and press Enter. Press another wheel button within 15 seconds. Close the menu and try it.
6. Open the menu again. On **Key for the desktop**, press Enter and then a third button. Close the menu. That button shows your Windows desktop, and the next press hides it.
7. On **Key for this mask** choose another mask and try to give it the button from step 5. The menu refuses it and says what the button already does.
8. In the launcher, change **Wheel fitted** in the list and back. The other wheel's masks are used at once.

**Pass when:** each button does only its own job, a turned mask stays turned after you restart the launcher, and the refused button keeps its old job.

**Send:** a photo of the headset menu, and how the half-degree step feels: too small, right or too big.

## M24: how far the masks look

**What:** real things show through a mask only when they are nearer than a distance you set, so you see your hands and wheel but not the room behind them. This isn't built yet.

**Part 1: Varjo's own setting (10 min, in the headset)**

1. Set **Layer mode** to `off`, so that only Varjo's setting works.
2. In Varjo Base, open Settings > Mixed reality > Mixed reality effects > Occlusion. Write down what it was set to.
3. Choose the one for all objects in range, set the range to about 1 m, and start iRacing. Look at your hands, the wheel and the room.
4. Do the same with **People**.
5. Set it back to what you wrote down.

Varjo says that this needs Varjo Base Pro. If it asks for a licence, stop there and write that down. Don't buy anything for this test.

**Part 2** comes later: a trial of a limit for each mask, in iRacing (D3D11), Assetto Corsa EVO (D3D12), and RaceRoom with DXVK.

**Pass when:** there is no pass yet. This decides whether M22 and M24 are worth building.

**Send:** whether a licence message appeared, whether your hands were cut out cleanly, and a photo of each of the two settings.

## What to send after each test

- The milestone, the date and the commit from `VERSION.txt`.
- Pass or fail, and what you saw. One sentence is enough.
- The photos and logs named in that section. The logs are in `%LOCALAPPDATA%\SimRacingXR\logs`. Copy `SimRacingXR_Layer.log` after every game. The next start renames it to `SimRacingXR_Layer.previous.log`, and the one after that replaces it.
