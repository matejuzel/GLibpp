# Mereni plynulosti dema: spusti GLibpp.exe, necha ho bezet, vzorkuje titulek
# okna, volitelne ulozi snimky okna a nakonec okno zavre.
#
# POZOR: zaznam casu po snimcich (CSV pro stat.py), rozpad casu GPU (-Split) a
# jizda bez klavesnice (-Drive) potrebuji merici kod v enginu a v demu, ktery
# v repu NENI - viz README.md vedle tohoto souboru. Bez nej skript jen spusti
# demo a vypise titulky.
#
# Spousti okenni program: nejdriv se zeptej vlastnika (CLAUDE.md, "Ask before
# launching the app"). Na dobu behu upravi GLibpp\glibpp.ini (rozmer okna,
# vsync) a hned po startu ho vrati bajt po bajtu.
#
#   & "docs\mereni\run.ps1" -Name pokus -Seconds 50 -Drive -Width 1920 -Height 1000
#   python docs\mereni\stat.py work\trace\pokus.csv
param([string]$Name = "vsync", [int]$Seconds = 30, [string]$Config = "Debug", [switch]$Drive,
      [switch]$Split, [switch]$NoVsync, [int]$Width = 800, [int]$Height = 600, [string]$Shot = "", [int]$ShotAt = 10)
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public class TraceShot {
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hWnd, out RECT rect);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
}
'@
function Save-Shot($hwnd, $path) {
    # obsah okna bez popredi: PrintWindow (PW_CLIENTONLY | PW_RENDERFULLCONTENT)
    $r = New-Object TraceShot+RECT
    $null = [TraceShot]::GetClientRect($hwnd, [ref]$r)
    $bmp = New-Object System.Drawing.Bitmap ($r.Right - $r.Left), ($r.Bottom - $r.Top)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $hdc = $g.GetHdc()
    $null = [TraceShot]::PrintWindow($hwnd, $hdc, 3)
    $g.ReleaseHdc($hdc); $g.Dispose()
    $bmp.Save($path); $bmp.Dispose()
}
$root = Split-Path (Split-Path $PSScriptRoot)
# vystupy patri do work/ (neni v gitu)
$outDir = Join-Path $root "work\trace"
$null = New-Item -ItemType Directory -Force $outDir
$out = Join-Path $outDir "$Name.csv"
$env:GLIB_FRAME_TRACE = $out
# jizda bez klavesnice: autopilot primo v demu (zadne klavesy do plochy)
if ($Drive) { $env:GLIB_AUTODRIVE = "1" } else { Remove-Item Env:GLIB_AUTODRIVE -ErrorAction SilentlyContinue }
if ($Split) { $env:GLIB_GPU_SPLIT = "1" } else { Remove-Item Env:GLIB_GPU_SPLIT -ErrorAction SilentlyContinue }

# ini uzivatele se na dobu behu upravi (rozmer okna, vsync) a pak vrati bajt po bajtu
$ini = Join-Path $root "GLibpp\glibpp.ini"
$orig = [IO.File]::ReadAllBytes($ini)
try {
    $t = [IO.File]::ReadAllText($ini)
    $t = $t -replace '(?m)^width = \d+', "width = $Width" -replace '(?m)^height = \d+', "height = $Height"
    if ($NoVsync) { $t = $t -replace '(?m)^vsync = true', 'vsync = false' }
    [IO.File]::WriteAllText($ini, $t)

    $p = Start-Process -FilePath (Join-Path $root "x64\$Config\GLibpp.exe") -WorkingDirectory (Join-Path $root "GLibpp") `
        -RedirectStandardOutput (Join-Path $outDir "$Name.stdout.txt") -PassThru
    $null = $p.Handle
    Start-Sleep -Seconds 5
}
finally { [IO.File]::WriteAllBytes($ini, $orig) }

for ($i = 0; $i -lt $Seconds; $i += 5) {
    Start-Sleep -Seconds 5
    $p.Refresh()
    if ($i % 15 -eq 10) { Write-Output $p.MainWindowTitle }
    if ($Shot -ne "" -and $i -ge $ShotAt) { Save-Shot $p.MainWindowHandle (Join-Path $outDir "$Shot-$i.png") }
}
$null = $p.CloseMainWindow()
if (-not $p.WaitForExit(15000)) { Write-Output "NESKONCIL - zabijim"; $p.Kill() }
Write-Output "exit: $($p.ExitCode)"

