"""Siroke okoli Tater pro prohlizec Svet (backlog Funkce-108): cast sceny "surroundings".

Kolem podrobneho terenu (sada bloku tatry_1m projektu terrainviews) slozi kusy 10 x 8 km:
vysky z laseru po 5 m (UGKK SR), kde nejsou, z Copernicus GLO-30 navazaneho na laser; snimky
z hotove pyramidy, pak ze stazenych polskych listu a jinde barva odhadnuta z vysky a sklonu.
Site jsou presne podle clenitosti (dem_to_tin.py). Nic nestahuje a zdrojova data jen cte.

  <terrainviews>/.venv/Scripts/python.exe okruh.py <nova slozka> [--casti vysky snimky site popis]

Casti na sebe navazuji a jdou pustit zvlast; hotove kusy se preskoci.
"""
import argparse
import json
import re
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
from rasterio.windows import from_bounds
from scipy import ndimage

sys.path.insert(0, str(Path(__file__).resolve().parent))
from presna_sit import read_ply, write_glmesh  # noqa: E402

PROJECT = Path("C:/www/other/Projects/terrainviews")
DATA = Path("E:/terrainviews-data")
DEM = DATA / "derived/dem"
DETAILED = "tatry_1m"                       # tohle uz kresli "terrain"
LASER = (DETAILED, "spis_tatry_1m", "tatry_sire_sk_1m")
WORKERS = 6

LEFT, TOP, RIGHT, BOTTOM = -430000, -1120000, -280000, -1240000   # S-JTSK
CELL = (2500, 2000)                         # blok terrainviews
CHUNK = (10000, 8000)
CENTER = (-348750.0, -1179000.0)            # stred sceny, stejny jako u podrobneho terenu
STEP = 5                                    # m, mrizka vysek
NODATA = -9999.0
OUTSIDE = -1000.0                           # vyskova mrizka tam, kde kameru drzi podrobny teren

# slozka, krok mrizky, odchylka na zlomech a na planich (m); None = vsude stejna
LEVELS = (("blizko", 5, 1.5, 6.0), ("stred", 10, 4.0, 14.0), ("daleko", 20, 12.0, None))
TEXTURES = ((2, ".jpg"), (4, "_r4.jpg"), (8, "_r8.jpg"), (16, "_r16.jpg"))   # m na bod


def chunks():
    """(jmeno, (zapad, jih, vychod, sever)) vsech kusu"""
    for row in range((TOP - BOTTOM) // CHUNK[1]):
        for column in range((RIGHT - LEFT) // CHUNK[0]):
            west = LEFT + column * CHUNK[0]
            north = TOP - row * CHUNK[1]
            yield f"okoli_{column:02d}_{row:02d}", (west, north - CHUNK[1], west + CHUNK[0], north)


def cells(box):
    west, south, east, north = box
    for top in range(north, south, -CELL[1]):
        for left in range(west, east, CELL[0]):
            yield left, top - CELL[1], left + CELL[0], top


def detailed_cells():
    found = set()
    for path in (DEM / DETAILED).glob("*.tif"):
        with rasterio.open(path) as source:
            found.add((round(source.bounds.left), round(source.bounds.bottom)))
    return found


# ---- vysky ----

def laser(box):
    """Vysky z laseru prumerovane na STEP, NaN = nejsou."""
    west, south, east, north = box
    shape = ((north - south) // STEP, (east - west) // STEP)
    heights = np.full(shape, np.nan, np.float32)
    for name in LASER:
        with rasterio.open(DEM / name / f"{name}.vrt") as source:
            window = from_bounds(west, south, east, north, source.transform)
            part = source.read(1, window=window, out_shape=shape, boundless=True, fill_value=NODATA,
                               resampling=Resampling.average, masked=True).filled(np.nan)
        part[part < -500] = np.nan
        use = np.isnan(heights) & np.isfinite(part)
        heights[use] = part[use]
    return box, heights


def copernicus(box):
    west, south, east, north = box
    width, height = (east - west) // STEP, (north - south) // STEP
    heights = np.full((height, width), np.nan, np.float32)
    for path in sorted((DATA / "source/copernicus/GLO30").glob("*N4[89]*E0[12][890]*.tif")):
        with rasterio.open(path) as source:
            with WarpedVRT(source, crs="EPSG:5514", transform=from_origin(west, north, STEP, STEP), width=width,
                           height=height, resampling=Resampling.cubic, nodata=NODATA, src_nodata=None) as warped:
                part = warped.read(1)
        use = np.isnan(heights) & (part > -500) & (part != 0)
        heights[use] = part[use]
    return box, heights


def assemble(function, pool):
    whole = np.full(((TOP - BOTTOM) // STEP, (RIGHT - LEFT) // STEP), np.nan, np.float32)
    for (west, _, _, north), part in pool.map(function, [box for _, box in chunks()]):
        row, column = (TOP - north) // STEP, (west - LEFT) // STEP
        whole[row:row + part.shape[0], column:column + part.shape[1]] = part
    return whole


def make_heights(out, pool):
    target = out / "vysky.tif"
    if target.exists():
        return
    measured = assemble(laser, pool)
    coarse = assemble(copernicus, pool)
    print(f"  laser pokryva {np.isfinite(measured).mean():.0%}", flush=True)
    # druzicova vyska je i s korunami stromu a v jinem systemu: u hranice laseru se posune na nej
    # a oprava s vzdalenosti dozniva na obvykly rozdil
    every = 10
    difference = (measured - coarse)[::every, ::every]
    known = np.isfinite(difference)
    usual = float(np.median(difference[known]))
    weight = ndimage.gaussian_filter(known.astype(np.float32), 4)
    smooth = ndimage.gaussian_filter(np.where(known, difference, 0), 4) / np.maximum(weight, 1e-6)
    distance, nearest = ndimage.distance_transform_edt(~known, return_indices=True)
    fading = np.exp(-distance * every * STEP / 800.0)
    correction = usual + (smooth[tuple(nearest)] - usual) * fading
    correction = ndimage.zoom(correction.astype(np.float32), every, order=1, grid_mode=True, mode="nearest")
    print(f"  Copernicus proti laseru obvykle {-usual:+.1f} m", flush=True)
    missing = np.isnan(measured)
    measured[missing] = (coarse + correction)[missing]
    if np.isnan(measured).any():
        sys.exit("vysky maji diry")
    part = out / "vysky.part.tif"
    with rasterio.open(part, "w", driver="GTiff", width=measured.shape[1], height=measured.shape[0], count=1,
                       dtype="float32", crs="EPSG:5514", transform=from_origin(LEFT, TOP, STEP, STEP),
                       nodata=NODATA, tiled=True) as file:
        file.write(measured, 1)
    part.rename(target)


# ---- snimky ----

def polish_sheets(out):
    """Stazene polske listy v oblasti: (soubor, obalka, 'pl'), od nejjemnejsiho."""
    cache = out / "polske_listy.json"
    if not cache.exists():
        found = []
        for path in (DATA / "source/gugik/ORTO").glob("*.tif"):
            if not re.search(r"M-34-(8|9|1)", path.name):
                continue
            with rasterio.open(path) as source:
                box = transform_bounds(source.crs, "EPSG:5514", *source.bounds)
                found.append((source.res[0], str(path), box, "pl"))
        cache.write_text(json.dumps([item[1:] for item in sorted(found)]))
    return [tuple(item) for item in json.loads(cache.read_text())]


def slope_of(heights, step):
    down, across = np.gradient(heights, step)
    return np.hypot(down, across)


def read_heights(out, box, step):
    west, south, east, north = box
    with rasterio.open(out / "vysky.tif") as source:
        return source.read(1, window=from_bounds(west, south, east, north, source.transform),
                           out_shape=((north - south) // step, (east - west) // step), resampling=Resampling.average)


def pyramid_file(level, left, bottom):
    for prefix in ("SK", "PL"):
        path = DATA / f"derived/ortho/pyr/r{level}/{prefix}_{left}_{bottom}.jpg"
        if path.exists():
            return path
    return None


HEIGHT_BINS = np.arange(300, 1600, 100)
SLOPE_BINS = np.array([0.05, 0.1, 0.2, 0.35, 0.6])


def usual_colors(out):
    """Obvykla barva snimku podle vysky a sklonu, ze severni casti oblasti."""
    cache = out / "barvy.npy"
    if cache.exists():
        return np.load(cache)
    total = np.zeros((len(HEIGHT_BINS) + 1, len(SLOPE_BINS) + 1, 4))
    for box in cells((LEFT, -1180000, RIGHT, -1144000)):
        path = pyramid_file(16, box[0], box[1])
        if path is None:
            continue
        heights = read_heights(out, box, 20)
        with Image.open(path) as image:
            colors = np.asarray(image.convert("RGB").resize(heights.shape[::-1], Image.BOX), np.float64)
        band = np.digitize(heights, HEIGHT_BINS)
        steep = np.digitize(slope_of(heights, 20), SLOPE_BINS)
        np.add.at(total, (band, steep), np.dstack([colors, np.ones(heights.shape)]))
    for channel in range(4):   # nektere prihradky jsou prazdne
        total[..., channel] = ndimage.gaussian_filter(total[..., channel], 0.7) + 1e-9
    table = total[..., :3] / total[..., 3:]
    np.save(cache, table)
    return table


def make_picture(job):
    name, box, out, sheets, lut = job
    if all((out / "snimky" / (name + suffix)).exists() for _, suffix in TEXTURES):
        return name, 0.0
    sys.path.insert(0, str(PROJECT / "tools"))
    from ortho_blocks import FILL, compose
    west, south, east, north = box
    finest = TEXTURES[0][0]
    picture = np.zeros((CHUNK[1] // finest, CHUNK[0] // finest, 3), np.uint8)
    missing = np.ones(picture.shape[:2], bool)
    for cell in cells(box):
        row, column = (north - cell[3]) // finest, (cell[0] - west) // finest
        place = np.s_[row:row + CELL[1] // finest, column:column + CELL[0] // finest]
        ready = pyramid_file(finest, cell[0], cell[1])
        if ready is not None:
            with Image.open(ready) as image:
                picture[place] = np.asarray(image.convert("RGB"))
            # kde ma barvu vyplne, tam snimek nebyl
            gap = np.abs(picture[place].astype(np.int16) - FILL).max(axis=2) <= 3
            missing[place] = ndimage.binary_opening(gap, iterations=4)
        if missing[place].any() and any(b[0] < cell[2] and b[2] > cell[0] and b[1] < cell[3] and b[3] > cell[1]
                                        for _, b, _ in sheets):
            image, bad, _, _ = compose("okoli", cell, finest, sheets, lut)
            use = missing[place] & ~bad
            picture[place][use] = image.transpose(1, 2, 0)[use]
            missing[place] &= ~use
    share = float(missing.mean())
    if missing.any():
        step = 20
        heights = read_heights(out, box, step)
        band = np.digitize(heights, HEIGHT_BINS)
        steep = np.digitize(slope_of(heights, step), SLOPE_BINS)
        guess = ndimage.gaussian_filter(usual_colors(out)[band, steep], (1.5, 1.5, 0))
        guess = np.asarray(Image.fromarray(np.clip(guess, 0, 255).astype(np.uint8)).resize(picture.shape[1::-1], Image.BILINEAR))
        # prechod snimku do odhadu rozmazany asi 100 m
        cover = ndimage.uniform_filter(ndimage.binary_dilation(missing[::10, ::10], iterations=4).astype(np.float32), 5)
        cover = np.asarray(Image.fromarray(cover).resize(picture.shape[1::-1], Image.BILINEAR))
        cover = np.maximum(cover, missing)[..., None]
        picture = (picture * (1 - cover) + guess * cover).astype(np.uint8)
    image = Image.fromarray(picture)
    for meters, suffix in TEXTURES:
        size = (CHUNK[0] // meters, CHUNK[1] // meters)
        scaled = image if image.size == size else image.resize(size, Image.BOX)
        part = out / "snimky" / (name + suffix + ".part")
        scaled.save(part, "JPEG", quality=90)
        part.replace(out / "snimky" / (name + suffix))
    return name, share


# ---- site ----

def underlaps(box, detailed):
    """Krajni podrobne bloky: export na hranici zahazuje trojuhelniky, ktere sahaji za ni, a okraj je deravy."""
    for cell in cells(box):
        around = [(cell[0] + i * CELL[0], cell[1] + j * CELL[1]) for i in (-1, 0, 1) for j in (-1, 0, 1)]
        if (cell[0], cell[1]) in detailed and not detailed.issuperset(around):
            yield cell


def make_sunken(out, detailed):
    """vysky_pod.tif: pod podrobnym terenem zapustene, aby jim nikde neprostoupily"""
    target = out / "vysky_pod.tif"
    if target.exists():
        return
    coarse = 20
    inside = np.zeros(((TOP - BOTTOM) // coarse, (RIGHT - LEFT) // coarse), bool)
    for left, bottom in detailed:
        row, column = (TOP - bottom - CELL[1]) // coarse, (left - LEFT) // coarse
        inside[row:row + CELL[1] // coarse, column:column + CELL[0] // coarse] = True
    distance = ndimage.distance_transform_edt(inside) * coarse
    sink = np.where(inside, np.minimum(0.1 * distance, 30), 0).astype(np.float32)
    with rasterio.open(out / "vysky.tif") as source:
        heights, profile = source.read(1), source.profile
    heights -= np.kron(sink, np.ones((coarse // STEP, coarse // STEP), np.float32))
    part = out / "vysky_pod.part.tif"
    with rasterio.open(part, "w", **profile) as file:
        file.write(heights, 1)
    part.replace(target)


def make_mesh(job):
    name, box, out, level, detailed = job
    folder, step, error, flat_error = level
    target = out / folder / f"{name}.glmesh"
    if target.exists():
        return folder, name, int(np.fromfile(target, "<u4", 6)[5]) // 3
    sys.path.insert(0, str(PROJECT / "tools"))
    from dem_to_tin import build_block
    free = [cell for cell in cells(box) if (cell[0], cell[1]) not in detailed]
    if len(free) == (CHUNK[0] // CELL[0]) * (CHUNK[1] // CELL[1]):
        free = [box]   # cely kus najednou, bez zbytecnych hran uvnitr
    parts = [(out / "vysky.tif", part) for part in free]
    parts += [(out / "vysky_pod.tif", part) for part in underlaps(box, detailed)]
    adapt = None
    if flat_error:
        adapt = {"flat_error": flat_error, "feature_sigma": 3.0 * step, "smooth": 6.0 * step,
                 "curv": [0.06 / step, 0.15 / step], "grow": 2.0 * step}
    work = out / "_ply" / f"{folder}_{name}"
    work.mkdir(parents=True, exist_ok=True)
    positions, uvs, faces, count = [], [], [], 0
    west, south, east, north = box
    for number, (heights, part) in enumerate(parts):
        build_block(heights, str(number), part, step, error, 40.0, CENTER, work, False, adapt)
        vertices, triangles = read_ply(work / f"{number}.ply")
        (work / f"{number}.ply").unlink()
        u = (vertices[:, 0] + CENTER[0] - west) / (east - west)
        v = (north - vertices[:, 1] - CENTER[1]) / (north - south)
        half_u, half_v = 0.5 * 16 / CHUNK[0], 0.5 * 16 / CHUNK[1]
        positions.append(np.column_stack([vertices[:, 0], vertices[:, 2], -vertices[:, 1]]))
        uvs.append(np.column_stack([np.clip(u, half_u, 1 - half_u), np.clip(v, half_v, 1 - half_v)]))
        faces.append(triangles + count)
        count += len(vertices)
    work.rmdir()
    triangles = np.vstack(faces)
    part = target.with_suffix(".part")
    write_glmesh(part, np.vstack(positions), np.vstack(uvs), triangles)
    part.replace(target)
    return folder, name, len(triangles)


# ---- popis ----

def write_quality(out, names):
    """kvalita.json: z ceho a jak presne je ktery kus v ktere urovni (pro streamovani siti)"""
    sheets = [box for _, box, _ in polish_sheets(out)]
    boxes = dict(chunks())
    blocks = {}
    for name in names:
        west, south, east, north = boxes[name]
        measured = np.zeros((CHUNK[1] // 100, CHUNK[0] // 100), bool)
        for source_name in LASER:
            with rasterio.open(DEM / source_name / f"{source_name}.vrt") as source:
                window = from_bounds(west, south, east, north, source.transform)
                part = source.read(1, window=window, out_shape=measured.shape, boundless=True, fill_value=NODATA)
            measured |= part > -500
        pictured = [pyramid_file(16, cell[0], cell[1]) is not None
                    or any(b[0] <= cell[0] and b[2] >= cell[2] and b[1] <= cell[1] and b[3] >= cell[3] for b in sheets)
                    for cell in cells(boxes[name])]
        triangles = {level[0]: int(np.fromfile(out / level[0] / f"{name}.glmesh", "<u4", 6)[5]) // 3 for level in LEVELS}
        blocks[name] = {"sjtsk": boxes[name], "laser": round(float(measured.mean()), 3),
                        "snimky": round(float(np.mean(pictured)), 3), "trojuhelniku": triangles}
    levels = [{"slozka": folder, "krok": step, "odchylka": error, "odchylkaNaPlani": flat or error}
              for folder, step, error, flat in LEVELS]
    text = json.dumps({"stred": CENTER, "metryNaBodSnimku": [meters for meters, _ in TEXTURES], "urovne": levels,
                       "kusy": blocks}, indent=1)
    (out / "kvalita.json").write_text(text + "\n", encoding="ascii")


def write_description(out, detailed):
    step = 100
    with rasterio.open(out / "vysky.tif") as source:
        shape = ((TOP - BOTTOM) // step, (RIGHT - LEFT) // step)
        fine = source.read(1)
    inside = step // STEP
    heights = fine.reshape(shape[0], inside, shape[1], inside).max(axis=(1, 3))
    for left, bottom in detailed:
        row, column = (TOP - bottom - CELL[1]) // step, (left - LEFT) // step
        heights[row:row + CELL[1] // step, column:column + CELL[0] // step] = OUTSIDE
    lines = ["# nejvyssi mista okoli, radek 0 = sever",
             f"grid {shape[1]} {shape[0]} {step} {LEFT - CENTER[0]:.2f} {CENTER[1] - TOP:.2f}"]
    lines += [" ".join(f"{height:.0f}" for height in row) for row in heights]
    (out / "vysky.txt").write_text("\n".join(lines) + "\n", encoding="ascii")
    names = [name for name, box in chunks() if (out / LEVELS[0][0] / f"{name}.glmesh").exists()]
    lines = ["# okoli Tater (okruh.py); vysky UGKK SR (CC BY 4.0), Copernicus GLO-30; snimky UGKK SR, GUGiK",
             f"bounds {LEFT - CENTER[0]:.2f} {CENTER[1] - TOP:.2f} {RIGHT - CENTER[0]:.2f} {CENTER[1] - BOTTOM:.2f}"]
    lines += [f"block {name}" for name in names]
    (out / "scena.txt").write_text("\n".join(lines) + "\n", encoding="ascii")
    write_quality(out, names)
    print(f"  {len(names)} kusu, nejvyssi misto {heights.max():.0f} m")


def main():
    arguments = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    arguments.add_argument("slozka", type=Path)
    arguments.add_argument("--casti", nargs="+", default=["vysky", "snimky", "site", "popis"])
    options = arguments.parse_args()
    out = options.slozka
    for folder in ["snimky"] + [level[0] for level in LEVELS]:
        (out / folder).mkdir(parents=True, exist_ok=True)
    detailed = detailed_cells()
    wanted = [(name, box) for name, box in chunks()
              if any((c[0], c[1]) not in detailed for c in cells(box)) or any(underlaps(box, detailed))]
    start = time.time()
    with ProcessPoolExecutor(WORKERS) as pool:
        if "vysky" in options.casti:
            make_heights(out, pool)
            print(f"vysky hotove, {time.time() - start:.0f} s", flush=True)
        if "snimky" in options.casti:
            sheets = polish_sheets(out)
            sys.path.insert(0, str(PROJECT / "tools"))
            from ortho_blocks import campaign_luts
            lut = campaign_luts(DATA / "derived/ortho/colormatch_pl_kampane_tatry.json")   # kazdy rok foceni ma jine barvy
            usual_colors(out)
            shares = dict(pool.map(make_picture, [(name, box, out, sheets, lut) for name, box in wanted]))
            print(f"snimky hotove, odhadnuta barva {np.mean(list(shares.values())):.0%}, {time.time() - start:.0f} s", flush=True)
        if "site" in options.casti:
            make_sunken(out, detailed)
            totals = {}
            jobs = [(name, box, out, level, detailed) for level in LEVELS for name, box in wanted]
            for folder, _, triangles in pool.map(make_mesh, jobs):
                totals[folder] = totals.get(folder, 0) + triangles
            print(f"site hotove {totals}, {time.time() - start:.0f} s", flush=True)
        if "popis" in options.casti:
            write_description(out, detailed)


if __name__ == "__main__":
    main()
