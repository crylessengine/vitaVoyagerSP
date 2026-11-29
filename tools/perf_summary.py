import sys, statistics as st
segs = []  # each: dict(name, rows)
cur = {"name": "start", "rows": [], "lock": set()}
loads = []
for ln in open(sys.argv[1], encoding="latin1"):
    ln = ln.strip()
    if not ln:
        continue
    if ln.startswith("#"):
        print(ln[:90]); continue
    if ln.startswith("load "):
        loads.append(ln)
        segs.append(cur)
        cur = {"name": ln.split(":")[0][5:], "rows": [], "lock": set()}
        continue
    p = ln.split()
    try:
        t, fps, avg, mx, main, rend, aud, gw, arm, gpu, heap, vram, lock = map(float, p)
    except ValueError:
        continue
    cur["rows"].append((t, fps, avg, mx, main, rend if rend < 1000 else -1, aud, gw, heap, vram, lock))
segs.append(cur)

print("\nLOADS")
for l in loads:
    print(" ", l)

print("\nSEGMENTS (gameplay rows = fps>=5)")
print(f"{'after':22} {'rows':>5} {'lock':>6} {'fps med':>7} {'p5':>5} {'<28%':>5} {'max>50ms%':>9} {'main%':>6} {'mainmax':>7} {'rend%':>6} {'gpuw%':>6} {'heap':>5} {'vram':>5} {'t':>12}")
for s in segs:
    r = [x for x in s["rows"] if x[1] >= 5]
    if len(r) < 4:
        continue
    f = sorted(x[1] for x in r)
    locks = sorted(set(int(x[10]) for x in r))
    rend = [x[5] for x in r if x[5] >= 0]
    print(f"{s['name'][:22]:22} {len(r):5} {str(locks):>6} {st.median(f):7.1f} {f[len(f)//20]:5.1f} "
          f"{100*sum(1 for x in f if x < 28)/len(f):5.0f} {100*sum(1 for x in r if x[3] > 50)/len(r):9.0f} "
          f"{st.mean(x[4] for x in r):6.0f} {max(x[4] for x in r):7.0f} {st.mean(rend) if rend else 0:6.0f} "
          f"{st.mean(x[7] for x in r):6.1f} {max(x[8] for x in r):5.0f} {max(x[9] for x in r):5.0f} {r[0][0]:6.0f}-{r[-1][0]:.0f}")

# unlocked rows overall
un = [x for s in segs for x in s["rows"] if x[10] == 0 and x[1] >= 5]
if un:
    f = sorted(x[1] for x in un)
    print(f"\nUNLOCKED rows: {len(un)}  fps median {st.median(f):.1f}  p5 {f[len(f)//20]:.1f}  p95 {f[len(f)*19//20]:.1f}  main {st.mean(x[4] for x in un):.0f}%  gpuwait {st.mean(x[7] for x in un):.1f}%")
