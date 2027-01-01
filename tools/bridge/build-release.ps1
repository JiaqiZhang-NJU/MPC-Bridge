param()
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$helper = Join-Path $PSScriptRoot 'build_provenance.py'
$sourceJson = & python $helper identity --root $repoRoot
if ($LASTEXITCODE -ne 0) { throw 'Release source validation failed.' }
$source = $sourceJson | ConvertFrom-Json
# An independent checkout prevents old objects, probes, or ignored sources from
# entering the build. Keep this directory and its logs for diagnosis.
$run = Join-Path $repoRoot ('_bin/bridge/builds/' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$checkout = Join-Path $run 'src'
New-Item -ItemType Directory -Force $run | Out-Null
& git clone --quiet --no-hardlinks --no-checkout -- $repoRoot $checkout
if ($LASTEXITCODE -ne 0) { throw 'Could not create isolated build checkout.' }
& git -C $checkout checkout --quiet --detach $source.revision
if ($LASTEXITCODE -ne 0) { throw 'Could not check out release revision.' }
foreach ($module in $source.submodules) {
    $archive = Join-Path $run 'module.zip'
    & git -C (Join-Path $repoRoot $module.path) archive --format=zip --output=$archive $module.revision
    if ($LASTEXITCODE -ne 0) { throw 'Could not export pinned submodule.' }
    Expand-Archive -LiteralPath $archive -DestinationPath (Join-Path $checkout $module.path) -Force
}
# Local toolchain configuration is an explicit input, never player settings.
Copy-Item -LiteralPath (Join-Path $repoRoot 'environments.bat') -Destination $checkout
$inputs = @('environments.bat', 'lib64/libgcc.a', 'lib64/libmingwex.a')
foreach ($inputPath in $inputs | Select-Object -Skip 1) {
    Copy-Item -LiteralPath (Join-Path $repoRoot $inputPath) -Destination (Join-Path $checkout $inputPath)
}
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.ATLMFC -property installationPath
if (-not $vs) { throw 'VS 2022 with ATL/MFC is required.' }
$batch = Join-Path $run 'build.cmd'
@('@echo off', "call `"$vs/Common7/Tools/VsDevCmd.bat`" -arch=x64 -host_arch=x64 >nul",
    'if errorlevel 1 exit /b %errorlevel%',
    'set BridgeSubtitleProbe=false',
    'set MPCBE_BRIDGE_RELEASE=true',
    "cd /d `"$checkout`"",
    'echo WindowsSDKVersion=%WindowsSDKVersion%> _bin-build-toolchain.txt',
    'echo VCToolsVersion=%VCToolsVersion%>> _bin-build-toolchain.txt',
    'call build.bat Build x64 Main Release VS2022 NoWait',
    'if errorlevel 1 exit /b %errorlevel%',
    'call build.bat Build x64 Resources Release VS2022 NoWait',
    'exit /b %errorlevel%') | Set-Content -LiteralPath $batch -Encoding ASCII
& $env:ComSpec /d /c $batch *> (Join-Path $run 'build.log')
if ($LASTEXITCODE -ne 0) { throw "Release build failed. See $run/build.log" }
$expectedHash = $source.revision.Substring(0, 12)
if (!(Select-String -LiteralPath (Join-Path $checkout 'revision.h') -SimpleMatch ('#define REV_HASH "' + $expectedHash + '"') -Quiet)) {
    throw 'Built player revision does not match the release commit.'
}
$after = & python $helper identity --root $repoRoot
if ($LASTEXITCODE -ne 0 -or $after -ne $sourceJson) { throw 'Source changed during build; no receipt issued.' }
$output = Join-Path $checkout '_bin/mpc-be_x64'
$files = @((Join-Path $output 'mpc-be64.exe'), (Join-Path $output 'mpciconlib.dll'))
$languages = @(Get-ChildItem (Join-Path $output 'Lang') -Filter '*.dll' -File | Sort-Object FullName)
if (!$languages.Count) { throw 'Missing built language resources.' }
$files += @($languages.FullName)
$receipt = @{
    schemaVersion = 1; source = $source; configuration = 'Release'; platform = 'x64'; subtitleProbe = $false
    builtAt = (Get-Date).ToUniversalTime().ToString('o')
    toolchain = @{
        # Record only toolchain fields, never the full process environment.
        versions = @(Get-Content (Join-Path $checkout '_bin-build-toolchain.txt'))
        inputs = @($inputs | ForEach-Object { @{path = $_; sha256 = (Get-FileHash (Join-Path $checkout $_) -Algorithm SHA256).Hash.ToLowerInvariant()} })
    }
    files = @($files | ForEach-Object { @{path = $_.Substring($output.Length + 1).Replace('\','/'); sha256 = (Get-FileHash $_ -Algorithm SHA256).Hash.ToLowerInvariant()} })
}
$receipt | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $output 'build-receipt.json') -Encoding UTF8
& python $helper verify --root $repoRoot --directory $output | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'Built payload validation failed.' }
Write-Output "Verified release build: $output"
Write-Output "Package with: powershell -File tools/bridge/package-preview.ps1 -BuildDirectory `"$output`" -Parser <yt-dlp.exe>"
