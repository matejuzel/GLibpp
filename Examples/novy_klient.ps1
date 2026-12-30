# Zalozi noveho klienta enginu ze sablony Examples\Sablona (backlog Engine-17).
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File Examples\novy_klient.ps1 -Jmeno MujKlient
#
# Vytvori Examples\<Jmeno>: kopii projektu a zdrojaku sablony s vlastnim jmenem
# a vlastnimi GUID, a zapise projekt do GLibpp.sln (slozka Klienti). Nic existujiciho neprepise:
# obsazene jmeno je chyba a nezmeni se nic. Nespousti ani nepreklada nic.
param(
    [Parameter(Mandatory = $true)][string]$Jmeno
)
$ErrorActionPreference = 'Stop'

$template = 'Sablona'
$templateGuid = 'A96F3B0E-6C1D-4D52-8B7A-E0C54D1F7A29'
$source = Join-Path $PSScriptRoot $template
$target = Join-Path $PSScriptRoot $Jmeno
$solution = Join-Path (Split-Path $PSScriptRoot -Parent) 'GLibpp.sln'

function Stop-WithMessage([string]$text) { Write-Host "CHYBA: $text"; exit 1 }

# jmeno je zaroven slozka, projekt a exe
if ($Jmeno -cnotmatch '^[A-Za-z][A-Za-z0-9_]{0,63}$') { Stop-WithMessage "jmeno '$Jmeno' - jen pismena bez diakritiky, cislice a podtrzitko, zacina pismenem" }
if ($Jmeno -match '^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])$') { Stop-WithMessage "jmeno '$Jmeno' je ve Windows vyhrazene" }
if (Test-Path -LiteralPath $target) { Stop-WithMessage "slozka $target uz existuje" }

$utf8 = New-Object System.Text.UTF8Encoding($true)
$sln = [IO.File]::ReadAllText($solution)
if ($sln -match ('(?i)= "' + $Jmeno + '",')) { Stop-WithMessage "projekt '$Jmeno' uz v GLibpp.sln je" }

# --- reseni: tytez radky, jake ma sablona, s novym jmenem a GUID ---
$guid = [Guid]::NewGuid().ToString().ToUpperInvariant()
$project = [regex]::Match($sln, '(?m)^Project\("[^"]+"\) = "' + $template + '",.*\r?\nEndProject\r?\n')
$configs = [regex]::Match($sln, '(?m)(^\t\t\{' + $templateGuid + '\}\..*\r?\n)+')
$nested = [regex]::Match($sln, '(?m)^\t\t\{' + $templateGuid + '\} = \{.*\r?\n')   # slozka Klienti v reseni
if (-not $project.Success -or -not $configs.Success -or -not $nested.Success) { Stop-WithMessage 'sablona neni v GLibpp.sln tak, jak ji skript ceka' }
$newProject = $project.Value.Replace($template, $Jmeno).Replace($templateGuid, $guid)
$newConfigs = $configs.Value.Replace($templateGuid, $guid)
# odzadu, at prvni vlozeni neposune druhe
$newSln = $sln.Insert($nested.Index + $nested.Length, $nested.Value.Replace($templateGuid, $guid)).Insert($configs.Index + $configs.Length, $newConfigs).Insert($project.Index + $project.Length, $newProject)

# --- soubory: jen projekt a zdrojaky (vystupy prekladu a .user ne) ---
$files = @("$template.vcxproj", "$template.vcxproj.filters") +
    @(Get-ChildItem -LiteralPath (Join-Path $source 'src') -File -Recurse | ForEach-Object { $_.FullName.Substring($source.Length + 1) })
$filterGuids = @{}
$newGuid = [System.Text.RegularExpressions.MatchEvaluator] {
    param($m)
    $key = $m.Value.ToUpperInvariant()
    if ($key -eq "{$templateGuid}") { return "{$($guid.ToLowerInvariant())}" }
    if (-not $filterGuids.ContainsKey($key)) { $filterGuids[$key] = '{' + [Guid]::NewGuid().ToString() + '}' }
    return $filterGuids[$key]
}
try {
    foreach ($file in $files) {
        $text = [IO.File]::ReadAllText((Join-Path $source $file))
        $text = [regex]::Replace($text, '(?ms)^// \[sablona\]\r?\n.*?^// \[/sablona\]\r?\n', '')
        if ($file -like '*.vcxproj*') { $text = [regex]::Replace($text, '\{[0-9A-Fa-f]{8}(-[0-9A-Fa-f]{4}){3}-[0-9A-Fa-f]{12}\}', $newGuid) }
        $text = $text.Replace($template, $Jmeno)
        $path = Join-Path $target $file.Replace($template, $Jmeno)
        New-Item -ItemType Directory -Force -Path (Split-Path $path -Parent) | Out-Null
        [IO.File]::WriteAllText($path, $text, $utf8)
    }
    [IO.File]::WriteAllText($solution, $newSln, $utf8)
}
catch {
    # slozka pred spustenim neexistovala, je cela nase; reseni se zapisuje posledni
    if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Recurse -Force }
    Stop-WithMessage "zapis se nepovedl, nic nezustalo zalozene: $($_.Exception.Message)"
}

Write-Host "Hotovo: Examples\$Jmeno je v GLibpp.sln."
Write-Host "  kod:     Examples\$Jmeno\src\main.cpp"
Write-Host "  preklad: GLibpp.sln, Debug x64 -> x64\Debug\$Jmeno.exe"
