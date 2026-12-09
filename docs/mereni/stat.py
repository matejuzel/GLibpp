import csv, sys

rows = []
with open(sys.argv[1]) as f:
    for r in csv.DictReader(f):
        rows.append({k: float(v) for k, v in r.items()})
rows = rows[400:]  # rozbeh pryc
cols = ["step", "present", "sync", "blit", "title", "flush"]
for r in rows:
    r["total"] = r["step"] + r["present"] + r["title"] + r["flush"]
    r["work"] = r["step"] + r["present"] + r["title"]
cols += ["work", "total"]
n = len(rows)
print(f"snimku: {n}, prumer FPS: {1000 * n / sum(r['total'] for r in rows):.1f}")
print(f"{'':8}{'prumer':>8}{'p50':>8}{'p99':>8}{'p99.9':>8}{'max':>8}")
for c in cols:
    v = sorted(r[c] for r in rows)
    print(f"{c:8}{sum(v)/n:8.3f}{v[n//2]:8.3f}{v[int(n*0.99)]:8.3f}{v[int(n*0.999)]:8.3f}{v[-1]:8.3f}")

# histogram celkove delky snimku
edges = [0, 3, 4.5, 5.6, 7, 9, 11, 16, 21, 1e9]
print("histogram total [ms]:")
for a, b in zip(edges, edges[1:]):
    k = sum(1 for r in rows if a <= r["total"] < b)
    print(f"  {a:>5}..{b if b < 1e9 else 'inf':<5} {k:7d}  {100*k/n:6.2f} %")

# nejhorsi snimky a jejich rozpad
print("nejhorsi snimky (index, total | step sync blit title flush):")
worst = sorted(range(n), key=lambda i: -rows[i]["total"])[:15]
for i in sorted(worst):
    r = rows[i]
    print(f"  {i:6d} {r['total']:7.2f} | {r['step']:6.2f} {r['sync']:6.2f} {r['blit']:6.2f} {r['title']:6.2f} {r['flush']:6.2f}")

# snimky, kde title blok neco stal
t = [r for r in rows if r["title"] > 0.05]
if t:
    print(f"title blok > 0.05 ms: {len(t)}x, prumer {sum(r['title'] for r in t)/len(t):.3f} ms, max {max(r['title'] for r in t):.3f} ms")

# prubeh v case: po sekundach (podle souctu total) prumer a max prace a cekani na GPU
print("prubeh po sekundach: t[s] snimku | work prumer/max | sync prumer/max | step max | snimku > 5.6 ms")
acc, bucket, sec = 0.0, [], 0
for r in rows:
    acc += r["total"]; bucket.append(r)
    if acc >= 1000.0:
        k = len(bucket)
        print(f"  {sec:3d} {k:5d} | {sum(b['work'] for b in bucket)/k:5.2f} {max(b['work'] for b in bucket):6.2f}"
              f" | {sum(b['sync'] for b in bucket)/k:5.2f} {max(b['sync'] for b in bucket):6.2f}"
              f" | {max(b['step'] for b in bucket):5.2f} | {sum(1 for b in bucket if b['total'] > 5.6):4d}")
        acc, bucket, sec = 0.0, [], sec + 1

if "tPre" in rows[0] and any(r["tPre"] > 0 for r in rows):
    print("rozpad GPU po sekundach [ms, prumer]: t | teren vtx/pre/shade | ostatni vtx/pre/shade | step")
    acc, bucket, sec = 0.0, [], 0
    for r in rows:
        acc += r["total"]; bucket.append(r)
        if acc >= 1000.0:
            k = len(bucket)
            m = lambda c: sum(b[c] for b in bucket) / k
            print(f"  {sec:3d} | {m('tVtx'):5.2f} {m('tPre'):5.2f} {m('tShade'):5.2f} | {m('oVtx'):5.2f} {m('oPre'):5.2f} {m('oShade'):5.2f} | {m('step'):5.2f}")
            acc, bucket, sec = 0.0, [], sec + 1
