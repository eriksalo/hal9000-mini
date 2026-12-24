# Flash the mini over USB from Windows, using PlatformIO's esptool.
#
#   .\flash.ps1                 update: app + assets only (keeps WiFi settings and pairing)
#   .\flash.ps1 -Full           everything from 0x0 (erases WiFi settings; device must be set up again)
#   .\flash.ps1 -Port COM8      name the port instead of finding the board
#   .\flash.ps1 -DryRun         print the command only
#
# Images come from out\ (copy them there after build.sh):
#   hal-mini-app.bin      <- build/xiaozhi.bin            @ 0x20000
#   hal-mini-assets.bin   <- build/generated_assets.bin   @ 0x800000
#   hal-mini-<commit>.bin <- build/merged-binary.bin      @ 0x0  (-Full)
#   blank otadata                                       @ 0xd000
# If the board does not enter download mode by itself: hold BOOT, tap PWR/RESET.
param(
    [string]$Port,
    [switch]$Full,
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
$out = Join-Path $PSScriptRoot 'out'
if (-not $Port) {
    $device = Get-CimInstance Win32_PnPEntity |
        Where-Object { $_.DeviceID -match 'VID_303A' -and $_.Name -match '\((COM\d+)\)' } | Select-Object -First 1
    if ($device) { $Port = $device.Name -replace '.*\((COM\d+)\).*', '$1' }
    elseif (-not $DryRun) { throw 'No Espressif board found on USB. Plug it in, or pass -Port.' }
    else { $Port = 'COM?' }
}
if ($Full) {
    $merged = Get-ChildItem (Join-Path $out 'hal-mini-*.bin') -Exclude 'hal-mini-app.bin', 'hal-mini-assets.bin' |
        Sort-Object LastWriteTime | Select-Object -Last 1
    if (-not $merged) { throw "No merged image in $out; run build.sh and copy it here." }
    $parts = @('0x0', $merged.FullName)
} else {
    $app = Join-Path $out 'hal-mini-app.bin'
    $assets = Join-Path $out 'hal-mini-assets.bin'
    foreach ($file in $app, $assets) { if (-not (Test-Path $file)) { throw "Missing $file" } }
    # After an update over the network the board may boot from its second app slot. Blank
    # otadata sends it back to the first, where this script writes.
    $blank = Join-Path ([IO.Path]::GetTempPath()) 'hal-mini-otadata.bin'
    [IO.File]::WriteAllBytes($blank, [byte[]](,0xFF * 0x2000))
    $parts = @('0xd000', $blank, '0x20000', $app, '0x800000', $assets)
}
$python = Join-Path $env:USERPROFILE '.platformio\penv\Scripts\python.exe'
if (-not (Test-Path $python)) { throw "PlatformIO python not found at $python" }
$esptoolArgs = @('-m', 'esptool', '--chip', 'esp32s3', '--port', $Port, '--baud', '921600',
    'write_flash', '--flash_mode', 'keep', '--flash_freq', 'keep', '--flash_size', '16MB') + $parts
Write-Host "$python $($esptoolArgs -join ' ')"
if (-not $DryRun) { & $python @esptoolArgs }
