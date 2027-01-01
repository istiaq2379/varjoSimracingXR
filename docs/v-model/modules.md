# Modules and reused code

[Plan index](../SimRacingXR%20V-model%20development%20plan.md)

## Module design

Twenty-five modules, grouped by subsystem; the integration layer's modules are split by owner into OpenXR integration and Varjo integration. Everything outside the integration layer is plain C++ with no headset dependency, so CI can unit-test it; only LayerDispatch, FrameHook, MaskRenderer and BenchHost touch OpenXR and Varjo. Unit tests use GoogleTest through CTest. Render tests use the WARP software D3D11 device, so they run without a GPU or headset.

| Subsystem | Module | Responsibility | Design rule | Tests |
| --- | --- | --- | --- | --- |
| Front end | ConfigEditor | Desktop app that edits every JSON file | Forms built from the JSON Schemas | UT-22 |
| Front end | HeadsetMenu | Menu inside the headset for calibration and races; the first version (M5) has masks on or off, recenter and the position of each mask | Drawn by the launcher into a shared texture; what each key does is plain C++; same forms as ConfigEditor from M18 | UT-39, IT-14, IT-18 |
| Front end | Calibration | Keyboard, pinch and gizmo editing of masks | Hit tests in rig space with steering applied; one action per key | UT-09, UT-10 |
| Front end | WheelReader | Reads the wheel through DirectInput and shares the angle with the layer | Only listens, on its own thread; the last angle stays when the wheel or the launcher goes | UT-42 |
| Detection | WheelInput | The steering axis as −1 to 1 | Raw axis normalised to −1 to 1 and clamped; device and axis from input.json | UT-07 |
| Detection | WheelCalibration | Hub centre, axis and rim radius from rim points | Plane fit, circle fit, then least-squares refinement | UT-20 |
| Detection | RigKinematics | Wheel pose from calibration and steering angle | Hub follows the rim, so the \~20° tilt carries over; angle × rotation range | UT-04, UT-05, UT-06 |
| Detection | Anchoring | Rig pose and the centre key | Stored against stage space or a spatial anchor, never local space; saved across restarts | UT-11, UT-12 |
| Detection | HandMask | Capsules from hand joints | Fallback volume when joints are invalid | UT-13 |
| Detection | GameLight | The shade over the masks from the measured colour of the game's picture | Shares of light per colour, smoothed over time, turned into one see-through layer | UT-49 |
| Detection | BodyOutline | The person's outline from the camera pictures (M22, for M17b); not connected yet | Our own model's input and answer for both eyes; an impossible answer is refused; the drawing thread takes the newest outline without waiting, and gets the boxes when it is late | UT-50 |
| Detection | PoseFilter | Smooths hand poses | One Euro filter; on or off in pipeline.json, its numbers in rig.json (`hands`) | UT-21 |
| Detection | MaskGeometry | Meshes for mask volumes | Grow masks by inflating sizes and radii, never by pushing faces out | UT-08 |
| Detection | OutlineFinder | The outline and size of one part in a picture (M7b) | Plain background, largest part, outer edge; its place in the camera pictures by search | UT-40 |
| Detection | PartDetector | The wheel and the button box in any loaded picture (M7b) | RF-DETR Nano trained on the person's own pictures, run with ONNX Runtime on the processor in the launcher only; the part's own edge inside each box; OutlineFinder alone without a model | UT-48 |
| Varjo integration | LayerDispatch | Loader negotiation and the dispatch chain; hands the hooked calls to FrameHook; enables the extensions the layer needs | Written from the OpenXR loader spec, with OpenXR-Layer-Template as a reference; calls the layer doesn't hook go straight to the next layer; if its own setup fails, it steps aside | UT-24 |
| Varjo integration | FrameHook | What the layer does in the hooked calls: off, pass-through, masking | Any error falls back to pass-through | UT-15 |
| Varjo integration | MaskRenderer | Draws the masks for the chosen route | Alpha in the game frame or a passthrough mesh, picked in pipeline.json | UT-14 |
| Varjo integration | WheelShare | Brings the steering angle from the launcher to the layer | One number written and read in one go, so there is no lock | UT-15 |
| Varjo integration | HeadsetPanel | Shows the launcher's menu on a quad layer | Never waits for the launcher; any error drops the panel, never the game's frame or the masks | UT-38, IT-18 |
| OpenXR integration | GameProfiles | Per-game enable list and route | From games.json, matched by executable name; asked once per game start, never per frame | UT-17 |
| OpenXR integration | GameQuirks | What differs per game: swapchain format and sRGB, depth submitted, view configuration, OpenComposite | From games.json, behind GameProfiles; no game-specific code anywhere else | UT-17 |
| Varjo integration | BenchHost | The bench app’s own OpenXR session | Same subsystems and config as the layer | UT-23, IT-01 |
| Diagnostics | Logger | Text log, and the run health summary at session end | spdlog, async, rotating files with a size cap; info and up in production, down to trace in development; the last lines kept in a fixed ring for the crash record; summary computed from the run's samples | UT-16 |
| Diagnostics | Sampler | Memory and frame-time samples, CSV writer | Sampling costs under 0.05 ms | UT-16 |
| Diagnostics | Profiler | CPU and GPU timing zones | Tracy zones for processor time and the masks' graphics time as a plot, built only into the profiling layer and off unless diagnostics.json turns them on (`tracy` in development mode); this PC only | IT-09, IT-16 |
| Diagnostics | Counters | Counters and timestamps that show each part runs: frames seen, calls per hooked function, masks drawn, pass-through fallbacks, errors | Fixed table of atomic counters with relaxed increments; QPC timestamps in a fixed ring; core counters always on, the rest behind one mode check; no allocation after load | UT-32 |
| Diagnostics | CrashReporter | Minidump and crash record on a crash in the layer or the bench, and the dump retention cap | DbgHelp MiniDumpWriteDump from a writer thread set up at load; chained unhandled-exception filter and a guard around each layer entry point; one dump per process; local only | UT-33 |
| Configuration | ConfigLoader | Loads and checks every JSON file | A file that breaks its schema is refused with the field named; last good config kept | UT-02, UT-18 |
| Configuration | ConfigStore | Where the config folder lives | %LOCALAPPDATA%\\SimRacingXR\\config, never the working directory | UT-03 |
| Configuration | RigConfig | Mask primitives (box, cylinder, torus) from rig.json | Saved and loaded without loss | UT-01 |
| Configuration | Pipeline | Builds the components pipeline.json lists | Names are the enums of its schema; an unknown name fails at load with a clear error | UT-19 |

## Reused algorithms and open-source code

Most of the hard parts already exist as proven algorithms or permissive open-source code, so SimRacingXR writes the glue, not the foundations. Wheel detection needs no camera vision: the rig doesn’t move, DirectInput gives the exact steering angle, and a one-time calibration fixes the geometry.

| Subsystem | Need | Reuse | License |
| --- | --- | --- | --- |
| Varjo integration | API layer skeleton: loader negotiation, call dispatch | Written from the OpenXR loader spec; [OpenXR-Layer-Template](https://github.com/mbucchia/OpenXR-Layer-Template) is a reference only | MIT (reference only) |
| OpenXR integration | Check the layer against the OpenXR spec in every game (test only, not shipped) | Core validation and api_dump API layers from [OpenXR-SDK-Source](https://github.com/KhronosGroup/OpenXR-SDK-Source) | Apache 2.0 |
| Varjo integration | Passthrough only inside the rig | Alpha in the game frame, or a passthrough mesh layer (XR\_ANDROID\_composition\_layer\_passthrough\_mesh), which [Varjo’s mixed reality docs](https://developer.varjo.com/docs/openxr/mixed-reality) name for cockpits; try both at step 3 | Varjo runtime |
| Detection | Rig anchor | Stage space or a spatial anchor (XR\_EXT\_spatial\_anchor), set by the centre key | Varjo runtime |
| Detection | Hands over the game | XR\_EXT\_hand\_tracking joints as capsules; or Varjo’s depth test in a 0 to 1 m range, which needs the game’s depth buffer | Varjo runtime |
| Detection | Wheel hub, axis and radius | Plane fit by SVD, Taubin circle fit, then Levenberg–Marquardt refinement, with Eigen | MPL 2.0 |
| Detection | Rig registration from touched points | Kabsch / Umeyama rigid fit, with Eigen | MPL 2.0 |
| Detection | Smooth, low-lag poses | One Euro filter (Casiez, Roussel and Vogel, 2012) | Published algorithm |
| Front end | Desktop editor and headset menu | Dear ImGui | MIT |
| Front end | Move and rotate masks in 3D | ImGuizmo | MIT |
| Configuration | JSON with comments | nlohmann/json | MIT |
| Configuration | Schema checks | json-schema-validator (pboettch) | MIT |
| Configuration | C++ structs from schemas | quicktype | Apache 2.0 |
| Diagnostics | Logs | spdlog | MIT |
| Diagnostics | CPU zones, and plots of measured values (profiling builds only) | [Tracy](https://github.com/wolfpld/tracy) | BSD-3 |
| Diagnostics | Crash dumps | MiniDumpWriteDump from DbgHelp, part of Windows; no new dependency | Windows SDK |
| Tests | Unit tests | GoogleTest | BSD-3 |

Camera images would need the video pass-through data stream, a [Pro feature](https://developer.varjo.com/docs/get-started/pro-features) that OpenXR doesn’t offer; the Legacy license may cover it through the native SDK. Crashpad (Apache 2.0) and Sentry Native (MIT) are deferred for crash capture: both are built around uploading to a server and add a handler process and size, and SimRacingXR keeps crash data on the PC. Licenses without a link are from memory, so confirm each before shipping.
