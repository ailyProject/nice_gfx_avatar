param(
    [string]$DataRoot=$env:ARDUINO_DIRECTORIES_DATA,
    [string]$NiceRoot=(Join-Path $PSScriptRoot '../../../nice_gfx'),
    [string]$XiaozhiRoot=$env:XIAOZHI_ARDUINO_ROOT,
    [string]$JsonRoot=(Join-Path $env:USERPROFILE 'Documents/Arduino/libraries/ArduinoJson'),
    [string]$BuildRoot=(Join-Path ([IO.Path]::GetTempPath()) 'nice-gfx-avatar/BlueTalk'),
    [string]$Cli='arduino-cli'
)
$ErrorActionPreference='Stop'
$avatar=(Resolve-Path -LiteralPath "$PSScriptRoot/../..").Path
if(!$DataRoot) {
    $DataRoot=@("$env:LOCALAPPDATA/Arduino15","E:/temp/p4-ab-sdk4") |
        Where-Object {Test-Path "$_/packages/esp32/hardware/esp32/4.0.0/platform.txt"} |
        Select-Object -First 1
    if(!$DataRoot){throw 'Pass -DataRoot pointing to the Arduino-ESP32 4.0.0 data directory.'}
}
if(!$XiaozhiRoot) {
    $XiaozhiRoot=@("$avatar/../../xiaozhi/xiaozhi-arduino","$avatar/../xiaozhi-arduino","$avatar/../Xiaozhi") |
        Where-Object {Test-Path "$_/src/Xiaozhi.h"} | Select-Object -First 1
    if(!$XiaozhiRoot){throw 'Pass -XiaozhiRoot pointing to xiaozhi-arduino 2.7.1 with the P4 extras.'}
}
if($Cli -eq 'arduino-cli' -and !(Get-Command $Cli -ErrorAction SilentlyContinue)){
    $Cli=Join-Path $env:ProgramFiles 'Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe'
}
$XiaozhiRoot=(Resolve-Path -LiteralPath $XiaozhiRoot).Path
$NiceRoot=(Resolve-Path -LiteralPath $NiceRoot).Path
$JsonRoot=(Resolve-Path -LiteralPath $JsonRoot).Path
$DataRoot=(Resolve-Path -LiteralPath $DataRoot).Path
$BuildRoot=[IO.Path]::GetFullPath($BuildRoot)
$audio="$XiaozhiRoot/extras/arduino-libraries"
if(!(Test-Path "$audio/EspressifOpus/src/esp32p4/libesp_audio_codec.a") -or
   !(Test-Path "$audio/EspressifEs8311/src/EspressifEs8311.h") -or
   !(Select-String -LiteralPath "$XiaozhiRoot/src/xiaozhi/audio/I2sOpusAudioPort.h" -Pattern 'processingStacksInPsram' -Quiet)){
    throw 'Xiaozhi 2.7.1 with P4 audio support and both extras is required.'
}
$sdk="$DataRoot/packages/esp32/tools/esp32p4-libs/4.0.0"
$hosted="$PSScriptRoot/board/libespressif__esp_hosted.a"
if((Get-FileHash "$sdk/lib/libespressif__esp_hosted.a").Hash -ne '816D250CC053FE2CDCF8A674A26303E8B82ED544B7FC39E7B3D5247F6AE29531'){throw 'Require the matching Arduino-ESP32 4.0.0 P4 SDK'}
if((Get-FileHash $hosted).Hash -ne 'C67E12E96DDA73883923C7AD10A53622BF3E18F686FD6DA2CE465C33F5718BB4'){throw 'C5 transport checksum mismatch'}
# Keep this board-specific link override local to the sketch.
New-Item -ItemType Directory -Force -Path "$BuildRoot/user","$BuildRoot/cache" | Out-Null
$libs=(Get-Content "$sdk/flags/ld_libs" -Raw).Replace('-lespressif__esp_hosted','"'+$hosted.Replace('\','/')+'"')
if(!$libs.Contains('libespressif__esp_hosted.a')){throw 'Missing Hosted link option'}
[IO.File]::WriteAllText("$BuildRoot/p4x.rsp",$libs)
$fqbn='esp32:esp32:esp32p4:ChipVariant=postv3,PSRAM=enabled,FlashSize=16M,FlashMode=dio,PartitionScheme=custom,CDCOnBoot=default'
$oldData=$env:ARDUINO_DIRECTORIES_DATA
$oldUser=$env:ARDUINO_DIRECTORIES_USER
$oldCache=$env:ARDUINO_BUILD_CACHE_PATH
try {
    $env:ARDUINO_DIRECTORIES_DATA=$DataRoot
    $env:ARDUINO_DIRECTORIES_USER="$BuildRoot/user"
    $env:ARDUINO_BUILD_CACHE_PATH="$BuildRoot/cache"
    & $Cli compile --fqbn $fqbn --build-path "$BuildRoot/build" --jobs 10 `
        --library "$NiceRoot" --library "$avatar" --library "$JsonRoot" --library "$XiaozhiRoot" `
        --library "$audio/EspressifEs8311" --library "$audio/EspressifOpus" `
        --library "$PSScriptRoot/extras/ArduinoWebsockets" `
        --build-property "compiler.c.elf.libs=`"@$BuildRoot/p4x.rsp`"" "$PSScriptRoot"
    if($LASTEXITCODE -ne 0){throw "Compile failed ($LASTEXITCODE)"}
} finally {
    $env:ARDUINO_DIRECTORIES_DATA=$oldData
    $env:ARDUINO_DIRECTORIES_USER=$oldUser
    $env:ARDUINO_BUILD_CACHE_PATH=$oldCache
}
$bin=Get-Item "$BuildRoot/build/BlueTalk.ino.bin"
if($bin.Length -gt 0x600000){throw 'Image exceeds app0'}
Copy-Item -LiteralPath $bin.FullName -Destination "$BuildRoot/BlueTalk.bin"
Write-Host "BlueTalk image: $BuildRoot/BlueTalk.bin ($($bin.Length) bytes)"
