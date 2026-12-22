# /// script
# dependencies = ["uproot", "numpy"]
# ///
"""Photons arriving per detector from the sampled sources of one run, by region and source class.
usage: analyse.py PREFIX NJOBS NPT v6_map.csv ZLO ZHI [HIST_PREFIX]
PREFIX_points.csv from select_sources.py; opt_<mode>_<j>_hist.root (HIST_PREFIX = opt_<mode>) with the OpDets trees.
Estimate per detector d and group g of points: T = sum_p w_p c_pd (photons per event arriving at d from the deposits of the window)
with the variance sum_p (w_p c_pd)^2 (picks as independent contributions, conservative for systematic sampling).
ZLO, ZHI: z range of the detectors counted as 'slab' (membrane and cathode; end-wall detectors are those with face_z != 0)."""
import sys, csv, json, numpy as np, uproot
prefix, nj, npt, mapcsv, zlo, zhi = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], float(sys.argv[5]), float(sys.argv[6])
hp = sys.argv[7] if len(sys.argv) > 7 else 'opt_' + prefix.replace('src_', '')
rows = list(csv.DictReader(open(mapcsv)))
nch = len(rows)
cls = np.zeros(nch, int)      # 0 membrane, 1 cathode, 2 end wall
zdet = np.zeros(nch); xdet = np.zeros(nch); ydet = np.zeros(nch)
for r in rows:
    i = int(r['copynumber'])
    fy, fz, fx = abs(float(r['face_y'])), abs(float(r['face_z'])), abs(float(r['face_x']))
    cls[i] = 0 if fy > 0.5 else (2 if fz > 0.5 else 1)
    xdet[i], ydet[i], zdet[i] = float(r['x_cm']), float(r['y_cm']), float(r['z_cm'])
pts = list(csv.DictReader(open(prefix + '_points.csv')))
P = len(pts)
job = np.array([int(p['job']) for p in pts]); line = np.array([int(p['line']) for p in pts])
w = np.array([float(p['w']) for p in pts]); reg = np.array([int(p['region']) for p in pts]); chunk = np.array([int(p['chunk']) for p in pts])
key = {(j, l): k for k, (j, l) in enumerate(zip(job, line))}
C = np.zeros((P, nch), np.float32)
for j in range(nj):
    t = uproot.open('%s_%d_hist.root' % (hp, j))['pmtresponse/OpDets'].arrays(['EventID', 'OpChannel', 'CountDetected'], library='np')
    for e, c, n in zip(t['EventID'], t['OpChannel'], t['CountDetected']):
        if n > 0:
            C[key[(j, int(e))], int(c)] += n
print('points', P, 'events with counts', int((C.sum(1) > 0).sum()), 'photons shot', P * npt, ' photons detected total %.0f' % C.sum())
import os
# gap-field correction (AI -- gap-field.md): light yield factor per region of the deposit: y side 0.67, z ends 0.68, others 1.00. GAP=1 applies it; GAP unset: unweighted.
FAC = np.array([1.0, 0.67, 0.68, 1.0, 1.0, 1.0, 1.0]) if os.environ.get('GAP') else np.ones(7)
SUF = '_gap' if os.environ.get('GAP') else ''
w = w * FAC[reg]
X = (C * w[:, None]).astype(np.float64)      # photons per event represented by each pick, per detector: a deposit of ph photons is picked f*b*ph/NPT times on average, so each pick stands for NPT/(f*b) of its photons and c/NPT of those arrive: c * w
slab = (zdet >= zlo) & (zdet <= zhi)
cn = {int(l.split()[0]): l.split()[1] for l in open('chunk_names.txt')}
cl = {0: 'neutrino', 1: 'materials', 2: 'lar_bulk', 3: 'mesh', 4: 'foam_n', 5: 'Ar39', 6: 'Ar39', 7: 'cavern top x+', 8: 'cavern top x+', 9: 'cavern bottom x-', 10: 'cavern bottom x-',
      11: 'cavern low y', 12: 'cavern low y', 13: 'cavern high y', 14: 'cavern high y', 15: 'cavern z'}
cc = np.array([cl[c] for c in range(16)])[chunk]
rn = {0: 'active', 1: 'y side', 2: 'end', 3: 'below anode', 4: 'above anode', 5: 'enclosure', 6: 'cryo in box'}
out = {}


def tot(mp, md):
    """sum over picks in mask mp and detectors in mask md: value and error"""
    s = X[mp][:, md].sum(1)
    return s.sum(), np.sqrt((s ** 2).sum())


names = ['membrane', 'cathode', 'end wall']
print('\n== photons arriving per event from deposits in the window, by detector class (slab detectors: z %.0f to %.0f)' % (zlo, zhi))
print('%-10s %6s %14s %12s %14s %12s %8s %8s' % ('class', 'ndet', 'inside', 'err', 'outside', 'err', 'out/in', 'miss %'))
for k in range(3):
    md = (cls == k) & (slab if k < 2 else np.ones(nch, bool))
    if md.sum() == 0: continue
    a, ea = tot(reg == 0, md); b, eb = tot(reg != 0, md)
    ratio = b / a if a > 0 else np.inf
    er = ratio * np.hypot(ea / a, eb / b) if a > 0 and b > 0 else 0
    print('%-10s %6d %14.5g %12.3g %14.5g %12.3g %8.3f %8.1f   (out/in err %.3f)' % (names[k], md.sum(), a, ea, b, eb, ratio, 100 * b / (a + b), er))
    out[names[k]] = dict(n=int(md.sum()), inside=a, inside_err=ea, outside=b, outside_err=eb)
print('\n== outside part by region (columns: photons arriving per event, error), per class')
for k in range(3):
    md = (cls == k) & (slab if k < 2 else np.ones(nch, bool))
    if md.sum() == 0: continue
    print(names[k])
    for r in range(7):
        a, ea = tot(reg == r, md)
        if a: print('   %-14s %12.5g +- %.3g' % (rn[r], a, ea))
print('\n== by source class, per detector class (photons arriving per event: inside region 0 | outside regions)')
labs = list(dict.fromkeys(cl.values()))
for k in range(3):
    md = (cls == k) & (slab if k < 2 else np.ones(nch, bool))
    if md.sum() == 0: continue
    print(names[k])
    for L in labs:
        a, ea = tot((cc == L) & (reg == 0), md); b, eb = tot((cc == L) & (reg != 0), md)
        if a or b: print('   %-18s inside %12.5g +- %-10.3g outside %12.5g +- %.3g' % (L, a, ea, b, eb))
print('\n== membrane detectors of the slab, individually (photons arriving per event; inside, outside, outside/inside, outside fraction)')
mem = np.where((cls == 0) & slab)[0]
tab = []
for d in mem:
    md = np.zeros(nch, bool); md[d] = True
    a, ea = tot(reg == 0, md); b, eb = tot(reg != 0, md)
    tab.append((d, xdet[d], ydet[d], zdet[d], a, ea, b, eb))
    print('%4d x%7.1f y%7.1f z%7.1f  in %11.4g +- %-9.3g out %11.4g +- %-9.3g  out/in %6.3f  out frac %.3f' % (d, xdet[d], ydet[d], zdet[d], a, ea, b, eb, b / a if a else 0, b / (a + b) if a + b else 0))
json.dump(dict(classes=out, membrane=[list(map(float, t)) for t in tab]), open(prefix + SUF + '_results.json', 'w'), indent=1)
np.savez_compressed(prefix + SUF + '_X.npz', X=X.astype(np.float32), reg=reg, chunk=chunk, cls=cls, slab=slab, w=w)

# comparison with the chain's semi-analytical model on the same event (all deposits of the active volume; counts x 20 for ScintPreScale)
import os
if os.path.exists('semi_counts.csv'):
    sc = np.zeros(nch)
    for l in list(open('semi_counts.csv'))[1:]:
        a, b = l.split(','); sc[int(a)] = float(b) * 20
    print('\n== inside light: full simulation (deposits of the window) against the chain semi-analytical model (all active deposits, x20)')
    print('%-10s %6s %14s %14s %14s %8s' % ('class', 'ndet', 'full', 'err', 'semi', 'full/semi'))
    for k in range(3):
        md = (cls == k) & (slab if k < 2 else np.ones(nch, bool))
        if md.sum() == 0: continue
        a, ea = tot(reg == 0, md)
        print('%-10s %6d %14.5g %14.3g %14.5g %8.3f' % (names[k], md.sum(), a, ea, sc[md].sum(), a / sc[md].sum() if sc[md].sum() else 0))
    for k in (0, 1):
        md = (cls == k) & slab
        # per detector ratio spread: pairs with full counts above 10 sigma-ish
        r = []; 
        for d in np.where(md)[0]:
            m1 = np.zeros(nch, bool); m1[d] = True
            a, ea = tot(reg == 0, m1)
            r.append((d, a, ea, sc[d]))
        r = np.array(r); ok = r[:, 3] > 0
        z = (r[ok, 1] - r[ok, 3]) / np.hypot(r[ok, 2], 1e-9 + 0)
        print(names[k], 'detectors', len(r), ' mean full/semi per detector %.3f, rms spread of the ratio %.3f, mean relative error of full %.3f' % ((r[ok, 1] / r[ok, 3]).mean(), (r[ok, 1] / r[ok, 3]).std(), (r[ok, 2] / r[ok, 1]).mean()))
