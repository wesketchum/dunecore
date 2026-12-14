"""Tabulate the frame header fields of WIBEth and TDEEth fragments in the first record of a DUNE-DAQ HDF5 file.

usage: vdhdr.py FILE [max fragments per type]      (DUNE-DAQ environment, h5py)
"""
import collections
import struct
import sys

import h5py

FRAG_HDR = 72
FRAME = 7200
fname = sys.argv[1]
limit = int(sys.argv[2]) if len(sys.argv) > 2 else 40

with h5py.File(fname, "r") as f:
    print("attrs", {k: (v if len(str(v)) < 80 else "...") for k, v in f.attrs.items()})
    records = sorted(k for k in f.keys() if k.startswith("TriggerRecord"))
    print("records", len(records), records[:2])
    group = f[records[0]]["RawData"]
    kinds = collections.Counter(name.split("_")[-1] for name in group)
    print("datasets by type", dict(kinds))
    for kind in ("WIBEth", "TDEEth"):
        names = sorted(n for n in group if n.endswith(kind))
        if not names:
            continue
        sizes = collections.Counter(group[n].shape[0] for n in names)
        print(f"\n== {kind}: {len(names)} fragments, sizes {dict(sizes.most_common(4))}")
        fields = collections.defaultdict(collections.Counter)
        layout = collections.defaultdict(set)
        for n in names:
            head = group[n][:FRAG_HDR + 32].tobytes()
            w0 = struct.unpack_from("<Q", head, FRAG_HDR)[0]
            layout[((w0 >> 6) & 0x3F, (w0 >> 12) & 0x3FF)].add(((w0 >> 22) & 0xF, (w0 >> 26) & 0xFF))
        for (det, crate), ss in sorted(layout.items()):
            slots = sorted({s for s, _ in ss})
            streams = sorted({t for _, t in ss})
            print(f"   det {det} crate {crate}: {len(ss)} streams; slots {slots}; stream ids {streams}")
        for n in names[:limit]:
            data = group[n][:].tobytes()
            fh = struct.unpack_from("<IIQQQQQIIIIII", data, 0)
            fields["frag.version"][fh[1]] += 1
            fields["frag.type"][fh[9]] += 1
            fields["frag.window_ticks"][fh[6] - fh[5]] += 1
            fields["frag.detector_id"][fh[10] >> 16] += 1
            nframes = (len(data) - FRAG_HDR) // FRAME
            fields["frames"][nframes] += 1
            prev_ts = prev_seq = None
            for i in range(nframes):
                w0, ts, h0, h1 = struct.unpack_from("<QQQQ", data, FRAG_HDR + i * FRAME)
                fields["daq.version"][w0 & 0x3F] += 1
                fields["daq.det_id"][(w0 >> 6) & 0x3F] += 1
                fields["daq.block_length"][(w0 >> 52) & 0xFFF] += 1
                seq = (w0 >> 40) & 0xFFF
                if prev_ts is not None:
                    fields["ts step"][ts - prev_ts] += 1
                    fields["seq step"][(seq - prev_seq) & 0xFFF] += 1
                prev_ts, prev_seq = ts, seq
                if i == 0:
                    fields["first ts - trigger ts"][ts - fh[4]] += 1
                    fields["first ts - window begin"][ts - fh[5]] += 1
                if kind == "TDEEth":
                    fields["tde.reserved"][h0 & 0x3FFFFFF] += 1
                    fields["tde.tde_errors"][(h0 >> 26) & 0xFFFF] += 1
                    fields["tde.tde_header"][(h0 >> 42) & 0x3FF] += 1
                    fields["tde.version"][(h0 >> 52) & 0xF] += 1
                    fields["tde.channel"][(h0 >> 56) & 0xFF] += 1
                    fields["tde.TAItime - ts"][h1 - ts] += 1
                else:
                    fields["wib.word0 low 32"][h0 & 0xFFFFFFFF] += 1
        for key, counter in fields.items():
            print(f"   {key}: {dict(counter.most_common(6))}" + (" ..." if len(counter) > 6 else ""))
