# Our own body model (M22): one step at a time. Windows, with an NVIDIA graphics card and
# Python 3.12. See README.md.
#   .\body.ps1 frames  -Recordings D:\body-recordings
#   .\body.ps1 outline
#   .\body.ps1 train
param(
    [Parameter(Mandatory = $true, Position = 0)][ValidateSet('frames', 'outline', 'train')][string]$Step,
    [string]$Recordings,
    [string]$Work = "$env:LOCALAPPDATA\SimRacingXR\body-training",
    [int]$Epochs = 40,
    [int]$Batch = 16
)
$ErrorActionPreference = 'Stop'

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program stopped with code $LASTEXITCODE." }
}

if ($Step -eq 'frames' -and -not $Recordings) { throw 'Say where the recordings are: -Recordings <folder>.' }
if ($Step -ne 'frames' -and (Get-Process -Name iRacingSim64DX11, RRRE64, SimRacingXR -ErrorAction SilentlyContinue)) {
    throw 'A game or the bench is running. Close it first: this step needs the whole graphics card.'
}
New-Item -ItemType Directory -Force $Work | Out-Null
$python = Join-Path $Work 'venv\Scripts\python.exe'
if (-not (Test-Path $python)) {
    Invoke-Checked 'py' @('-3.12', '-m', 'venv', (Join-Path $Work 'venv'))
}
# Does nothing when they are there already.
Invoke-Checked $python @('-m', 'pip', 'install', '--quiet', 'torch==2.14.1', 'torchvision', '--index-url', 'https://download.pytorch.org/whl/cu130')
$env:SAM2_BUILD_CUDA = '0'  # its extra part needs a compiler and only tidies small holes
Invoke-Checked $python @('-m', 'pip', 'install', '--quiet', '-r', (Join-Path $PSScriptRoot 'requirements.txt'))

switch ($Step) {
    'frames' { Invoke-Checked $python @((Join-Path $PSScriptRoot 'frames.py'), $Recordings, $Work) }
    'outline' { Invoke-Checked $python @((Join-Path $PSScriptRoot 'outline.py'), $Work) }
    'train' {
        Invoke-Checked $python @((Join-Path $PSScriptRoot 'train.py'), $Work,
            "$env:LOCALAPPDATA\SimRacingXR\models\body.onnx", '--epochs', "$Epochs", '--batch', "$Batch")
    }
}
