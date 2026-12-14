"""Compare a DAQ HDF5 record written by FDDAQWriter with the raw digits it was written from.

usage: roundtrip.py FILE.hdf5 CHANNELMAP.txt DIGITS.bin [DIGITS.bin ...]     (h5py, numpy)

DIGITS.bin files come from alldigits.C.  Every fragment of the first record is unpacked
(WIBEth and TDEEth share the sample layout: 32 bytes of headers, then 64 samples of 64
channels of 14 bits), its channels are found through the channel map, and each is compared
with the simulated samples over the whole frames the file holds.
"""
import struct
import sys

import h5py
import numpy as np

FRAG_HDR, FRAME = 72, 7200
h5name, mapname = sys.argv[1], sys.argv[2]

chmap = {}
for line in open(mapname):
    p = line.split()
    chmap[(int(p[1]), int(p[3]), int(p[4]), int(p[5]), int(p[6]))] = int(p[0])

art = {}
for name in sys.argv[3:]:
    raw = open(name, "rb").read()
    pos = 0
    while pos < len(raw):
        channel, n = struct.unpack_from("<II", raw, pos)
        art[channel] = np.frombuffer(raw, dtype=np.int16, count=n, offset=pos + 8)
        pos += 8 + 2 * n

weights = (1 << np.arange(14)).astype(np.int32)
nfrag = nchan = nsample = ndiff = nmissing = 0
kinds = {}
with h5py.File(h5name, "r") as f:
    record = sorted(k for k in f if k.startswith("TriggerRecord"))[0]
    group = f[record]["RawData"]
    for name in group:
        kind = name.split("_")[-1]
        if kind not in ("WIBEth", "TDEEth"):
            continue
        data = group[name][:].view(np.uint8)
        nframes = (len(data) - FRAG_HDR) // FRAME
        frames = data[FRAG_HDR:].reshape(nframes, FRAME)
        w0 = int(frames[0, :8].view("<u8")[0])
        det, crate, slot, stream = (w0 >> 6) & 0x3F, (w0 >> 12) & 0x3FF, (w0 >> 22) & 0xF, (w0 >> 26) & 0xFF
        bits = np.unpackbits(frames[:, 32:].reshape(nframes, 64, 112), axis=2, bitorder="little")
        adc = (bits.reshape(nframes, 64, 64, 14) * weights).sum(axis=3).transpose(2, 0, 1).reshape(64, nframes * 64)
        nfrag += 1
        kinds[kind] = kinds.get(kind, 0) + 1
        for k in range(64):
            channel = chmap[(det, crate, slot, stream, k)]
            if channel not in art:
                nmissing += 1
                continue
            n = adc.shape[1]
            ndiff += int((adc[k] != art[channel][:n]).sum())
            nsample += n
            nchan += 1
print(f"ROUNDTRIP {h5name} {record}: {nfrag} fragments {kinds}, {nchan} channels, {nsample} samples compared, "
      f"{ndiff} differ, {nmissing} channels not in the digit files; {len(art)} channels simulated")
sys.exit(0 if ndiff == 0 and nmissing == 0 and nchan == nfrag * 64 else 1)
