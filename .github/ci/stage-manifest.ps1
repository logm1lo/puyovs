# Records the SHA-256 of every file in the Windows stage folder (-Write), or checks a folder that
# came back from SignPath against that record (-Check): the same set of files, every file
# unchanged except PuyoVS.exe and puyovs-server.exe, and those two changed (signed). So the
# signing round trip can only have touched the two executables.

param(
    [Parameter(Mandatory)] [string] $Stage,
    [string] $Write,
    [string] $Check
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if ([bool]$Write -eq [bool]$Check) { throw 'give exactly one of -Write and -Check' }

$signedNames = @('PuyoVS.exe', 'puyovs-server.exe')

function Get-Manifest([string] $Root) {
    $root = (Resolve-Path $Root).Path
    $map = [ordered]@{}
    foreach ($file in Get-ChildItem -Recurse -File -Force $root | Sort-Object FullName) {
        $rel = [IO.Path]::GetRelativePath($root, $file.FullName).Replace('\', '/')
        $map[$rel] = (Get-FileHash -Algorithm SHA256 $file.FullName).Hash
    }
    return $map
}

$now = Get-Manifest $Stage
if ($Write) {
    foreach ($name in $signedNames) { if (-not $now.Contains($name)) { throw "$name not in $Stage" } }
    $now | ConvertTo-Json | Set-Content -Encoding utf8NoBOM -Path $Write
    Write-Host "recorded $($now.Count) files from $Stage"
    exit 0
}

$before = Get-Content -Raw $Check | ConvertFrom-Json -AsHashtable
$missing = @($before.Keys | Where-Object { -not $now.Contains($_) })
$added = @($now.Keys | Where-Object { -not $before.ContainsKey($_) })
if ($missing.Count -or $added.Count) {
    throw "signed stage differs in its files. Missing: $($missing -join ', '). Added: $($added -join ', ')"
}
foreach ($rel in $now.Keys) {
    $same = $now[$rel] -eq $before[$rel]
    if ($signedNames -contains $rel) {
        if ($same) { throw "$rel came back unchanged; it was not signed" }
    } elseif (-not $same) {
        throw "$rel changed during signing; only the executables may change"
    }
}
Write-Host "ok  signed stage: $($now.Count) files, only $($signedNames -join ' and ') changed"
