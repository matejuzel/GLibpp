# Runtime gate pro GLibpp: spusti exe, zmeri frame pacing z titulku okna,
# (parametrem -App i jiny okenni program reseni, napr. priklad Krychle)
# volitelne simuluje jizdu, ulozi screenshot a otestuje ESC shutdown.
# Samostatny skript - nese si vlastni Add-Type (stav shellu mezi volanimi nepersistuje).
param(
    [ValidateSet("Debug", "Release")] [string]$Config = "Debug",
    [ValidatePattern("^[A-Za-z0-9_]+$")] [string]$App = "GLibpp",
    [switch]$Drive,
    [switch]$TestEsc,
    [switch]$TestClose,
    [string]$Screenshot = "",
    [int]$MinLow = 52,
    [int]$Samples = 5,
    [int]$WarmupSeconds = 6
)

$ErrorActionPreference = "Stop"

Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public class GLibVerify {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hWnd);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern void keybd_event(byte bVk, byte bScan, uint dwFlags, UIntPtr dwExtraInfo);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hWnd, uint msg, IntPtr wParam, IntPtr lParam);
  [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr dpiContext);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
}
'@

$repoRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..\..")
$exe = Join-Path $repoRoot "x64\$Config\$App.exe"
if (-not (Test-Path $exe)) { Write-Output "FAIL: $exe neexistuje - nejdriv build"; exit 1 }

# uklid pripadne bezici instance
try { Stop-Process -Name $App -Force -ErrorAction Stop } catch {}

$p = Start-Process -FilePath $exe -WorkingDirectory $repoRoot -PassThru
$null = $p.Handle   # bez toho PowerShell 5.1 po skonceni procesu nezna ExitCode
Start-Sleep -Seconds $WarmupSeconds
$p.Refresh()        # okno vzniklo az po startu - nacist MainWindowHandle
if ($p.HasExited) { Write-Output "FAIL: proces po startu nezije (navratovy kod $($p.ExitCode))"; exit 1 }

# Program ma po zadosti skoncit sam a s navratovym kodem 0. Nenulovy kod
# znamena, ze skoncil chybou (vyjimka dosla az do main, nebo pad).
function Test-CleanExit([string]$what) {
    if (-not $p.WaitForExit(3000)) {
        Write-Output "FAIL: $what program neukoncilo"
        try { $p.Kill() } catch {}
        exit 1
    }
    if ($p.ExitCode -ne 0) {
        Write-Output "FAIL: $what - program skoncil s navratovym kodem $($p.ExitCode)"
        exit 1
    }
    Write-Output "$what OK (navratovy kod 0)"
}

function Save-WindowShot([System.Diagnostics.Process]$proc, [string]$path) {
    # Na obrazovce s meritkem (napr. 125 %) by se jinak vzal logicky rozmer okna,
    # ale snimaly by se fyzicke pixely - snimek by byl oriznuty. Per-monitor DPI
    # kontext (-4) zajisti, ze obdelnik okna i snimani jsou ve fyzickych pixelech.
    try { [void][GLibVerify]::SetThreadDpiAwarenessContext([IntPtr](-4)) } catch {}
    $r = New-Object "GLibVerify+RECT"
    [GLibVerify]::GetWindowRect($proc.MainWindowHandle, [ref]$r) | Out-Null
    $w = $r.Right - $r.Left; $h = $r.Bottom - $r.Top
    $bmp = New-Object System.Drawing.Bitmap($w, $h)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.Left, $r.Top, 0, 0, $bmp.Size)
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
    Write-Output "screenshot: $path ($w x $h)"
}

# Aplikace dostava klavesy JEN v popredi (raw input bez RIDEV_INPUTSINK), takze
# pred posilanim klaves musi byt jeji okno opravdu aktivni. Jinak by klavesy
# spadly do okna, ve kterem uzivatel prave pracuje, a aplikace by nedostala nic.
# Kratky stisk Alt odemyka SetForegroundWindow pro proces na pozadi.
function Set-AppForeground([IntPtr]$hwnd) {
    [GLibVerify]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero)
    [GLibVerify]::SetForegroundWindow($hwnd) | Out-Null
    [GLibVerify]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 400
    return ([GLibVerify]::GetForegroundWindow() -eq $hwnd)
}

# posle klavesu jen tehdy, kdyz je okno aplikace stale v popredi
function Send-AppKey([IntPtr]$hwnd, [int]$vk, [bool]$down) {
    if ([GLibVerify]::GetForegroundWindow() -ne $hwnd) { return $false }
    $flags = 0; if (-not $down) { $flags = 2 }
    [GLibVerify]::keybd_event([byte]$vk, 0, [uint32]$flags, [UIntPtr]::Zero)
    return $true
}

if ($Drive) {
    $hwnd = $p.MainWindowHandle
    if (Set-AppForeground $hwnd) {
        [void](Send-AppKey $hwnd 0x26 $true)     # UP down
        Start-Sleep -Milliseconds 1200
        # screenshot uprostred jizdy - auto je jeste v zaberu staticke demo kamery
        if ($Screenshot -ne "") { Save-WindowShot $p $Screenshot }
        Start-Sleep -Milliseconds 800
        [void](Send-AppKey $hwnd 0x25 $true)     # LEFT down
        Start-Sleep -Seconds 1
        [void](Send-AppKey $hwnd 0x25 $false)    # LEFT up
        [void](Send-AppKey $hwnd 0x26 $false)    # UP up
        Start-Sleep -Milliseconds 300
        Write-Output "jizda: klavesy poslany do okna aplikace"
    } else {
        Write-Output "NEOVERENO: okno aplikace se nepodarilo dostat do popredi - jizda se nesimulovala"
        if ($Screenshot -ne "") { Save-WindowShot $p $Screenshot }
    }
}
elseif ($Screenshot -ne "") {
    # Snima se oblast obrazovky, ne okno: kdyz okno aplikace neni navrchu,
    # vyfoti se to, co ho prekryva. Proto ho nejdriv dostaneme do popredi.
    if (-not (Set-AppForeground $p.MainWindowHandle)) {
        Write-Output "NEOVERENO: okno aplikace se nepodarilo dostat do popredi - screenshot muze ukazovat cizi okno"
    }
    Save-WindowShot $p $Screenshot
}

# mereni: titulek nese "FPS: n ||| 1% Low: n ||| ..." aktualizovany 1x/s render vlaknem
$titles = @()
$lows = @()
for ($i = 0; $i -lt $Samples; $i++) {
    $proc = Get-Process $App -ErrorAction SilentlyContinue
    if (-not $proc) { Write-Output "FAIL: proces behem mereni umrel"; exit 1 }
    $t = $proc.MainWindowTitle
    if ($t -match '1% Low: (\d+)') {
        $titles += $t
        $lows += [int]$Matches[1]
    }
    Start-Sleep -Seconds 1
}

$titles | ForEach-Object { Write-Output $_ }

if ($TestClose) {
    # zavreni okna jako krizkem: WM_CLOSE do fronty okna. Nepotrebuje popredi.
    [void][GLibVerify]::PostMessage($p.MainWindowHandle, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
    Test-CleanExit "zavreni okna (WM_CLOSE)"
}
elseif ($TestEsc) {
    $hwnd = $p.MainWindowHandle
    if (-not (Set-AppForeground $hwnd) -or -not (Send-AppKey $hwnd 0x1B $true)) {
        # bez popredi by ESC dostalo cizi okno a aplikace by bezela dal -
        # to neni selhani shutdownu, jen se test nedal provest
        Write-Output "FAIL: ESC test neproveden - okno aplikace se nepodarilo dostat do popredi"
        try { Stop-Process -Name $App -Force -ErrorAction Stop } catch {}
        exit 1
    }
    Start-Sleep -Milliseconds 100
    [void](Send-AppKey $hwnd 0x1B $false)
    Test-CleanExit "ESC shutdown"
} else {
    try { Stop-Process -Name $App -Force -ErrorAction Stop } catch {}
}

if ($lows.Count -eq 0) { Write-Output "FAIL: nenamereno nic (titulek bez FPS stats)"; exit 1 }
$minLowMeasured = ($lows | Measure-Object -Minimum).Minimum
if ($minLowMeasured -lt $MinLow) {
    Write-Output "FAIL: min 1% Low = $minLowMeasured < $MinLow"
    exit 1
}
Write-Output "PASS: min 1% Low = $minLowMeasured (prah $MinLow)"
exit 0
