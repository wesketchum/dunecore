"""Deposits of the v6 event and of the trial event (tables made by extract.py), by region and source, and the charge in the
active volume, side by side.
usage: uv run --with numpy python compare.py dep_v6.npz dep_trial.npz
Photons are unscaled: the chain's IonAndScint multiplies the scintillation photons by ScintPreScale = 0.05, so true = stored / 0.05.
Region cuts are those of the outside-light study (regions.py): the extremes of the volTPCActive deposits."""
import sys
import numpy as np

PRESCALE = 0.05
X0, X1, Y1, Z0, Z1 = -652.2, 652.2, 672.5, 0.0, 5976.5
XC = 0.08            # centre of the cathode (-1.92 to 2.08)
DRIFT = 652.1        # anode to cathode centre
SRC = {0: 'neutrino', 1: 'detector materials', 2: 'LAr bulk (Kr85, Ar42, K42, Rn, PDS)', 3: 'cathode mesh', 4: 'foam and neutron gammas',
       5: 'Ar-39', 6: 'Ar-39', 7: 'top-plane gammas', 8: 'top-plane gammas', 9: 'bottom-plane gammas', 10: 'bottom-plane gammas',
       11: 'y-plane gammas', 12: 'y-plane gammas', 13: 'y-plane gammas', 14: 'y-plane gammas', 15: 'z-plane gammas'}
SRC_ORDER = ['top-plane gammas', 'bottom-plane gammas', 'y-plane gammas', 'z-plane gammas', 'Ar-39', 'neutrino', 'detector materials',
             'LAr bulk (Kr85, Ar42, K42, Rn, PDS)', 'cathode mesh', 'foam and neutron gammas']


def load(p):
    d = np.load(p)
    x, y, z, e, nph, nel, vol, ch = (d[k] for k in ('x', 'y', 'z', 'e', 'nph', 'nel', 'vol', 'chunk'))
    ph = nph.astype(np.float64) / PRESCALE
    # coarse region: 0 active, 1 y gap, 2 z gap, 3 below lower anode, 4 above top anode, 5 enclosure, 6 cryostat inside the box
    reg = np.zeros(len(x), np.int8)
    reg[vol == 2] = 5
    r = np.full(len(x), 6, np.int8)
    r[np.abs(y) > Y1] = 1
    r[(z < Z0) | (z > Z1)] = 2
    r[x < X0] = 3
    r[x > X1] = 4
    reg[vol == 1] = r[vol == 1]
    return dict(x=x, y=y, z=z, e=e, ph=ph, nel=nel.astype(np.float64), vol=vol, ch=ch, reg=reg,
                src=np.array([SRC[c] for c in range(16)])[ch])


A, B = load(sys.argv[1]), load(sys.argv[2])
NAMES = ['active volume', 'y-side gaps (|y|>672.5)', 'z-end gaps (z<0 or >5976.5)', 'below the lower anode (x<-652.2)',
         'above the top anode (x>652.2)', 'volEnclosureTPC', 'volCryostat inside the box']


def row(label, a, b, fmt='%12.4g'):
    ra = (b / a) if a else float('nan')
    print(('%-46s' + fmt + fmt + '%9.3f') % (label, a, b, ra))


print('== 1. energy (GeV) and scintillation photons produced (unscaled) by region: v6 | trial | trial/v6')
print('%-46s%12s%12s%9s' % ('region', 'v6', 'trial', 'ratio'))
for tag, key, sc in (('energy GeV', 'e', 1e-3), ('photons', 'ph', 1.0), ('deposits', None, 1.0)):
    print('--', tag)
    for k, n in enumerate(NAMES):
        f = lambda D: (D['reg'] == k).sum() if key is None else D[key][D['reg'] == k].sum() * sc
        row(n, f(A), f(B))
    tot = lambda D: len(D['x']) if key is None else D[key].sum() * sc
    row('all', tot(A), tot(B))
print('-- active volume in pieces (volTPCActive deposits; distance from the anode d = 652.1 - |x - 0.08|)')
print('%-46s%12s%12s%9s%12s%12s%9s' % ('piece', 'E v6 GeV', 'E trial', 'ratio', 'ph v6', 'ph trial', 'ratio'))
for side, sel in (('upper (x>0.08)', lambda D: D['x'] > XC), ('lower (x<0.08)', lambda D: D['x'] <= XC)):
    for part, lo, hi in (('anode side, d<50 cm', 0, 50), ('d 50 to 602 cm', 50, 602.1), ('cathode side, d>602 cm', 602.1, 700)):
        vals = []
        for D in (A, B):
            d = DRIFT - np.abs(D['x'] - XC)
            m = (D['reg'] == 0) & sel(D) & (d >= lo) & (d < hi)
            vals += [D['e'][m].sum() / 1e3, D['ph'][m].sum()]
        print('%-46s%12.4g%12.4g%9.3f%12.4g%12.4g%9.3f' % (side + ', ' + part, vals[0], vals[2], vals[2] / vals[0], vals[1], vals[3], vals[3] / vals[1]))

print('\n== 2. by source: photons produced (unscaled), v6 | trial | ratio, in the regions active volume, above the top anode, below the lower anode, y and z gaps, other')
cols = [('active', [0]), ('above top anode', [4]), ('below lower anode', [3]), ('y gaps', [1]), ('z gaps', [2]), ('encl+cryobox', [5, 6])]
for tag, key, sc in (('photons', 'ph', 1.0), ('energy GeV', 'e', 1e-3)):
    print('--', tag)
    print('%-38s' % 'source' + ''.join('%-9s v6 / trial   ' % c[0][:9] for c in cols))
    for s in SRC_ORDER + ['all']:
        out = '%-38s' % s[:37]
        for nm, rs in cols:
            va = [D[key][(D['reg'] == r) & ((D['src'] == s) | (s == 'all'))].sum() * sc for D in (A, B) for r in rs]
            a = sum(va[:len(rs)])
            b = sum(va[len(rs):])
            out += '%9.3g/%-9.3g  ' % (a, b)
        print(out)

print('\n== 3. charge in the active volume (volTPCActive deposits): number of deposits and ionisation electrons, v6 | trial | trial/v6')
print('%-30s%12s%12s%9s%14s%14s%9s' % ('', 'N v6', 'N trial', 'ratio', 'e- v6', 'e- trial', 'ratio'))
for side, sel in (('all', lambda D: np.ones(len(D['x']), bool)), ('upper volume (x>0.08)', lambda D: D['x'] > XC), ('lower volume (x<0.08)', lambda D: D['x'] <= XC)):
    va = []
    for D in (A, B):
        m = (D['reg'] == 0) & sel(D)
        va += [m.sum(), D['nel'][m].sum()]
    print('%-30s%12d%12d%9.3f%14.4g%14.4g%9.3f' % (side, va[0], va[2], va[2] / va[0], va[1], va[3], va[3] / va[1]))
edges = np.linspace(0, DRIFT, 11)
for side, sel in (('upper volume', lambda D: D['x'] > XC), ('lower volume', lambda D: D['x'] <= XC)):
    print('-- %s, by distance from its anode (cm); statistical error on N is sqrt(N)' % side)
    print('%-16s%10s%10s%9s%14s%14s%9s' % ('d (cm)', 'N v6', 'N trial', 'ratio', 'e- v6', 'e- trial', 'ratio'))
    for i in range(10):
        va = []
        for D in (A, B):
            d = DRIFT - np.abs(D['x'] - XC)
            m = (D['reg'] == 0) & sel(D) & (d >= edges[i]) & (d < edges[i + 1] + (1e-6 if i == 9 else 0))
            va += [m.sum(), D['nel'][m].sum()]
        print('%-16s%10d%10d%9.3f%14.4g%14.4g%9.3f' % ('%.0f-%.0f' % (edges[i], edges[i + 1]), va[0], va[2], va[2] / max(va[0], 1), va[1], va[3], va[3] / max(va[1], 1)))
print('-- by source, active volume: deposits and electrons')
print('%-38s%10s%10s%9s%14s%14s%9s' % ('source', 'N v6', 'N trial', 'ratio', 'e- v6', 'e- trial', 'ratio'))
for s in SRC_ORDER:
    va = []
    for D in (A, B):
        m = (D['reg'] == 0) & (D['src'] == s)
        va += [m.sum(), D['nel'][m].sum()]
    print('%-38s%10d%10d%9.3f%14.4g%14.4g%9.3f' % (s[:37], va[0], va[2], va[2] / max(va[0], 1), va[1], va[3], va[3] / max(va[1], 1)))

print('\n== 4. where the volume sources put their deposits in x (outside the active volume), v6 | trial: deposits with x above 652.2 and below -652.2, Ar-39 and LAr bulk')
for s in ('Ar-39', 'LAr bulk (Kr85, Ar42, K42, Rn, PDS)', 'top-plane gammas', 'bottom-plane gammas'):
    for D, nm in ((A, 'v6'), (B, 'trial')):
        m = D['src'] == s
        xs = D['x'][m & (D['reg'] != 0)]
        print('%-38s %-6s x range of outside deposits %9.2f to %9.2f; above 652.2: %8d (%.3g GeV)  below -652.2: %8d (%.3g GeV)' % (
            s[:37], nm, xs.min() if len(xs) else 0, xs.max() if len(xs) else 0, (D['x'][m] > X1).sum(), D['e'][m & (D['x'] > X1)].sum() / 1e3,
            (D['x'][m] < X0).sum(), D['e'][m & (D['x'] < X0)].sum() / 1e3))
print('\nextreme x of all deposits (any volume): v6 %.2f to %.2f, trial %.2f to %.2f' % (A['x'].min(), A['x'].max(), B['x'].min(), B['x'].max()))

print('\n== 5. charge in the active volume without the neutrino chunk (the two events have different neutrinos): deposits and electrons, v6 | trial | ratio')
for side, sel in (('upper volume', lambda D: D['x'] > XC), ('lower volume', lambda D: D['x'] <= XC)):
    print('-- %s, by distance from its anode (cm)' % side)
    print('%-16s%10s%10s%9s%14s%14s%9s' % ('d (cm)', 'N v6', 'N trial', 'ratio', 'e- v6', 'e- trial', 'ratio'))
    for i in range(10):
        va = []
        for D in (A, B):
            d = DRIFT - np.abs(D['x'] - XC)
            m = (D['reg'] == 0) & sel(D) & (D['src'] != 'neutrino') & (d >= edges[i]) & (d < edges[i + 1] + (1e-6 if i == 9 else 0))
            va += [m.sum(), D['nel'][m].sum()]
        print('%-16s%10d%10d%9.3f%14.4g%14.4g%9.3f' % ('%.0f-%.0f' % (edges[i], edges[i + 1]), va[0], va[2], va[2] / max(va[0], 1), va[1], va[3], va[3] / max(va[1], 1)))
va = []
for D in (A, B):
    m = (D['reg'] == 0) & (D['src'] != 'neutrino')
    va += [m.sum(), D['nel'][m].sum()]
print('all, no neutrino: N %d | %d (%.3f)  e- %.4g | %.4g (%.3f)' % (va[0], va[2], va[2] / va[0], va[1], va[3], va[3] / va[1]))
