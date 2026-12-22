# /// script
# dependencies = ["numpy"]
# ///
"""Combine run A (common factor) and run B (boosted near field) of the slab by inverse variance.
usage: combine.py ZLO ZHI  (reads src_common_X.npz, src_boost_X.npz and the points files; v6_map.csv)
Prints, for membrane and cathode detectors of the slab: inside, outside, ratio, missing fraction, outside by region and by source class."""
import sys, csv, numpy as np
rows = list(csv.DictReader(open('v6_map.csv')))
nch = len(rows)
cls = np.zeros(nch, int)
for r in rows:
    cls[int(r['copynumber'])] = 0 if abs(float(r['face_y'])) > .5 else (2 if abs(float(r['face_z'])) > .5 else 1)
import os
SUF = '_gap' if os.environ.get('GAP') else ''
runs = [np.load('src_%s%s_X.npz' % (m, SUF)) for m in ('common', 'boost')]
cl = {0: 'neutrino', 1: 'materials', 2: 'lar_bulk', 3: 'mesh', 4: 'foam_n', 5: 'Ar39', 6: 'Ar39', 7: 'cavern top x+', 8: 'cavern top x+', 9: 'cavern bottom x-', 10: 'cavern bottom x-',
      11: 'cavern low y', 12: 'cavern low y', 13: 'cavern high y', 14: 'cavern high y', 15: 'cavern z'}
rn = {1: 'y side', 2: 'end', 3: 'below anode', 4: 'above anode', 5: 'enclosure', 6: 'cryo in box'}


def est(z, mp, md):
    s = z['X'][mp][:, md].astype(np.float64).sum(1)
    return s.sum(), (s ** 2).sum()


def comb(f):
    """f(z) -> (value, variance) per run; inverse-variance mean"""
    v = [f(z) for z in runs]
    wts = [1 / max(x[1], 1e-30) for x in v]
    m = sum(w * x[0] for w, x in zip(wts, v)) / sum(wts)
    return m, np.sqrt(1 / sum(wts)), [x[0] for x in v], [np.sqrt(x[1]) for x in v]


for k, name in ((0, 'membrane'), (1, 'cathode')):
    slabmask = runs[0]['slab']
    md = (cls == k) & slabmask
    print('\n##', name, 'detectors of the slab:', md.sum())
    ins = comb(lambda z: est(z, z['reg'] == 0, md))
    out = comb(lambda z: est(z, z['reg'] != 0, md))
    print('inside  %.4g +- %.2g   (A %.4g +- %.2g, B %.4g +- %.2g)' % (ins[0], ins[1], ins[2][0], ins[3][0], ins[2][1], ins[3][1]))
    print('outside %.4g +- %.2g   (A %.4g +- %.2g, B %.4g +- %.2g)' % (out[0], out[1], out[2][0], out[3][0], out[2][1], out[3][1]))
    r = out[0] / ins[0]
    er = r * np.hypot(out[1] / out[0], ins[1] / ins[0])
    fm = out[0] / (out[0] + ins[0])
    efm = fm * (1 - fm) * np.hypot(out[1] / out[0], ins[1] / ins[0])
    print('outside/inside %.3f +- %.3f ; missing fraction of the total (outside/(inside+outside)) %.3f +- %.3f ; light the chain misses relative to what it has: +%.0f%%' % (r, er, fm, efm, 100 * r))
    print('by region (outside):')
    for rg in rn:
        a = comb(lambda z: est(z, z['reg'] == rg, md))
        if a[0] > 0: print('   %-12s %.4g +- %.2g   (%.1f%% of outside)' % (rn[rg], a[0], a[1], 100 * a[0] / out[0]))
    print('by source class (inside | outside):')
    for L in dict.fromkeys(cl.values()):
        def sel(z, outside):
            cc = np.array([cl[c] for c in range(16)])[z['chunk']]
            return (cc == L) & ((z['reg'] != 0) if outside else (z['reg'] == 0))
        a = comb(lambda z: est(z, sel(z, False), md)); b = comb(lambda z: est(z, sel(z, True), md))
        print('   %-18s in %10.4g +- %-9.2g out %10.4g +- %-9.2g (%.1f%% of outside)' % (L, a[0], a[1], b[0], b[1], 100 * b[0] / out[0]))
    # per detector spread
    dets = np.where(md)[0]
    fr = []
    for d in dets:
        m1 = np.zeros(nch, bool); m1[d] = True
        i = comb(lambda z: est(z, z['reg'] == 0, m1)); o = comb(lambda z: est(z, z['reg'] != 0, m1))
        fr.append((d, i[0], i[1], o[0], o[1]))
    fr = np.array(fr)
    f = fr[:, 3] / (fr[:, 1] + fr[:, 3])
    print('per detector missing fraction: min %.3f  median %.3f  max %.3f ; outside/inside min %.2f median %.2f max %.2f' % (f.min(), np.median(f), f.max(), (fr[:, 3] / fr[:, 1]).min(), np.median(fr[:, 3] / fr[:, 1]), (fr[:, 3] / fr[:, 1]).max()))
    if k == 0:
        print('membrane detectors, combined: det x y z inside +- outside +- missing fraction')
        rr = {int(r['copynumber']): r for r in rows}
        for row in fr:
            d = int(row[0])
            print('  %4d %8.1f %8.1f %8.1f  %10.4g +- %-9.3g %10.4g +- %-9.3g %.3f' % (d, float(rr[d]['x_cm']), float(rr[d]['y_cm']), float(rr[d]['z_cm']), row[1], row[2], row[3], row[4], row[3] / (row[1] + row[3])))
        # sides: +x/-x drift volumes
        for lab, sel_ in (('x>0', np.array([float(rr[int(d)]['x_cm']) > 0 for d in dets])), ('x<0', np.array([float(rr[int(d)]['x_cm']) < 0 for d in dets]))):
            mm = np.zeros(nch, bool); mm[dets[sel_]] = True
            i = comb(lambda z: est(z, z['reg'] == 0, mm)); o = comb(lambda z: est(z, z['reg'] != 0, mm))
            print('  drift side %s: %d detectors, inside %.4g, outside %.4g, missing fraction %.3f' % (lab, mm.sum(), i[0], o[0], o[0] / (i[0] + o[0])))
