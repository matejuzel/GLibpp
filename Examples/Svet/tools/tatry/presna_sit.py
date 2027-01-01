"""Nejblizsi uroven site Tater (backlog Funkce-103): hotove presne site PLY -> .glmesh.

Vedle sady, kterou klient uz pouziva (export_glibpp.py z projektu terrainviews), vznikne nova
slozka s tymiz kusy (kus_<i>_<j>.glmesh) z presnejsi sady siti. Stred, rozsah i jmena kusu se
berou z existujici sady, takze se site kryji a sdili textury i UV. Zdrojova data se jen ctou.

  python presna_sit.py <slozka siti PLY s index.json> <sada klienta se scena.txt> <nova slozka>

Priklad:
  python Examples/Svet/tools/tatry/presna_sit.py E:/terrainviews-data/derived/tin/tatry_1m_e025_f8 \
      E:/terrainviews-data/export/glibpp_tatry/lod_blizko_r2_e1_f4_s10_m1 \
      E:/terrainviews-data/export/glibpp_tatry/lod_detail_r1_e025_f8_m1
"""
import json
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

MAGIC = b"GLMESH\0\0"
WORKERS = 6


def read_ply(path):
    """Binarni PLY: float32 x y z, plochy (uchar 3, int32 x 3)."""
    data = path.read_bytes()
    marker = b"end_header\n"
    body = data.index(marker) + len(marker)
    counts = {}
    for line in data[:body].decode("ascii").splitlines():
        words = line.split()
        if words[:1] == ["element"]:
            counts[words[1]] = int(words[2])
    vertices = np.frombuffer(data, "<f4", counts["vertex"] * 3, body).reshape(-1, 3).astype(np.float64)
    face_type = np.dtype([("count", "u1"), ("index", "<i4", 3)])
    faces = np.frombuffer(data, face_type, counts["face"], body + counts["vertex"] * 12)
    if not (faces["count"] == 3).all():
        raise ValueError(f"{path}: plocha s jinym poctem vrcholu nez 3")
    return vertices, faces["index"]


def write_glmesh(path, positions, uv, faces):
    indices = np.ascontiguousarray(faces, dtype="<u4").reshape(-1)
    if not np.isfinite(positions).all() or indices.max() >= len(positions):
        raise ValueError(f"{path}: neplatna sit")
    with open(path, "wb") as file:
        file.write(MAGIC + np.array([1, 1, len(positions), len(indices)], dtype="<u4").tobytes())
        file.write(np.ascontiguousarray(positions, dtype="<f4").tobytes())
        file.write(np.ascontiguousarray(uv, dtype="<f4").tobytes())
        file.write(indices.tobytes())


def read_scene(folder):
    """Stred (S-JTSK), rozsah oblasti v osach klienta a jmena kusu ze scena.txt."""
    names = []
    for line in (folder / "scena.txt").read_text(encoding="ascii").splitlines():
        words = line.split()
        if words[:1] == ["center"]:
            center = (float(words[1]), float(words[2]))
        elif words[:1] == ["bounds"]:
            bounds = tuple(float(word) for word in words[1:5])
        elif words[:1] == ["block"]:
            names.append(words[1])
    return center, bounds, names


def convert(job):
    source, target, bbox, origin, center = job
    vertices, faces = read_ply(source)
    left, bottom, right, top = bbox
    east = vertices[:, 0] + origin[0]
    north = vertices[:, 1] + origin[1]
    # kraj o pul texelu dovnitr jako u export_glibpp.py (tam textura 2 m/px), at UV sedi na ostatni urovne
    half_u = 0.5 / 1250
    half_v = 0.5 / 1000
    u = np.clip((east - left) / (right - left), half_u, 1 - half_u)
    v = np.clip((top - north) / (top - bottom), half_v, 1 - half_v)
    positions = np.column_stack([east - center[0], vertices[:, 2], center[1] - north])
    write_glmesh(target, positions, np.column_stack([u, v]), faces)
    return target.stem, len(positions), len(faces)


def main():
    source, scene, out = (Path(text) for text in sys.argv[1:4])
    if out.exists():
        sys.exit(f"{out} uz existuje - nic se neprepisuje")
    index = json.loads((source / "index.json").read_text(encoding="utf-8"))
    origin = (index["origin"]["x"], index["origin"]["y"])
    center, bounds, names = read_scene(scene)
    out.mkdir(parents=True)
    jobs = []
    for block in index["blocks"]:
        left, bottom, right, top = block["bbox"]
        column = round((left - center[0] - bounds[0]) / (right - left))
        row = round((center[1] - top - bounds[1]) / (top - bottom))
        name = f"kus_{column:02d}_{row:02d}"
        if name in names:
            jobs.append((source / f"{block['block']}.ply", out / f"{name}.glmesh", block["bbox"], origin, center))
    with ProcessPoolExecutor(WORKERS) as pool:
        rows = sorted(pool.map(convert, jobs))
    lines = [
        "# Tatry - nejblizsi uroven site (Examples/Svet/tools/tatry/presna_sit.py)",
        "# vysky: CUZK, UGKK SR, GUGiK",
        f"source {source}",
        f"center {center[0]:.2f} {center[1]:.2f}",
        "bounds " + " ".join(f"{value:.2f}" for value in bounds),
        f"triangles {sum(row[2] for row in rows)}",
    ]
    lines += [f"block {name} {vertices} {triangles}" for name, vertices, triangles in rows]
    (out / "scena.txt").write_text("\n".join(lines) + "\n", encoding="ascii")
    print(f"{len(rows)} z {len(names)} kusu, {sum(row[2] for row in rows):,} trojuhelniku")


if __name__ == "__main__":
    main()
