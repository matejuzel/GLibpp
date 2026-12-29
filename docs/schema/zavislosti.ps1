# Zavislosti casti enginu (backlog Engine-8): z #include "..." v GLibpp\src
# sestavi, ktera cast na ktere zavisi, a overi, ze
#   1) nikde neni kruh (ani pres vic casti),
#   2) backendy na sobe navzajem nezavisi (sdileny kod patri do Backend/Common),
#   3) z hostitele zna platformu jen HostPlatformWin32.h (backlog Engine-23),
#   4) hlavicky Windows vklada z enginu jen HostPlatformWin32.h (backlog Engine-24)
#      a D3D12Api.h - Direct3D jinde nez na Windows neni (backlog Funkce-5),
#   5) matice zavislosti ve schematu (docs\schema\aplikace.html) odpovida kodu.
# Dopredne deklarace nevidi - jen radky #include.
# Nic nepreklada, trva sekundy; vidi i kod pro CUDA.
#
# Pouziti (z korene repa):
#   powershell -NoProfile -ExecutionPolicy Bypass -File docs\schema\zavislosti.ps1
#   ... -Update    matici ve schematu prepise podle kodu (ne kdyz nasel kruh)
#   ... -List      vypise vsechny zavislosti a pocty radku casti (pro stitky v blocich)
# Navratovy kod 0 = v poradku.
#
# Skript je cisty ASCII: Windows PowerShell 5.1 cte .ps1 bez BOM jako ANSI.
param([switch]$Update, [switch]$List)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$src = Join-Path $repoRoot "GLibpp\src"
$schema = Join-Path $repoRoot "docs\schema\aplikace.html"
$failed = $false

# cast enginu, do ktere soubor patri
function Get-Part([string]$relative) {
    $p = $relative.Replace('\', '/')
    if ($p -match '^Engine/Render/(Backend/[^/]+)/') { return $Matches[1] }
    if ($p -match '^Engine/([^/]+)/') { return $Matches[1] }
    # slozka Math je v gitu jako math: na disku ma podle stroje jedno nebo druhe
    # a cisty klon (CI) by jinak dal jinou matici
    if ($p -match '^([^/]+)/') { return $Matches[1].Substring(0, 1).ToUpperInvariant() + $Matches[1].Substring(1) }
    throw "soubor primo v GLibpp\src nepatri do zadne casti: $relative"
}

# includy jsou ploche: jmeno souboru -> cast
$files = @(Get-ChildItem $src -Recurse -File | Where-Object { $_.Extension -in '.h', '.cpp', '.cu', '.glsl', '.vert', '.frag', '.comp', '.hlsl', '.hlsli' })
$partOf = @{}
foreach ($f in $files) {
    if ($partOf.ContainsKey($f.Name)) { Write-Output "FAIL: dva soubory stejneho jmena: $($f.Name)"; $failed = $true }
    $partOf[$f.Name] = Get-Part $f.FullName.Substring($src.Length + 1)
}
if ($files.Count -lt 50) { Write-Output "FAIL: v $src se nenasly zdrojaky"; exit 1 }

# shadery enginu jsou ve dvou seznamech (Engine-26): GlibEngine.props pro klienty a testy, GLibpp.vcxproj (+ .filters) pro Visual Studio
foreach ($project in "GlibEngine.props", "GLibpp\GLibpp.vcxproj", "GLibpp\GLibpp.vcxproj.filters") {
    $text = [System.IO.File]::ReadAllText((Join-Path $repoRoot $project)) -replace '(?s)<!--.*?-->', ''
    $listed = @([regex]::Matches($text, '<CustomBuild Include="(?:\$\(GlibEngineSrc\)|src\\)([^"]+)"') | ForEach-Object { $_.Groups[1].Value } | Sort-Object)
    $real = @($files | Where-Object { $_.Extension -notin '.h', '.cpp', '.cu', '.hlsli' } | ForEach-Object { $_.FullName.Substring($src.Length + 1) } | Sort-Object)
    foreach ($d in Compare-Object $real $listed) { Write-Output "FAIL: seznam shaderu v $project nesouhlasi se slozkou: $($d.InputObject)"; $failed = $true }
}

$arrow = [string][char]0x2192
$edges = @{}   # "A>B" -> seznam "soubor -> soubor"
$next = @{}    # A -> mnozina B
foreach ($f in $files) {
    $from = $partOf[$f.Name]
    foreach ($m in [regex]::Matches([System.IO.File]::ReadAllText($f.FullName), '(?m)^[ \t]*#[ \t]*include[ \t]+"([^"]+)"')) {
        $name = ($m.Groups[1].Value -split '[/\\]')[-1]
        if (-not $partOf[$name]) { $name = $name -replace '\.h$', '' }   # Mesh.vert.h je vygenerovana z Mesh.vert
        $to = $partOf[$name]
        if (-not $to -or $to -eq $from) { continue }
        $key = "$from>$to"
        if (-not $edges[$key]) { $edges[$key] = @() }
        $edges[$key] += "$($f.Name) $arrow $name"
        if (-not $next[$from]) { $next[$from] = @{} }
        $next[$from][$to] = $true
    }
}
$keys = [string[]]@($edges.Keys)
[Array]::Sort($keys, [System.StringComparer]::Ordinal)
foreach ($key in $keys) {
    $items = [string[]]@($edges[$key] | Select-Object -Unique)
    [Array]::Sort($items, [System.StringComparer]::Ordinal)
    $edges[$key] = $items
    if ($List) { Write-Output ("{0}: {1}" -f $key.Replace('>', ' -> '), ($items -join ', ').Replace($arrow, '->')) }
}

if ($List) {
    foreach ($g in ($files | Group-Object { $partOf[$_.Name] } | Sort-Object Name)) {
        $lines = 0
        foreach ($f in $g.Group) { $lines += [System.IO.File]::ReadAllLines($f.FullName).Count }
        Write-Output ("{0,-16} {1,4} souboru {2,6} radku" -f $g.Name, $g.Count, $lines)
    }
}

# 1) kruh: odebirat casti, ktere uz na zadne zbyle nezavisi; co zbude, je v kruhu nebo nad nim
$left = @{}
foreach ($p in ($partOf.Values | Select-Object -Unique)) { $left[$p] = $true }
do {
    $free = @($left.Keys | Where-Object { $p = $_; -not $next[$p] -or -not @($next[$p].Keys | Where-Object { $left[$_] }).Count })
    foreach ($p in $free) { $left.Remove($p) }
} while ($free.Count -gt 0)
# a to same shora: co nikdo ze zbylych nepouziva, v kruhu neni
do {
    $free = @($left.Keys | Where-Object { $p = $_; -not @($left.Keys | Where-Object { $next[$_] -and $next[$_][$p] }).Count })
    foreach ($p in $free) { $left.Remove($p) }
} while ($free.Count -gt 0)
if ($left.Count -gt 0) {
    $failed = $true
    Write-Output "FAIL: kruh v zavislostech:"
    foreach ($key in $keys) {
        $a, $b = $key -split '>'
        if ($left[$a] -and $left[$b]) { Write-Output ("  {0} -> {1}: {2}" -f $a, $b, ($edges[$key] -join ', ').Replace($arrow, '->')) }
    }
}

# 2) backend na backendu
foreach ($key in $keys) {
    $a, $b = $key -split '>'
    if ($a -like 'Backend/*' -and $b -like 'Backend/*' -and $b -ne 'Backend/Common') {
        $failed = $true
        Write-Output ("FAIL: {0} zavisi na {1}: {2}" -f $a, $b, ($edges[$key] -join ', ').Replace($arrow, '->'))
    }
}

# 3) hostitel zna platformu jen v jednom souboru
foreach ($item in @($edges['Host>Platform'])) {
    if ($item -and $item -notlike 'HostPlatformWin32.h *') {
        $failed = $true
        Write-Output ("FAIL: platformu smi v hostiteli vkladat jen HostPlatformWin32.h: {0}" -f $item.Replace($arrow, '->'))
    }
}

# 4) Windows v enginu a matematice jen v platforme hostitele; tyka se i knihoven pro linker
foreach ($f in $files) {
    if ($partOf[$f.Name] -eq 'Platform' -or $f.Name -in 'HostPlatformWin32.h', 'D3D12Api.h') { continue }
    $hits = [regex]::Matches([System.IO.File]::ReadAllText($f.FullName),
        '(?mi)^[ \t]*#[ \t]*(include[ \t]*<(win[a-z0-9_]*|dwmapi|timeapi|mmsystem|dinput|xinput|gdiplus|d3d\w*|dxgi\w*|objbase|combaseapi|synchapi|processthreadsapi|handleapi|fileapi|consoleapi|conio|direct|process|io|gl/[^>]*)\.?h?>|pragma[ \t]+comment[ \t]*\([ \t]*lib)')
    foreach ($m in $hits) {
        $failed = $true
        Write-Output ("FAIL: {0} saha na Windows ({1}) - patri to do Platform" -f $f.Name, $m.Value.Trim())
    }
}

# 5) matice ve schematu
$text = [System.IO.File]::ReadAllText($schema)
$order = [regex]::Match($text, "var ORDER = \[([^\]]*)\]").Groups[1].Value
foreach ($p in ($partOf.Values | Select-Object -Unique)) {
    if (-not $order.Contains("'$p'")) { $failed = $true; Write-Output "FAIL: cast $p chybi ve schematu v seznamu ORDER - matice by ji neukazala" }
}
$found = [regex]::Match($text, '(?s)(?<=\r?\n  var E = \{\r?\n).*?(?=\r?\n  \};)')
if (-not $found.Success) { Write-Output "FAIL: ve schematu se nenasla matice (var E = {...})"; exit 1 }
$rows = foreach ($key in $keys) { "      '$key': [" + (($edges[$key] | ForEach-Object { "'$_'" }) -join ', ') + "]" }
$newline = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }
$wanted = $rows -join ",$newline"
if ($found.Value -cne $wanted) {
    if ($Update -and -not $failed) {
        $text = $text.Substring(0, $found.Index) + $wanted + $text.Substring($found.Index + $found.Length)
        $bom = [System.IO.File]::ReadAllBytes($schema)[0] -eq 0xEF
        [System.IO.File]::WriteAllText($schema, $text, (New-Object System.Text.UTF8Encoding $bom))
        Write-Output "matice ve schematu prepsana podle kodu"
    }
    else {
        $failed = $true
        Write-Output "FAIL: matice zavislosti ve schematu neodpovida kodu - spust skript s -Update"
    }
}

if ($failed) { exit 1 }
Write-Output "PASS: $($files.Count) souboru, $($keys.Count) zavislosti mezi castmi, zadny kruh, matice ve schematu odpovida"
exit 0
