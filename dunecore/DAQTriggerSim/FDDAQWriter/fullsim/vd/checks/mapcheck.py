"""Compare where each electronics channel sits on a CRP in ProtoDUNE-VD and in the FD-VD simulation map.

usage: mapcheck.py detector_pdvd.json PD2VDTPCChannelMap_v2.txt detector_vd.json FDVDChannelMap_Sim_v1.txt

For a CRP, every electronics channel (slot, stream, stream channel; for top CRPs the card and
channel on the card) is given the strip it reads in the geometry: the view, which quarter of
the CRP (the TPC's offset from the CRP centre) and the strip's coordinate across its view,
relative to the CRP centre.  The same electronics channel is then compared between detectors.
"""
import collections
import json
import sys

CRP = 3072


def strips(detector_path):
    """offline channel -> list of (view, tpc offset from CRP centre (2 coordinates), strip coordinate from CRP centre)."""
    d = json.load(open(detector_path))
    tpcs = {(t["cryostat"], t["tpc"]): t for t in d["tpcs"]}
    crp_tpcs = collections.defaultdict(set)
    for u in d["units"]:
        for w in u["wires"]:
            for _, first_channel, count, step in w["pieces"]:
                crp_tpcs[first_channel // CRP].add((w["cryostat"], w["tpc"]))
    centre = {c: [sum(tpcs[k]["centre"][i] for k in ks) / len(ks) for i in range(3)] for c, ks in crp_tpcs.items()}
    out = collections.defaultdict(list)
    for u in d["units"]:
        for w in u["wires"]:
            t = tpcs[(w["cryostat"], w["tpc"])]
            p = next(q for q in t["planes"] if q["plane"] == w["plane"])
            direction = p["increasing_wire_direction"]
            axis = max(range(3), key=lambda i: abs(t["drift_direction"][i]))
            for first_wire, first_channel, count, step in w["pieces"]:
                for k in range(count):
                    channel = first_channel + step * k
                    c = centre[channel // CRP]
                    s = p["s0"] + (first_wire + k) * p["pitch"] - sum(c[i] * direction[i] for i in range(3))
                    offset = tuple((t["centre"][i] > c[i] + 1) - (t["centre"][i] < c[i] - 1) for i in range(3) if i != axis)   # which side of the CRP centre
                    out[channel].append((p["view"], offset, round(s, 2)))
    return {c: sorted(v) for c, v in out.items()}


def electronics(map_path):
    """offline channel -> (detector id, crate, slot, stream, stream channel)."""
    out = {}
    for line in open(map_path):
        p = [int(v) for v in line.split()]
        out[p[0]] = (p[1], p[3], p[4], p[5], p[6])
    return out


def crp_table(strip, elec, crp, top):
    """electronics channel within the CRP -> strips.  Top cards are numbered in (crate, slot) order."""
    chans = range(crp * CRP, (crp + 1) * CRP)
    if top:
        cards = {card: i for i, card in enumerate(sorted({elec[c][1:3] for c in chans}))}
        return {(cards[elec[c][1:3]], elec[c][4]): strip[c] for c in chans}
    return {elec[c][2:5]: strip[c] for c in chans}


def compare(name, a, b, tolerance=0.3):
    keys = sorted(set(a) & set(b))
    same_view = sum(1 for k in keys if [s[0] for s in a[k]] == [s[0] for s in b[k]])
    same_quarter = sum(1 for k in keys if [s[:2] for s in a[k]] == [s[:2] for s in b[k]])
    shifts = [abs(x[2] - y[2]) for k in keys if [s[:2] for s in a[k]] == [s[:2] for s in b[k]] for x, y in zip(a[k], b[k])]
    close = sum(1 for k in keys if [s[:2] for s in a[k]] == [s[:2] for s in b[k]] and all(abs(x[2] - y[2]) <= tolerance for x, y in zip(a[k], b[k])))
    print(f"{name}: {len(keys)} electronics channels in both ({len(a)} and {len(b)}); same view {same_view}; same view and quarter of the CRP {same_quarter}; "
          f"strip within {tolerance} cm {close}; largest strip shift where the quarter agrees {max(shifts) if shifts else float('nan'):.2f} cm")
    return keys


pd_strip, pd_elec = strips(sys.argv[1]), electronics(sys.argv[2])
fd_strip, fd_elec = strips(sys.argv[3]), electronics(sys.argv[4])

pd_crps = {c // CRP: e[0] for c, e in pd_elec.items()}
fd_first = {}
for c, e in fd_elec.items():
    fd_first.setdefault(e[0], c // CRP)
print("ProtoDUNE-VD CRPs (channel block: detector id):", dict(sorted(pd_crps.items())), "| FD CRPs compared:", fd_first)

compare("BOTTOM, FD CRP against the ProtoDUNE-VD CRP it copies (block 0)", crp_table(pd_strip, pd_elec, 0, False), crp_table(fd_strip, fd_elec, fd_first[10], False))
compare("BOTTOM, the two ProtoDUNE-VD CRPs against each other (blocks 0 and 1)", crp_table(pd_strip, pd_elec, 0, False), crp_table(pd_strip, pd_elec, 1, False))
compare("TOP, FD CRP against the ProtoDUNE-VD CRP it copies (block 2)", crp_table(pd_strip, pd_elec, 2, True), crp_table(fd_strip, fd_elec, fd_first[11], True))

# How the two ProtoDUNE-VD bottom CRPs differ: try the mirror images of block 1.
a = crp_table(pd_strip, pd_elec, 0, False)
b = crp_table(pd_strip, pd_elec, 1, False)
for label, flip in (("as is", lambda s: s), ("strip coordinate and quarter mirrored", lambda s: (s[0], tuple(-v for v in s[1]), round(-s[2], 2)))):
    match = sum(1 for k in a if k in b and all(x[0] == y[0] and abs(x[2] - y[2]) <= 0.6 for x, y in zip(a[k], sorted(flip(s) for s in b[k]))))
    print(f"   ProtoDUNE-VD bottom block 1 {label}: {match} of {len(a)} electronics channels read the same view at the same strip position as block 0")
