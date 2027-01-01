# Phase 4: Advanced tracking and release

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

**Step 10: Button box, footwell and front end**

- [x] Button box detection over HID, with its mask lit on a press: a mask's `button` in rig.json; the launcher looks at the button through DirectInput and the layer shows that mask as the real world only while it is held (M17, IF-05, UT-15, UT-35, UT-37). Not run on the rig
- [x] Legs and pedals mask geometry: two boxes in the built-in rig, off until **Show legs and pedals** in the launcher (M17, UT-43). They don't follow the legs, since the XR-4 doesn't track them. Not run on the rig
- [x] ConfigEditor forms from the schemas, and the M5 HeadsetMenu grown to the same forms: **All settings** in the launcher and four lines in the headset menu, for all seven files (M18, UT-22). In the headset, texts and settings that aren't in the file yet can't be changed. Not run on the rig
- [x] Export and import of a wheel or button box, and undo of the last rim measurement (M18, UT-20, UT-43, UT-46). Not run on the rig
- [x] Desktop and headset save paths (M18); changes take effect as the Configuration table in [architecture.md](architecture.md) says
- [x] Tests: UT-22 and UT-46, on the Mac with a stand-in for GoogleTest
- [ ] Run IT-12 and IT-14

**Milestone M17b: body detection (on hold; doesn't block G4)**

Your arms, body and legs cut out along their real outline, instead of through fixed boxes (UR-18, SR-22). Planned only: nothing runs until the person says so. A trial outside git, on the PC on Dec 24, 2026, timed two existing person-outline models on test pictures; nothing was trained. The small one (PPHumanSeg), at half precision with both eyes in one call, took about 0.5 ms of GPU time per frame (0.45 to 0.86), with no game running. Not known yet: how well it outlines the driver, its cost beside iRacing, and the cost of drawing the mask.

- [ ] With the person's OK: a 30-second recording from the headset cameras, kept on the PC. It shows whether the pictures arrive (832 × 640 per eye), whether the Legacy license covers them (SR-06), and how good the outline is
- [ ] Decide from that recording whether to go on, and set the GPU budget: the target of about 0.9 ms with drawing is above SR-07's
- [ ] Check the licenses of the chosen model's code and weights, for shipping
- [ ] Decide where the camera stream and the model run, so that the game never waits for an outline
- [ ] Outline to mask in MaskRenderer, with a switch, and the boxes when no outline comes
- [ ] Tests: UT-47
- [ ] Run IT-22, then AT-18

**Milestone M21: masks in the game's light (doesn't block G4)**

What shows through the masks gets darker and a little tinted with the light in the game's picture (UR-19, SR-23). Off until `light` is added to the rig in rig.json.

- [x] Measure: the mean colour of a few hundred pixels of the game's picture, a few frames later, without ever waiting for the graphics card (UT-49)
- [x] Shade: one see-through layer over the camera's share of each pixel, the same in both eyes, in D3D11 and D3D12 (UT-49). The image is then submitted as premultiplied
- [x] Settings in rig.json, taken over while the game runs (UT-01, IF-06)
- [ ] Run IT-24, then AT-19. The built-in brightness limits are guesses until then

What it can't do: a layer over the camera picture only takes light away. Nothing gets brighter than the cameras show it, and the tint is exact only for a middle grey, since bright and dark parts get the same colour added.

Optional later part, not built: Varjo's own [video post-process shader](https://developer.varjo.com/docs/native/video-post-processing) runs on the camera picture itself, so it could really multiply each colour. It is experimental, needs Varjo's native SDK (OpenXR doesn't offer it) and a second session beside the game's. Newer headsets need Varjo Base Pro for it ([pro features](https://developer.varjo.com/docs/get-started/pro-features)).

- [ ] With the person's OK, after IT-24: a small trial on the rig. Does a second native session run beside iRacing, does this headset's licence cover it, and what does it cost?

**Milestone M22: our own body model (for M17b; doesn't block G4)**

A model trained on the person's own view from the rig, in place of the ready-made one in M17b (SR-24). Skeleton only: nothing is recorded or trained until the person is there and says so. How to do each step: [tools/body-model](../../tools/body-model/README.md).

- [x] Tools: unpack a recording, mark the person in a few pictures, outlines for the rest with SAM 2, split by recording, train, check, export (UT-50). Unpacking, marks and split are tested; the steps that need the graphics card haven't run
- [x] BodyOutline in `src/detection`: the model's input and answer, and the hand-over to the drawing thread (UT-50). Nothing calls it yet
- [x] Varjo Base's own People mode can't replace this: it came in 4.16 and needs Pro, and this headset's Legacy license covers the features up to 4.10 ([licenses](https://support.varjo.com/hc/en-us/varjo-base-pro-for-xr-4)). The camera pictures this milestone needs were [in 4.10 already](https://developer.varjo.com/docs/v4.10.0/get-started/pro-features), so Legacy should cover them; the first recording shows it
- [ ] Fit the recorder from the December trial to the tools' format. It is on the PC only
- [ ] With the person there and their OK: twelve recordings of 30 seconds
- [ ] Check the licences of SAM 2 and of the start file, then train
- [ ] Run IT-25: the check's result, and the GPU time beside iRacing
- [ ] Then M17b: run the model, and the outline in MaskRenderer

**Milestone M23: keys for every mask, and moving masks comfortably (doesn't block G4)**

Builds on the key mapping of M8c and the desktop panel of M12b (UR-15, SR-14, SR-19).

- [x] A key or button for each mask and for the desktop view, set beside the mask in the launcher (**Add**, then press it) and from the headset menu (**Key for this mask**, **Key for the desktop**). One that has another job already is refused by name (UT-37, UT-39)
- [x] Moving and turning on all six axes: three turn lines in the headset menu, 0.5 degrees a press (`headsetMenu.turnStepDegrees`), and six rows with - and + in the launcher's Masks panel (UT-39)
- [x] Changing the wheel profile from a list: **Wheel fitted** in the launcher's Masks panel, there since M8b. No key needed
- [ ] On the rig: M23 in the test guide

**Milestone M24: how far the masks look (doesn't block G4)**

Real things show through a mask only when they are nearer than a set distance, such as 1 m: hands and wheel, and not the room behind (UR-20, SR-25). Checked in the documentation on 1 January 2027; not built.

What is known:

- Varjo's [depth test](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrCompositionLayerDepthTestVARJO.html) compares the game's depth with the headset's [estimate for the camera picture](https://developer.varjo.com/docs/openxr/mixed-reality), within a range in metres. It needs a depth picture on the game's layer; without one it does nothing.
- The idea to try: our layer adds its own depth picture, with the set distance inside the masks and "in front of everything" outside. Then it doesn't matter whether the game sends depth. Varjo's documentation doesn't say whether such a depth is allowed.
- The risk: Varjo also uses the depth picture to [correct the image for head movement](https://developer.varjo.com/docs/native/occlusion-mesh-and-layer-extensions). A made-up depth could make the game's picture swim.
- The license should allow it: the depth test and the depth estimate were [in 4.10 already](https://developer.varjo.com/docs/v4.10.0/openxr/mixed-reality), and neither is on Varjo's list of [Pro features](https://developer.varjo.com/docs/get-started/pro-features). The bench trial confirms it (SR-06).
- Varjo Base 4.16 and later have a range slider and a People mode of their own, with Varjo Base Pro ([Using occlusion](https://support.varjo.com/hc/en-us/using-occlusion)). The rig's Legacy license ends at 4.10, so the plan doesn't count on them. Without depth from the game, real things always show in front. Dark and shiny things are hard for the sensor.

| Games | What it takes |
| --- | --- |
| D3D11: iRacing, Le Mans Ultimate | A D3D11 depth picture from the headset's runtime, drawn with the masks |
| D3D12: Assetto Corsa EVO, EA Sports WRC | The same through the D3D11 on D3D12 bridge, or drawn in D3D12. Whether the bridge can use the runtime's depth pictures is to be checked |
| DXVK: RaceRoom | Not known. If DXVK makes the game use Vulkan, the masks don't work there either; IT-11 finds out |

- [ ] On the rig: does Varjo Base show the Occlusion settings at all? Most likely not
- [ ] On the rig: log which depth formats the runtime offers, and whether each game sends depth (D3D11, D3D12, DXVK)
- [ ] A trial in the bench, then in iRacing: our own depth picture. Look for swimming, and measure the GPU time
- [ ] Decide from those whether to build it, then a distance per mask in rig.json, the launcher and the headset menu
- [ ] Run IT-26, then AT-20

**Step 11: Release and acceptance**

- [ ] Run the remaining system tests, then the acceptance tests after full races
- [x] Checklists for the whole of G4, with each requirement beside its test: [G4-release.md](../../tests/integration/G4-release.md) (M19)
- [ ] Check every stakeholder requirement against its traceability row, when the tests have run
- [ ] Produce the CPU, GPU, memory and frame-timing report
- [x] List the licenses, and ship them with the installer: [THIRD-PARTY.md](../../THIRD-PARTY.md) (M19)
- [ ] Confirm the reuse rights for the Varjo example in the bench, a license of our own, and signing
- [ ] Archive the commit, Varjo Base version, CSV and evidence clips for every gate, and the PDBs for every release

**G4 gate**

- [ ] ST-01 to ST-10 and AT-01 to AT-13 pass
- [ ] Every release blocker and open issue is resolved
- [ ] The performance report is within budget, or a budget change is approved

## Tests for this phase

### Unit tests

| ID | Module | Check | Pass when | Status |
| --- | --- | --- | --- | --- |
| UT-22 | ConfigEditor | Build forms from every schema | Every schema field gets a control; a wrong value is named and not saved | Pass on the Mac (M18) |
| UT-46 | DeviceFile | Export a wheel or button box and read it back; restore it | The same device and measurement; nothing else changes; another file is refused with the reason | Pass on the Mac (M18) |
| UT-47 | Body outline (M17b) | Outline a person in test pictures, then run a picture without one, a late picture and a model that fails | Outline within the limit set after the recording; no person: no outline; late or failed: the boxes are used and nothing waits | Not written (on hold) |
| UT-49 | GameLight, MaskRenderer, FrameHook | Dark, bright, coloured and impossible pictures; a change of light over time; every picture format; the layer with the light on, off, switched and not available; the drawing on WARP with D3D11 and D3D12 | Shade within the limits set and smooth; the same in both eyes; off or nothing measured: no shade; the game's picture outside the masks is unchanged; no memory allocated per frame | Pass on the Mac; the Windows check passed on 651d821, with the drawing tests in it (M21) |
| UT-37, UT-39 | ButtonMapping, HeadsetMenu (M23) | Learn a key and a button; set, refuse and remove them for a mask, all masks and the desktop; turn a mask, past a whole turn and after a restart; the chosen mask goes away meanwhile | The right action gets the input and no other changes; a turned mask is the same after a restart; nothing is set for a mask that took the other's place | Pass on the Mac |
| UT-50 | BodyOutline and its training tools (M22) | Made-up pictures and answers: none, impossible and far too much; a late, stopped and restarted model; unpack a made-up recording; wrong marks; the split; the same numbers in the tools and the app | Outline with a soft edge; refused answers never replace a good one; late or stopped: the boxes; no recording in both halves; only a good model is used | Pass on the Mac |
| UT-33 | CrashReporter | Real faults in our work, below it and unhandled; the record, the names, how many are kept; the layer after a fault | One record and dump; our fault becomes an exception and every later call passes through; a fault below us is left alone; the oldest crashes go | Portable part: pass on the Mac (M19). Windows part: see the Windows check |

### Integration tests

| ID | Interface | Setup | Pass when | Status |
| --- | --- | --- | --- | --- |
| IT-12 | IF-05 | Press each button on the button box | Its mask lights up | Not run |
| IT-14 | IF-08 | Change a mask size in the desktop editor, then in the headset menu | JSON saved; change visible in the game | Not run |
| IT-22 | SR-22 | In iRacing with body detection on: hold and turn the wheel, reach for the button box, look at your legs; then cover the cameras (M17b, on hold) | Outline follows you; GPU cost within the budget set for M17b; with the cameras covered the boxes come back and the game runs on | Not run |
| IT-24 | SR-23 | In iRacing with the light on: drive in daylight, at dusk and at night, and through a tunnel or under a bridge; then switch it off (M21, test guide) | The rig gets darker and lighter with the game, smoothly and alike in both eyes; the game's picture looks as without it; GPU time within SR-07's budget | Not run |
| IT-25 | SR-24 | Record, mark, train and check the body model on the PC (M22) | The check's two limits are met; the GPU time beside iRacing is within SR-22's target | Not run |
| IT-26 | SR-25 | In iRacing with a limit of 1 m: hold the wheel, reach out, have something stand 2 m away; then a D3D12 game, and RaceRoom with DXVK (M24, planned) | Near things show and far ones don't; the game's picture doesn't swim; GPU time within SR-07's budget | Not run |

### System tests

| ID | Proves | Scenario | Pass when | Status |
| --- | --- | --- | --- | --- |
| ST-01 | SR-01, SR-05 | 30-min iRacing race with wheel, hand and button box masks | Passthrough only inside masks for the whole race | Not run |
| ST-02 | SR-02 | Touch marked points on the rim and compare with the mask edge | Error ≤ 10 mm | Not run |
| ST-03 | SR-03 | Slow and fast lock-to-lock sweeps | Angle error ≤ 2°, no visible lag | Not run |
| ST-04 | SR-04 | Lean, turn your head, recentre, take the headset off and on | Mask shift ≤ 5 mm | Not run |
| ST-07 | SR-11 | Cover the cameras, stop hand tracking mid-race | Game image never black or frozen | Not run |
| ST-08 | SR-06 | Full session with every feature in use | No Varjo Base license notification | Not run |
| ST-10 | SR-16 | Test build of the layer with a fault trigger: fault inside a hook in iRacing, then crash the bench, then repeat past the dump cap | One dump and record per crash; each dump symbolises against the release PDBs to the faulting function; after the hook fault the game keeps running with its frame passed through; the game's own crash handling is unchanged; dumps stay at the cap; nothing sent over the network | Not run |

### Acceptance tests

| ID | You confirm after a race | Status |
| --- | --- | --- |
| AT-01 | Hands visible on the wheel all race | Not run |
| AT-02 | Wheel rim visible and turning with you | Not run |
| AT-03 | One press of the centre key holds for the whole session | Not run |
| AT-04 | No license notification in normal use | Not run |
| AT-05 | iRacing feels as smooth as without the tool | Not run |
| AT-06 | Works in iRacing, LMU and ACE | Not run |
| AT-07 | One bench calibration serves every game | Not run |
| AT-08 | Button box visible when you look at it | Not run |
| AT-09 | SimHub and Crew Chief run as usual, no extra steps | Not run |
| AT-10 | Installer and per-game switch work | Not run |
| AT-11 | Legs and pedals visible in the footwell | Not run |
| AT-12 | Works in AC and RaceRoom | Not run |
| AT-13 | A change in a JSON file took effect without a rebuild | Not run |
| AT-15 | Pressing the menu key while driving opened SimRacingXR's menu in the headset, a change made there took effect, and the key closed it again | Not run |
| AT-18 | My arms, body and legs showed along their real outline in a race, without stutter (M17b, on hold) | Not run |
| AT-19 | The wheel and my hands looked as if they were in the game's light, by day and at night (M21) | Not run |
| AT-20 | My hands and wheel showed through the masks and the room behind them didn't (M24, planned) | Not run |
