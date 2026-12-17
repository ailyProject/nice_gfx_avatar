param([Parameter(Mandatory=$true)][string]$Port,
      [switch]$InstallWakeModel,
      [string]$BuildRoot=(Join-Path ([IO.Path]::GetTempPath()) 'nice-gfx-avatar/BlueTalk'),
      [string]$Tool=(Join-Path $env:LOCALAPPDATA 'Arduino15/packages/esp32/tools/esptool_py/5.3.1/esptool.exe'))
$ErrorActionPreference='Stop'
$bin=Get-Item -LiteralPath "$BuildRoot/BlueTalk.bin"
if($bin.Length -gt 0x600000 -or $bin.Length -lt 0x10000){throw 'Invalid app image length'}
$temp=[IO.Path]::GetTempFileName()
try {
    & $Tool --chip esp32p4 --port $Port --baud 921600 read-flash 0x8000 4096 $temp
    if($LASTEXITCODE -ne 0){throw 'Cannot read partition table'}
    if((Get-FileHash -LiteralPath $temp).Hash -ne '619CD694D3DA9B0024D2BE35D1A120A70421306D1476B1C03E349537DABD2CEC'){
        throw 'Unexpected partition table. This installer is only for the tested P4X 16 MB layout.'
    }
    if ($InstallWakeModel) {
        # This exact range was erased on the test board. Never overwrite a
        # filesystem payload on another board, even with the same table.
        $model=Get-Item -LiteralPath "$PSScriptRoot/board/mn7-cn.bin"
        $expected='dec3196aaadcf4e6305434462f5735e1148e5ddfe1f6a0696776d666f9066d34'
        if ((Get-FileHash $model.FullName).Hash -ne $expected) {throw 'Unexpected wake model'}
        $size=[int]([Math]::Ceiling($model.Length / 4096.0)*4096)
        & $Tool --chip esp32p4 --port $Port --baud 921600 read-flash 0xc20000 $size $temp
        if($LASTEXITCODE -ne 0){throw 'Cannot verify wake model region'}
        $data=[IO.File]::ReadAllBytes($temp)
        if($data.Length -ne $size){throw 'Incomplete flash read'}
        $sha=[Security.Cryptography.SHA256]::Create()
        $actual=[BitConverter]::ToString($sha.ComputeHash($data,0,$model.Length)).Replace('-','')
        $sha.Dispose()
        if($actual -ne $expected) {
            foreach($value in $data) {if($value -ne 255){throw 'Wake model range is occupied. No flash writes made.'}}
            & $Tool --chip esp32p4 --port $Port --baud 921600 write-flash 0xc20000 $model.FullName
            if($LASTEXITCODE -ne 0){throw 'Wake model installation failed'}
        }
    }
} finally { [IO.File]::Delete($temp) }
& $Tool --chip esp32p4 --port $Port --baud 921600 write-flash 0x10000 $bin.FullName
if($LASTEXITCODE -ne 0){throw 'Image upload failed'}
