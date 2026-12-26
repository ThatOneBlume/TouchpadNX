$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$lock = Get-Content -LiteralPath (Join-Path $root 'dependencies.lock.json') -Raw | ConvertFrom-Json
foreach ($source in $lock.sources) {
    $destination = Join-Path $root $source.path
    if (Test-Path -LiteralPath $destination) {
        $actual = & git -C $destination rev-parse HEAD
        if ($LASTEXITCODE -ne 0 -or $actual -ne $source.commit) { throw "Existing checkout differs: $destination" }
        Write-Output "Already present: $($source.name)"
        continue
    }
    New-Item -ItemType Directory -Force -Path $destination | Out-Null
    & git -C $destination init --quiet
    if ($LASTEXITCODE -ne 0) { throw 'Git init failed' }
    & git -C $destination fetch --depth 1 $source.url $source.commit
    if ($LASTEXITCODE -ne 0) { throw "Fetch failed: $($source.name)" }
    & git -C $destination checkout --detach FETCH_HEAD
    if ($LASTEXITCODE -ne 0) { throw "Checkout failed: $($source.name)" }
}
# TouchpadNX HUD needs a few libtesla extensions that are not in the pinned upstream commit.
$libtesla = Join-Path $root '.research\libtesla'
$patch = Join-Path $root 'patches\libtesla-hud-support.patch'
if ((Test-Path -LiteralPath $libtesla) -and (Test-Path -LiteralPath $patch)) {
    & git -C $libtesla apply --check $patch 2>$null
    if ($LASTEXITCODE -eq 0) {
        & git -C $libtesla apply $patch
        if ($LASTEXITCODE -ne 0) { throw 'Failed to apply libtesla HUD patch' }
        Write-Output 'Applied: libtesla HUD patch'
    }
}
