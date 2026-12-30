# Build from a clean, explicit source set. Never package a running or stale EXE.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
Push-Location $PSScriptRoot
$stage = $null
try {
    $source = @(
        'LICENSE','README.md','README.ru.md','CHANGELOG.md','build.cmd','package.ps1','.gitattributes',
        'docs/BUILD.md','docs/CLI.md','docs/LINUX.md','docs/LOGGING.md','docs/settings-en.png','docs/settings-ru.png','docs/cpu-ru.png',
        'vendor/PawnIO/NOTICE.md','vendor/PawnIO/COPYING',
        'vendor/PawnIO/IntelMSR.bin','vendor/PawnIO/IntelMSR.p','vendor/PawnIO/AMDFamily17.bin','vendor/PawnIO/AMDFamily17.p',
        'src/clock.h','src/clock.ico','src/clock.rc','src/clock.manifest','src/version.h',
        'src/conflicts.h','src/conflicts.cpp','src/conflict_ui.h','src/publisher.h','src/publisher.cpp',
        'src/cli.cpp','src/cli.h','src/cli_windows.cpp','src/cpu.cpp','src/cpu.h','src/device.cpp','src/device.h',
        'src/diagnostics.cpp','src/diagnostics.h','src/gpu_selection.h','src/helper.cpp','src/helper.h',
        'src/lang.h','src/main.cpp','src/preferences.h','src/ui.cpp','src/ui.h','src/worker.cpp','src/worker.h',
        'linux/70-deepclock.rules','linux/Makefile','linux/app.cpp','linux/app.h','linux/hardware.cpp',
        'linux/hardware.h','linux/main.cpp','linux/panel.cpp','linux/panel.h','linux/ui.cpp',
        'tests/cli_test.cpp','tests/cpu_test.cpp','tests/gpu_test.cpp','tests/log_test.cpp','tests/worker_test.cpp','tests/conflict_test.cpp',
        'tests/probe.cpp','tests/test.cpp','tests/tray.ps1','tests/tray_preferences.h','tests/linux_sensors.cpp'
    )
    $build = New-Item -ItemType Directory -Force -Path 'build'
    $stage = New-Item -ItemType Directory -Path (Join-Path $build.FullName ('package-' + [guid]::NewGuid().ToString('N')))
    foreach ($item in $source) {
        $path = Join-Path $stage.FullName $item
        $null = New-Item -ItemType Directory -Path (Split-Path $path) -Force
        Copy-Item -LiteralPath $item -Destination $path
    }
    $folder = New-Item -ItemType Directory -Force -Path 'release'
    Push-Location $stage.FullName
    try {
        $expected = @{
            'AMDFamily17.bin' = 'DAE74615761B78BDF064DFB3E136252DDCC6FC727D88F14738D0E5800D427A91'
            'IntelMSR.bin' = '30A5A302283DE1E080DFEE99E686ECA91D7E53E911095CB91A320FB961F1CE12'
        }
        foreach ($module in $expected.Keys) {
            if ((Get-FileHash -LiteralPath (Join-Path 'vendor\PawnIO' $module)).Hash -ne $expected[$module]) {
                throw "Module checksum mismatch: $module"
            }
        }
        $version = [regex]::Match((Get-Content -Raw src/version.h),'(?m)^#define DEEPCLOCK_VERSION "([0-9A-Za-z.-]+)"').Groups[1].Value
        if (!$version) { throw 'Missing version' }
        & .\build.cmd
        if ($LASTEXITCODE) { throw 'Build failed' }
        & .\build.cmd test
        if ($LASTEXITCODE) { throw 'Tests failed' }
        $executables = @('DeepClock.exe','DeepClockCLI.exe')
        foreach ($name in $executables) {
            $info = (Get-Item -LiteralPath $name).VersionInfo
            if ($info.ProductVersion -ne $version -or $info.OriginalFilename -ne $name -or
                $info.IsPreRelease -ne ($version -match '-')) { throw "Invalid version info for $name" }
        }
        $response = & .\DeepClockCLI.exe --version --json
        if ($LASTEXITCODE -or ($response | ConvertFrom-Json).version -ne $version) { throw 'CLI version mismatch' }
        $archive = "DeepClock-$version-win-x64.zip"
        $files = ($executables + $source) | Sort-Object -CaseSensitive
        $zip = [IO.Compression.ZipFile]::Open((Join-Path $stage.FullName $archive),'Create')
        try {
            foreach ($item in $files) {
                $entry = $zip.CreateEntry($item,[IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = [DateTimeOffset]::new(2026,1,1,0,0,0,[TimeSpan]::Zero)
                $fileStream = [IO.File]::OpenRead((Join-Path $stage.FullName $item))
                try {
                    $output = $entry.Open()
                    try { $fileStream.CopyTo($output) } finally { $output.Dispose() }
                } finally { $fileStream.Dispose() }
            }
        } finally { $zip.Dispose() }
        $zip = [IO.Compression.ZipFile]::OpenRead((Join-Path $stage.FullName $archive))
        try {
            if ($zip.Entries.Count -ne $files.Count) { throw 'Wrong file count' }
            foreach ($item in $files) {
                $contents = $zip.GetEntry($item).Open()
                try {
                    if ((Get-FileHash -InputStream $contents).Hash -ne (Get-FileHash -LiteralPath $item).Hash) {
                        throw "Archive checksum mismatch: $item"
                    }
                } finally { $contents.Dispose() }
            }
        } finally { $zip.Dispose() }
        $artifacts = $executables + @($archive)
        foreach ($file in $artifacts) { Copy-Item -LiteralPath $file -Destination $folder.FullName -Force }
    } finally { Pop-Location }

    $linux = "DeepClock-$version-linux-x86_64.tar.gz"
    if (Test-Path -LiteralPath (Join-Path $folder.FullName $linux)) { $artifacts += $linux }
    $hashes = foreach ($file in $artifacts) {
        (Get-FileHash -LiteralPath (Join-Path $folder.FullName $file)).Hash.ToLowerInvariant() + '  ' + $file
    }
    [IO.File]::WriteAllText((Join-Path $folder.FullName 'SHA256SUMS.txt'),($hashes -join "`n") + "`n",[Text.Encoding]::ASCII)
    $hashes
} finally {
    Pop-Location
    if ($stage) {
        $resolved = (Resolve-Path -LiteralPath $stage.FullName).ProviderPath
        if ((Split-Path $resolved) -eq $build.FullName -and (Split-Path -Leaf $resolved) -match '^package-[a-f0-9]{32}$') {
            Remove-Item -LiteralPath $resolved -Recurse -Force
        }
    }
}
