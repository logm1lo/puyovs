# Stages the Windows release from a finished build: PuyoVS.exe, puyovs-server.exe and the game
# data (cmake --install), Qt's DLLs and plugins (windeployqt), the MSVC runtime DLLs next to the
# executables (app-local, so no admin install of the redistributable is needed), and the
# OpenSSL DLLs from .github/ci/build-openssl.ps1. Then a smoke test, the hardening check, a zip
# and the per-user installer (Inno Setup 6 is required), and the list of shipped components for
# the SBOM (components-windows.json).
#
# -Phase All (default) does everything. A signed release runs -Phase Stage, has the two
# executables in the stage folder signed, then runs -Phase Package -RequireSigned to build the
# zip and installer from the signed files (see .github/workflows/release.yml and
# docs/code-signing.md).
#
# Run in the MSVC x64 environment with Qt's bin folder on PATH and OPENSSL_ROOT set (as the
# Windows jobs do).

param(
    [Parameter(Mandatory)] [string] $Build,
    [Parameter(Mandatory)] [string] $Stage,
    [Parameter(Mandatory)] [string] $Out,
    [ValidateSet('All', 'Stage', 'Package')] [string] $Phase = 'All',
    [switch] $RequireSigned,
    # The exact certificate subject the executables must be signed with (with -RequireSigned).
    [string] $SignerSubject
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Invoke-Native([string] $Exe, [string[]] $Arguments) {
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Exe failed with exit code $LASTEXITCODE" }
}

$src = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$version = (Select-String -Path (Join-Path $src 'CMakeLists.txt') -Pattern '^project\(puyovs VERSION ([0-9.]+)\)').Matches[0].Groups[1].Value
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$exeNames = @('PuyoVS.exe', 'puyovs-server.exe')

# Starts puyovs-server from $Dir with PATH narrowed to that folder (restored afterwards, so pwsh,
# dumpbin and ISCC are found again below), checks it prints an invite, and returns its output.
function Invoke-ServerSmoke([string] $Dir, [int] $Port, [bool] $DebugPlugins) {
    $data = Join-Path $Out "smoke-data-$Port"
    $stdout = Join-Path $Out "smoke-out-$Port.txt"
    $stderr = Join-Path $Out "smoke-err-$Port.txt"
    $oldPath = $env:PATH
    $oldDebug = $env:QT_DEBUG_PLUGINS
    $oldConsole = $env:QT_ASSUME_STDERR_HAS_CONSOLE
    $server = $null
    try {
        $env:PATH = "$Dir;$env:SystemRoot\System32;$env:SystemRoot"
        $env:QT_DEBUG_PLUGINS = if ($DebugPlugins) { '1' } else { $null }
        # Qt on Windows writes messages to stderr only with a console; CI steps have none.
        $env:QT_ASSUME_STDERR_HAS_CONSOLE = '1'
        $server = Start-Process -FilePath (Join-Path $Dir 'puyovs-server.exe') -PassThru -NoNewWindow `
            -RedirectStandardOutput $stdout -RedirectStandardError $stderr `
            -ArgumentList @('--no-password', '--listen', '127.0.0.1', '--port', "$Port", '--data-dir', $data)
        Start-Sleep -Seconds 5
    } finally {
        if ($server) { Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue }
        $env:PATH = $oldPath
        $env:QT_DEBUG_PLUGINS = $oldDebug
        $env:QT_ASSUME_STDERR_HAS_CONSOLE = $oldConsole
    }
    $lines = @(Get-Content $stdout, $stderr)
    if (-not (Select-String -Path $stdout -Pattern "^Invite .*pvs://127\.0\.0\.1:$Port#[0-9a-f]{64}$" -Quiet)) {
        $lines | Write-Host
        throw "puyovs-server did not start from $Dir"
    }
    Remove-Item -Recurse -Force $data, $stdout, $stderr
    return $lines
}

# Product version from a file's version resource, for the SBOM.
function Get-ProductVersion([string] $Path) {
    $info = (Get-Item $Path).VersionInfo
    $v = if ($info.ProductVersion) { $info.ProductVersion } else { $info.FileVersion }
    if (-not $v) { throw "no version resource in $Path" }
    return $v.Trim()
}

if ($Phase -in 'All', 'Stage') {
    if (Test-Path $Stage) { Remove-Item -Recurse -Force $Stage }
    New-Item -ItemType Directory -Force -Path $Stage | Out-Null

    Invoke-Native 'cmake' @('--install', $Build, '--prefix', $Stage)
    $exes = $exeNames | ForEach-Object { Join-Path $Stage $_ }
    foreach ($exe in $exes) { if (-not (Test-Path $exe)) { throw "missing after install: $exe" } }

    # Qt. No translations (the game has its own), no software OpenGL or D3D compiler (the game
    # draws with the system's OpenGL driver), and no compiler runtime installer (the DLLs go in
    # below). --force-openssl: Qt 6.12's windeployqt skips the OpenSSL TLS backend otherwise. It
    # copies no OpenSSL DLLs itself; ours (the 3.5.10 build) are copied below.
    Invoke-Native 'windeployqt' (@('--release', '--no-translations', '--no-system-d3d-compiler',
        '--no-opengl-sw', '--no-compiler-runtime', '--force-openssl', '--dir', $Stage) + $exes)
    if (-not (Test-Path (Join-Path $Stage 'tls\qopensslbackend.dll'))) {
        throw "Qt's OpenSSL TLS plugin was not deployed; rooms would not work"
    }

    # MSVC runtime, app-local (Microsoft's documented alternative to the redistributable).
    $crt = Get-ChildItem -Directory (Join-Path $env:VCToolsRedistDir 'x64') -Filter 'Microsoft.VC*.CRT' | Select-Object -First 1
    if (-not $crt) { throw "no MSVC runtime under $env:VCToolsRedistDir" }
    Copy-Item (Join-Path $crt.FullName '*.dll') $Stage
    Write-Host "ok  MSVC runtime from $($crt.FullName)"

    # OpenSSL: the DLLs built with admin-only compiled-in paths (build-openssl.ps1).
    foreach ($dll in 'libcrypto-3-x64.dll', 'libssl-3-x64.dll') {
        Copy-Item (Join-Path $env:OPENSSL_ROOT "bin\$dll") $Stage
    }

    # qt.conf with explicit paths. Without it, Qt 6 (qlibraryinfo.cpp, getRelocatablePrefix) takes
    # the folder above the exe as its prefix whenever <exe>\..\lib\Qt6Core.lib exists, and
    # searches <exe>\..\plugins before the app's own folder. With the zip unpacked to C:\PuyoVS,
    # any local user could create C:\lib and C:\plugins\tls and have a DLL loaded into
    # puyovs-server. A qt.conf with [Paths] makes Qt use only the paths it lists plus the app
    # folder.
    Set-Content -NoNewline -Encoding ascii -Path (Join-Path $Stage 'qt.conf') -Value "[Paths]`r`nPrefix = .`r`n"

    # Smoke test from the staged folder only: Qt, libcrypto (key generation) and the TLS backend
    # load, and the room server starts on loopback and prints an invite.
    Invoke-ServerSmoke $Stage 24998 $false | Write-Host

    # Relocated-prefix check: a copy of the stage under a folder holding lib\Qt6Core.lib and an
    # empty plugins\tls. Without qt.conf Qt must search that plugins folder (shows the check
    # works); with qt.conf it must not.
    $reloc = Join-Path $Out 'reloc-check'
    $relocApp = Join-Path $reloc 'app'
    if (Test-Path $reloc) { Remove-Item -Recurse -Force $reloc }
    New-Item -ItemType Directory -Path $reloc | Out-Null
    Copy-Item -Recurse $Stage $relocApp
    New-Item -ItemType Directory -Force -Path (Join-Path $reloc 'lib'), (Join-Path $reloc 'plugins\tls') | Out-Null
    New-Item -ItemType File -Path (Join-Path $reloc 'lib\Qt6Core.lib') | Out-Null
    $decoy = 'reloc-check/plugins'
    Remove-Item (Join-Path $relocApp 'qt.conf')
    if (-not ((Invoke-ServerSmoke $relocApp 24996 $true) -match [regex]::Escape($decoy))) {
        throw "without qt.conf Qt did not search $decoy; the relocated-prefix check no longer detects the problem"
    }
    Write-Host "ok  without qt.conf Qt searches the folder above the exe (expected)"
    Copy-Item (Join-Path $Stage 'qt.conf') $relocApp
    $withConf = Invoke-ServerSmoke $relocApp 24997 $true
    if ($withConf -match [regex]::Escape($decoy)) {
        $withConf | Write-Host
        throw "with qt.conf Qt still searches $decoy"
    }
    Write-Host "ok  with qt.conf Qt searches only the app folder"
    Remove-Item -Recurse -Force $reloc

    Invoke-Native 'pwsh' (@((Join-Path $src 'tools\check-hardening.ps1')) + $exes)
}

if ($Phase -in 'All', 'Package') {
    $exes = $exeNames | ForEach-Object { Join-Path $Stage $_ }
    foreach ($exe in $exes) { if (-not (Test-Path $exe)) { throw "not staged: $exe" } }
    if (-not (Test-Path (Join-Path $Stage 'qt.conf'))) { throw "qt.conf missing from $Stage" }

    if ($RequireSigned) {
        if (-not $SignerSubject) { throw '-RequireSigned needs -SignerSubject' }
        # The signed files came back from outside the job: check their hardening flags again, and
        # that the signed server still starts.
        Invoke-Native 'pwsh' (@((Join-Path $src 'tools\check-hardening.ps1')) + $exes)
        Invoke-ServerSmoke $Stage 24995 $false | Write-Host
        # Signatures after the smoke test, right before packaging, so they hold for what is packed.
        foreach ($exe in $exes) {
            Invoke-Native 'pwsh' @((Join-Path $src '.github\ci\check-signature.ps1'), '-Path', $exe,
                '-Subject', $SignerSubject)
        }
    }

    $zip = Join-Path $Out "PuyoVS-$version-windows-x64.zip"
    Compress-Archive -Path (Join-Path $Stage '*') -DestinationPath $zip -Force
    Write-Host "built $zip"
    if ($RequireSigned) {
        # And once more on the executables as they are inside the zip.
        $unzipped = Join-Path ([IO.Path]::GetTempPath()) "puyovs-zipcheck-$PID"
        if (Test-Path $unzipped) { Remove-Item -Recurse -Force $unzipped }
        Expand-Archive -Path $zip -DestinationPath $unzipped
        try {
            foreach ($name in $exeNames) {
                Invoke-Native 'pwsh' @((Join-Path $src '.github\ci\check-signature.ps1'), '-Path',
                    (Join-Path $unzipped $name), '-Subject', $SignerSubject)
            }
        } finally {
            Remove-Item -Recurse -Force $unzipped
        }
    }

    $iscc = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'
    if (-not (Test-Path $iscc)) { throw "Inno Setup 6 not found at $iscc; the installer is part of the release" }
    $isccOutput = Invoke-Native $iscc @("/DAppVersion=$version", "/DStageDir=$Stage", "/O$Out",
        (Join-Path $PSScriptRoot 'puyovs.iss'))
    $isccOutput | Write-Host
    # ISCC.exe's version resource says 0.0.0.0; the engine version it prints is the real one.
    $innoMatch = [regex]::Match(($isccOutput -join "`n"), 'Compiler engine version: Inno Setup ([0-9]+(?:\.[0-9]+)+)')
    if (-not $innoMatch.Success) { throw 'ISCC did not print its compiler engine version' }
    $innoVersion = $innoMatch.Groups[1].Value
    Write-Host "built $(Join-Path $Out "PuyoVS-$version-windows-x64-setup.exe")"

    # What the zip and installer ship besides the game, for tools/gen-sbom.py --components.
    $qtVersion = Get-ProductVersion (Join-Path $Stage 'Qt6Core.dll')
    $sslVersion = Get-ProductVersion (Join-Path $Stage 'libcrypto-3-x64.dll')
    $crtVersion = Get-ProductVersion (Join-Path $Stage 'vcruntime140.dll')
    $components = @(
        [ordered]@{ name = 'Qt'; version = $qtVersion; package = 'windows'; license = 'LGPL-3.0-only'
            purl = "pkg:generic/qt@$qtVersion"; url = 'https://www.qt.io/' },
        [ordered]@{ name = 'OpenSSL'; version = $sslVersion; package = 'windows'; license = 'Apache-2.0'
            purl = "pkg:generic/openssl@$sslVersion"; url = 'https://openssl-library.org/' },
        [ordered]@{ name = 'Microsoft Visual C++ runtime'; version = $crtVersion; package = 'windows'
            license = 'LicenseRef-Microsoft-Visual-Studio-Redistributable'
            url = 'https://learn.microsoft.com/cpp/windows/redistributing-visual-cpp-files' },
        [ordered]@{ name = 'Inno Setup (installer runtime)'; version = $innoVersion; package = 'windows'
            license = 'LicenseRef-Inno-Setup'; url = 'https://jrsoftware.org/isinfo.php' }
    )
    $componentsFile = Join-Path $Out 'components-windows.json'
    ConvertTo-Json -InputObject $components -Depth 3 | Set-Content -Encoding utf8NoBOM -Path $componentsFile
    Write-Host "wrote $componentsFile (Qt $qtVersion, OpenSSL $sslVersion, MSVC runtime $crtVersion, Inno Setup $innoVersion)"
}
