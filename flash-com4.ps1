param(
    [string]$Fqbn = 'esp32:esp32:esp32s3',
    [string]$Port = 'COM4',
    [switch]$SkipMonitor
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$arduinoCli = (Get-Command arduino-cli.exe -ErrorAction Stop).Source
$sketchPath = Join-Path $projectRoot 'main'

Push-Location $projectRoot
try {
    & $arduinoCli compile --fqbn $Fqbn $sketchPath
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    & $arduinoCli upload -p $Port --fqbn $Fqbn $sketchPath
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if (-not $SkipMonitor) {
        & $arduinoCli monitor -p $Port -c baudrate=115200
    }
} finally {
    Pop-Location
}
