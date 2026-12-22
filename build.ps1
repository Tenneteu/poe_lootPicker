param([string]$Sdk)
$ErrorActionPreference='Stop'
$revision='f7c4e21a0ea602aba08c5a88e21d1115d59b911d'
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) {throw 'MSVC x64 is required'}
$dev=Join-Path $vs 'Common7\Tools\VsDevCmd.bat'
$dir=New-Item -ItemType Directory -Path (Join-Path $env:TEMP ('poe_lootPicker-'+[guid]::NewGuid()))
if (!$Sdk) {
    Invoke-WebRequest "https://codeload.github.com/POEFixer/ExamplePlugin/zip/$revision" -OutFile "$dir\sdk.zip"
    if ((Get-FileHash "$dir\sdk.zip").Hash -ne 'D350F8155BE8E2BC4A00901D686BEE32A0FD15B9E6FFD273CF1AEAFBB7A81144') {throw 'SDK archive hash changed'}
    Expand-Archive "$dir\sdk.zip" "$dir\sdk-source"
    $Sdk="$dir\sdk-source\ExamplePlugin-$revision\POEFixer"
}
$Sdk=(Resolve-Path $Sdk).Path
Push-Location $dir
try {
    Copy-Item "$PSScriptRoot\*.cpp" .
    Copy-Item "$PSScriptRoot\Picker.h" .
    Copy-Item "$PSScriptRoot\src","$PSScriptRoot\lib" . -Recurse
    $flags="/nologo /std:c++20 /EHsc /O2 /MD /utf-8 /DNOMINMAX /DPLUGIN_EXPORTS /D_CRT_SECURE_NO_WARNINGS /DNDEBUG /I""$Sdk"" /I""$Sdk\imgui"""
    $imgui=(@('imgui','imgui_widgets','imgui_draw','imgui_tables') | ForEach-Object {"""$Sdk\imgui\$_.cpp"""}) -join ' '
    New-Item -ItemType Directory -Path 'Plugins\poe_lootPicker' | Out-Null
    & $env:ComSpec /d /c "call ""$dev"" -no_logo -arch=x64 -host_arch=x64 && cl $flags /MP /LD poe_lootPicker.cpp $imgui /link /Brepro && cl $flags Test.cpp imgui*.obj /link /Brepro && copy poe_lootPicker.dll Plugins\poe_lootPicker\ && Test.exe && dumpbin /exports poe_lootPicker.dll"
    if ($LASTEXITCODE) {throw 'Build or tests failed'}
    New-Item -ItemType Directory -Force "$PSScriptRoot\Plugins\poe_lootPicker" | Out-Null
    Copy-Item poe_lootPicker.dll "$PSScriptRoot\Plugins\poe_lootPicker" -Force
    Compress-Archive -LiteralPath Plugins -DestinationPath "$PSScriptRoot\poe_lootPicker.zip" -Force
    Copy-Item Test.exe "$PSScriptRoot\PickerTest.exe" -Force
} finally {Pop-Location}
