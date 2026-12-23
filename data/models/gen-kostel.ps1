# Generator .obj modelu kostela pro GLibpp (krizovy pudorys, vez se spici, apsida).
#
# Konvence: y nahoru, delka chramu podel z, fasada s vezi na -z. Vinuti je
# standardni CCW pri pohledu ZVENKU (jako .obj z Blenderu), tedy lic ven -
# presne podle konvence enginu (MeshData.h); model se nacita bez uprav.
#
# POZOR na locale: cislo se MUSI formatovat invariantne, jinak ceska Windows
# napise desetinnou carku a ObjLoader (std::from_chars) to odmitne.

param([string]$Out = "kostel.obj")

# POZOR na typy: zaporne cislo v argumentu (AddBox -3.4 ...) preda PowerShell jako
# text a soucet dvou takovych selze - stred pak vysel 0 a spice veze i cepicky
# rohovych piliru se natahly k z = 0. Proto maji parametry [double] a chyba skript zastavi.
$ErrorActionPreference = "Stop"

$inv = [System.Globalization.CultureInfo]::InvariantCulture
$verts = New-Object System.Collections.Generic.List[string]
$faces = New-Object System.Collections.Generic.List[string]

function fmt($v) { return ([double]$v).ToString("0.0000", $inv) }

function AddV($x, $y, $z) {
    $verts.Add("v " + (fmt $x) + " " + (fmt $y) + " " + (fmt $z)) | Out-Null
    return $verts.Count   # 1-based index, jak to .obj chce
}

function AddF([int[]]$idx) {
    $faces.Add("f " + ($idx -join " ")) | Out-Null
}

function AddGroup($name) { $faces.Add("g $name") | Out-Null }

# ---- kvadr ----
function AddBox([double]$x0, [double]$y0, [double]$z0, [double]$x1, [double]$y1, [double]$z1) {
    $i1 = AddV $x0 $y0 $z0
    $i2 = AddV $x1 $y0 $z0
    $i3 = AddV $x1 $y0 $z1
    $i4 = AddV $x0 $y0 $z1
    $i5 = AddV $x0 $y1 $z0
    $i6 = AddV $x1 $y1 $z0
    $i7 = AddV $x1 $y1 $z1
    $i8 = AddV $x0 $y1 $z1

    AddF @($i1, $i2, $i3, $i4)   # spodek  (-y)
    AddF @($i5, $i8, $i7, $i6)   # vrch    (+y)
    AddF @($i1, $i5, $i6, $i2)   # celo    (-z)
    AddF @($i4, $i3, $i7, $i8)   # zada    (+z)
    AddF @($i2, $i6, $i7, $i3)   # vpravo  (+x)
    AddF @($i1, $i4, $i8, $i5)   # vlevo   (-x)
}

# ---- sedlova strecha, hreben podel Z (kridlo orientovane po z) ----
# POZOR: pudorys se zadava jako (x0, z0, x1, z1) - stejne jako AddPyramid.
# Prvni verze mela (x0, x1, z0, z1) a call sity to prohodily (x vyslo
# -15.8..7 misto symetrickeho) - jednotny order je proti tomu obrana.
function AddGableZ([double]$x0, [double]$z0, [double]$x1, [double]$z1, [double]$yEave, [double]$yRidge) {
    $xc = ($x0 + $x1) * 0.5
    $i1 = AddV $x0 $yEave $z0
    $i2 = AddV $x1 $yEave $z0
    $i3 = AddV $xc $yRidge $z0
    $i4 = AddV $x0 $yEave $z1
    $i5 = AddV $x1 $yEave $z1
    $i6 = AddV $xc $yRidge $z1

    AddF @($i1, $i3, $i2)        # stitova stena -z
    AddF @($i4, $i5, $i6)        # stitova stena +z
    AddF @($i1, $i4, $i6, $i3)   # skos -x
    AddF @($i2, $i3, $i6, $i5)   # skos +x
    AddF @($i1, $i2, $i5, $i4)   # spodek
}

# ---- sedlova strecha, hreben podel X (transept) ----
# pudorys opet (x0, z0, x1, z1)
function AddGableX([double]$x0, [double]$z0, [double]$x1, [double]$z1, [double]$yEave, [double]$yRidge) {
    $zc = ($z0 + $z1) * 0.5
    $i1 = AddV $x0 $yEave $z0
    $i2 = AddV $x0 $yEave $z1
    $i3 = AddV $x0 $yRidge $zc
    $i4 = AddV $x1 $yEave $z0
    $i5 = AddV $x1 $yEave $z1
    $i6 = AddV $x1 $yRidge $zc

    AddF @($i1, $i2, $i3)        # stitova stena -x
    AddF @($i4, $i6, $i5)        # stitova stena +x
    AddF @($i1, $i3, $i6, $i4)   # skos -z
    AddF @($i2, $i5, $i6, $i3)   # skos +z
    AddF @($i1, $i4, $i5, $i2)   # spodek
}

# ---- jehlan (spice vezi, kryci cepicky piliru) ----
function AddPyramid([double]$x0, [double]$z0, [double]$x1, [double]$z1, [double]$yBase, [double]$yApex) {
    $cx = ($x0 + $x1) * 0.5
    $cz = ($z0 + $z1) * 0.5
    $i1 = AddV $x0 $yBase $z0
    $i2 = AddV $x1 $yBase $z0
    $i3 = AddV $x1 $yBase $z1
    $i4 = AddV $x0 $yBase $z1
    $ia = AddV $cx $yApex $cz

    AddF @($i1, $i2, $i3, $i4)   # podstava (-y)
    AddF @($i1, $ia, $i2)
    AddF @($i2, $ia, $i3)
    AddF @($i3, $ia, $i4)
    AddF @($i4, $ia, $i1)
}

# ---- apsida: pulvalec + pulkuzelova strecha, vyklenuta k +z ----
function AddApse([double]$radius, [double]$zc, [double]$y0, [double]$y1, [double]$yApex, [int]$segments) {
    $bottom = @()
    $top = @()
    for ($i = 0; $i -le $segments; $i++) {
        $a = -[Math]::PI * 0.5 + [Math]::PI * $i / $segments
        $x = $radius * [Math]::Sin($a)
        $z = $zc + $radius * [Math]::Cos($a)
        $bottom += (AddV $x $y0 $z)
        $top += (AddV $x $y1 $z)
    }
    $cBottom = AddV 0 $y0 $zc
    $apex = AddV 0 $yApex $zc

    for ($i = 0; $i -lt $segments; $i++) {
        AddF @($bottom[$i], $bottom[$i + 1], $top[$i + 1], $top[$i])   # obvodova stena
        AddF @($cBottom, $bottom[$i + 1], $bottom[$i])                 # podlaha (-y)
        AddF @($apex, $top[$i], $top[$i + 1])                          # kuzelova strecha
    }
}

# =====================================================================
# Kostel: krizovy pudorys, delka podel z, fasada s vezi na -z.
# Rozmery drzi proporce ~ realneho venkovskeho kostela v jednotkach sceny
# (auto je ~4 dlouhe, sloup ~2 vysoky).
# =====================================================================

# --- hlavni chramova lod ---
AddGroup "lod"
AddBox      -4.0 0.0 -8.0   4.0 7.0 10.0
AddGableZ   -4.4      -8.2  4.4 10.2   7.0 11.5

# --- transept (pricne kridlo) - z toho je krizovy pudorys ---
AddGroup "transept"
AddBox      -7.0 0.0  2.0   7.0 6.5  7.5
AddGableX   -7.0       2.0  7.0  7.5  6.5 10.5

# --- apsida za lodi ---
AddGroup "apsida"
AddApse     4.0 10.0  0.0  6.0  9.5  12

# --- vez pred fasadou ---
AddGroup "vez"
AddBox      -3.0 0.0 -14.0   3.0 18.0 -8.0
AddBox      -3.4 18.0 -14.4  3.4 19.4 -7.6    # rimsa zvonice
AddPyramid  -3.4      -14.4  3.4      -7.6  19.4 29.0   # spice

# kriz na spici
AddGroup "kriz"
AddBox      -0.12 29.0 -11.12   0.12 31.4 -10.88
AddBox      -0.75 30.3 -11.06   0.75 30.6 -10.94

# --- portal ve fasade vezi ---
AddGroup "portal"
AddBox      -1.7 0.0 -15.6   1.7 4.0 -14.0
AddGableZ   -2.0      -15.8  2.0      -14.0  4.0 5.4

# --- pilire (opery) podel lodi a na rozich vezi ---
AddGroup "pilire"
$naveZ = @(-6.5, -3.0, 0.5, 8.2)
foreach ($z in $naveZ) {
    foreach ($side in @(-1.0, 1.0)) {
        $xIn = 4.0 * $side
        if ($side -gt 0) { $xOut = $xIn + 0.95 } else { $xOut = $xIn - 0.95 }
        $x0 = [Math]::Min($xIn, $xOut)
        $x1 = [Math]::Max($xIn, $xOut)
        AddBox     $x0 0.0 ($z - 0.5)  $x1 5.0 ($z + 0.5)
        AddPyramid $x0     ($z - 0.5)  $x1     ($z + 0.5)  5.0 5.9
    }
}

# rohove pilire vezi
foreach ($sx in @(-1.0, 1.0)) {
    $xIn = 3.0 * $sx
    if ($sx -gt 0) { $xOut = $xIn + 0.9 } else { $xOut = $xIn - 0.9 }
    $x0 = [Math]::Min($xIn, $xOut)
    $x1 = [Math]::Max($xIn, $xOut)
    AddBox     $x0 0.0 -13.6  $x1 9.0 -12.6
    AddPyramid $x0     -13.6  $x1     -12.6  9.0 10.0
}

# --- rimsa pod strechou lodi ---
AddGroup "rimsa"
AddBox -4.25 6.6 -8.1   4.25 7.0 10.1

# =====================================================================

# Hlavicka BEZ DIAKRITIKY zamerne: tento .ps1 je UTF-8 bez BOM a PowerShell 5.1
# ho cte jako CP1250, takze by se cestina v literalech rozsypala jeste pred
# zapisem (overeno - prvni verze vygenerovala mojibake).
$faceCount = ($faces | Where-Object { $_ -like 'f *' }).Count
$header = @(
    "# Kostel - proceduralne generovany model pro demo scenu GLibpp.",
    "# Generator: data/models/gen-kostel.ps1 - model se da regenerovat/upravit.",
    "#",
    "# Konvence: y nahoru, delka chramu podel z, fasada s vezi na -z.",
    "# Vinuti je CCW zvenku (jako .obj z Blenderu), tedy lic ven - presne podle",
    "# konvence enginu (MeshData.h). Nacita se bez uprav, stejne jako sloup.obj.",
    "#",
    "# Bez vt/vn: ObjLoader je zahazuje a Mesh nese jen pozice, takze se model",
    "# kresli plochym Lambertem - stinovani dela jeho tvar.",
    "#",
    "# Casti: lod, transept (krizovy pudorys), apsida, vez se spici a krizem,",
    "# portal, opere pilire, rimsa. Vrcholu: $($verts.Count), facu: $faceCount",
    "o Kostel"
)

$all = $header + $verts + $faces
[System.IO.File]::WriteAllLines($Out, $all, (New-Object System.Text.UTF8Encoding $false))

Write-Output ("hotovo: {0}" -f $Out)
Write-Output ("vrcholu: {0}" -f $verts.Count)
Write-Output ("facu:    {0}" -f ($faces | Where-Object { $_ -like 'f *' }).Count)
