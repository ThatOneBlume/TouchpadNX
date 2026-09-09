$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$vs = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207'
$sdk = 'C:\Program Files (x86)\Windows Kits\10'
$ver = '10.0.26100.0'
$env:INCLUDE = "$vs\include;$sdk\Include\$ver\ucrt;$sdk\Include\$ver\shared;$sdk\Include\$ver\um"
$env:LIB = "$vs\lib\x64;$sdk\Lib\$ver\ucrt\x64;$sdk\Lib\$ver\um\x64"
Set-Location -LiteralPath $root
New-Item -ItemType Directory -Force -Path build | Out-Null
& "$vs\bin\Hostx64\x64\cl.exe" /nologo /std:c++20 /W4 /WX /EHsc /Icommon common/core.cpp tests/core_tests.cpp /Febuild/core_tests.exe /Fobuild/
if ($LASTEXITCODE -ne 0) { throw 'Core test build failed' }
& ./build/core_tests.exe
if ($LASTEXITCODE -ne 0) { throw 'Core tests failed' }
& "$vs\bin\Hostx64\x64\cl.exe" /nologo /std:c++20 /W4 /WX /EHsc /Icommon tests/ring_tests.cpp /Febuild/ring_tests.exe /Fobuild/
if ($LASTEXITCODE -ne 0) { throw 'Ring test build failed' }
& ./build/ring_tests.exe
if ($LASTEXITCODE -ne 0) { throw 'Ring tests failed' }
