# Flash a merged firmware image to the mini over USB, using PlatformIO's esptool.
#
#   .\flash.ps1 -Port COM7 [-Image out\hal-mini-xxxx.bin] [-DryRun]
#
# Put the board in download mode if it does not enter it by itself: hold BOOT, tap PWR/RESET.
param(
    [Parameter(Mandatory = $true)][string]$Port,
    [string]$Image,
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
if (-not $Image) {
    $latest = Get-ChildItem (Join-Path $PSScriptRoot 'out\hal-mini-*.bin') | Sort-Object LastWriteTime | Select-Object -Last 1
    if (-not $latest) { throw "No image in $PSScriptRoot\out; run build.sh first or pass -Image." }
    $Image = $latest.FullName
}
$python = Join-Path $env:USERPROFILE '.platformio\penv\Scripts\python.exe'
if (-not (Test-Path $python)) { throw "PlatformIO python not found at $python" }
$esptoolArgs = @('-m', 'esptool', '--chip', 'esp32s3', '--port', $Port, '--baud', '921600',
    'write_flash', '--flash_mode', 'keep', '--flash_freq', 'keep', '--flash_size', '16MB', '0x0', $Image)
Write-Host "$python $($esptoolArgs -join ' ')"
if (-not $DryRun) { & $python @esptoolArgs }
