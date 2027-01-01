# Requirements and traceability

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

## Stakeholder requirements

Fifteen requirements, written from the driver’s seat, define what done means. Each one has an acceptance test with the same number (UR-03 is accepted by AT-03).

| ID | Requirement | Priority |
| --- | --- | --- |
| UR-01 | See my real hands on the wheel inside the game | Must |
| UR-02 | See the real wheel rim turning with my steering | Must |
| UR-03 | Set the centre once with one key; the masks then stay fixed to the rig when I move my head or recentre | Must |
| UR-04 | Run on my XR-4 without a Varjo Base Pro license | Must |
| UR-05 | Keep iRacing at 90 FPS with best image quality | Must |
| UR-06 | Work in iRacing first, then Le Mans Ultimate and Assetto Corsa EVO | Must |
| UR-07 | Calibrate once on the bench and reuse it in every game | Should |
| UR-08 | See the button box when I look at it | Should |
| UR-09 | Run alongside SimHub and Crew Chief with no extra steps before a race | Should |
| UR-10 | Install once and switch it on or off per game | Should |
| UR-11 | See my legs and pedals in the footwell | Should |
| UR-12 | Work in Assetto Corsa and RaceRoom | Should |
| UR-13 | Change settings, and which parts run, in JSON files without rebuilding | Must |
| UR-15 | Open SimRacingXR's own menu in the headset with one key while I drive | Must |
| UR-18 | See my arms, body and legs along their real outline, wherever they are | Should (M17b, on hold) |
| UR-19 | See what shows through the masks in the game's light: darker in a tunnel, tinted at dusk | Should |
| UR-20 | Choose how far away real things still show through the masks | Should (M24, planned) |

## System requirements

Eighteen system requirements turn the driver’s wishes into things that can be measured; the system tests check each one. The numbers in Target are proposals to confirm after the first measurements.

| ID | Requirement | Target | From | Verified by |
| --- | --- | --- | --- | --- |
| SR-01 | Submit the game frame with alpha blend and source alpha; alpha 0 inside every mask volume | Passthrough shows only inside masks | UR-01, UR-02, UR-08, UR-11 | IT-03, ST-01 |
| SR-02 | Draw the wheel mask at the real rim position | Edge error ≤ 10 mm at the rim | UR-02 | ST-02 |
| SR-03 | Rotate the wheel mask by the DirectInput steering angle × rotation range | Angle error ≤ 2°, lag ≤ 1 frame (11.1 ms at 90 Hz) | UR-02 | IT-04, ST-03 |
| SR-04 | Store the rig pose against stage space or a spatial anchor, with no marker on the rig; set it with one centre key and keep it across restarts | Shift ≤ 5 mm after recentre, head motion, or headset off and on | UR-03 | IT-05, ST-04 |
| SR-05 | Build hand masks from XR\_EXT\_hand\_tracking joints, with a wheel volume when tracking drops | Hands visible on the wheel at all times | UR-01 | IT-06, ST-01 |
| SR-06 | Use only features free on the XR-4 or covered by the Legacy license | No Varjo Base license notification | UR-04 | ST-08 |
| SR-07 | Keep the layer’s cost per frame small | CPU ≤ 0.3 ms, GPU ≤ 0.5 ms, 90 FPS held | UR-05 | ST-05 |
| SR-08 | Keep the layer’s memory small and flat | CPU ≤ 100 MB and VRAM ≤ 256 MB added; growth ≤ 2 MB per hour | UR-05 | ST-06 |
| SR-09 | Load as an OpenXR API layer in iRacing, LMU and ACE; in AC and RaceRoom through OpenComposite | Mask works in each game | UR-06, UR-12 | IT-02, IT-11, IT-15, ST-09 |
| SR-10 | Read and write calibration.json in one fixed config folder, shared by bench and layer | Same mask placement in both | UR-07 | IT-07 |
| SR-11 | Pass the game frame through unchanged when disabled or on any error, and log the cause | Never a black or frozen frame | UR-05, UR-09 | ST-07 |
| SR-12 | Enable per game by executable name; install with one installer | No manual file copying | UR-10 | IT-02, AT-10 |
| SR-13 | Run beside SimHub and Crew Chief | No conflicts over a full race | UR-09 | IT-08 |
| SR-14 | Keep every tunable value and the component wiring in JSON files, each checked against a JSON Schema; nothing tunable hard-coded | A value or a component changes without a rebuild; a bad file is refused with the field named | UR-13 | UT-18, UT-19, IT-13 |
| SR-15 | Offer development diagnostics, switched on in diagnostics.json and off in the shipped defaults: counters (frames seen by xrEndFrame, calls per hooked OpenXR function, masks drawn, pass-through fallbacks, errors), a QPC timestamp per frame and event, trace-level log, Tracy zones and the diagnostics CSV | Off: no measurable cost; on at the default rate: ≤ 0.05 ms CPU per frame and the SR-07 budget still held | UR-05, UR-13 | UT-32, IT-16, ST-05 |
| SR-16 | Ship production crash diagnostics, always on: a minidump and a crash record on any crash in the layer or the bench, a size-capped info log and the run health summary; kept on the PC only | Every crash leaves one dump and one record that symbolise against the release PDBs; nothing sent over the network; at most the configured number of dumps kept; diagnostics never crash the game themselves | UR-05, UR-09 | UT-33, IT-16, ST-10 |
| SR-19 | Show SimRacingXR's menu as a panel in the headset, opened and closed with one key (Shift+Down by default, set in launcher.json) while the game is in front; no interface or keyboard code runs in the game | Masks on or off, recenter and the position of each mask, one at a time or all together, work from the menu; the SR-07 budget still held; if the launcher stops, the panel goes and the game carries on | UR-15 | UT-38, UT-39, IT-18 |
| SR-22 | Find the person in the headset's camera picture with an existing person-outline model and cut the game frame along that outline; switched off in the shipped defaults, with the fixed mask volumes as the fallback; camera pictures never leave the PC and are saved only in a recording the person agreed to | Outline and drawing together about 0.9 ms GPU per frame for both eyes, a target to confirm by measurement; it is above SR-07's mask budget, so that is decided before building; the game never waits for an outline | UR-18 | UT-47, IT-22 |
| SR-23 | Shade what shows through the masks by the brightness and colour of the game's own picture, with OpenXR's normal blending and no extra Varjo licence; limits in rig.json; switched off in the shipped defaults | The shade follows the game's light within the time set (0.4 s built in) without flicker; the same in both eyes; hands and wheel always stay visible; the SR-07 budget still held; nothing measured: no shade | UR-19 | UT-49, IT-24 |
| SR-24 | Train a person-outline model of our own, for SR-22, from camera recordings the person made and agreed to; recordings, marks, training and the model stay on the PC; a model is used only after it passed a check on recordings it wasn't trained on | Outlines overlap the marked ones by at least 90 %, and at most 1 % of a picture without the person is taken for them (first limits, to confirm); with the drawing within SR-22's GPU target of about 0.9 ms | UR-18 | UT-50, IT-25 |
| SR-25 | Let the real world show through a mask only where it is nearer than a distance set in rig.json, with Varjo's depth test; off in the shipped defaults | To be set after the trial on the rig; the game's picture must not move differently from before; no depth available: the mask works as without the limit | UR-20 | IT-26 |

## Traceability

Every stakeholder requirement traces through a system requirement to the tests that prove it. Unit tests trace to modules (see Module design), not to these rows.

| Stakeholder | System | Integration | System test | Acceptance |
| --- | --- | --- | --- | --- |
| UR-01 Hands | SR-01, SR-05 | IT-03, IT-06 | ST-01 | AT-01 |
| UR-02 Wheel | SR-01, SR-02, SR-03 | IT-04 | ST-02, ST-03 | AT-02 |
| UR-03 Centre key | SR-04 | IT-05 | ST-04 | AT-03 |
| UR-04 No Pro license | SR-06 | IT-10 | ST-08 | AT-04 |
| UR-05 90 FPS | SR-07, SR-08, SR-11, SR-15, SR-16 | IT-09, IT-16 | ST-05, ST-06, ST-07, ST-10 | AT-05 |
| UR-06 iRacing, LMU, ACE | SR-09 | IT-02, IT-15 | ST-09 | AT-06 |
| UR-07 Calibrate once | SR-10 | IT-07 |  | AT-07 |
| UR-08 Button box | SR-01 | IT-12 | ST-01 | AT-08 |
| UR-09 SimHub, Crew Chief | SR-11, SR-13, SR-16 | IT-08, IT-16 | ST-07, ST-10 | AT-09 |
| UR-10 Install, per game | SR-12 | IT-02 |  | AT-10 |
| UR-11 Footwell | SR-01 |  | ST-01 | AT-11 |
| UR-12 AC, RaceRoom | SR-09 | IT-11 | ST-09 | AT-12 |
| UR-13 JSON config | SR-14, SR-15 | IT-13, IT-14, IT-16 |  | AT-13 |
| UR-15 Headset menu | SR-19 | IT-18 | ST-05 | AT-15 |
| UR-18 Body outline (M17b, M22) | SR-22, SR-24, SR-07 | IT-22, IT-25 | ST-05 | AT-18 |
| UR-19 Masks in the game's light (M21) | SR-23, SR-07 | IT-24 | ST-05 | AT-19 |
| UR-20 Distance limit (M24) | SR-25, SR-07 | IT-26 | ST-05 | AT-20 |
