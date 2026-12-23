if ($PSVersionTable.PSEdition -ne 'Core' -or $PSVersionTable.PSVersion.Major -lt 7) {
    throw "This script requires PowerShell 7 (pwsh). Run it with: pwsh -File `"$PSCommandPath`""
}
$root = Split-Path -Parent $PSScriptRoot

$gitHash = "unknown"
try { $gitHash = (git rev-parse --short HEAD) 2>$null } catch {}
if (-not $gitHash) { $gitHash = "unknown" }
$date = Get-Date -Format "yyyyMMdd"

$baseVersion = "0.12.4"
$displayString = "Beta $baseVersion ($date.$gitHash)"
# 数值版本（更新检查比较用）：0.patch.minor,0
$verParts = $baseVersion -split '\.'
$verPatch = if ($verParts.Count -gt 2) { $verParts[2] } else { 0 }
$verQuad = "0,$($verParts[1]),$verPatch,0"
$headerPath = Join-Path $root "winui\VersionInfo.h"
$content = "#pragma once`r`n#define APP_VERSION_STRING L`"$displayString`"`r`n#define POPKILLER_VERSION_NUMBER $verQuad`r`n"

$need = $true
if (Test-Path $headerPath) {
    $old = Get-Content $headerPath -Raw
    if ($old -and $old.Contains($displayString)) { $need = $false }
}
if ($need -or -not (Test-Path $headerPath) -or -not (Get-Content $headerPath -Raw).Contains("POPKILLER_VERSION_NUMBER $verQuad")) {
    [System.IO.File]::WriteAllText($headerPath, $content)
    Write-Host "VersionInfo.h -> $displayString"
} else {
    Write-Host "VersionInfo.h up-to-date"
}

$rcPath = Join-Path $root "winui\winui.rc"
if (Test-Path $rcPath) {
    $rc = [System.IO.File]::ReadAllText($rcPath)
    if (-not $rc.Contains($displayString)) {
        $verStr = "$baseVersion.$date.$gitHash"
        $verParts = $baseVersion -split '\.'
        $verPatch = if ($verParts.Count -gt 2) { $verParts[2] } else { 0 }
        $verQuad = "0,$($verParts[1]),$verPatch,0"
        $rc = [regex]::Replace($rc, 'FILEVERSION\s+[\d,]+', "FILEVERSION $verQuad")
        $rc = [regex]::Replace($rc, 'PRODUCTVERSION\s+[\d,]+', "PRODUCTVERSION $verQuad")
        $rc = [regex]::Replace($rc, '(?<=VALUE "FileVersion",\s*")[^"]*', $verStr)
        $rc = [regex]::Replace($rc, '(?<=VALUE "ProductVersion",\s*")[^"]*', $verStr)
        [System.IO.File]::WriteAllText($rcPath, $rc)
        Write-Host "winui.rc -> $verStr"
    }
}