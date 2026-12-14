"""Per-record structure check of a DAQ HDF5 file of WIBEth and TDEEth fragments, and one unpack of each type.

usage: vdfilecheck.py FILE      (DUNE-DAQ environment)
"""
import collections
import struct
import sys

import h5py

import daqdataformats  # noqa: F401
import hdf5libs
import rawdatautils.unpack.tde as tde
import rawdatautils.unpack.wibeth as wibeth

fname = sys.argv[1]
with h5py.File(fname, "r") as f:
    print("attrs", {k: (v if len(str(v)) < 60 else "...") for k, v in f.attrs.items()})
    records = sorted(k for k in f.keys() if k.startswith("TriggerRecord"))
    print("records", len(records))
    for rec in records:
        group = f[rec]["RawData"]
        kinds = collections.Counter()
        sizes = collections.Counter()
        crates = collections.defaultdict(set)
        first_ts = set()
        trig_ts = set()
        for name in group:
            kind = name.split("_")[-1]
            if kind not in ("WIBEth", "TDEEth"):
                continue
            ds = group[name]
            kinds[kind] += 1
            sizes[ds.shape[0]] += 1
            head = ds[0:88].tobytes()
            trig_ts.add(struct.unpack_from("<Q", head, 24)[0])
            w0, ts = struct.unpack_from("<QQ", head, 72)
            crates[(w0 >> 6) & 0x3F].add((w0 >> 12) & 0x3FF)
            first_ts.add(ts)
        print(rec, dict(kinds), "sizes", dict(sizes), "crates per detector id", {d: len(c) for d, c in sorted(crates.items())},
              "one trigger timestamp", len(trig_ts) == 1, "first frame timestamps equal to it", first_ts == trig_ts)

h5 = hdf5libs.HDF5RawDataFile(fname)
record = h5.get_all_record_ids()[0]
seen = set()
for sid in h5.get_source_ids(record):
    frag = h5.get_frag(record, sid)
    kind = str(frag.get_fragment_type()).split(".")[-1]
    if kind in seen or kind not in ("kWIBEth", "kTDEEth"):
        continue
    seen.add(kind)
    unpack = tde if kind == "kTDEEth" else wibeth
    adc = unpack.np_array_adc(frag)
    ts = unpack.np_array_timestamp(frag)
    print("UNPACK", kind, "detector id", frag.get_detector_id(), "adc", adc.shape, "mean", round(float(adc.mean()), 1),
          "min", int(adc.min()), "max", int(adc.max()), "sample step", float(ts[1] - ts[0]))
    if len(seen) == 2:
        break
