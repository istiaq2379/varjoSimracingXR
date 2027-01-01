# Installs, repairs and uninstalls SimRacingXR silently and checks what each step leaves
# (M16; SR-12, AT-10 in part). For a CI machine: it uses the current account's own registry,
# Start menu and %LOCALAPPDATA%, so it refuses to run where SimRacingXR is in use.
param([Parameter(Mandatory)] [string] $Setup)
$ErrorActionPreference = 'Stop'

$app = Join-Path $env:LOCALAPPDATA 'Programs\SimRacingXR'
$data = Join-Path $env:LOCALAPPDATA 'SimRacingXR'
$menu = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\SimRacingXR.lnk'
$manifest = Join-Path $app 'layer\SimRacingXR_Layer.json'
$layers = 'HKCU:\Software\Khronos\OpenXR\1\ApiLayers\Implicit'
$installed = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\*'

function Check([bool] $Ok, [string] $What) {
    if (-not $Ok) { throw "FAILED: $What" }
    Write-Host "ok: $What"
}
function Entry { Get-ItemProperty $installed -ErrorAction SilentlyContinue | Where-Object { $_.PSObject.Properties['DisplayName'] -and $_.DisplayName -like 'SimRacingXR*' } }
function LayerValue {
    if (-not (Test-Path $layers)) { return $null }
    (Get-Item $layers).GetValue($manifest, $null)
}
function Install { (Start-Process $Setup '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait -PassThru).ExitCode }

if ((Test-Path $app) -or (Test-Path $data) -or (Entry)) { throw 'SimRacingXR is already on this PC: run this on a clean machine.' }

foreach ($round in 'first install', 'the same version again') {
    Check ((Install) -eq 0) "$round exits with 0"
    Check (Test-Path (Join-Path $app 'SimRacingXR_Launcher.exe')) "$round puts the launcher in place"
    Check ((LayerValue) -eq 0) "$round registers the layer"
    Check (Test-Path $menu) "$round makes the Start menu entry"
    Check (@(Entry).Count -eq 1) "$round is listed once under installed apps"
}
& (Join-Path $app 'srxr.exe') list | Out-Null
Check ($LASTEXITCODE -eq 0) 'srxr list works from the installed folder'

# The person's own settings, and a game that holds the layer.
New-Item -ItemType Directory -Force (Join-Path $data 'config') | Out-Null
Set-Content (Join-Path $data 'config\rig.json') 'mine'
$uninstall = Join-Path $app 'unins000.exe'
$held = [IO.File]::Open((Join-Path $app 'layer\SimRacingXR_Layer.dll'), 'Open', 'Read', 'Read')
try {
    Check ((Install) -ne 0) 'an install while the layer is in use is refused'
    Start-Process $uninstall '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait
    Check ((Test-Path $manifest) -and (LayerValue) -eq 0) 'an uninstall while the layer is in use changes nothing'
} finally { $held.Dispose() }

Start-Process $uninstall '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait
# The uninstaller finishes from a copy of itself.
for ($i = 0; $i -lt 60 -and (Test-Path $app); ++$i) { Start-Sleep -Milliseconds 500 }
Check (-not (Test-Path $app)) 'the program folder is gone'
Check ($null -eq (LayerValue)) 'the layer is not registered any more'
Check (-not (Test-Path $menu)) 'the Start menu entry is gone'
Check (-not (Entry)) 'it is not listed under installed apps'
Check ((Get-Content (Join-Path $data 'config\rig.json')) -eq 'mine') 'the settings are kept'
Write-Host 'installer_check=PASS'
