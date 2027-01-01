# Trains the detector for the steering wheel and the button box (M7b). Windows, with an NVIDIA
# graphics card and Python 3.12. See README.md.
#   .\train.ps1 -Pictures D:\rig-pictures
param(
    [Parameter(Mandatory = $true)][string]$Pictures,
    [string]$Work = "$env:LOCALAPPDATA\SimRacingXR\training",
    [int]$Epochs = 60,
    [int]$Batch = 8
)
$ErrorActionPreference = 'Stop'

function Invoke-Checked([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program stopped with code $LASTEXITCODE." }
}

if (Get-Process -Name iRacingSim64DX11, RRRE64, SimRacingXR -ErrorAction SilentlyContinue) {
    throw 'A game or the bench is running. Close it first: training needs the whole graphics card.'
}
$python = Join-Path $Work 'venv\Scripts\python.exe'
if (-not (Test-Path $python)) {
    Invoke-Checked 'py' @('-3.12', '-m', 'venv', (Join-Path $Work 'venv'))
}
# Does nothing when they are there already.
Invoke-Checked $python @('-m', 'pip', 'install', '--quiet', 'torch==2.14.1', 'torchvision', '--index-url', 'https://download.pytorch.org/whl/cu130')
Invoke-Checked $python @('-m', 'pip', 'install', '--quiet', '-r', (Join-Path $PSScriptRoot 'requirements.txt'))

Invoke-Checked $python @((Join-Path $PSScriptRoot 'prepare.py'), $Pictures, (Join-Path $Work 'data'))
Push-Location $Work  # the start file is downloaded into the current folder
try {
    Invoke-Checked $python @((Join-Path $PSScriptRoot 'train.py'), (Join-Path $Work 'data'), $Work,
        "$env:LOCALAPPDATA\SimRacingXR\models\parts.onnx", '--epochs', "$Epochs", '--batch', "$Batch")
} finally {
    Pop-Location
}
