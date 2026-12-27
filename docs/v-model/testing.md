# Testing

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

Each test's row (check, pass criterion, status) is in the file of the phase that needs it. Find one with `grep -rn "^| UT-06 " docs/v-model/`.

| Tests | File |
| --- | --- |
| UT-14, UT-15, UT-23, UT-24, UT-29 to UT-31, UT-36; IT-01, IT-03, IT-10 | [phase-1.md](phase-1.md) |
| UT-01 to UT-13, UT-18 to UT-21, UT-40, UT-41; IT-04 to IT-07, IT-19 | [phase-2.md](phase-2.md) |
| UT-16, UT-17 (UT-32 and UT-33 are named in step 9 but have no row yet); IT-02, IT-08, IT-09, IT-11, IT-13, IT-15, IT-16, IT-20; ST-05, ST-06, ST-09 | [phase-3.md](phase-3.md) |
| UT-22, UT-37; IT-12, IT-14, IT-17; ST-01 to ST-04, ST-07, ST-08, ST-10; AT-01 to AT-14, AT-16, AT-17 | [phase-4.md](phase-4.md) |

## Unit tests

Twenty-nine unit tests cover the modules and run in CI on every commit, with no headset. The first run, in Windows CI on a5b9dfc, covered UT-15 and UT-24: both are Blocked, since what exists passed but one part of each waits on code that isn't written yet (tests/results/unit.csv has the detail). 0 of 29 passed. UT-25 to UT-31 are held for rows proposed on other branches. Record the commit and set Status after each run.

## Integration tests

Nineteen integration tests join the subsystems one interface at a time on the real rig. IT-03 is the step 3 checkpoint that decides the route. None has run yet: 0 of 19 passed.

## System and acceptance tests

System tests measure the whole tool in a game against the system requirements; acceptance tests are you, in the car, signing off each stakeholder requirement after a race. None has run yet.

## When each level runs

- Unit tests: every commit, on a Windows CI runner.
- Integration tests: on the rig before each gate.
- System tests: at each gate, with the diagnostics CSV saved.
- Acceptance tests: at release, after a full race.
- A failed test blocks its gate. Each failure gets an issue with the test ID, commit, CSV and a short clip; a fix reruns that test and its whole level.

## Test environment

- PC gunner2379: RTX 5090, Ryzen 7 7800X3D.
- Varjo XR-4 on the Legacy license; the Varjo Base version is recorded with every run, since features added after 4.10 aren’t covered.
- Logitech G Pro wheel, Reaperware button box, Simagic P-HPR, SimHub, Crew Chief.
- Games: iRacing, Le Mans Ultimate, Assetto Corsa EVO and EA Sports WRC; then RaceRoom with DXVK, and later Assetto Corsa (through Content Manager and OpenComposite). See the table below.
- CI: GitHub Actions on the `windows-latest` runner (Visual Studio, x64). Every push builds the bench and the layer and runs the unit tests in Debug and Release (`.github/workflows/build.yml`); integration and system tests run on gunner2379.

## Games

What was found on the web on Dec 24, 2026; the RaceRoom row on Dec 27, also from its installed files. Nothing here has been tried on the rig. "To verify" means no source was found, or only players' reports.

| Game | OpenXR | Graphics API | Anti-cheat and API layers | View count |
| --- | --- | --- | --- | --- |
| iRacing | Built in | D3D11, from the executable name (iRacingSim64DX11.exe) | To verify | To verify |
| Le Mans Ultimate | Built in; `+XR` launch option; OpenXR 1.0 compatible [since 1.4.0.2](https://www.bsimracing.com/le-mans-ultimate-update-v1-4-0-2-hotfix-2-deployed/) | [D3D11](https://store.steampowered.com/app/2399420/Le_Mans_Ultimate/) (Steam requirements) | Easy Anti-Cheat, kernel level (same page); whether it accepts our layer: to verify | To verify |
| Assetto Corsa EVO | [Built in](https://store.steampowered.com/app/3058630/Assetto_Corsa_EVO) | D3D12 (Steam requirements, same page) | To verify | To verify |
| EA Sports WRC | Built in, through Unreal Engine; EA called it a [VR beta](https://www.ea.com/en/games/ea-sports-wrc/wrc-24/news/vr-faq) in April 2024 | D3D12 (EA's VR requirements, same page) | EA anti-cheat. Players [report](https://forums.ea.com/discussions/wrc-vr-beta-technical-issues-en/openxr-motion-compensation-not-working/8400080) that another OpenXR API layer stopped the game from starting, and that a version with signed binaries fixed it. Seen in search results only; to verify | To verify |
| Assetto Corsa (later) | Through OpenComposite | To verify | To verify | To verify |
| RaceRoom, with DXVK (M15) | Built in since October 2026 ([Steam page](https://store.steampowered.com/app/211500)); no OpenComposite | Renders with D3D9 (same page), or Vulkan through DXVK. The OpenXR session is probably D3D11 both ways: `XR_KHR_D3D11_enable` is the only graphics extension named in RRRE64.exe; to verify | The exe names Easy Anti-Cheat; whether it runs and accepts our layer: to verify | To verify |

## Open questions

- Screenshot (M8c): the layer sees the game's image, and the headset software adds the camera picture afterwards, so a screenshot taken in the layer probably shows a hole where the real hands are. What we found on Dec 27, 2026:
  - Varjo's Mirror API (`varjo_SetMirrorConfig` in the native SDK) gives the [final composited image](https://support.varjo.com/hc/en-us/varjo-base-features). Varjo's page and the SDK header both say it needs Varjo Base Pro.
  - Varjo Base has its own Screenshot button for the headset view. We found no hotkey or API for it.
  - Neither source says whether the camera picture is included. To check on the rig: that, whether the Mirror API works while iRacing holds the OpenXR session, and whether the Legacy license covers it (SR-06).
- Set up once (M8b, M8d): does the saved centre still fit after a PC and a headset restart, and do the games' anti-cheats accept a layer that is registered for every OpenXR game?
- Camera picture (M7b): does the Legacy license cover the [camera stream](https://developer.varjo.com/docs/native/datastream-api), which Varjo lists as Pro, and is 832 × 640 per eye sharp enough to place a mask within 10 mm?
- Does the anti-cheat in LMU and WRC let our layer load, and does the DLL have to be signed for that? Signing is planned only for step 11, so a yes brings it forward to step 8.
- How many views does each game submit on the XR-4 (two, or four with quad views), and does the mask land right in all of them?

- Do the proposed targets hold: 10 mm rim error, 2° angle, 5 mm shift, 100 MB CPU, 256 MB VRAM?
- Which Varjo Base version gets pinned for testing?
- Does hand tracking work outside OpenXR, for Plan B?
- Does iRacing submit a depth buffer, so Varjo’s depth test could stand in for hand capsules?
- Does the passthrough mesh layer work when added by an API layer inside the game’s session?
- Does GpuResourcePool, between the Varjo integration and memory management, need its own IF-xx and integration test? The interface table has none yet.
- Does BenchHost's own session with the Varjo OpenXR runtime (reference spaces, swapchains) need its own IF row? IF-01 covers only the game and the layer.
