#!/usr/bin/env python3
"""Make a simulation electronics channel map for the full far detector vertical drift module.

usage: make_fdvd_sim_map.py detector.json PD2VDTPCChannelMap_v2.txt FDVDChannelMap_Sim_v1.txt

No electronics map exists for the full detector, so this one copies the wiring of a
ProtoDUNE-VD CRP onto every far detector CRP.  The two geometries number the 3072 channels
of a CRP the same way (induction 1, induction 2, collection; the same strip directions,
mirrored between bottom and top), so a channel's place within its CRP is carried over.

  bottom CRPs (detector id 10, WIBEth): wired as the ProtoDUNE-VD CRP of crate 11
      (offline channels 0-3071): one crate per CRP, 6 WIBs (slots), 8 streams of 64 channels.
      The crate number is the CRP number + 1.
  top CRPs (detector id 11, TDEEth): the 48 cards of 64 channels of the ProtoDUNE-VD CRP at
      offline channels 6144-9215, kept in its (crate, slot) order and packed 10 to a crate:
      5 crates per CRP (10, 10, 10, 10 and 8 cards), stream 0.  Crate numbers count up from 1
      across the top CRPs.

Not established: the orientation of each far detector CRP (the two ProtoDUNE-VD bottom CRPs
are wired differently from each other; only one is used here), and the real far detector
crate layout.  The columns are those of dune::TPCChannelMapSP: offline channel, detector id,
detector element (CRP number), crate, slot, stream, stream channel, plane, channel in plane,
femb, asic, asic channel.
"""
import json
import sys

CRP_CHANNELS = 3072
BOTTOM_REFERENCE = 0       # first offline channel of the ProtoDUNE-VD bottom CRP used
TOP_REFERENCE = 6144       # first offline channel of the ProtoDUNE-VD top CRP used
CARDS_PER_CRATE = 10

detector_path, reference_path, out_path = sys.argv[1:4]
detector = json.load(open(detector_path))
reference = {}
for line in open(reference_path):
    row = [int(v) for v in line.split()]
    reference[row[0]] = row

tpcs = {(t["cryostat"], t["tpc"]): t for t in detector["tpcs"]}
ncrp = detector["nchannels"] // CRP_CHANNELS
assert ncrp * CRP_CHANNELS == detector["nchannels"]

# Which drift volume each CRP reads: -1 where charge drifts toward smaller coordinate (bottom).
drift = {}
for unit in detector["units"]:
    tpc = tpcs[tuple(unit["tpcs"][0])]
    axis = max(range(3), key=lambda i: abs(tpc["drift_direction"][i]))
    sign = -1 if tpc["drift_direction"][axis] < 0 else 1
    for entry in unit["wires"]:
        for _, first_channel, count, step in entry["pieces"]:
            for channel in (first_channel, first_channel + step * (count - 1)):
                crp = channel // CRP_CHANNELS
                assert drift.setdefault(crp, sign) == sign, f"CRP {crp} is read from both drift volumes"
assert sorted(drift) == list(range(ncrp))

bottom_ref = [reference[BOTTOM_REFERENCE + c] for c in range(CRP_CHANNELS)]
top_ref = [reference[TOP_REFERENCE + c] for c in range(CRP_CHANNELS)]
assert all(r[1] == 10 for r in bottom_ref) and all(r[1] == 11 for r in top_ref)
cards = sorted({(r[3], r[4]) for r in top_ref})
card_index = {card: i for i, card in enumerate(cards)}

nbottom = ntop = 0
with open(out_path, "w") as out:
    for crp in range(ncrp):
        base = crp * CRP_CHANNELS
        if drift[crp] < 0:
            crate = nbottom + 1
            nbottom += 1
            for c, r in enumerate(bottom_ref):
                out.write(f"{base + c}\t10\t{crp}\t{crate}\t{r[4]}\t{r[5]}\t{r[6]}\t{r[7]}\t{r[8]}\t{r[9]}\t{r[10]}\t{r[11]}\n")
        else:
            first_crate = ntop * ((len(cards) + CARDS_PER_CRATE - 1) // CARDS_PER_CRATE) + 1
            ntop += 1
            for c, r in enumerate(top_ref):
                card = card_index[(r[3], r[4])]
                out.write(f"{base + c}\t11\t{crp}\t{first_crate + card // CARDS_PER_CRATE}\t{card % CARDS_PER_CRATE}\t0\t{r[6]}\t{r[7]}\t{r[8]}\t{r[9]}\t{r[10]}\t{r[11]}\n")
print(f"MAP {out_path}: {ncrp} CRPs ({nbottom} bottom, {ntop} top), {detector['nchannels']} channels, {len(cards)} cards per top CRP")
