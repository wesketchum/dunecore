# FDHDDAQWriter

`FDHDDAQWriter` writes simulated far detector horizontal drift TPC raw digits to a DUNE-DAQ HDF5 raw data file, in the layout the DAQ itself writes. Each art event becomes one TriggerRecord, holding one WIBEth fragment per electronics stream (64 channels).

## Running it

The input file must hold `raw::RawDigit`s. The standard detector simulation keeps only signal-processed wires, so use the `notpcsigproc` variant. For the 1x2x6 geometry:

```
lar -c prod_eminus_1-500MeV_dune10kt_1x2x6.fcl -n 2 -o gen.root
lar -c standard_g4_dune10kt_1x2x6.fcl -s gen.root -o g4.root
lar -c detsim_dune10kt_1x2x6_notpcsigproc.fcl -s g4.root -o detsim.root
lar -c fdhddaqwriter_dune10kt_1x2x6.fcl -s detsim.root --no-output
```

The last step writes `fdhdsim_raw_run<run number>_0000.hdf5` in the current directory. An existing file of the same name is replaced. A 1x2x6 event has 30720 channels in 480 streams and takes about 320 MB in the file.

Any generator fcl can replace the first step. For another job, add the module as an analyzer (`@local::FDHDdaqwriter` in `FDHDDAQWriter.fcl`) and set `services.TPCChannelMapService: @local::fdhdwibethchannelmap` (in `FDHDChannelMapService.fcl`), as `fdhddaqwriter_dune10kt_1x2x6.fcl` does.

## Parameters

| Parameter | Default | Meaning |
|---|---|---|
| `rawdigitlabel` | `"tpcrawdecoder:daq"` | Input tag of the raw digits |
| `FileNamePrefix` | `"fdhdsim_raw"` | Files are named `<prefix>_run<6-digit run>_<4-digit file index>.hdf5` |
| `ApplicationName` | `"FDHDDAQWriter"` | Stored in the file's `application_name` attribute |
| `MaxFileSizeMB` | `0` | Start a new file (next file index) once this much is written; `0` gives one file per run |
| `TriggerType` | `1` | Trigger type bits of the TriggerRecordHeader |
| `DAQEthHeaderVersion` | `0` | Version field of each frame's DAQEthHeader |
| `WIBEthHeaderVersion` | `5` | Version field of each frame's WIBEthHeader (5 in ProtoDUNE-HD data) |

## What is in the file

- A file holds one run. A new run, or reaching `MaxFileSizeMB`, closes the file and opens another.
- The trigger number is the art event number.
- Consecutive art events with the same run and event number are written as one TriggerRecord, each adding the streams of its own digits. A detector too large to simulate in one job can then be simulated in pieces and given to the writer one piece at a time, with all the pieces of an event before the next event. The record's fragments are held in memory until the event number changes.
- Electronics addresses (crate, slot, stream) come from the channel map. SourceIDs count up from 1 in (crate, slot, stream) order, and the file's `source_id_geo_id_map` attribute records the correspondence.
- ADC values and pedestals are those of the simulation, unchanged.

## Limitations

- The simulation samples every 500 ns and the WIBEth readout every 512 ns. Samples are written unchanged and labelled as 512 ns apart; nothing is resampled.
- The simulation has no absolute time. Each record is stamped with the wall-clock time at which it is written.
- A WIBEth frame holds 64 samples. Samples beyond the last whole frame are dropped (6000 simulated samples give 93 frames, 5952 samples).
- The record and fragment headers use the versions of the `dunedaqdataformats` product in the offline release. Tools from newer DAQ releases that require later versions may reject them.
