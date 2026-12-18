# Full far detector simulation to DAQ HDF5 files

This directory holds what was used in December 2026 to simulate TPC raw digits for the whole far detector, horizontal drift (HD, 150 APAs) and vertical drift (VD, 320 CRUs), and write them as DUNE-DAQ HDF5 raw data files with the writers one directory up (`FDDAQWriter`, and `FDHDDAQWriter` beside it). It is a working record on a hand-off branch, not something meant to be merged: the files here are not installed by the build, so copy a subdirectory into a run directory and work there.

Status in one line: both chains run end to end for 10 events with beam neutrinos and radiological backgrounds, the files pass structure and round-trip checks, and the points under "Open points" are not settled.

## Where everything is

| What | Where |
|---|---|
| Writers, VD simulation channel map, this directory | `wesketchum/dunecore`, branch `wketchum/fd_full_detector_sim` (this branch) |
| The same without this directory, for a pull request | `wesketchum/dunecore`, branch `wketchum/fd_daq_hdf5_writer`; its first four commits are `wketchum/fdhd_daq_hdf5_writer` (the HD-only writer) |
| DAQ-side channel map for simulated HD files (`FDHDSimTPCChannelMap`) | `DUNE-DAQ/detchannelmaps`, branch `wketchum/fdhdsim_channel_map` |
| Event display scripts and notes on what was measured | `wesketchum/dunesw-ai-tools` (private), `skills/event-display` and `knowledge/event-display.md` |
| Three small unpacker bugs met on the way | DUNE-DAQ/rawdatautils issue 133 |

No pull request is open for any of the branches.

## Environment

- dunesw `v11_01_00d00`, qualifier `e28:prof`, in the SL7 container. Make an `mrb` area for that release, check out this branch of dunecore in `srcs/` and build it (`mrb i`). Nothing else needs building.
- The checks that read HDF5 files (`checks/vdfilecheck.py`, `checks/vdhdr.py`, `checks/extract_crate.py`) need a DUNE-DAQ environment (`hdf5libs`, `rawdatautils`); `NFD_DEV_261207_A9` was used. `checks/reccheck.py` and `checks/roundtrip.py` need only `h5py` and `numpy`.

## Vertical drift (`vd/`)

Copy `vd/` to a run directory and, in it:

```
export FHICL_FILE_PATH=.:$FHICL_FILE_PATH
lar -c prodgenie_nu_radiological_decay0_dunevd10kt_full.fcl -n 10 -o gen.root
lar -c g4_dunevd10kt_tpconly.fcl -s gen.root -o g4.root
bash run_vd.sh g4.root 16 4 320
```

`run_vd.sh <g4 file> [anodes per group] [detsim jobs at once] [number of anodes]` runs the detector simulation in groups of Wire-Cell anodes over the same g4 file and then the writer over all the group files. The output is `fdvdsim_raw_run<run>_0000.hdf5`.

| File | What it is |
|---|---|
| `prodgenie_nu_radiological_decay0_dunevd10kt_full.fcl` | `prodgenie_nu_dunevd10kt.fcl` plus the radiological generators in the same event. For neutrinos alone use `prodgenie_nu_dunevd10kt.fcl` |
| `radiological_decay0_dunevd10kt_full.fcl` | The 1x8x14 radiological model (v3.6, nominal rates) adapted to the full geometry. Its header lists every change made |
| `prodbackground_radiological_decay0_dunevd10kt_full.fcl` | Backgrounds alone. Never run |
| `g4_dunevd10kt_tpconly.fcl` | `standard_g4_dunevd10kt.fcl` without the photon simulation and SimChannels: `[rns, largeant, IonAndScint]`. Wire-Cell reads the energy deposits, so the raw digits need nothing else |
| `detsim_dunevd10kt_rawdigits.fcl` | Wire-Cell in "multi-sim" mode: one `raw::RawDigit` collection per anode (`tpcrawdecoder:daq<anode>`), one output file per event, no signal processing |
| `make-multisim-fcl.py` | Copied from dunereco (`dunereco/DUNEWireCell/scripts/`): writes the overlay that lists the anodes of one group |
| `nosp/` | The release's `wcls-fdvd-sim-sigproc-multi.jsonnet` with the signal-processing branch removed (one line changed). `run_vd.sh` puts it first in `WIRECELL_PATH` |
| `checks/vdfilecheck.py` | Per-record structure check of the HDF5 file and one unpack of each fragment type |
| `checks/roundtrip.py`, `alldigits.C`, `digitsummary.C` | Compare a written record with the digits it was written from |
| `checks/mapcheck.py` | Compares the simulation channel map with the ProtoDUNE-VD one, CRP by CRP |
| `checks/vdhdr.py` | Tabulates WIBEth and TDEEth frame header fields |

Measured for 10 events of neutrinos plus radiologicals on a 128-core host:

| Stage | Wall time | Peak memory |
|---|---|---|
| Generation | 62 min | 2.0 GB |
| Geant4, charge only | 9.8 min | 5.9 GB |
| Detector simulation, 20 groups of 16 anodes, 4 at a time | 66 min in all, 12 to 15 min per group | 3.9 GB per group |
| Writer | 8 min | 8.6 GB |

- Output: 73 GB for 10 records (7.3 GB per record): 3840 WIBEth fragments (detector id 10, bottom) and 3840 TDEEth fragments (detector id 11, top), 8448 samples each. The detector simulation's intermediate files take another 36 GB and can be deleted once the writer has run.
- The standard Geant4 job with photon simulation took 311 s and 12.9 GB for one such event, against 66 s and 5.6 GB for the charge-only job.
- Geant4 memory did not grow from 1 event to 10. Reducing it further has not been looked at.

## Vertical drift in 2 GB (`vd/chain/`)

`vd/chain/run_chain.sh` simulates one event of the whole detector as a chain of `lar` processes that each stay below 2 GB, and writes it as one art event with one collection per anode: Fibonacci-compressed `raw::RawDigit` (stage `raw`) or `recob::Wire` (stage `wire`), with all `simb::MCTruth` and the particles that lead to charge in the TPC. It does not write DAQ HDF5 files.

```
mkdir run && cd run
<this directory>/vd/chain/run_chain.sh sim raw              # beam neutrino, raw digits
<this directory>/vd/chain/run_chain.sh -g gen_cosmic.fcl sim wire
```

The header of the script describes the stages, the options (`-g` for the generator, `-w` to write the configuration of a grid job without running) and what a step must respect. It needs this branch of dunecore built (`FDSimMerge`), and larwirecell branch `wketchum/framesaver_compression` built for the `compression` option of `wclsFrameSaver` and for `wclsRandom`.

## Horizontal drift (`hd/`)

Copy `hd/` to a run directory and, in it:

```
export FHICL_FILE_PATH=.:$FHICL_FILE_PATH
lar -c prodgenie_nu_radiological_decay0_dune10kt_full.fcl -n 10 -o gen.root
lar -c standard_g4_dune10kt.fcl -s gen.root -o g4.root
./run_groups.sh g4.root '0 12 24 36 48 60 72 84 96 108 120 132 144' 12 4
```

`run_groups.sh <g4 file> <first APA of each group> [APAs per group] [detsim jobs at once]` does for HD what `run_vd.sh` does for VD. The output is `fdhdsim_full_raw_run<run>_0000.hdf5`, about 40 GB for 10 records.

| File | What it is |
|---|---|
| `prodgenie_nu_radiological_decay0_dune10kt_full.fcl`, `radiological_decay0_dune10kt_full.fcl` | Neutrinos plus the 1x2x6 radiological model (v3.6) adapted to the full geometry; the header of the second lists the changes |
| `prodbackground_radiological_decay0_dune10kt_full.fcl`, `..._full_internal.fcl` | Backgrounds alone, all sources or only those placed by volume name |
| `detsim_dune10kt_apagroup_notpcsigproc.fcl`, `pgrapher/` | Wire-Cell raw-digit simulation of a contiguous group of APAs, 6000 samples |
| `fdhddaqwriter_dune10kt_fullhd.fcl` | The HD writer with the file name prefix for this sample |
| `checks/reccheck.py` | Per-record structure check of the HDF5 file |
| `checks/` (others) | Helpers used once: dump an APA's digits, extract a crate's fragments, print geometry extents, print the neutrino truth |

The HD samples were written with `FDHDDAQWriter`. `FDDAQWriter` (`fddaqwriter_dune10kt.fcl`) is meant to replace it for HD as well, but an HD file written by it has not been compared with one from `FDHDDAQWriter`.

## What was checked

- **Round trip.** HD: two APAs decode from the DAQ file exactly as simulated (0 of 30.5 million samples differ). VD: six CRUs decode exactly as simulated.
- **Structure.** Every record of the VD radiological file has the expected number of fragments, all the same size, one trigger timestamp, and first-frame timestamps equal to it (`checks/vdfilecheck.py`). The other three 10-event files were checked with the same scripts when they were made; rerun the check on any file before relying on it.
- **Event displays.** In the VD radiological sample a track starts at the true neutrino vertex in all 9 records whose vertex is inside the active volume.
- **Radiological level, VD.** About 47 pulses over 6 sigma per CRM per record on the collection plane, in both drift volumes, against a median of zero in the neutrino-only file. The level is the same in CRPs at the upstream and downstream ends and at the side walls as in the interior, within about 3%. That is expected: the external gamma planes at the ends are about 1 m of inactive argon away from the active volume.

## Open points

1. **VD raw digits are 5.57 us (11 samples) late.** The Wire-Cell configuration drifts charge to a response plane 18.1 cm from the collection plane at the bulk speed (1.6056 mm/us at 500 V/cm), the field response file `protodunevd_FR_imbalance3p_260501.json.bz2` carries it the rest at 1.53 mm/us, and the readout window is shifted back at the bulk speed (`wire-cell-cfg/pgrapher/experiment/dune10kt-vd/params-10kt.jsonnet`, `response_time_offset`). The configuration's comments state the number; signal processing and SimChannels are corrected for it, raw digits are not. With the electronics peaking time, a collection signal peaks about 19 samples after drift distance / drift speed. If 500 V/cm is the intended field, the fix is on the Wire-Cell side (a field response at that field, or shifting by the response's own transit time).
2. **The radiological models for the full detectors have not been reviewed by the model's authors.** The choices are in the headers of the two `radiological_decay0_*_full.fcl` files. For VD: a sixth external plane below the bottom anode, cathode-mesh layers on both faces of the cathode with rates scaled by 5.457 from the 1x8x14 model, and the radon-daughter profile mirrored into both drift volumes. For HD: six external planes with the 1x2x6 rates, and the gammas from the APA boards left out.
3. **The external generators have not been counted.** The flat radiological level across the detector cannot tell "shielded" from "not generated"; counting decays per generator label in `gen.root` would. The top and bottom planes, 25 cm from the anodes, would show as a dependence on drift time, which has not been looked at.
4. **VD geometry.** In `dunevd10kt_3view_30deg_v6_refactored` the liquid surface is at the top anode; about 7 cm of liquid argon above it is missing (a known error). The top external plane therefore sits in gas.
5. **VD electronics settings taken on assumption:** bottom gain 7.8 mV/fC, the CRP orientations in the simulation channel map (copied from a ProtoDUNE-VD CRP), and the TDEEth frame header values. The top noise is about twice the bottom's in ADC (11.9 against 5.9); whether that is intended has not been checked.
6. **Sampling period.** The simulation samples every 500 ns; the files label WIBEth samples 512 ns apart and nothing is resampled.
7. **DAQ side.** `FDHDSimTPCChannelMap` exists on the detchannelmaps branch; there is no DAQ-side plugin for the VD simulation map (`FDVDChannelMap_Sim_v1.txt` in `dunecore/ChannelMap`).
8. **Memory.** Geant4 with radiologicals needs about 6 GB and the writer about 9 GB for a VD record. Ideas not tried: raising the particle list's `EnergyCut`, and splitting the backgrounds over several Geant4 jobs with a merge step.
