param([string]$Compiler = 'g++')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$testOutput = Join-Path $repoRoot '_bin/bridge'
New-Item -ItemType Directory -Path $testOutput -Force | Out-Null
& python (Join-Path $PSScriptRoot 'release_versions.py')
if ($LASTEXITCODE -ne 0) { throw 'Release version consistency check failed.' }
& python (Join-Path $repoRoot 'tests/bridge/test_release_versions.py')
if ($LASTEXITCODE -ne 0) { throw 'Release version regression tests failed.' }
& python (Join-Path $repoRoot 'tests/bridge/test_ci_runner.py')
if ($LASTEXITCODE -ne 0) { throw 'CI runner failure propagation tests failed.' }
& python (Join-Path $repoRoot 'tests/bridge/test_build_provenance.py')
if ($LASTEXITCODE -ne 0) { throw 'Release build provenance tests failed.' }
& python (Join-Path $PSScriptRoot 'generate_profiles.py') --check
if ($LASTEXITCODE -ne 0) { throw 'Embedded preset validation failed.' }
& $Compiler -std=c++17 -Wall -Wextra -Werror -Wno-error=class-memaccess -pedantic `
    -I (Join-Path $repoRoot 'src') `
    (Join-Path $repoRoot 'src/apps/mplayerc/bridge/ShortcutProfile.cpp') `
    (Join-Path $repoRoot 'src/apps/mplayerc/bridge/OnlineUrl.cpp') `
    (Join-Path $repoRoot 'tests/bridge/shortcut_profile_tests.cpp') `
    -static-libgcc -static-libstdc++ -o (Join-Path $testOutput 'shortcut-profile-tests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Shortcut profile compilation failed.' }
& (Join-Path $testOutput 'shortcut-profile-tests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Shortcut profile tests failed.' }
& $Compiler -std=c++17 -Wall -Wextra -Werror -pedantic -I (Join-Path $repoRoot 'src') `
    (Join-Path $repoRoot 'tests/bridge/cache_model_tests.cpp') `
    -static-libgcc -static-libstdc++ -o (Join-Path $testOutput 'cache-model-tests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Cache model compilation failed.' }
& (Join-Path $testOutput 'cache-model-tests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Cache/quality model tests failed.' }
& $Compiler -std=c++17 -Wall -Wextra -Werror -pedantic -I (Join-Path $repoRoot 'src') `
    (Join-Path $repoRoot 'tests/bridge/dual_subtitle_tests.cpp') `
    -static-libgcc -static-libstdc++ -o (Join-Path $testOutput 'dual-subtitle-tests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Dual subtitle model compilation failed.' }
& (Join-Path $testOutput 'dual-subtitle-tests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Dual subtitle model tests failed.' }
& $Compiler -std=c++17 -Wall -Wextra -Werror -Wno-error=class-memaccess -pedantic -I (Join-Path $repoRoot 'src') `
    (Join-Path $repoRoot 'src/apps/mplayerc/bridge/SubtitleTranslation.cpp') `
    (Join-Path $repoRoot 'tests/bridge/subtitle_translation_tests.cpp') `
    -static-libgcc -static-libstdc++ -o (Join-Path $testOutput 'subtitle-translation-tests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Subtitle translation compilation failed.' }
& (Join-Path $testOutput 'subtitle-translation-tests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Subtitle translation protocol tests failed.' }

# The playback store exercises Win32 file locks, recovery and process ownership.
if ([Environment]::OSVersion.Platform -ne [PlatformID]::Win32NT) {
    Write-Output 'SKIP: playback memory is exercised by the Windows core job.'
    return
}
& $Compiler -std=c++17 -Wall -Wextra -Werror -Wno-error=class-memaccess -pedantic -I (Join-Path $repoRoot 'src') `
    (Join-Path $repoRoot 'src/apps/mplayerc/bridge/PlaybackMemory.cpp') `
    (Join-Path $repoRoot 'tests/bridge/playback_memory_tests.cpp') `
    -static-libgcc -static-libstdc++ -o (Join-Path $testOutput 'playback-memory-tests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Playback memory compilation failed.' }
& (Join-Path $testOutput 'playback-memory-tests.exe')
if ($LASTEXITCODE -ne 0) { throw 'Playback memory tests failed.' }
