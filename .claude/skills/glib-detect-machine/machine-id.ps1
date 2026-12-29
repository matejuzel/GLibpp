# Identifikace stroje, na kterem bezi tato session, a dusledky pro praci v repu
# GLibpp. Primarni klic je model CPU (nejcistsi rozliseni obou znamych stroju);
# COMPUTERNAME a ostatni udaje jsou doplnkove a MERI se, netvrdi se z tabulky.
#
# Pozn.: ASCII bez diakritiky zamerne (stejne jako check-encoding.ps1) - .ps1
# soubory nemaji BOM a diakritika by se v CP1250 konzoli rozsypala.
#   -CpuOverride "...": jen pro SELFTEST vystupnich vetvi (predstira jiny CPU),
#   nikdy nepouzivat pro skutecnou identifikaci stroje.
param([switch]$Json, [switch]$Raw, [string]$CpuOverride)

$ErrorActionPreference = "Stop"
$repoRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..\..")

# ---- 1) posbirat fingerprint ----

$cpu  = Get-CimInstance Win32_Processor | Select-Object -First 1
$cs   = Get-CimInstance Win32_ComputerSystem
$gpus = @(Get-CimInstance Win32_VideoController)
$encl = Get-CimInstance Win32_SystemEnclosure | Select-Object -First 1

$fp = [ordered]@{
    computerName = $env:COMPUTERNAME
    cpu          = $(if ($CpuOverride) { $CpuOverride } else { $cpu.Name.Trim() })
    cores        = $cpu.NumberOfCores
    threads      = $cpu.NumberOfLogicalProcessors
    ramGB        = [math]::Round($cs.TotalPhysicalMemory / 1GB)
    model        = "$($cs.Manufacturer) $($cs.Model)".Trim()
    chassis      = $(if ($encl.ChassisTypes -contains 10 -or $encl.ChassisTypes -contains 9 -or $encl.ChassisTypes -contains 8) { "notebook" } else { "desktop" })
    gpus         = @($gpus | ForEach-Object { $_.Name })
    refreshHz    = @($gpus | Where-Object { $_.CurrentRefreshRate } | ForEach-Object { $_.CurrentRefreshRate })
    resolution   = @($gpus | Where-Object { $_.CurrentHorizontalResolution } | ForEach-Object { "$($_.CurrentHorizontalResolution)x$($_.CurrentVerticalResolution)" })
    cudaPath13_1 = $env:CUDA_PATH_V13_1
    hipPath      = $env:HIP_PATH
    vulkanSdk    = $env:VULKAN_SDK
}

# ---- 2) detekce CUDA presne jako GlibCuda.props (PropertyGroup CudaDetection) ----
# GlibHasCuda == true  <=>  existuje "CUDA 13.1.props" v BuildCustomizations
#                           A  CUDA_PATH_V13_1 je neprazdna. Obe podminky nutne.

$cudaProps = @()
foreach ($root in @("C:\Program Files\Microsoft Visual Studio\2022",
                    "C:\Program Files (x86)\Microsoft Visual Studio\2022")) {
    if (Test-Path $root) {
        $cudaProps += @(Get-ChildItem -Path $root -Filter "CUDA 13.1.props" -Recurse -ErrorAction SilentlyContinue |
                        Where-Object { $_.DirectoryName -match 'BuildCustomizations' } |
                        Select-Object -ExpandProperty FullName)
    }
}
$hasProps   = $cudaProps.Count -gt 0
$hasEnv     = -not [string]::IsNullOrEmpty($env:CUDA_PATH_V13_1)
$hasCuda    = $hasProps -and $hasEnv
$fp.cudaVsProps = $cudaProps
$fp.glibHasCuda = $hasCuda

# ---- 3) ktery backend si VYBIRA konfigurace (jina vec nez dostupnost) ----
# Od Engine-15 se backend voli pri startu: [render] backend v glibpp.ini
# (auto | dib | cuda; chybi = auto), prikazova radka --backend ho prebije.
# Demo spoustene z korene repa cte glibpp.ini v koreni.

$ini = Join-Path $repoRoot "glibpp.ini"
$selected = "auto"
if (Test-Path $ini) {
    $section = ""
    foreach ($line in Get-Content $ini) {
        if ($line -match '^\s*\[(\w+)\]') { $section = $Matches[1]; continue }
        if ($section -eq "render" -and $line -match '^\s*backend\s*=\s*(\w+)') { $selected = $Matches[1].ToLower() }
    }
}
$fp.selectedBackend = $selected

# ---- 4) tabulka znamych stroju ----
# Klic = regex na model CPU. Do 'known' patri jen to, co je OVERENE; vse ostatni
# se bere z meraneho fingerprintu vyse. Novy stroj => doplnit radek sem.

$machines = @(
    @{
        id      = "LAPTOP-5825U"
        match   = '5825U'
        desc    = "Dell Vostro 5625, notebook - kazdodenni vyvoj a MERICI baseline"
        verified= "2026-08-31 (COMPUTERNAME HOLESOVICKYLOKA, 8C/16T, 32 GB, 2560x1440 @ 60 Hz, gfx90c)"
        gpuNote = "AMD Radeon iGPU gfx90c (Vega 8, GCN 5.1, 8 CU) - zadna NVIDIA"
        minLow  = 52
        notes   = @(
            "Tento stroj je perf BASELINE pro frame budget (viz .claude/rules/render-a-assety.md).",
            "Vsync strop je 60 FPS (DwmFlush na 60Hz panelu) - 'FPS: 60' znamena STROP, ne rychlost.",
            "Cisla v .claude/rules/backend-cuda.md oznacena '~200 Hz monitor' jsou z DESKTOPU - neporovnavat s temito.",
            "Vulkan 1.3 a OpenCL 2.0 funkci; HIP/ROCm nainstalovano, ale gfx90c neni ROCm-capable.",
            "Rozvaha k druhemu GPU backendu na tomto HW: docs/analyzy/2026-08-31-amd-backend.md"
        )
    },
    @{
        id      = "DESKTOP-9700X"
        match   = '9700X'
        desc    = "stolni masina - Ryzen 7 9700X + RTX 5070 Ti 16GB, 64 GB DDR5, 2560x1080 @ 199 Hz"
        verified= "2026-12-23 (COMPUTERNAME STOLAK, 8C/16T, 62 GB, 2560x1080 @ 199 Hz, RTX 5070 Ti, CUDA 13.1)"
        gpuNote = "NVIDIA RTX 5070 Ti - jediny stroj, kde ma smysl CUDA backend"
        # zmereny zdravy stav (Debug): FPS ~190-200, 1% Low ~95-105 -> prah 90
        minLow  = 90
        notes   = @(
            "Vsechna CUDA cisla v .claude/rules/backend-cuda.md pochazeji odsud (~200 Hz monitor).",
            "Zdrave (Debug, mereno 2026-08-08): FPS ~190-200, 1% Low ~95-105. Pod ~90 = vynechane kompozice.",
            "Mereno 2026-12-23 (Debug, CUDA): demo a priklady FPS 200, 1% Low 176-191; Tatry 1% Low ~100 (Chyba-28).",
            "DIB cisla z tohoto stroje nejsou srovnatelna s baseline notebookem."
        )
    }
)

$hit = $null
foreach ($m in $machines) { if ($fp.cpu -match $m.match) { $hit = $m; break } }

# ---- 5) vystup ----

if ($Json) {
    $out = [ordered]@{ machineId = $(if ($hit) { $hit.id } else { "UNKNOWN" }); fingerprint = $fp }
    $out | ConvertTo-Json -Depth 6
    exit $(if ($hit) { 0 } else { 3 })
}

if ($Raw) { $fp.GetEnumerator() | ForEach-Object { "{0,-16} {1}" -f $_.Key, ($_.Value -join ' | ') }; exit 0 }

$hz = $(if ($fp.refreshHz.Count) { ($fp.refreshHz | Measure-Object -Maximum).Maximum } else { 0 })

Write-Output "=== Stroj ==="
if ($hit) {
    Write-Output ("ID           : {0}  (znamy)" -f $hit.id)
    Write-Output ("Popis        : {0}" -f $hit.desc)
    Write-Output ("Overeno      : {0}" -f $hit.verified)
} else {
    Write-Output "ID           : UNKNOWN  <-- tento stroj neni v tabulce v machine-id.ps1"
}
Write-Output ("COMPUTERNAME : {0}" -f $fp.computerName)
Write-Output ("CPU          : {0} ({1}C/{2}T)" -f $fp.cpu, $fp.cores, $fp.threads)
Write-Output ("GPU          : {0}" -f ($fp.gpus -join ' | '))
if ($hit) { Write-Output ("               {0}" -f $hit.gpuNote) }
Write-Output ("RAM          : {0} GB   Sasi: {1}   Model: {2}" -f $fp.ramGB, $fp.chassis, $fp.model)
Write-Output ("Displej      : {0} @ {1} Hz" -f (($fp.resolution | Select-Object -Unique) -join ' | '), (($fp.refreshHz | Select-Object -Unique) -join ' | '))

Write-Output ""
Write-Output "=== Dusledky pro praci v tomto repu ==="

if ($hasCuda) {
    Write-Output ("Backend      : DIB + CUDA. GLIB_HAS_CUDA bude definovano (props: {0}, CUDA_PATH_V13_1: {1})" -f $cudaProps[0], $env:CUDA_PATH_V13_1)
} else {
    $why = @()
    if (-not $hasProps) { $why += "chybi 'CUDA 13.1.props' v BuildCustomizations" }
    if (-not $hasEnv)   { $why += "chybi env CUDA_PATH_V13_1" }
    Write-Output ("Backend      : DIB ONLY - GLIB_HAS_CUDA nebude definovano ({0})" -f ($why -join ", "))
    Write-Output "               backend = cuda (nebo --backend cuda) zde skonci chybou pri startu; auto vybere DIB"
}
Write-Output ("Vybrano      : backend = {0} ([render] v glibpp.ini v koreni repa; --backend ho prebije)" -f $fp.selectedBackend)
if ($fp.selectedBackend -eq "cuda" -and -not $hasCuda) {
    Write-Output "               !!! nesoulad: binarka tu CUDA nema - demo se se 'cuda' nespusti"
}

if ($hz -gt 0) {
    Write-Output ("Vsync strop  : ~{0} FPS (DwmFlush) - FPS na teto hodnote znamena STROP, ne rychlost" -f $hz)

    # Prah 1% Low pro NEZNAMY stroj. Poznamka k presnosti: 1% Low NEROSTE
    # linearne s refresh rate - na 60Hz notebooku je zdravy podil 52/60 = 0.87,
    # ale na 199Hz desktopu je zmerene zdrave 1% Low ~95-105 pri ~195 FPS,
    # tedy podil jen ~0.5 (viz tabulka ve verifier-gui/SKILL.md). Vyssi refresh
    # necha driv vyniknout jednotlivym vynechanym kompozicim.
    # Proto: u ZNAMEHO stroje se bere zmerene minLow z tabulky, tenhle podil je
    # jen hruby zachranny odhad, ktery se ma po prvnim mereni nahradit.
    $kGateRatioFallback = 0.5
    $suggest = [math]::Floor($hz * $kGateRatioFallback)
    # 52 = default -MinLow ve verify.ps1; cokoli jineho se musi predat explicitne
    $kVerifyDefaultMinLow = 52

    if ($hit -and $hit.minLow -gt 0) {
        if ($hit.minLow -eq $kVerifyDefaultMinLow) {
            Write-Output ("Verifier gate: default -MinLow {0} je pro tento stroj spravny (zmereno)" -f $hit.minLow)
        } else {
            Write-Output ("Verifier gate: pouzij -MinLow {0} (zmereno pro tento stroj);" -f $hit.minLow)
            Write-Output ("               default {0} by zde propustil i regresi" -f $kVerifyDefaultMinLow)
        }
    } elseif ($suggest -gt 52) {
        Write-Output ("Verifier gate: default -MinLow 52 je zde PRILIS NIZKY (projde skoro cokoli);" -f $hz)
        Write-Output ("               pro {0} Hz panel pouzij ~ -MinLow {1}" -f $hz, $suggest)
    } else {
        Write-Output ("Verifier gate: pro {0} Hz panel odpovida ~ -MinLow {1} (default 52)" -f $hz, $suggest)
    }
}

if ($hit) {
    Write-Output ""
    Write-Output "=== Poznamky ke stroji ==="
    foreach ($n in $hit.notes) { Write-Output ("- {0}" -f $n) }
    exit 0
}

Write-Output ""
Write-Output "=== Neznamy stroj: co udelat ==="
Write-Output "1) Pridej radek do tabulky `$machines v .claude/skills/glib-detect-machine/machine-id.ps1"
Write-Output "   (klic = regex na model CPU, plus desc/gpuNote/minLow/notes)."
Write-Output "2) U jiz zalozeneho radku s 'NEOVERENO' doplnu realne hodnoty z vystupu vyse."
Write-Output "3) Dokud stroj neni v tabulce, NEPOROVNAVEJ jeho FPS s cisly v .claude/rules/."
exit 3
