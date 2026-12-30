# Runtime gate pro GLibpp: spusti exe, zmeri frame pacing z titulku okna,
# (parametrem -App i jiny okenni program reseni, napr. priklad Krychle)
# volitelne simuluje jizdu, ulozi screenshot a otestuje ESC shutdown.
# Samostatny skript - nese si vlastni Add-Type (stav shellu mezi volanimi nepersistuje).
param(
    [ValidateSet("Debug", "Release")] [string]$Config = "Debug",
    [ValidatePattern("^[A-Za-z0-9_]+$")] [string]$App = "Auto",
    [switch]$Drive,
    [switch]$TestEsc,
    [switch]$TestClose,
    [switch]$TestDrag,
    [switch]$TestMouseDrag,
    [string]$Screenshot = "",
    [int]$MinLow = 52,
    [int]$Samples = 5,
    [int]$WarmupSeconds = 6,
    # auto | dib | cuda: preda se aplikaci jako --backend a titulek se pak
    # musi s backendem shodovat (jinak FAIL); prazdne = co rika glibpp.ini
    [ValidateSet("", "auto", "dib", "cuda", "opengl", "d3d12")] [string]$Backend = "",
    # auto | gdi | d3d11 | d3d12: preda se jako --present a titulek pak musi jmenovat
    # tentyz prezenter za backendem (jinak FAIL); prazdne = co rika aplikace
    [ValidateSet("", "auto", "gdi", "d3d11", "d3d12")] [string]$Present = "",
    # dalsi argumenty programu, napr. -AppArgs "--data","E:/.../sada" (priklad Tatry)
    [string[]]$AppArgs = @()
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
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  [StructLayout(LayoutKind.Sequential)] public struct GUITHREADINFO {
    public int cbSize; public uint flags;
    public IntPtr hwndActive, hwndFocus, hwndCapture, hwndMenuOwner, hwndMoveSize, hwndCaret;
    public RECT rcCaret;
  }
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint processId);
  [DllImport("user32.dll")] public static extern bool GetGUIThreadInfo(uint threadId, ref GUITHREADINFO info);
  [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT point);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  // vlakno okna je prave ve smycce presunu nebo zmeny velikosti (GUI_INMOVESIZE)
  public static bool InMoveSize(IntPtr hWnd) {
    uint pid; uint tid = GetWindowThreadProcessId(hWnd, out pid);
    GUITHREADINFO info = new GUITHREADINFO(); info.cbSize = Marshal.SizeOf(typeof(GUITHREADINFO));
    if (!GetGUIThreadInfo(tid, ref info)) return false;
    return (info.flags & 0x2) != 0;
  }
}
'@

$repoRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..\..")
$exe = Join-Path $repoRoot "x64\$Config\$App.exe"
if (-not (Test-Path $exe)) { Write-Output "FAIL: $exe neexistuje - nejdriv build"; exit 1 }

# uklid pripadne bezici instance
# (jen nas exe podle cesty - jmeno "Auto" muze mit i cizi program)
Get-Process $App -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe } | Stop-Process -Force -ErrorAction SilentlyContinue

$launchArgs = @()
if ($Backend) { $launchArgs += @("--backend", $Backend) }
if ($Present) { $launchArgs += @("--present", $Present) }
$launchArgs += $AppArgs
# Start-Process spoji argumenty mezerou bez uvozovek - cesta s mezerou by se rozpadla
$launchArgs = @($launchArgs | ForEach-Object { if ($_ -match '\s' -and $_ -notmatch '^".*"$') { '"' + $_ + '"' } else { $_ } })
if ($launchArgs.Count -gt 0) {
    $p = Start-Process -FilePath $exe -WorkingDirectory $repoRoot -ArgumentList $launchArgs -PassThru
} else {
    $p = Start-Process -FilePath $exe -WorkingDirectory $repoRoot -PassThru
}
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
    # .NET bere relativni cestu od sve pracovni slozky (ne od slozky PowerShellu)
    # a do neexistujici slozky neulozi ("obecna chyba GDI+") - skript by spadl
    # a nechal program bezet
    $path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($path)
    $dir = Split-Path -Parent $path
    if ($dir -and -not (Test-Path $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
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

# Kolik bodu se ve stredni casti dvou snimku okna lisi (titulek s citacem
# snimku se meni vzdy, proto se nepocita). Vraci @(rozdilnych, porovnanych);
# porovnanych = 0, kdyz snimky nejdou porovnat.
function Compare-WindowShots([string]$pathA, [string]$pathB) {
    $a = New-Object System.Drawing.Bitmap($pathA)
    $b = New-Object System.Drawing.Bitmap($pathB)
    $different = 0; $compared = 0
    if ($a.Width -eq $b.Width -and $a.Height -eq $b.Height) {
        for ($y = [int]($a.Height * 0.25); $y -lt [int]($a.Height * 0.85); $y += 12) {
            for ($x = [int]($a.Width * 0.2); $x -lt [int]($a.Width * 0.8); $x += 12) {
                $compared++
                if ($a.GetPixel($x, $y).ToArgb() -ne $b.GetPixel($x, $y).ToArgb()) { $different++ }
            }
        }
    }
    $a.Dispose(); $b.Dispose()
    return @($different, $compared)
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

# Tazeni okna: kdyz uzivatel chytne titulek, Windows drzi vlakno okna ve vlastni
# smycce. Simulace na nem nesmi zaviset - obraz se ma menit dal. Okno se "chytne"
# zpravou WM_SYSCOMMAND SC_MOVE (kurzor mysi pritom skoci na titulek okna), behem
# te smycky se poridi dva snimky a porovnaji se; WM_CANCELMODE pak okno pusti.
# Ma smysl jen u programu, ktery se sam hybe (Krychle).
if ($TestDrag) {
    $dragDir = Join-Path $repoRoot ("work\{0:yyyyMMdd}\verify-drag" -f (Get-Date))
    New-Item -ItemType Directory -Force $dragDir | Out-Null
    $shotA = Join-Path $dragDir "$App-tazeni-1.png"
    $shotB = Join-Path $dragDir "$App-tazeni-2.png"
    $hwnd = $p.MainWindowHandle
    if (-not (Set-AppForeground $hwnd)) {
        Write-Output "NEOVERENO: tazeni okna - okno aplikace se nepodarilo dostat do popredi, test se neprovedl"
    }
    else {
        $cursor = New-Object "GLibVerify+POINT"
        [void][GLibVerify]::GetCursorPos([ref]$cursor)
        [void][GLibVerify]::PostMessage($hwnd, 0x0112, [IntPtr]0xF010, [IntPtr]::Zero)   # WM_SYSCOMMAND, SC_MOVE
        Start-Sleep -Milliseconds 600

        # bez tohohle by test nic nedokazoval: krychle se toci vzdy
        if (-not [GLibVerify]::InMoveSize($hwnd)) {
            [void][GLibVerify]::SetCursorPos($cursor.X, $cursor.Y)
            Write-Output "NEOVERENO: tazeni okna - okno do smycky presunu nevstoupilo, test se neprovedl"
        }
        else {
            Save-WindowShot $p $shotA
            Start-Sleep -Milliseconds 700
            $stillDragging = [GLibVerify]::InMoveSize($hwnd)
            Save-WindowShot $p $shotB
            [void][GLibVerify]::PostMessage($hwnd, 0x001F, [IntPtr]::Zero, [IntPtr]::Zero)   # WM_CANCELMODE
            Start-Sleep -Milliseconds 400
            [void][GLibVerify]::SetCursorPos($cursor.X, $cursor.Y)

            if ([GLibVerify]::InMoveSize($hwnd)) {
                Write-Output "FAIL: tazeni okna - okno zustalo ve smycce presunu (chyba skriptu, ne aplikace)"
                try { $p.Kill() } catch {}
                exit 1
            }
            if (-not $stillDragging) {
                Write-Output "NEOVERENO: tazeni okna - smycka presunu skoncila driv, nez se poridil druhy snimek"
            }
            else {
                $cmp = Compare-WindowShots $shotA $shotB
                $different = $cmp[0]; $compared = $cmp[1]
                if ($compared -eq 0) { Write-Output "FAIL: snimky pri tazeni okna nejdou porovnat"; try { $p.Kill() } catch {}; exit 1 }
                if ($different -lt 5) {
                    Write-Output "FAIL: pri tazeni okna se obraz nemeni (rozdilnych bodu $different z $compared) - simulace stoji"
                    try { $p.Kill() } catch {}
                    exit 1
                }
                Write-Output "tazeni okna OK: okno bylo ve smycce presunu a obraz se behem ni menil (rozdilnych bodu $different z $compared)"
            }
        }
    }
}

# Tazeni mysi V OKNE: stisk leveho tlacitka uprostred okna, tah doprava, pusteni.
# Posila se zpravami primo oknu, takze skutecny kurzor uzivatele se nehybe.
# Selze, kdyz tah obraz nezmeni. K tomu vypise tri zjisteni, ktera si vyhodnoti
# volajici podle toho, co ma program delat: jestli se obraz hybal pred kliknutim,
# jestli stoji pri drzenem tlacitku bez pohybu a jestli stoji po pusteni.
if ($TestMouseDrag) {
    $mouseDir = Join-Path $repoRoot ("work\{0:yyyyMMdd}\verify-mouse" -f (Get-Date))
    New-Item -ItemType Directory -Force $mouseDir | Out-Null
    $hwnd = $p.MainWindowHandle
    if (-not (Set-AppForeground $hwnd)) {
        Write-Output "NEOVERENO: tazeni mysi - okno aplikace se nepodarilo dostat do popredi, test se neprovedl"
    }
    else {
        function Get-MouseLParam([int]$x, [int]$y) { return [IntPtr]((($y -band 0xFFFF) -shl 16) -bor ($x -band 0xFFFF)) }
        $shots = @{}
        foreach ($name in @("pred1", "pred2", "drzi1", "drzi2", "tah", "po1", "po2")) { $shots[$name] = Join-Path $mouseDir "$App-mys-$name.png" }
        $x = 400; $y = 300

        Save-WindowShot $p $shots["pred1"]
        Start-Sleep -Milliseconds 500
        Save-WindowShot $p $shots["pred2"]

        [void][GLibVerify]::PostMessage($hwnd, 0x0200, [IntPtr]::Zero, (Get-MouseLParam $x $y))   # WM_MOUSEMOVE
        [void][GLibVerify]::PostMessage($hwnd, 0x0201, [IntPtr]1, (Get-MouseLParam $x $y))        # WM_LBUTTONDOWN
        Start-Sleep -Milliseconds 400
        Save-WindowShot $p $shots["drzi1"]
        Start-Sleep -Milliseconds 500
        Save-WindowShot $p $shots["drzi2"]

        for ($i = 1; $i -le 10; $i++) {
            [void][GLibVerify]::PostMessage($hwnd, 0x0200, [IntPtr]1, (Get-MouseLParam ($x + 12 * $i) $y))   # tah doprava
            Start-Sleep -Milliseconds 30
        }
        Start-Sleep -Milliseconds 300
        Save-WindowShot $p $shots["tah"]

        [void][GLibVerify]::PostMessage($hwnd, 0x0202, [IntPtr]::Zero, (Get-MouseLParam ($x + 120) $y))      # WM_LBUTTONUP
        Start-Sleep -Milliseconds 400
        Save-WindowShot $p $shots["po1"]
        Start-Sleep -Milliseconds 500
        Save-WindowShot $p $shots["po2"]

        $before = Compare-WindowShots $shots["pred1"] $shots["pred2"]
        $held = Compare-WindowShots $shots["drzi1"] $shots["drzi2"]
        $drag = Compare-WindowShots $shots["drzi2"] $shots["tah"]
        $after = Compare-WindowShots $shots["po1"] $shots["po2"]
        Write-Output ("mys: pred kliknutim se obraz meni: {0} (rozdilnych bodu {1} z {2})" -f ($before[0] -ge 5), $before[0], $before[1])
        Write-Output ("mys: pri drzenem tlacitku bez pohybu obraz stoji: {0} (rozdilnych bodu {1})" -f ($held[0] -lt 5), $held[0])
        Write-Output ("mys: po pusteni obraz stoji: {0} (rozdilnych bodu {1})" -f ($after[0] -lt 5), $after[0])
        if ($drag[1] -eq 0) { Write-Output "FAIL: snimky pri tazeni mysi nejdou porovnat"; try { $p.Kill() } catch {}; exit 1 }
        if ($drag[0] -lt 5) {
            Write-Output "FAIL: tah mysi s drzenym tlacitkem obraz nezmenil (rozdilnych bodu $($drag[0]) z $($drag[1]))"
            try { $p.Kill() } catch {}
            exit 1
        }
        Write-Output "tazeni mysi OK: tah s drzenym tlacitkem obraz zmenil (rozdilnych bodu $($drag[0]) z $($drag[1]))"
    }
}

# mereni: titulek nese "FPS: n ||| 1% Low: n ||| ..." aktualizovany 1x/s render vlaknem
$titles = @()
$lows = @()
for ($i = 0; $i -lt $Samples; $i++) {
    $proc = Get-Process -Id $p.Id -ErrorAction SilentlyContinue
    if (-not $proc) { Write-Output "FAIL: proces behem mereni umrel"; exit 1 }
    $t = $proc.MainWindowTitle
    if ($t -match '1% Low: (\d+)') {
        $titles += $t
        $lows += [int]$Matches[1]
    }
    Start-Sleep -Seconds 1
}

$titles | ForEach-Object { Write-Output $_ }

# Bezi opravdu pozadovany backend? Titulek zacina "[<BACKEND>" ("[CUDA]",
# "[DIB]", s auto "[CUDA - auto]" s puntikem). Mereni jineho backendu, nez se
# chtelo, je horsi nez zadne (backlog Engine-15).
if ($Backend) {
    if ($titles.Count -eq 0) {
        # vyslovna volba, ktera nejde spustit: aplikace ukaze okno s chybou
        # a titulek bez FPS - hlasit to jako nespusteny backend
        $now = (Get-Process -Id $p.Id -ErrorAction SilentlyContinue).MainWindowTitle
        Write-Output "FAIL: backend '$Backend' se nespustil (titulek okna: '$now')"
        try { $p.Kill() } catch {}
        exit 1
    }
    # pred zavorkou muze byt jmeno aplikace, za "auto" jmeno prezenteru ("[CUDA · auto · D3D11]")
    $auto = $titles[0] -match '^(\S.* \S+ )?\[[A-Z]+ \S+ auto[\] ]'
    if ($Backend -eq "auto") {
        if (-not $auto) { Write-Output "FAIL: pozadovano auto, titulek rika '$($titles[0])'"; try { $p.Kill() } catch {}; exit 1 }
        Write-Output "backend OK: auto"
    } else {
        $want = $Backend.ToUpperInvariant()
        if ($titles[0] -notmatch ("^(\S.* \S+ )?\[" + $want + "[\] ]") -or $auto) {
            Write-Output "FAIL: pozadovan backend $want (vyslovne), titulek rika '$($titles[0])'"
            try { $p.Kill() } catch {}
            exit 1
        }
        Write-Output "backend OK: bezi $want"
    }
}

# Bezi pozadovany prezenter? Jeho jmeno stoji v titulku posledni v hranate
# zavorce ("[CUDA · D3D11]", "[DIB · auto · GDI]"). Auto se v titulku
# neoznacuje (duvod volby je v logu) - overi se jen, ze nejaky prezenter bezi.
if ($Present) {
    if ($titles.Count -eq 0) {
        Write-Output "FAIL: prezenter '$Present' se nespustil (titulek bez FPS)"
        try { $p.Kill() } catch {}
        exit 1
    }
    $want = if ($Present -eq "auto") { "(GDI|D3D11|D3D12)" } else { "(" + $Present.ToUpperInvariant() + ")" }
    if ($titles[0] -notmatch ("^(\S.* \S+ )?\[[^\]]* " + $want + "\]")) {
        Write-Output "FAIL: pozadovan prezenter $Present, titulek rika '$($titles[0])'"
        try { $p.Kill() } catch {}
        exit 1
    }
    Write-Output "prezenter OK: $($Matches[2])"
}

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
        try { Stop-Process -Id $p.Id -Force -ErrorAction Stop } catch {}
        exit 1
    }
    Start-Sleep -Milliseconds 100
    [void](Send-AppKey $hwnd 0x1B $false)
    Test-CleanExit "ESC shutdown"
} else {
    try { Stop-Process -Id $p.Id -Force -ErrorAction Stop } catch {}
}

if ($lows.Count -eq 0) { Write-Output "FAIL: nenamereno nic (titulek bez FPS stats)"; exit 1 }
$minLowMeasured = ($lows | Measure-Object -Minimum).Minimum
if ($minLowMeasured -lt $MinLow) {
    Write-Output "FAIL: min 1% Low = $minLowMeasured < $MinLow"
    exit 1
}
Write-Output "PASS: min 1% Low = $minLowMeasured (prah $MinLow)"
exit 0
