# Builds OpenSSL for the Windows CI job from the official release, after checking it.
#
# - The tarball must match the pinned SHA-256.
# - Its signature must be valid and made by OpenSSL's release key (primary key pinned below;
#   the key file is .github/ci/openssl-release-key.asc, exported from
#   https://openssl-library.org/source/pubkeys.asc and matching doc/fingerprints.txt in the
#   openssl repository at the release tag).
# - NASM, for the assembly code paths (AES-NI and the other constant-time implementations),
#   comes from nasm.us and must match its pinned SHA-256. NASM does not sign its builds.
#
# The paths OpenSSL compiles in (OPENSSLDIR, where it reads openssl.cnf; ENGINESDIR and
# MODULESDIR, where it loads DLLs from) are OpenSSL's own Windows defaults under
# C:\Program Files, which only administrators can write. These DLLs ship in the Windows
# release: a path any user could create (such as this job's temp folder on another drive) would
# let one user plant an openssl.cnf that loads code into another user's game. The build is
# installed into -Prefix with DESTDIR, and the script fails if a compiled-in path is anywhere else.
#
# Run inside the MSVC x64 environment (vcvars64). Writes OPENSSL_ROOT to GITHUB_ENV and the
# DLL folder to GITHUB_PATH.

param(
    [Parameter(Mandatory)] [string] $Prefix,
    [Parameter(Mandatory)] [string] $Work
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$OpenSslVersion = '3.5.10'
$OpenSslSha256 = '809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03'
$OpenSslKey = 'B146647E45A7B33947AB226B2A2C87D161692D40' # gitleaks:allow (public OpenSSL release key fingerprint)
$NasmVersion = '3.02'
$NasmSha256 = '161d0bfaff53c2f9e9f3e69fd0672323ebabafd1268976a5cec11be92a19aee7'

function Get-Checked([string] $Url, [string] $Path, [string] $Sha256) {
    Invoke-WebRequest -Uri $Url -OutFile $Path -UseBasicParsing
    $actual = (Get-FileHash -Algorithm SHA256 $Path).Hash.ToLowerInvariant()
    if ($Sha256 -and $actual -ne $Sha256) {
        throw "SHA-256 mismatch for ${Url}: got $actual, expected $Sha256"
    }
    Write-Host "ok  $Url ($actual)"
}

function Invoke-Native([string] $Exe, [string[]] $Arguments) {
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Exe failed with exit code $LASTEXITCODE" }
}

New-Item -ItemType Directory -Force -Path $Work | Out-Null
Set-Location $Work

# NASM
$nasmZip = Join-Path $Work "nasm-$NasmVersion-win64.zip"
Get-Checked "https://www.nasm.us/pub/nasm/releasebuilds/$NasmVersion/win64/nasm-$NasmVersion-win64.zip" $nasmZip $NasmSha256
Expand-Archive -Path $nasmZip -DestinationPath $Work -Force
$env:PATH = (Join-Path $Work "nasm-$NasmVersion") + ';' + $env:PATH
Invoke-Native 'nasm' @('-v')

# OpenSSL tarball, hash and signature
$base = "https://github.com/openssl/openssl/releases/download/openssl-$OpenSslVersion"
$tarball = Join-Path $Work "openssl-$OpenSslVersion.tar.gz"
Get-Checked "$base/openssl-$OpenSslVersion.tar.gz" $tarball $OpenSslSha256
Get-Checked "$base/openssl-$OpenSslVersion.tar.gz.asc" "$tarball.asc" ''

# Git for Windows ships gpg. It is an MSYS program: a "D:/..." path is relative to it, so every
# path it gets goes through Git's own cygpath first ("/d/...").
$gitBin = Join-Path $env:ProgramFiles 'Git\usr\bin'
$gpg = Join-Path $gitBin 'gpg.exe'
function ConvertTo-Msys([string] $Path) {
    $converted = & (Join-Path $gitBin 'cygpath.exe') -u $Path
    if ($LASTEXITCODE -ne 0 -or -not $converted) { throw "cygpath failed for $Path" }
    return $converted
}
$gnupgHome = Join-Path $Work 'gnupg'
New-Item -ItemType Directory -Force -Path $gnupgHome | Out-Null
$env:GNUPGHOME = ConvertTo-Msys $gnupgHome
$keyFile = ConvertTo-Msys (Join-Path $PSScriptRoot 'openssl-release-key.asc')
Invoke-Native $gpg @('--batch', '--quiet', '--import', $keyFile)
$status = & $gpg --batch --status-fd 1 --verify (ConvertTo-Msys "$tarball.asc") (ConvertTo-Msys $tarball) 2>$null
# VALIDSIG's last field is the primary key fingerprint. GOODSIG, or EXPKEYSIG once the signing
# subkey has expired (2027-05-26): the signature itself is still the one checked here, and the
# tarball is pinned by hash anyway.
$valid = $status | Where-Object { $_ -match "^\[GNUPG:\] VALIDSIG \S+ .* $OpenSslKey\s*$" }
$good = $status | Where-Object { $_ -match '^\[GNUPG:\] (GOODSIG|EXPKEYSIG) ' }
$bad = $status | Where-Object { $_ -match '^\[GNUPG:\] (BADSIG|ERRSIG|REVKEYSIG) ' }
if (-not $valid -or -not $good -or $bad) {
    $status | Write-Host
    throw "OpenSSL $OpenSslVersion signature check failed"
}
Write-Host "ok  signature by OpenSSL release key $OpenSslKey"

# Build: shared DLLs (Qt's TLS backend loads libssl-3-x64.dll), no legacy provider, no tests or
# docs. Strawberry Perl, not Git's MSYS perl, which OpenSSL's Configure does not support.
Invoke-Native 'tar' @('-xzf', $tarball)
Set-Location (Join-Path $Work "openssl-$OpenSslVersion")
$perl = 'C:\Strawberry\perl\bin\perl.exe'
$installTop = 'C:\Program Files\OpenSSL'
$sslDir = 'C:\Program Files\Common Files\SSL'
Invoke-Native $perl @('Configure', 'VC-WIN64A', 'shared', 'no-legacy', 'no-tests', 'no-docs',
    "--prefix=$installTop", "--openssldir=$sslDir")
Invoke-Native 'nmake' @('/nologo')
# DESTDIR drops the drive letter: the files land in $Prefix\Program Files\OpenSSL.
Invoke-Native 'nmake' @('/nologo', 'install_sw', "DESTDIR=$Prefix")
$root = Join-Path $Prefix 'Program Files\OpenSSL'
$openssl = Join-Path $root 'bin\openssl.exe'
if (-not (Test-Path $openssl)) { throw "OpenSSL was not installed where expected: $root" }

# OPENSSLDIR: "...", ENGINESDIR: "...", MODULESDIR: "..."
$dirs = & $openssl version -d -e -m
if ($LASTEXITCODE -ne 0) { throw 'openssl version failed' }
foreach ($line in $dirs) {
    if ($line -notmatch '^\w+: "C:\\Program Files\\') {
        throw "OpenSSL compiled-in path outside C:\Program Files: $line"
    }
    Write-Host "ok  $line"
}

"OPENSSL_ROOT=$root" | Out-File -FilePath $env:GITHUB_ENV -Encoding utf8 -Append
"$root\bin" | Out-File -FilePath $env:GITHUB_PATH -Encoding utf8 -Append
Invoke-Native $openssl @('version', '-a')
