"""Per-record structure check of a DAQ HDF5 file of WIBEth fragments (read-only)."""
import collections
import struct
import sys

import h5py

with h5py.File(sys.argv[1], "r") as f:
    print("attrs", {k: (v if len(str(v)) < 60 else "...") for k, v in f.attrs.items()})
    recs = sorted(k for k in f.keys() if k.startswith("TriggerRecord"))
    print("records", len(recs))
    for rec in recs:
        grp = f[rec]["RawData"]
        nfrag = 0
        sizes = collections.Counter()
        crates = set()
        slots = set()
        streams = set()
        first_ts = set()
        trig_ts = set()
        for name in grp:
            if not name.endswith("WIBEth"):
                continue
            ds = grp[name]
            nfrag += 1
            sizes[ds.shape[0]] += 1
            head = ds[0:88].tobytes()
            trig_ts.add(struct.unpack_from("<Q", head, 24)[0])
            w0, ts = struct.unpack_from("<QQ", head, 72)
            crates.add((w0 >> 12) & 0x3FF)
            slots.add((w0 >> 22) & 0xF)
            streams.add((w0 >> 26) & 0xFF)
            first_ts.add(ts)
        print(rec, "fragments", nfrag, "sizes", dict(sizes), "crates", len(crates), min(crates), max(crates),
              "slots", sorted(slots), "streams", sorted(streams), "trigger ts", sorted(trig_ts),
              "first frame ts equal to it", first_ts == trig_ts)
