# Overi, ze se docs/schema/aplikace.html v prohlizeci opravdu vykresli, a umi
# ulozit snimek zvolene zalozky. Stranka je jeden staticky soubor se skriptem:
# jedina zatoulana zavorka v datech skript zastavi a stranka pak ukaze bloky,
# ale prazdnou matici zavislosti a mrtve odkazy. To se z diffu nepozna.
#
# Pouziti (z korene repa):
#   powershell -NoProfile -ExecutionPolicy Bypass -File docs\schema\over.ps1
#   ... -Tab 5 -Screenshot work\schema-p5.png          snimek zalozky 5
#   ... -Tab 2 -Screenshot work\schema-p2.png -Height 1500
# Navratovy kod 0 = matice zavislosti ma tolik bunek, kolik ma mit.
#
# Potrebuje Microsoft Edge (soucast Windows); bezi bez okna (--headless).
# Skript je cisty ASCII: Windows PowerShell 5.1 cte .ps1 bez BOM jako ANSI.
param(
    [int]$Tab = 0,
    [string]$Screenshot = "",
    [int]$Width = 1280,
    [int]$Height = 2700
)

$ErrorActionPreference = "Stop"
$page = (Resolve-Path (Join-Path $PSScriptRoot "aplikace.html")).Path

$edge = @("C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
          "C:\Program Files\Microsoft\Edge\Application\msedge.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $edge) { Write-Output "FAIL: Microsoft Edge nenalezen"; exit 1 }

$url = "file:///" + ($page.Replace("\", "/").Replace(" ", "%20"))

# pocet modulu v matici = pocet polozek pole ORDER ve skriptu stranky
$html = [System.IO.File]::ReadAllText($page, [System.Text.Encoding]::UTF8)
$order = [regex]::Match($html, "var ORDER = \[([^\]]*)\]")
if (-not $order.Success) { Write-Output "FAIL: ve strance neni pole ORDER"; exit 1 }
$modules = @($order.Groups[1].Value.Split(",") | Where-Object { $_.Trim() -ne "" }).Count
$expected = $modules * $modules

# Edge pise hlaseni na chybovy vystup; ve Windows PowerShellu 5.1 by z nich
# presmerovani udelalo chyby, proto se spousti pres cmd a ten je zahodi.
function Invoke-Edge([string]$arguments) {
    return (cmd /c "`"$edge`" --headless --disable-gpu $arguments 2>nul")
}

# Edge vypise vykresleny DOM; bunky matice vyrabi az skript stranky
$dom = Invoke-Edge "--dump-dom `"$url`"" | Out-String
$cells = ([regex]::Matches($dom, "<td")).Count

if ($cells -ne $expected) {
    Write-Output "FAIL: matice zavislosti ma $cells bunek, ma jich mit $expected ($modules x $modules) - skript stranky nejspis nedobehl"
    exit 1
}
Write-Output "OK: stranka se vykreslila, matice ma $cells bunek ($modules x $modules)"

if ($Screenshot -ne "") {
    $target = $Screenshot
    if (-not [System.IO.Path]::IsPathRooted($target)) { $target = Join-Path (Get-Location).Path $target }
    $shotUrl = $url
    if ($Tab -ge 1) { $shotUrl = "$url#p$Tab" }
    if (Test-Path $target) { Remove-Item $target -Force }
    Invoke-Edge "--window-size=$Width,$Height `"--screenshot=$target`" `"$shotUrl`"" | Out-Null
    if (Test-Path $target) { Write-Output "snimek: $target" } else { Write-Output "FAIL: snimek se neulozil"; exit 1 }
}
exit 0
