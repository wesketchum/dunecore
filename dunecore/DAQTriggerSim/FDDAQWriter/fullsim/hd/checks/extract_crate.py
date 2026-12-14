"""Copy the WIBEth fragments of one crate (one APA) of one TriggerRecord out of a DUNE-DAQ HDF5 file.

usage: extract_crate.py <hdf5 file> <trigger number> <crate> <output file>
The output is the fragments, header included, one after the other.
"""
import struct
import sys

import h5py

FRAGMENT_HEADER_BYTES = 72

fname, trigger, crate, outname = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
nfound = 0
with h5py.File(fname, "r") as f, open(outname, "wb") as out:
    group = f[f"TriggerRecord{trigger:06d}.0000/RawData"]
    for name in sorted(group):
        if "WIBEth" not in name:
            continue
        dataset = group[name]
        (word,) = struct.unpack("<Q", dataset[FRAGMENT_HEADER_BYTES:FRAGMENT_HEADER_BYTES + 8].tobytes())
        if (word >> 12) & 0x3FF != crate:
            continue
        out.write(dataset[:].tobytes())
        nfound += 1
print(f"EXTRACT {fname} record {trigger} crate {crate}: {nfound} fragments -> {outname}")
