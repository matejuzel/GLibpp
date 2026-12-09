# Spocita zavislosti mezi moduly GLibpp z direktiv #include a vypise je ve tvaru,
# ktery jde vlozit do docs/schema/aplikace.html (objekt E v <script>) - plus pocty
# radku na modul pro stitky v blocich. Modul = adresar pod GLibpp/src (viz $rules).
#
# Pouziti (z korene repa):
#   & "docs\schema\zavislosti.ps1"
#
# Skript je zamerne cisty ASCII: Windows PowerShell 5.1 cte .ps1 bez BOM jako ANSI.
param(
    [string]$SrcRoot = (Join-Path $PSScriptRoot "..\..\GLibpp\src")
)

$ErrorActionPreference = "Stop"

# vystup obsahuje sipku (U+2192); bez UTF-8 by se pri presmerovani do souboru
# nebo roury zmenila v nesmyslny bajt a text by nesel vlozit do stranky
try { [Console]::OutputEncoding = [System.Text.Encoding]::UTF8 } catch {}

# poradi je dulezite: delsi (konkretnejsi) cesta musi byt pred svym prefixem
$rules = @(
    @("engine/render/backend/common", "Backend/Common"),
    @("engine/render/backend/dib",    "Backend/DIB"),
    @("engine/render/backend/cuda",   "Backend/CUDA"),
    @("engine/render",                "Render"),
    @("engine/host",                  "Host"),
    @("engine/core",                  "Core"),
    @("engine/geometry",              "Geometry"),
    @("engine/assets",                "Assets"),
    @("engine/physics",               "Physics"),
    @("platform",                     "Platform"),
    @("math",                         "Math"),
    @("app",                          "App")
)

function Get-ModuleName([string]$relativePath) {
    $p = $relativePath.Replace("\", "/").ToLowerInvariant()
    foreach ($r in $rules) {
        if ($p.StartsWith($r[0])) { return $r[1] }
    }
    return "main"
}

$root = (Resolve-Path $SrcRoot).Path.TrimEnd("\")
$files = Get-ChildItem -Path $root -Recurse -File |
    Where-Object { $_.Extension -in ".h", ".cpp", ".cu" }

# includy jsou ploche (#include "Mtx4.h"), takze cil hledame podle jmena souboru
$byName = @{}
foreach ($f in $files) { $byName[$f.Name.ToLowerInvariant()] = $f }

$arrow = [string][char]0x2192
$edges = New-Object "System.Collections.Generic.SortedDictionary[string,System.Collections.Generic.SortedSet[string]]" ([System.StringComparer]::Ordinal)
$lineCount = @{}
$fileCount = @{}

foreach ($f in $files) {
    $module = Get-ModuleName $f.FullName.Substring($root.Length + 1)
    $content = [System.IO.File]::ReadAllLines($f.FullName)

    $lineCount[$module] = [int]$lineCount[$module] + $content.Count
    $fileCount[$module] = [int]$fileCount[$module] + 1

    foreach ($line in $content) {
        if ($line -notmatch '^\s*#include\s+"([^"]+)"') { continue }

        $target = [System.IO.Path]::GetFileName($Matches[1]).ToLowerInvariant()
        if (-not $byName.ContainsKey($target)) { continue }

        $targetFile = $byName[$target]
        $targetModule = Get-ModuleName $targetFile.FullName.Substring($root.Length + 1)
        if ($targetModule -eq $module) { continue }

        $key = "$module>$targetModule"
        if (-not $edges.ContainsKey($key)) {
            $edges[$key] = New-Object "System.Collections.Generic.SortedSet[string]" ([System.StringComparer]::Ordinal)
        }
        [void]$edges[$key].Add("$($f.Name) $arrow $($targetFile.Name)")
    }
}

# --- vystup 1: objekt E pro aplikace.html (main.cpp v matici neni) ---
Write-Output "// vlozit do docs/schema/aplikace.html misto stavajiciho 'var E = { ... };'"
Write-Output "var E = {"
$keys = @($edges.Keys | Where-Object { -not $_.StartsWith("main>") })
for ($i = 0; $i -lt $keys.Count; $i++) {
    $k = $keys[$i]
    $items = ($edges[$k] | ForEach-Object { "'" + $_ + "'" }) -join ", "
    $comma = if ($i -lt $keys.Count - 1) { "," } else { "" }
    Write-Output ("    '{0}': [{1}]{2}" -f $k, $items, $comma)
}
Write-Output "};"

# --- vystup 2: prehled pro kontrolu ---
Write-Output ""
Write-Output ("hran mezi moduly: {0} (z toho z main.cpp: {1})" -f $edges.Count, ($edges.Count - $keys.Count))
Write-Output ""
Write-Output "modul              souboru  radku"
foreach ($m in ($lineCount.Keys | Sort-Object)) {
    Write-Output ("{0,-18} {1,7} {2,6}" -f $m, $fileCount[$m], $lineCount[$m])
}
