function Get-BridgeRelease {
    $root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
    $config = Get-Content (Join-Path $root 'bridge/release.json') -Raw | ConvertFrom-Json
    if ($config.schemaVersion -ne 1) { throw 'Unknown release configuration schema.' }
    foreach ($entry in @($config.published, $config.candidate)) {
        if ($entry.version -notmatch '^\d+\.\d+\.\d+-[A-Za-z0-9.]+$' -or $entry.fileVersion -notmatch '^\d+\.\d+\.\d+\.\d+$') { throw 'Invalid release configuration.' }
    }
    return $config
}
function Get-BridgeFileVersion([string]$Version) {
    $config = Get-BridgeRelease
    foreach ($entry in @($config.published, $config.candidate)) {
        if ($Version -eq $entry.version) { return $entry.fileVersion }
    }
    throw 'Specify -FileVersion explicitly for a custom build version.'
}
