"""Drobny relief skal a normaly pro Tatry (backlog Funkce-103).

  <venv terrainviews>/python skala.py <vyskova mapa *.vrt> <sada z presna_sit.py> <nova sada>

Nova sada je kopie puvodni a navic ma
  skala.png         vyska v alfe (0.5 = puvodni povrch), opakuje se bez svu; je spocitana, ne z dat
  *.glmesh          kazdy vrchol dostane tri cisla (MeshData::custom): smer kolmo od svahu krat
                    sila 0..1. Silu urcuje sklon (barva ortofota skalu od porostu nerozlisi), sukne
                    na okraji kusu ma nulu. A normalu primo z vyskove mapy, at neni videt, kde
                    konci trojuhelnik.
Sousedni kusy maji na spolecnem okraji tytez polohy vrcholu, a protoze vsechno zavisi jen na
poloze (pocitaji se z map cele oblasti), vyjdou na bit stejne a nevznikne spara.
"""
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
import rasterio
from PIL import Image
from rasterio.enums import Resampling

STEP = 4.0              # m, krok map, ze kterych se bere smer a sila
FLAT, STEEP = 35.0, 50.0   # stupne: odkud a kam roste sila se sklonem
MARGIN = 4              # bodu vyskove mapy navic kolem kusu
SIZE = 1024             # bodu mapy vysek
WORKERS = 6

HEADER = 24             # format .glmesh: Engine/Assets/GlmeshLoader.h
FLAG_UV = 1
FLAG_NORMALS = 4
CUSTOM_SHIFT = 3


def smooth(low, high, x):
    t = np.clip((x - low) / (high - low), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def noise(random, cells):
    """Hladky sum -1..1, ktery se po SIZE bodech opakuje."""
    grid = random.uniform(-1.0, 1.0, (cells, cells))
    at = np.arange(SIZE) * cells / SIZE
    low = at.astype(int)
    part = at - low
    part = part * part * (3.0 - 2.0 * part)
    high = (low + 1) % cells
    rows = grid[low] * (1.0 - part)[:, None] + grid[high] * part[:, None]
    return rows[:, low] * (1.0 - part) + rows[:, high] * part


def relief():
    """Popraskana skala: hrany mezi bloky (nejblizsi body) a na nich lomeny sum."""
    random = np.random.default_rng(103)
    y, x = np.mgrid[0:SIZE, 0:SIZE] / SIZE
    bend_x = 0.03 * noise(random, 8) + 0.01 * noise(random, 32)
    bend_y = 0.03 * noise(random, 8) + 0.01 * noise(random, 32)
    height = np.zeros((SIZE, SIZE))
    for count, share in ((40, 0.5), (260, 0.3)):
        nearest = np.full((SIZE, SIZE), 9.0)
        second = np.full((SIZE, SIZE), 9.0)
        level = np.zeros((SIZE, SIZE))
        for px, py, own in random.uniform(0.0, 1.0, (count, 3)):
            dx = (x + bend_x - px + 0.5) % 1.0 - 0.5
            dy = (y + bend_y - py + 0.5) % 1.0 - 0.5
            distance = np.hypot(dx, dy)
            closer = distance < nearest
            second = np.where(closer, nearest, np.minimum(second, distance))
            level = np.where(closer, own, level)
            nearest = np.where(closer, distance, nearest)
        crack = smooth(0.0, 0.25 / np.sqrt(count), second - nearest)   # 0 ve spare
        height += share * (crack * (0.55 + 0.45 * level))
    for cells, share in ((32, 0.10), (64, 0.06), (128, 0.035), (256, 0.02)):
        height += share * (1.0 - 2.0 * np.abs(noise(random, cells)))
    low, high = np.percentile(height, (0.5, 99.5))
    height = np.clip((height - low) / (high - low), 0.0, 1.0)
    return np.clip(height + 0.5 - np.median(height), 0.0, 1.0)


def read_heights(dem, bounds, rows, columns):
    with rasterio.open(dem) as source:
        window = rasterio.windows.from_bounds(*bounds, source.transform)
        z = source.read(1, window=window, out_shape=(rows, columns), resampling=Resampling.average, boundless=True,
                        fill_value=source.nodata, masked=True)
    return z.astype(np.float32).filled(np.nan)


def upward(z, step):
    """Jednotkovy smer kolmo od svahu v osach klienta (X vychod, Y nahoru, Z jih); bez dat nula."""
    south, east = np.gradient(z, step)
    direction = np.dstack([-east, np.ones_like(z), -south])
    return np.nan_to_num(direction / np.linalg.norm(direction, axis=2, keepdims=True))


def maps(dem, bounds):
    """Smer od svahu a sila po STEP metrech nad celou oblasti."""
    left, bottom, right, top = bounds
    columns = round((right - left) / STEP)
    rows = round((top - bottom) / STEP)
    direction = upward(read_heights(dem, bounds, rows, columns), STEP)
    slope = np.degrees(np.arccos(np.clip(direction[..., 1], 0.0, 1.0)))
    strength = smooth(FLAT, STEEP, slope) * (direction[..., 1] > 0.0)
    return direction.astype(np.float32), strength.astype(np.float32)


def sample(field, x, y):
    """Bilinearni cteni; x, y v bodech mapy (stred bodu = cele cislo + 0.5)."""
    x = np.clip(x - 0.5, 0.0, field.shape[1] - 1.001)
    y = np.clip(y - 0.5, 0.0, field.shape[0] - 1.001)
    i, j = x.astype(int), y.astype(int)
    fx, fy = x - i, y - j
    if field.ndim == 3:
        fx, fy = fx[:, None], fy[:, None]
    upper = field[j, i] * (1.0 - fx) + field[j, i + 1] * fx
    lower = field[j + 1, i] * (1.0 - fx) + field[j + 1, i + 1] * fx
    return upper * (1.0 - fy) + lower * fy


shared = {}


def share(folder):
    for name in ("direction", "strength"):
        shared[name] = np.load(folder / f"_{name}.npy", mmap_mode="r")


def add_custom(job):
    path, target, corner, dem, center = job
    data = path.read_bytes()
    version, flags, vertices, indices = (int(number) for number in np.frombuffer(data, "<u4", 4, 8))
    if flags != FLAG_UV:
        raise ValueError(f"{path}: cekam sit jen s UV (priznaky {FLAG_UV}, ma {flags})")
    positions = np.frombuffer(data, "<f4", vertices * 3, HEADER).reshape(-1, 3)
    uv_end = HEADER + vertices * 20
    x = (positions[:, 0].astype(np.float64) - corner[0]) / STEP
    y = (positions[:, 2].astype(np.float64) - corner[1]) / STEP
    push = sample(shared["direction"], x, y) * sample(shared["strength"], x, y)[:, None]
    push[skirt_bottom(positions)] = 0.0
    normals = normals_at(dem, center, positions)

    header = np.array([version, FLAG_UV | FLAG_NORMALS | 3 << CUSTOM_SHIFT, vertices, indices], dtype="<u4")
    with open(target, "wb") as file:
        file.write(data[:8] + header.tobytes())
        file.write(data[HEADER:uv_end])
        file.write(normals.astype("<f4").tobytes())
        file.write(push.astype("<f4").tobytes())
        file.write(data[uv_end:])
    return vertices, int(np.any(push != 0.0, axis=1).sum())


def normals_at(dem, center, positions):
    """Normala vyskove mapy v plnem rozliseni; kazdy bod mapy vyjde stejne z ktereho koli kusu."""
    east = positions[:, 0].astype(np.float64) + center[0]
    north = center[1] - positions[:, 2].astype(np.float64)
    left, top = np.floor(east.min()) - MARGIN, np.ceil(north.max()) + MARGIN
    right, bottom = np.ceil(east.max()) + MARGIN, np.floor(north.min()) - MARGIN
    z = read_heights(dem, (left, bottom, right, top), round(top - bottom), round(right - left))
    normals = sample(upward(z, 1.0), east - left, top - north)
    length = np.linalg.norm(normals, axis=1, keepdims=True)
    return np.divide(normals, length, out=np.zeros_like(normals), where=length > 1e-6)


def skirt_bottom(positions):
    """Vrcholy, ktere lezi hluboko pod jinym vrcholem na temz miste pudorysu."""
    plan = np.round(positions[:, [0, 2]] * 8.0).astype(np.int64)
    _, group = np.unique(plan[:, 0] * (1 << 32) + plan[:, 1], return_inverse=True)
    highest = np.full(group.max() + 1, -1e9, dtype=np.float32)
    np.maximum.at(highest, group, positions[:, 1])
    return positions[:, 1] < highest[group] - 5.0


def main():
    dem, scene, out = (Path(text) for text in sys.argv[1:4])
    if out.exists():
        sys.exit(f"{out} uz existuje - nic se neprepisuje")
    for line in (scene / "scena.txt").read_text(encoding="ascii").splitlines():
        words = line.split()
        if words[:1] == ["center"]:
            center = (float(words[1]), float(words[2]))
        elif words[:1] == ["bounds"]:
            west, north, east, south = (float(word) for word in words[1:5])
    bounds = (center[0] + west, center[1] - south, center[0] + east, center[1] - north)
    out.mkdir(parents=True)
    (out / "scena.txt").write_bytes((scene / "scena.txt").read_bytes())
    height = np.round(relief() * 255.0).astype(np.uint8)
    white = np.full_like(height, 255)
    Image.fromarray(np.dstack([white, white, white, height]), "RGBA").save(out / "skala.png")
    direction, strength = maps(dem, bounds)
    np.save(out / "_direction.npy", direction)
    np.save(out / "_strength.npy", strength)
    jobs = [(path, out / path.name, (west, north), dem, center) for path in sorted(scene.glob("*.glmesh"))]
    with ProcessPoolExecutor(WORKERS, initializer=share, initargs=(out,)) as pool:
        counts = list(pool.map(add_custom, jobs))
    (out / "_direction.npy").unlink()
    (out / "_strength.npy").unlink()
    vertices = sum(count[0] for count in counts)
    moved = sum(count[1] for count in counts)
    print(f"{len(jobs)} kusu, posouva se {moved:,} z {vertices:,} vrcholu")


if __name__ == "__main__":
    main()
