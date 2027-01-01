$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
Push-Location -LiteralPath $root
try {
    New-Item -ItemType Directory -Force _bin/bridge | Out-Null
    & ./tools/bridge/build-cache-tests.cmd
    if ($LASTEXITCODE -ne 0) { throw 'Failed to build the cache and MP4 probes.' }
    foreach ($test in 'mp4_index_fixtures.py', 'cache_integration.py') {
        & python (Join-Path 'tests/bridge' $test)
        if ($LASTEXITCODE -ne 0) { throw "$test failed with exit code $LASTEXITCODE." }
    }
} finally {
    Pop-Location
}
