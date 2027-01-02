"""Namereny povrch pro nejpresnejsi sit Tater (Funkce-106): pro kazdy kus mapa s bodem
po 1 m, ktera rika, o kolik se zjednodusena sit lisi od vyskoveho modelu a jak je
povrch naklonen. Karta podle ni povrch posune (Material::measured).

  python zmereny.py <vyskovy model .vrt> <slozka site> <nova slozka> [<kus>...]   (bez jmen vsechny)
  python zmereny.py E:/terrainviews-data/derived/dem/tatry_1m/tatry_1m.vrt
      E:/terrainviews-data/export/glibpp_tatry/lod_detail_r1_e025_f8_m1_skala
      E:/terrainviews-data/export/glibpp_tatry/zmereny_tatry_1m

Vystup: <kus>.png (RGB normala v osach sceny, alfa rozdil vysek, 0.5 = bez rozdilu) a
zmereny.txt: na radku jmeno kusu a jeho celkovy rozsah rozdilu v metrech. Rozsah ma kazdy
kus svuj, aby jedno hluboke misto nezhrublo krok vysky vsude (8 bitu na cely rozsah).
Zdroje jen cte. Potrebuje Python terrainviews (rasterio, numpy, Pillow).
"""
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
import rasterio
from PIL import Image

WORKERS = 6
BATCH = 200_000     # trojuhelniku naraz
MARGIN = 1          # bodu modelu navic, at ma i kraj kusu sklon z obou stran


def read_mesh(path):
    data = path.read_bytes()
    _, _, vertices, indices = (int(n) for n in np.frombuffer(data, "<u4", 4, 8))
    positions = np.frombuffer(data, "<f4", vertices * 3, 24).reshape(-1, 3).astype(np.float64)
    return positions, np.frombuffer(data[len(data) - indices * 4:], "<u4").reshape(-1, 3)


def heights_of(positions, triangles, left, top, columns, rows):
    """Vyska site v bodech mrizky po 1 m; svisle trojuhelniky (sukne) se nepocitaji."""
    corners = positions[triangles]
    corners[..., 0] -= left
    corners[..., 2] -= top
    ax, az = corners[:, 0, 0], corners[:, 0, 2]
    area = (corners[:, 1, 0] - ax) * (corners[:, 2, 2] - az) - (corners[:, 2, 0] - ax) * (corners[:, 1, 2] - az)
    flat = np.abs(area) > 1e-6
    corners, area = corners[flat], area[flat]
    first = np.maximum(np.ceil(corners[..., [0, 2]].min(1)), 0).astype(int)
    last = np.minimum(np.floor(corners[..., [0, 2]].max(1)), [columns - 1, rows - 1]).astype(int)
    size = np.maximum(last - first + 1, 0)
    points = size[:, 0] * size[:, 1]
    heights = np.full((rows, columns), np.nan)
    for start in range(0, len(corners), BATCH):
        count = points[start:start + BATCH]
        triangle = np.repeat(np.arange(len(count)), count) + start
        order = np.arange(count.sum()) - np.repeat(np.cumsum(count) - count, count)
        x = first[triangle, 0] + order % size[triangle, 0]
        z = first[triangle, 1] + order // size[triangle, 0]
        corner = corners[triangle]

        def weight(p, q):
            return ((corner[:, q, 0] - corner[:, p, 0]) * (z - corner[:, p, 2])
                    - (x - corner[:, p, 0]) * (corner[:, q, 2] - corner[:, p, 2])) / area[triangle]

        weights = [weight(1, 2), weight(2, 0), weight(0, 1)]
        inside = np.minimum.reduce(weights) >= -1e-9
        height = sum(w * corner[:, i, 1] for i, w in enumerate(weights))
        heights[z[inside], x[inside]] = height[inside]
    return heights


def survey(job):
    """(normala, rozdil v metrech) kusu po 1 m"""
    dem, mesh, center = job
    positions, triangles = read_mesh(mesh)
    left, top = positions[:, 0].min(), positions[:, 2].min()
    columns = round(positions[:, 0].max() - left) + 1
    rows = round(positions[:, 2].max() - top) + 1
    west, north = center[0] + left - 0.5 - MARGIN, center[1] - top + 0.5 + MARGIN
    wide, high = columns + 2 * MARGIN, rows + 2 * MARGIN
    with rasterio.open(dem) as source:
        window = rasterio.windows.from_bounds(west, north - high, west + wide, north, source.transform)
        z = source.read(1, window=window, boundless=True, fill_value=source.nodata, masked=True)
    if z.shape != (high, wide):
        raise ValueError(f"{mesh.name}: model ma v miste kusu {z.shape} bodu misto {(high, wide)}")
    z = z.astype(np.float64).filled(np.nan)
    south, east = np.gradient(z)
    up = np.dstack([-east, np.ones_like(z), -south])[MARGIN:-MARGIN, MARGIN:-MARGIN]
    up /= np.linalg.norm(up, axis=2, keepdims=True)
    difference = z[MARGIN:-MARGIN, MARGIN:-MARGIN] - heights_of(positions, triangles, left, top, columns, rows)
    unknown = ~np.isfinite(difference) | ~np.isfinite(up).all(axis=2)
    difference[unknown] = 0.0
    up[unknown] = 0.0    # seda = puvodni normala
    return up.astype(np.float32), difference.astype(np.float32), int(unknown.sum())


def write(job):
    """Mapa jednoho kusu na disk; vrati radek pro zmereny.txt a co se zjistilo."""
    name, target = job[1].stem, job[3]
    up, difference, unknown = survey(job[:3])
    size = np.abs(difference)
    depth = max(float(np.ceil(size.max() * 20.0) / 10.0), 0.1)
    color = np.round(up * 127.0 + 128.0)
    alpha = np.round((difference / depth + 0.5) * 255.0)
    Image.fromarray(np.dstack([color, alpha]).astype(np.uint8), "RGBA").save(target, compress_level=3)
    return f"{name} {depth:.1f}", (f"{name}: rozdil median {np.median(size):.2f} m, 95 % {np.percentile(size, 95):.2f} m, "
                                   f"nejvic {size.max():.2f} m, bez dat {unknown} bodu")


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    dem, meshes, out = (Path(text) for text in sys.argv[1:4])
    names = sys.argv[4:] or sorted(path.stem for path in meshes.glob("kus_*.glmesh"))
    if out.exists():
        sys.exit(f"{out} uz existuje - nic se neprepisuje")
    center = next((float(w[1]), float(w[2])) for w in map(str.split, open(meshes / "scena.txt", encoding="utf-8"))
                  if w[:1] == ["center"])
    unfinished = out.with_name(out.name + "_rozdelane")    # at po chybe nezustane neuplna slozka pod pravym jmenem
    unfinished.mkdir(parents=True, exist_ok=True)
    jobs = [(dem, meshes / f"{name}.glmesh", center, unfinished / f"{name}.png") for name in names]
    lines = []
    with ProcessPoolExecutor(WORKERS) as pool:
        for line, text in pool.map(write, jobs):
            lines.append(line)
            print(text, flush=True)
    (unfinished / "zmereny.txt").write_text("\n".join(lines) + "\n", encoding="ascii")
    unfinished.rename(out)


if __name__ == "__main__":
    main()
