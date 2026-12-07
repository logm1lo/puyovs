# Checks that Windows PE binaries were built with the hardening from CMakeModules/Hardening.cmake.
# Usage: pwsh tools/check-hardening.ps1 <exe-or-dll>...   (exit code 1 if any check fails)
#
# ASLR, high-entropy ASLR, DEP and the CFG flag are read straight from the PE header, so no tools
# are needed for those. If dumpbin.exe (Visual Studio) is on PATH, CFG instrumentation, CET
# compatibility and the /GS security cookie are checked as well.

param([Parameter(Mandatory = $true, ValueFromRemainingArguments = $true)][string[]]$Paths)

$ErrorActionPreference = 'Stop'
$script:failed = $false

function Report([string]$name, [bool]$ok) {
    if ($ok) { Write-Host "  ok    $name" }
    else { Write-Host "  FAIL  $name"; $script:failed = $true }
}

function Get-DllCharacteristics([string]$path) {
    $bytes = [System.IO.File]::ReadAllBytes($path)
    if ($bytes.Length -lt 0x40 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) { throw "$path is not a PE file" }
    $peOffset = [BitConverter]::ToInt32($bytes, 0x3C)
    if ($peOffset -lt 0 -or $peOffset + 24 + 72 -gt $bytes.Length) { throw "$path has a bad PE header offset" }
    if ([BitConverter]::ToUInt32($bytes, $peOffset) -ne 0x00004550) { throw "$path has no PE signature" }
    $optional = $peOffset + 24
    $magic = [BitConverter]::ToUInt16($bytes, $optional)
    $machine = [BitConverter]::ToUInt16($bytes, $peOffset + 4)
    # DllCharacteristics is at offset 70 of the optional header for both PE32 and PE32+.
    return @{
        Magic = $magic
        Machine = $machine
        Value = [BitConverter]::ToUInt16($bytes, $optional + 70)
    }
}

$dumpbin = Get-Command dumpbin.exe -ErrorAction SilentlyContinue

foreach ($path in $Paths) {
    Write-Host $path
    try { $pe = Get-DllCharacteristics $path }
    catch { Report "readable PE file ($($_.Exception.Message))" $false; continue }

    $dc = $pe.Value
    Report 'ASLR (DYNAMIC_BASE)' (($dc -band 0x0040) -ne 0)
    Report 'DEP (NX_COMPAT)' (($dc -band 0x0100) -ne 0)
    if ($pe.Magic -eq 0x20B) {
        Report 'high-entropy ASLR (HIGH_ENTROPY_VA)' (($dc -band 0x0020) -ne 0)
    }
    Report 'Control Flow Guard flag (GUARD_CF)' (($dc -band 0x4000) -ne 0)

    if ($dumpbin) {
        $headers = & $dumpbin.Source /nologo /headers $path | Out-String
        $loadcfg = & $dumpbin.Source /nologo /loadconfig $path | Out-String
        Report 'CFG instrumented (load config)' ($loadcfg -match 'CF Instrumented')
        Report '/GS security cookie' ($loadcfg -match 'Security Cookie\s+[0-9A-Fa-f]*[1-9A-Fa-f]')
        if ($pe.Machine -eq 0x8664) {
            Report 'CET shadow stack compatible' ($headers -match 'CET compatible')
        }
    }
    else {
        Write-Host '  skip  dumpbin.exe not on PATH: CFG instrumentation, CET and /GS not checked'
    }
}

if ($script:failed) { exit 1 }
exit 0
