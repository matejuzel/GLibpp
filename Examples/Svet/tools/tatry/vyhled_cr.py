"""Vyhled od Tater k Beskydum, Jesenikum a Krkonosim pro prohlizec Svet (backlog Funkce-112):
druha, hruba polozka casti sceny "surroundings" kolem okoli z okruh.py.

Kusy 15 x 10 km: vysky jen Copernicus GLO-30 (i s korunami stromu), snimky z pyramidy projektu
terrainviews (cela CR, kousek Polska a Slovenska), jinde barva odhadnuta z vysky a sklonu.
Kde vysky nejsou, je rovina. Nic nestahuje a zdrojova data jen cte.

  <terrainviews>/.venv/Scripts/python.exe vyhled_cr.py <nova slozka> --okoli <slozka z okruh.py>

Hotove soubory se preskoci.
"""
import argparse
import json
import sys
import time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
import rasterio
from PIL import Image
from rasterio.enums import Resampling
from rasterio.transform import from_origin
from rasterio.vrt import WarpedVRT
from rasterio.warp import transform_bounds
from scipy import ndimage

sys.path.insert(0, str(Path(__file__).resolve().parent))
import okruh  # noqa: E402
from okruh import CENTER, DATA, NODATA, OUTSIDE, PROJECT, slope_of  # noqa: E402
from presna_sit import read_ply, write_glmesh  # noqa: E402

LEFT, TOP, RIGHT, BOTTOM = -670000, -960000, -280000, -1240000   # S-JTSK; okoli lezi v jihovychodnim rohu
CHUNK = (15000, 10000)
STEP = 40                 # m, mrizka vysek
PLAIN = 200.0             # m, rovina tam, kde vysky nejsou
SKIRT = 60.0              # m
WORKERS = 6
# slozka, krok mrizky, odchylka na zlomech a na planich (m)
LEVELS = (("blizko", 40, 5.0, 14.0), ("daleko", 80, 15.0, 30.0))
COARSE = 20               # m na bod, v tom se snimek sklada a doplnuje odhadem
COARSE_TEXTURES = ((20, "_r20.jpg"), (40, "_r40.jpg"))      # m na bod; maji je vsechny kusy
FINE_TEXTURES = ((2, ".jpg"), (4, "_r4.jpg"), (8, "_r8.jpg"))   # jen kde jsou snimky
LEAST_PICTURED = 0.02     # pod timto podilem snimku kus jemne textury nema
HEIGHT_BINS = np.arange(200, 1600, 100)
SLOPE_BINS = np.array([0.03, 0.07, 0.15, 0.3, 0.5])


def chunks():
    """(jmeno, (zapad, jih, vychod, sever)) kusu, ktere nepatri okoli"""
    for row in range((TOP - BOTTOM) // CHUNK[1]):
        for column in range((RIGHT - LEFT) // CHUNK[0]):
            west, north = LEFT + column * CHUNK[0], TOP - row * CHUNK[1]
            if west < okruh.LEFT or north > okruh.TOP:
                yield f"cr_{column:02d}_{row:02d}", (west, north - CHUNK[1], west + CHUNK[0], north)


def cut(array, box, step):
    """vyrez pole cele oblasti s krokem step"""
    west, south, east, north = box
    return array[(TOP - north) // step:(TOP - south) // step, (west - LEFT) // step:(east - LEFT) // step]


# ---- vysky ----

def copernicus(path):
    """(radek, sloupec, vysky) jednoho stupne v mrizce oblasti"""
    with rasterio.open(path) as source:
        west, south, east, north = transform_bounds(source.crs, "EPSG:5514", *source.bounds)
        left, right = max(0, int((west - LEFT) // STEP)), min((RIGHT - LEFT) // STEP, int((east - LEFT) // STEP) + 1)
        top, bottom = max(0, int((TOP - north) // STEP)), min((TOP - BOTTOM) // STEP, int((TOP - south) // STEP) + 1)
        if right <= left or bottom <= top:
            return 0, 0, np.zeros((0, 0), np.float32)
        with WarpedVRT(source, crs="EPSG:5514", transform=from_origin(LEFT + left * STEP, TOP - top * STEP, STEP, STEP),
                       width=right - left, height=bottom - top, resampling=Resampling.bilinear, nodata=NODATA) as warped:
            return top, left, warped.read(1)


def make_heights(out, around, pool):
    target = out / "vysky.tif"
    if target.exists():
        return
    whole = np.full(((TOP - BOTTOM) // STEP, (RIGHT - LEFT) // STEP), np.nan, np.float32)
    for top, left, part in pool.map(copernicus, sorted((DATA / "source/copernicus/GLO30").glob("*.tif"))):
        place = whole[top:top + part.shape[0], left:left + part.shape[1]]
        use = np.isnan(place) & (part > -500) & (part != 0)
        place[use] = part[use]
    # uvnitr okoli jeho vysky, at site na hranici navazou; zbytek se posune na jeho uroven
    with rasterio.open(around / "vysky.tif") as source:
        inner = source.read(1, out_shape=((okruh.TOP - okruh.BOTTOM) // STEP, (okruh.RIGHT - okruh.LEFT) // STEP),
                            resampling=Resampling.average)
    place = cut(whole, (okruh.LEFT, okruh.BOTTOM, okruh.RIGHT, okruh.TOP), STEP)
    rim = np.ones(inner.shape, bool)
    rim[4000 // STEP:, 4000 // STEP:] = False
    shift = float(np.nanmedian((inner - place)[rim]))
    whole += shift
    place[:] = inner
    missing = np.isnan(whole)
    print(f"  posun na okoli {shift:+.1f} m, rovina misto chybejicich vysek {missing.mean():.1%}", flush=True)
    if missing.any():
        every = 10
        distance, nearest = ndimage.distance_transform_edt(missing[::every, ::every], return_indices=True)
        edge = ndimage.gaussian_filter(whole[::every, ::every][tuple(nearest)], 8)
        plain = PLAIN + (edge - PLAIN) * np.exp(-distance * every * STEP / 5000.0)   # at na kraji neni stena
        plain = ndimage.zoom(plain.astype(np.float32), every, order=1, grid_mode=True, mode="nearest")
        whole[missing] = plain[missing]
    part = out / "vysky.part.tif"
    with rasterio.open(part, "w", driver="GTiff", width=whole.shape[1], height=whole.shape[0], count=1, dtype="float32",
                       crs="EPSG:5514", transform=from_origin(LEFT, TOP, STEP, STEP), nodata=NODATA, tiled=True) as file:
        file.write(whole, 1)
    part.replace(target)


def make_wider(out):
    """vysky_sirsi.tif: s okrajem navic, site krajnich kusu ctou i za hranici oblasti"""
    target = out / "vysky_sirsi.tif"
    if target.exists():
        return
    margin = 100   # bodu mrizky
    with rasterio.open(out / "vysky.tif") as source:
        heights, profile = np.pad(source.read(1), margin, mode="edge"), source.profile
    profile.update(width=heights.shape[1], height=heights.shape[0],
                   transform=from_origin(LEFT - margin * STEP, TOP + margin * STEP, STEP, STEP))
    part = out / "vysky_sirsi.part.tif"
    with rasterio.open(part, "w", **profile) as file:
        file.write(heights, 1)
    part.replace(target)


# ---- snimky ----

def pictures():
    """[(soubor, obalka)] snimku 16 m na bod v oblasti"""
    folder = DATA / "derived/ortho/pyr/r16"
    index = json.loads((folder / "index.json").read_text(encoding="utf-8"))
    found = []
    for block in index["blocks"]:
        box = [round(value) for value in block["bbox"]]
        if box[0] < RIGHT and box[2] > LEFT and box[1] < TOP and box[3] > BOTTOM:
            found.append((str(folder / f"{block['block']}.jpg"), box))
    return found


def gap(picture):
    """kde snimek neni: vyplnova barva pyramidy a bily okraj statniho snimku"""
    from ortho_blocks import FILL
    empty = (np.abs(picture.astype(np.int16) - FILL).max(axis=2) <= 3) | (picture.min(axis=2) >= 250)
    return ndimage.binary_dilation(ndimage.binary_opening(empty, iterations=2), iterations=3)


def read_picture(file, size):
    with Image.open(file) as image:
        return np.asarray(image.convert("RGB").resize(size, Image.BILINEAR))


def color_sums(job):
    """soucty barev podle vysky a sklonu z casti snimku"""
    out, files = job
    sys.path.insert(0, str(PROJECT / "tools"))
    total = np.zeros((len(HEIGHT_BINS) + 1, len(SLOPE_BINS) + 1, 4))
    with rasterio.open(out / "vysky.tif") as source:
        for file, box in files:
            row, column = (TOP - box[3]) // STEP, (box[0] - LEFT) // STEP
            window = ((max(row, 0), (TOP - box[1]) // STEP), (max(column, 0), (box[2] - LEFT) // STEP))
            heights = source.read(1, window=window)
            if min(heights.shape) < 3 or not Path(file).exists():
                continue
            colors = read_picture(file, heights.shape[::-1])
            use = ~gap(colors)
            band, steep = np.digitize(heights, HEIGHT_BINS), np.digitize(slope_of(heights, STEP), SLOPE_BINS)
            np.add.at(total, (band[use], steep[use]), np.column_stack([colors[use], np.ones(use.sum())]))
    return total


def near_surroundings(box):
    """podil barev okoli v mrizce STEP: na jeho hranici 1, s vzdalenosti dozniva, at neni videt zlom"""
    x = np.arange(box[0], box[2], STEP) + STEP / 2
    y = np.arange(box[3], box[1], -STEP) - STEP / 2
    distance = np.hypot(np.maximum(okruh.LEFT - x, 0)[None, :], np.maximum(y - okruh.TOP, 0)[:, None])
    return np.exp(-(distance / 30000.0) ** 2)[..., None]


def make_picture(job):
    name, box, out, files, table, near_table = job
    last = out / "snimky" / (name + COARSE_TEXTURES[-1][1])
    if last.exists():
        return 0.0
    sys.path.insert(0, str(PROJECT / "tools"))
    west, south, east, north = box
    step = COARSE
    picture = np.zeros((CHUNK[1] // step, CHUNK[0] // step, 3), np.uint8)
    missing = np.ones(picture.shape[:2], bool)
    for file, (left, bottom, right, top) in files:
        if not Path(file).exists():
            continue
        colors = read_picture(file, ((right - left) // step, (top - bottom) // step))
        use = ~gap(colors)
        row, column = (north - top) // step, (left - west) // step
        inside = np.s_[max(0, -row):picture.shape[0] - row, max(0, -column):picture.shape[1] - column]
        place = np.s_[max(0, row):row + colors.shape[0], max(0, column):column + colors.shape[1]]
        colors, use = colors[inside], use[inside] & missing[place]
        picture[place][use] = colors[use]
        missing[place] &= ~use
    cover = None
    if missing.any():
        with rasterio.open(out / "vysky.tif") as source:
            heights = cut(source.read(1), box, STEP)
        guess = table[np.digitize(heights, HEIGHT_BINS), np.digitize(slope_of(heights, STEP), SLOPE_BINS)]
        near = near_table[np.digitize(heights, okruh.HEIGHT_BINS), np.digitize(slope_of(heights, STEP), okruh.SLOPE_BINS)]
        share = near_surroundings(box)
        guess = ndimage.gaussian_filter(guess * (1 - share) + near * share, (1.5, 1.5, 0))
        guess = np.asarray(Image.fromarray(np.clip(guess, 0, 255).astype(np.uint8)).resize(picture.shape[1::-1], Image.BILINEAR))
        # prechod snimku do odhadu rozmazany asi 400 m
        cover = ndimage.uniform_filter(ndimage.binary_dilation(missing, iterations=10).astype(np.float32), 21)
        cover = np.maximum(cover, missing)[..., None]
        picture = (picture * (1 - cover) + guess * cover).astype(np.uint8)
    if missing.mean() < 1 - LEAST_PICTURED:
        save(fine_picture(box, files, picture, cover), out, name, FINE_TEXTURES)
    save(picture, out, name, COARSE_TEXTURES)
    return float(missing.mean())


def fine_picture(box, files, picture, cover):
    """tentyz snimek v nejjemnejsim kroku; kde prechazi do odhadu (cover), je z hrubeho"""
    step = FINE_TEXTURES[0][0]
    fine = np.array(Image.fromarray(picture).resize((CHUNK[0] // step, CHUNK[1] // step), Image.BILINEAR))
    share = None
    if cover is not None:
        share = np.asarray(Image.fromarray((cover[..., 0] * 255).astype(np.uint8)).resize(fine.shape[1::-1], Image.BILINEAR))
    for file, (left, bottom, right, top) in files:
        file = Path(file.replace("/r16", f"/r{step}").replace("\\r16", f"\\r{step}"))
        if not file.exists():
            continue
        colors = read_picture(file, ((right - left) // step, (top - bottom) // step))
        row, column = (box[3] - top) // step, (left - box[0]) // step
        inside = np.s_[max(0, -row):fine.shape[0] - row, max(0, -column):fine.shape[1] - column]
        place = np.s_[max(0, row):row + colors.shape[0], max(0, column):column + colors.shape[1]]
        colors = colors[inside]
        if share is None or not share[place].any():
            fine[place] = colors
            continue
        weight = share[place][..., None].astype(np.uint16)
        mixed = (colors * (255 - weight) + fine[place] * weight) // 255
        # pod castecnym prechodem uz hruby snimek odhad obsahuje, cisty snimek je jen tam, kde prechod neni
        fine[place] = np.where(weight == 0, colors, mixed).astype(np.uint8)
    return fine


def save(picture, out, name, textures):
    image = Image.fromarray(picture)
    for meters, suffix in textures:
        size = (CHUNK[0] // meters, CHUNK[1] // meters)
        if image.size != size:
            image = image.resize(size, Image.BOX)   # z predchozi, jemnejsi
        part = out / "snimky" / (name + suffix + ".part")
        image.save(part, "JPEG", quality=88)
        part.replace(out / "snimky" / (name + suffix))


# ---- site ----

def make_mesh(job):
    name, box, out, (folder, step, error, flat_error) = job
    target = out / folder / f"{name}.glmesh"
    if target.exists():
        return folder, int(np.fromfile(target, "<u4", 6)[5]) // 3
    sys.path.insert(0, str(PROJECT / "tools"))
    from dem_to_tin import build_block
    adapt = {"flat_error": flat_error, "feature_sigma": 3.0 * step, "smooth": 6.0 * step,
             "curv": [0.06 / step, 0.15 / step], "grow": 2.0 * step}
    work = out / "_ply"
    work.mkdir(exist_ok=True)
    build_block(out / "vysky_sirsi.tif", f"{folder}_{name}", box, step, error, SKIRT, CENTER, work, False, adapt)
    ply = work / f"{folder}_{name}.ply"
    vertices, triangles = read_ply(ply)
    ply.unlink()
    west, south, east, north = box
    u = (vertices[:, 0] + CENTER[0] - west) / (east - west)
    v = (north - vertices[:, 1] - CENTER[1]) / (north - south)
    half_u, half_v = 0.5 * COARSE_TEXTURES[-1][0] / CHUNK[0], 0.5 * COARSE_TEXTURES[-1][0] / CHUNK[1]
    part = target.with_suffix(".part")
    write_glmesh(part, np.column_stack([vertices[:, 0], vertices[:, 2], -vertices[:, 1]]),
                 np.column_stack([np.clip(u, half_u, 1 - half_u), np.clip(v, half_v, 1 - half_v)]), triangles)
    part.replace(target)
    return folder, len(triangles)


# ---- popis ----

def write_description(out, names):
    step = 250
    rows, columns = (TOP - BOTTOM) // step, (RIGHT - LEFT) // step
    with rasterio.open(out / "vysky.tif") as source:
        fine = ndimage.maximum_filter(source.read(1), 7)   # 280 m, at mezi vzorky nic neunikne
    heights = fine[np.ix_(((np.arange(rows) + 0.5) * step / STEP).astype(int), ((np.arange(columns) + 0.5) * step / STEP).astype(int))]
    cut(heights, (okruh.LEFT, okruh.BOTTOM, okruh.RIGHT, okruh.TOP), step)[:] = OUTSIDE   # tam kameru drzi okoli
    lines = ["# nejvyssi mista vyhledu, radek 0 = sever",
             f"grid {columns} {rows} {step} {LEFT - CENTER[0]:.2f} {CENTER[1] - TOP:.2f}"]
    lines += [" ".join(f"{height:.0f}" for height in row) for row in heights]
    (out / "vysky.txt").write_text("\n".join(lines) + "\n", encoding="ascii")
    lines = ["# vyhled z Tater do CR (vyhled_cr.py); vysky Copernicus GLO-30; snimky CUZK, UGKK SR (CC BY 4.0), GUGiK",
             f"bounds {LEFT - CENTER[0]:.2f} {CENTER[1] - TOP:.2f} {RIGHT - CENTER[0]:.2f} {CENTER[1] - BOTTOM:.2f}"]
    lines += [f"block {name}" for name in names]
    (out / "scena.txt").write_text("\n".join(lines) + "\n", encoding="ascii")


def main():
    arguments = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    arguments.add_argument("slozka", type=Path)
    arguments.add_argument("--okoli", type=Path, required=True)
    options = arguments.parse_args()
    out = options.slozka
    for folder in ["snimky"] + [level[0] for level in LEVELS]:
        (out / folder).mkdir(parents=True, exist_ok=True)
    wanted = list(chunks())
    start = time.time()
    with ProcessPoolExecutor(WORKERS) as pool:
        make_heights(out, options.okoli, pool)
        make_wider(out)
        print(f"vysky hotove, {time.time() - start:.0f} s", flush=True)
        files = pictures()
        total = sum(pool.map(color_sums, [(out, files[i::WORKERS]) for i in range(WORKERS)]))
        for channel in range(4):   # nektere prihradky jsou prazdne
            total[..., channel] = ndimage.gaussian_filter(total[..., channel], 0.7) + 1e-9
        table = total[..., :3] / total[..., 3:]
        near_table = np.load(options.okoli / "barvy.npy")
        jobs = []
        for name, box in wanted:
            near = [(file, b) for file, b in files if b[0] < box[2] and b[2] > box[0] and b[1] < box[3] and b[3] > box[1]]
            jobs.append((name, box, out, near, table, near_table))
        guessed = np.mean(list(pool.map(make_picture, jobs)))
        print(f"snimky hotove, odhadnuta barva {guessed:.0%}, {time.time() - start:.0f} s", flush=True)
        totals = {}
        for folder, triangles in pool.map(make_mesh, [(name, box, out, level) for level in LEVELS for name, box in wanted]):
            totals[folder] = totals.get(folder, 0) + triangles
        print(f"site hotove {totals}, {time.time() - start:.0f} s", flush=True)
    write_description(out, [name for name, _ in wanted])
    print(f"{len(wanted)} kusu, {time.time() - start:.0f} s")


if __name__ == "__main__":
    main()
