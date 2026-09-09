$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
$agent = 'pacman/7.0.0 (Windows x86_64) libalpm/15.0.0'
$lock = Get-Content -LiteralPath (Join-Path $root 'dependencies.lock.json') -Raw | ConvertFrom-Json
New-Item -ItemType Directory -Force -Path '.toolchain/packages','.toolchain/root' | Out-Null
foreach ($package in $lock.windows_packages) {
    $name = $package.name
    $filename = $package.filename
    $expected = $package.sha256
    $dest = '.toolchain/packages/'+$filename
    if (-not ((Test-Path $dest) -and (Get-FileHash $dest -Algorithm SHA256).Hash.ToLower() -eq $expected)) {
        Write-Output "Downloading $name"
        & curl.exe -sSL --fail --retry 2 --connect-timeout 15 --max-time 300 -A $agent $package.url -o $dest
        if ($LASTEXITCODE -ne 0) { throw "Download failed: $name" }
    }
    if ((Get-FileHash $dest -Algorithm SHA256).Hash.ToLower() -ne $expected) { throw "Checksum mismatch: $name" }
    & tar.exe -xf $dest -C .toolchain/root
    if ($LASTEXITCODE -ne 0) { throw "Extraction failed: $name" }
    Write-Output "Verified $filename"
}
