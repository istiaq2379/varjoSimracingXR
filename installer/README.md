# Installer (installer/)

Owner: openxr-integration-dev. Registers the SimRacingXR API layer, and installs and uninstalls the program (SR-12, IF-10).

## setup/: the installer (M16)

`SimRacingXR.iss` is an [Inno Setup](https://jrsoftware.org/isinfo.php) script. GitHub's Build run makes `SimRacingXR-Setup.exe` from the rig bundle, tries it with `.github/scripts/check-installer.ps1` (install, install again, refuse while the layer is in use, uninstall, nothing left but the settings) and uploads it as `simracingxr-setup`.

- It installs for the current Windows account, without admin rights, into `%LOCALAPPDATA%\Programs\SimRacingXR`, with a Start menu entry.
- `srxr register` and `srxr unregister` do the OpenXR registration. Registering removes the entry of any other copy, such as the test build's.
- The licences of what others wrote go along, as `THIRD-PARTY.txt` and `licenses\`. The symbols to read a crash dump with stay out of it; the same run keeps them as `simracingxr-symbols`.
- Settings and logs in `%LOCALAPPDATA%\SimRacingXR` are never touched. The uninstaller says where they are.
- It refuses to start while a game uses the layer or the launcher runs.

Open: it isn't signed, so Windows warns about an unknown publisher (phase 4, step 10). Inno Setup's licence allows this use; its authors ask commercial users to buy one. The installed layer still loads only in games started through the launcher or `srxr`, as in the test build.

## dev/: development registration (plan build step 3)

PowerShell scripts, Windows PowerShell 5.1 or later, no admin rights. They are the fallback when the launcher isn't used, and do what `src/openxr/LayerRegistration` does. In the release bundle they sit in `scripts\`, beside `bench\` and `layer\`, and find both by default.

| Script | What it does |
| --- | --- |
| `Register-Layer.ps1` | Registers `layer\SimRacingXR_Layer.json` as an implicit layer for the current user (HKCU) and removes any other registered copy. `-Status` only shows the state, `-Unregister` removes it (`-All`: every copy). `-Manifest` points at another manifest, such as a build output |
| `Start-BenchWithLayer.ps1` | Starts `bench\SimRacingXR.exe` with the layer's enable variable set in the bench's environment only (`-NoLayer`: off), in `%LOCALAPPDATA%\SimRacingXR\bench`, and writes its console to `%LOCALAPPDATA%\SimRacingXR\logs\bench-console.log`. `-LoaderDebug info` makes the loader log the layers it loads. Other arguments go to the bench |
| `LayerRegistration.ps1` | Shared functions, dot-sourced by the two above |

The layer name and its enable and disable variables come from the manifest; the scripts never repeat them. The enable variable is set per process only: never user-wide, which would load the layer into every OpenXR app.

```
powershell -ExecutionPolicy Bypass -File scripts\Register-Layer.ps1
powershell -ExecutionPolicy Bypass -File scripts\Start-BenchWithLayer.ps1 -LoaderDebug info
powershell -ExecutionPolicy Bypass -File scripts\Start-BenchWithLayer.ps1 -NoLayer
powershell -ExecutionPolicy Bypass -File scripts\Register-Layer.ps1 -Unregister
```

From a source tree, pass the build outputs: `-Manifest build\varjo\Release\SimRacingXR_Layer.json` and `-Bench build\bench\Release\SimRacingXR.exe`.

Nothing here touches a game's files.
