param(
    [ValidateSet('sysmodule','overlay','diagnostic','all')][string]$Target='all',
    [string]$GitRoot='',
    [string]$PythonDirectory=''
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
if (-not $GitRoot) {
    $gitExecutable=(Get-Command git.exe -ErrorAction Stop).Source
    $GitRoot=Split-Path (Split-Path $gitExecutable -Parent) -Parent
}
if (-not $PythonDirectory) { $PythonDirectory=Split-Path (Get-Command python.exe -ErrorAction Stop).Source -Parent }
if (-not (Test-Path -LiteralPath "$GitRoot\usr\bin\sh.exe")) { throw 'Pass -GitRoot with the Git for Windows installation directory.' }
$posixRoot='/'+$root.Substring(0,1).ToLower()+$root.Substring(2).Replace('\','/')
$env:DEVKITPRO=$posixRoot+'/.toolchain/root/opt/devkitpro'
$env:DEVKITA64=$env:DEVKITPRO+'/devkitA64'
$env:PORTLIBS_PATH=$env:DEVKITPRO+'/portlibs'
$env:PATH="$root\.toolchain\root\usr\bin;$root\.toolchain\root\opt\devkitpro\devkitA64\bin;$root\.toolchain\root\opt\devkitpro\tools\bin;$GitRoot\usr\bin;$GitRoot\cmd;$PythonDirectory;$env:SystemRoot\System32"
Set-Location $root
$targets=if($Target -eq 'all') {@('sysmodule','overlay','diagnostic')} else {@($Target)}
foreach($item in $targets) {
    & "$gitRoot\usr\bin\sh.exe" -c "make -C $item -j6"
    if($LASTEXITCODE -ne 0) { throw "Switch build failed: $item" }
}
