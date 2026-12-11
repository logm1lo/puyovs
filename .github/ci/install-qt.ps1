# Installs Qt for the Windows jobs with aqtinstall, after checking it.
#
# Qt 6.12, because the 6.10 and 6.11 series no longer get open-source security fixes. From 6.11
# on, Qt's Windows repository is split per architecture, which aqtinstall 3.3.0 (the latest
# release) can't read. The fix is merged (miurahr/aqtinstall PR #1000) but not released, so
# aqtinstall runs from the source archive of a pinned commit, checked against its SHA-256.
# setuptools_scm normally writes aqt/version.py from git metadata, which an archive lacks, so this
# script writes it. Its dependencies come from aqt-requirements.txt, pinned with hashes.
# Move back to a PyPI release (and the requirements file) once one has the fix.
#
# Writes QT_ROOT to GITHUB_ENV and Qt's bin folder to GITHUB_PATH.

param(
    [Parameter(Mandatory)] [string] $Version,
    [Parameter(Mandatory)] [string] $Arch,
    [Parameter(Mandatory)] [string] $Work
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$AqtCommit = '4c759852b1108cc801d8e24979136b895b5155d4' # master, 2026-11-22
$AqtSha256 = '79c626ced685185092d5a8a34976328b79c7e9e1b30aa83bbf6c4a0ddad61162'

function Invoke-Native([string] $Exe, [string[]] $Arguments) {
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Exe failed with exit code $LASTEXITCODE" }
}

New-Item -ItemType Directory -Force -Path $Work | Out-Null
$archive = Join-Path $Work 'aqtinstall.tar.gz'
Invoke-WebRequest -Uri "https://github.com/miurahr/aqtinstall/archive/$AqtCommit.tar.gz" -OutFile $archive -UseBasicParsing
$actual = (Get-FileHash -Algorithm SHA256 $archive).Hash.ToLowerInvariant()
if ($actual -ne $AqtSha256) { throw "SHA-256 mismatch for aqtinstall $AqtCommit`: got $actual" }
Write-Host "ok  aqtinstall $AqtCommit ($actual)"

$source = Join-Path $Work 'src'
New-Item -ItemType Directory -Force -Path $source | Out-Null
Invoke-Native 'tar' @('-xzf', $archive, '-C', $source)
$aqtRoot = Join-Path $source "aqtinstall-$AqtCommit"
Set-Content -Path (Join-Path $aqtRoot 'aqt\version.py') -Value '__version__ = "3.3.1.dev0"' -Encoding ascii

$venv = Join-Path $Work 'venv'
Invoke-Native 'python' @('-m', 'venv', $venv)
$python = Join-Path $venv 'Scripts\python.exe'
Invoke-Native $python @('-m', 'pip', 'install', '--disable-pip-version-check', '--require-hashes',
    '--only-binary=:all:', '-r', (Join-Path $PSScriptRoot 'aqt-requirements.txt'))

$out = Join-Path $Work 'Qt'
$env:PYTHONPATH = $aqtRoot
Set-Location $Work # aqtinstall writes aqtinstall.log into the current directory
Invoke-Native $python @('-m', 'aqt', 'install-qt', 'windows', 'desktop', $Version, $Arch, '--outputdir', $out)
Remove-Item Env:PYTHONPATH

$qt = Get-ChildItem -Directory (Join-Path $out $Version) | Select-Object -First 1
if (-not $qt) { throw "Qt $Version was not installed" }
"QT_ROOT=$($qt.FullName)" | Out-File -FilePath $env:GITHUB_ENV -Encoding utf8 -Append
"$($qt.FullName)\bin" | Out-File -FilePath $env:GITHUB_PATH -Encoding utf8 -Append
Write-Host "ok  Qt $Version in $($qt.FullName)"
