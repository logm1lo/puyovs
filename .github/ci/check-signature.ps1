# Checks that a file carries a valid Authenticode signature from the expected signer, with a
# timestamp. "Valid" alone only means some trusted publisher signed it; the subject pins the
# certificate SignPath signs with (the repository variable SIGNPATH_SIGNER_SUBJECT), and the
# timestamp keeps the signature valid after that certificate expires.

param(
    [Parameter(Mandatory)] [string] $Path,
    [Parameter(Mandatory)] [AllowEmptyString()] [string] $Subject
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not $Subject) { throw 'no signer subject given; set the repository variable SIGNPATH_SIGNER_SUBJECT' }
if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "not a file: $Path" }

$sig = Get-AuthenticodeSignature -LiteralPath $Path
if ($sig.Status -ne 'Valid') { throw "$Path is not validly signed: $($sig.Status) $($sig.StatusMessage)" }
if ($null -eq $sig.SignerCertificate -or $sig.SignerCertificate.Subject -cne $Subject) {
    throw "$Path is signed by '$($sig.SignerCertificate.Subject)', expected '$Subject'"
}
if ($null -eq $sig.TimeStamperCertificate) { throw "$Path has no timestamp" }
Write-Host "ok  signed $Path by $Subject, timestamped by $($sig.TimeStamperCertificate.Subject)"
