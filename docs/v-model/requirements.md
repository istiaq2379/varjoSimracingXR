# Requirements and traceability

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

## Stakeholder requirements

Sixteen requirements, written from the driver’s seat, define what done means. Each one has an acceptance test with the same number (UR-03 is accepted by AT-03).

| ID | Requirement | Priority |
| --- | --- | --- |
| UR-01 | See my real hands on the wheel inside the game | Must |
| UR-02 | See the real wheel rim turning with my steering | Must |
| UR-03 | Set the centre once with one key; the masks then stay fixed to the rig when I move my head or recentre | Must |
| UR-04 | Run on my XR-4 without a Varjo Base Pro license | Must |
| UR-05 | Keep iRacing at 90 FPS with best image quality | Must |
| UR-06 | Work in iRacing first, then Le Mans Ultimate (LMU), Assetto Corsa EVO (ACE) and EA Sports WRC (WRC) | Must |
| UR-07 | Calibrate once on the bench and reuse it in every game | Should |
| UR-08 | See the button box when I look at it | Should |
| UR-09 | Run alongside SimHub and Crew Chief with no extra steps before a race | Should |
| UR-10 | Install once and switch it on or off per game | Should |
| UR-11 | See my legs and pedals in the footwell | Should |
| UR-12 | Work in RaceRoom with DXVK, and in Assetto Corsa (AC) | RaceRoom: Should (M15); AC: Later |
| UR-13 | Change settings, and which parts run, in JSON files without rebuilding | Must |
| UR-14 | Choose which key, wheel button or button box button triggers each SimRacingXR action, such as recenter, masks on or off, and taking a screenshot | Later (M8c) |
| UR-16 | Load a picture of my wheel or button box and have its mask placed by itself | Should (M7b) |
| UR-17 | Set up my rig, wheel and button box once; after that I start the game as usual, the saved setup loads and everything works | Must (M8b, M8d) |

## System requirements

Twenty system requirements turn the driver’s wishes into things that can be measured; the system tests check each one. The numbers in Target are proposals to confirm after the first measurements.

| ID | Requirement | Target | From | Verified by |
| --- | --- | --- | --- | --- |
| SR-01 | Submit the game frame with alpha blend and source alpha; alpha 0 inside every mask volume | Passthrough shows only inside masks | UR-01, UR-02, UR-08, UR-11 | IT-03, ST-01 |
| SR-02 | Draw the wheel mask at the real rim position | Edge error ≤ 10 mm at the rim | UR-02 | ST-02 |
| SR-03 | Rotate the wheel mask by the DirectInput steering angle × rotation range | Angle error ≤ 2°, lag ≤ 1 frame (11.1 ms at 90 Hz) | UR-02 | IT-04, ST-03 |
| SR-04 | Store the rig pose against a Varjo marker, spatial anchor or stage space; set it with one centre key | Shift ≤ 5 mm after recentre, head motion, or headset off and on | UR-03 | IT-05, ST-04 |
| SR-05 | Build hand masks from XR\_EXT\_hand\_tracking joints, with a wheel volume when tracking drops | Hands visible on the wheel at all times | UR-01 | IT-06, ST-01 |
| SR-06 | Use only features free on the XR-4 or covered by the Legacy license | No Varjo Base license notification | UR-04 | ST-08 |
| SR-07 | Keep the layer’s cost per frame small | CPU ≤ 0.3 ms, GPU ≤ 0.5 ms, 90 FPS held | UR-05 | ST-05 |
| SR-08 | Keep the layer’s memory small and flat | CPU ≤ 100 MB and VRAM ≤ 256 MB added; growth ≤ 2 MB per hour | UR-05 | ST-06 |
| SR-09 | Load as an OpenXR API layer in iRacing, LMU, ACE and WRC, with each game's anti-cheat running and never worked around; then in RaceRoom, with and without DXVK, and later in AC through OpenComposite | Mask works in each game | UR-06, UR-12 | IT-02, IT-11, IT-15, ST-09 |
| SR-10 | Read and write calibration.json in one fixed config folder, shared by bench and layer | Same mask placement in both | UR-07 | IT-07 |
| SR-11 | Pass the game frame through unchanged when disabled or on any error, and log the cause | Never a black or frozen frame | UR-05, UR-09 | ST-07 |
| SR-12 | Enable per game by executable name; install with one installer | No manual file copying | UR-10 | IT-02, AT-10 |
| SR-13 | Run beside SimHub and Crew Chief | No conflicts over a full race | UR-09 | IT-08 |
| SR-14 | Keep every tunable value and the component wiring in JSON files, each checked against a JSON Schema; nothing tunable hard-coded | A value or a component changes without a rebuild; a bad file is refused with the field named | UR-13 | UT-18, UT-19, IT-13 |
| SR-15 | Offer development diagnostics, switched on in diagnostics.json and off in the shipped defaults: counters (frames seen by xrEndFrame, calls per hooked OpenXR function, masks drawn, pass-through fallbacks, errors), a QPC timestamp per frame and event, trace-level log, Tracy zones and the diagnostics CSV | Off: no measurable cost; on at the default rate: ≤ 0.05 ms CPU per frame and the SR-07 budget still held | UR-05, UR-13 | UT-32, IT-16, ST-05 |
| SR-16 | Ship production crash diagnostics, always on: a minidump and a crash record on any crash in the layer or the bench, a size-capped info log and the run health summary; kept on the PC only | Every crash leaves one dump and one record that symbolise against the release PDBs; nothing sent over the network; at most the configured number of dumps kept; diagnostics never crash the game themselves | UR-05, UR-09 | UT-33, IT-16, ST-10 |
| SR-17 | Draw the masks in the graphics API the game's OpenXR session uses: D3D11, D3D12, and Vulkan once a game in the plan needs it. One renderer class per API behind one interface, chosen by the graphics binding the game passes to xrCreateSession, never by what the game renders with internally | Same mask in each API; an API the layer can't draw in gets pass-through (SR-11) | UR-06, UR-12 | UT-14, ST-09 |
| SR-18 | Map keyboard keys, wheel buttons and button box buttons to named SimRacingXR actions, stored in input.json; listen outside the game process and never block the input from reaching the game | Any mapped input triggers its action, taking a screenshot included, while a game has focus; one input never triggers two actions; a changed mapping works on save, without a rebuild | UR-14 | UT-37, IT-17 |
| SR-20 | Take the outline from the loaded picture, find that wheel or button box in the headset's camera picture during setup, and save the result as a static mask; lining up by hand stays as the fallback | Mask edge within 10 mm of the real part, or the app says it can't place it; no camera picture read and no detection run while racing | UR-16 | UT-40, IT-19 |
| SR-21 | Keep everything the setup phase produces (rig, wheel and button box masks, their position and rotation, the rig centre, the calibration, the mask switches and the layer's mode) in the config folder, and load all of it at every game start. For a game switched on in games.json the layer loads however the game is started | After one setup, and after a PC restart: masks on the real parts within SR-02 and SR-04 with no key pressed, no window opened and no question asked. If a saved part is missing, refused or can't be trusted, the rest still loads and one message names the part to set up again | UR-17 | UT-41, IT-20 |

## Traceability

Every stakeholder requirement traces through a system requirement to the tests that prove it. Unit tests trace to modules (see Module design), not to these rows.

| Stakeholder | System | Integration | System test | Acceptance |
| --- | --- | --- | --- | --- |
| UR-01 Hands | SR-01, SR-05 | IT-03, IT-06 | ST-01 | AT-01 |
| UR-02 Wheel | SR-01, SR-02, SR-03 | IT-04 | ST-02, ST-03 | AT-02 |
| UR-03 Centre key | SR-04 | IT-05 | ST-04 | AT-03 |
| UR-04 No Pro license | SR-06 | IT-10 | ST-08 | AT-04 |
| UR-05 90 FPS | SR-07, SR-08, SR-11, SR-15, SR-16 | IT-09, IT-16 | ST-05, ST-06, ST-07, ST-10 | AT-05 |
| UR-06 iRacing, LMU, ACE, WRC | SR-09, SR-17 | IT-02, IT-15 | ST-09 | AT-06 |
| UR-07 Calibrate once | SR-10 | IT-07 |  | AT-07 |
| UR-08 Button box | SR-01 | IT-12 | ST-01 | AT-08 |
| UR-09 SimHub, Crew Chief | SR-11, SR-13, SR-16 | IT-08, IT-16 | ST-07, ST-10 | AT-09 |
| UR-10 Install, per game | SR-12 | IT-02 |  | AT-10 |
| UR-11 Footwell | SR-01 |  | ST-01 | AT-11 |
| UR-12 AC, RaceRoom (later) | SR-09, SR-17 | IT-11 | ST-09 | AT-12 |
| UR-13 JSON config | SR-14, SR-15 | IT-13, IT-14, IT-16 |  | AT-13 |
| UR-14 Button mapping (M8c) | SR-18 | IT-17 |  | AT-14 |
| UR-16 Mask from a picture (M7b) | SR-20 | IT-19 |  | AT-16 |
| UR-17 Set up once (M8b, M8d) | SR-21, SR-04, SR-10, SR-12 | IT-20 |  | AT-17 |
