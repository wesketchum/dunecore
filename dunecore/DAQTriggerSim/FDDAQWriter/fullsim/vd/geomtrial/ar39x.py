import numpy as np, sys
for p in sys.argv[1:]:
    d = np.load(p); m = (d['chunk'] == 5) | (d['chunk'] == 6)
    x = d['x'][m]; v = d['vol'][m]
    print(p, 'Ar39 deposits', m.sum())
    for lo, hi in [(-760,-700),(-700,-680),(-680,-652),(-652,-600),(600,640),(640,652.2),(652.2,655),(655,660),(660,670),(670,685.2),(685.2,740)]:
        s = (x >= lo) & (x < hi); print('  x %7.1f..%7.1f  n=%7d  per cm %.1f  vol0/1/2 = %d/%d/%d' % (lo, hi, s.sum(), s.sum()/(hi-lo), (v[s]==0).sum(), (v[s]==1).sum(), (v[s]==2).sum()))
