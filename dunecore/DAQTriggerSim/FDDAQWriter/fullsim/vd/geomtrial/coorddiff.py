"""Compare two geomdump outputs: every volume that exists in both must have the same global box.
usage: coorddiff.py dump_v6.txt dump_trial.txt"""
import sys, collections


def load(p):
    d = {}
    for line in open(p):
        t = line.split()
        d[t[0]] = list(map(float, t[1:7]))
    return d


a, b = load(sys.argv[1]), load(sys.argv[2])
only_a = sorted(set(a) - set(b))
only_b = sorted(set(b) - set(a))
print("volumes v6 %d, trial %d, only in v6 %d, only in trial %d" % (len(a), len(b), len(only_a), len(only_b)))


def cls(k):
    return k.split('/')[-1].rsplit('_', 1)[0]


cnt = collections.Counter(cls(k) for k in a)
maxd = collections.defaultdict(float)
moved = collections.defaultdict(int)
for k in set(a) & set(b):
    d = max(abs(x - y) for x, y in zip(a[k], b[k]))
    c = cls(k)
    maxd[c] = max(maxd[c], d)
    if d > 1e-6:
        moved[c] += 1
print("%-26s %6s %14s %8s" % ("volume", "n", "max |diff| cm", "n moved"))
for c in sorted(cnt):
    print("%-26s %6d %14.3g %8d" % (c, cnt[c], maxd[c], moved[c]))
for k in only_a[:5] + only_b[:5]:
    print("only:", k)
for name in ("volCryostat_0", "volGaseousArgon_0", "volEnclosureTPC_0"):
    for k in a:
        if k.endswith("/" + name):
            print(name, "v6   ", a[k])
            print(name, "trial", b.get(k))
