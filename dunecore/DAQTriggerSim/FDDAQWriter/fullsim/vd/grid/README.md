# Grid test of the full FD-VD simulation chain: 100 cosmic and 100 atmospheric neutrino events

Hand-off notes written on 2026-12-17 for whoever runs the grid test. Nothing has been sent to the grid, and no grid step (`grid_tarball`, `grid_test`, `grid_prepare`) has been run. Read the `dunesw-jobd:env-client` skill and its `knowledge/grid.md` first; these notes only add what is specific to this chain.

## Goal

Two justIN workflows, each 100 jobs of 1 event, of the full dunevd10kt detector with radiological backgrounds, with `raw::RawDigit` output (one collection per anode, Fibonacci-compressed, in one art event) and the pruned truth:

| Sample | Spec name | First stage | What an event is |
|---|---|---|---|
| Cosmic rays | `fdvd-cosmic-raw` | `gen_cosmic.fcl` | One MUSUN muon sampled on a box 5 m outside the detector enclosure (7 m above). The muon need not cross the TPC; the user accepted that |
| Atmospheric neutrinos | `fdvd-atm-raw` | `gen_atm.fcl` | One GENIE interaction in the active volume, weighted Honda flux at solar maximum (`prodgenie_atmnu_max_weighted_dunevd10kt.fcl`) |

Every step of a job must stay within a 1 core / 2 GB slot. The chain and why it is built this way are in `../chain/run_chain.sh` and `../../memplan/PLAN.md`.

## Where things are

- **Work area:** `fdsim-chain-v11` (dunesw v11_01_00d00 `e28:prof`) under `/exp/dune/app/users/wketchum/dunesw-jobd/work/`, shared by the `dunesw-jobd-build` and `dunesw-jobd-gpvm` services. dunecore is on `wketchum/fd_sim_chunk_merge`, larwirecell on `wketchum/framesaver_compression`; both are built in the area's `localProducts`. Neither branch is on GitHub. The chain's fcl files and scripts are used from `srcs/dunecore`, not from the build, so a change to them needs a push to the work clone but no rebuild.
- **Grid configuration, already written:** `runs/grid-cosmic` and `runs/grid-atm` in the area. Each holds the 56 stage fcl files, the fcl files they include, the Wire-Cell jsonnet files, `stages.txt` (label and fcl of each stage, in order) and `grid_steps.json` (the `grid_tarball` and `grid_test` steps, ready to paste into `dunesw_submit`). They were made with `run_chain.sh -g gen_<sample>.fcl -w fdvd-<sample>-raw sim raw`; run that again in the same directory after any change to the chain.
- **One-event checks on the gpvm:** `runs/e2e-cosmic` and `runs/e2e-atm` (simulation and the first 8 anodes), and `runs/e2e-1` (beam neutrino, all 320 anodes).

## What must be true before any grid step

1. **The job service has the `grid-long-chains` change.** It is commit `4dc31d1` on branch `grid-long-chains` of `~/ai_tools/repos/mcp-jobd-dunesw` on the user's laptop, not pushed and not deployed. The user reviews it and updates `/exp/dune/app/users/wketchum/mcp-jobd-dunesw`. Without it the grid job keeps all 40 raw-digit stage files (about 68 GB), cannot find the shipped jsonnet files, and `grid_prepare` refuses more than 20 jobs. To check that it is deployed, look for `GRID_CONFIRM_JOBS` in `/exp/dune/app/users/wketchum/mcp-jobd-dunesw/pack/dunesw.py`. The tests that run a generated jobscript were skipped on the laptop (no GNU `time`); run `python3 tests/test_dunesw_grid.py` on a Fermilab host once, with `MCP_JOBD_DIR=/exp/dune/app/users/wketchum/mcp-jobd`.
2. **A justIN session on the gpvm node** (`dunesw_auth` shows its age; on 2026-12-17 it had 4.4 days left on dunegpvm05). If it is missing or old the user runs the command `dunesw_auth` gives. Never run `justin` or `htgettoken` yourself.
3. **The MCP servers are connected.** They dropped during the preparation session; the user reconnects them with `/mcp`.

## Steps

All on `dunesw-jobd-gpvm`, area `fdsim-chain-v11`.

1. **Ship.** One tarball serves both samples, because the two directories hold the same files and a tarball takes each base name once. Submit the `grid_tarball` step of `runs/grid-cosmic/grid_steps.json` as it is (67 files and `products: true`). Everything in it becomes public on `/cvmfs`; it holds only fcl, jsonnet and the two builds.
2. **Test each sample.** Submit the `grid_test` step of `runs/grid-cosmic/grid_steps.json`, then the one of `runs/grid-atm/grid_steps.json` (they differ only in the name and the first stage). Each runs one whole job in the grid image, about an hour, and leaves a 3.3 GB output while it runs; `/tmp` on the node had 17 GB free. Run them one after the other.
3. **Check each test** before going on:
   - every stage exits 0, and every stage's peak memory is below 2000 MiB (see the table below for what to expect);
   - the jobscript log has `MCPJOBD js-product dunecore ...` and `MCPJOBD js-product larwirecell ...` with directories under `/cvmfs/fifeuser2...`;
   - a raw-digit stage's log mentions the shipped configuration (`fdsimchain-raw.jsonnet`), and with `keep_outputs` or an `inspect` of the output the file has 320 `raw::RawDigit` and 320 `sim::SimChannel` collections;
   - total wall time, to set `wall_s`.
4. **Prepare.** For each spec: `{"grid_prepare": {"name": "fdvd-cosmic-raw", "jobs": 100, "events_per_job": 1, "rss_mib": 2000, "wall_s": <several times the test's total>, "confirmed_jobs": 100}}`. `confirmed_jobs` may be given only after the user has agreed to 100 jobs for that workflow in this session; ask, stating jobs, events, memory, wall time and the 3.3 GB output per job (330 GB per sample in scratch).
5. **Submit.** Ask the user before each `dunesw_grid_submit`, as always. Two workflows may be active at once (`GRID_MAX_WORKFLOWS`), so both samples can run together.
6. **Follow** with `dunesw_grid_status`: count files by state, not jobs. Outputs land in `/pnfs/dune/scratch/users/wketchum/fnal/<workflow>/1/`, which is purged after some weeks.

## What a job is

56 `lar` stages, each reading the file of the stage before it; only the last file is kept.

| Stages | fcl | Peak on the gpvm (decimal GB) | Wall on the gpvm |
|---|---|---|---|
| 1 `gen` | `gen_cosmic.fcl` or `gen_atm.fcl` | 0.70 (cosmic), 1.24 (atmospheric) | 3.5 min, 1 min |
| 2 `rad` | `gen_rad.fcl` | 1.44 | 6.5 min |
| 3-14 `g4c0`..`g4c11` | `g4c<k>.fcl` | 1.02 to 1.24 | 3 to 5 min together |
| 15 `merge` | `merge.fcl` | 1.67 | 10 s |
| 16 `ionscint` | `ionandscint.fcl` | 1.51 | 15 s |
| 17-56 `raw000`..`raw312` | `raw<first anode>.fcl`, 8 anodes each | 1.35 to 1.45 | about 1 min each, 40 min together |

2000 MiB is 2.10 decimal GB, so the largest step (merge, 1.67 GB = 1590 MiB) has about 25% of margin. The whole job took 51 minutes on the gpvm for a beam neutrino event; grid nodes can be half as fast. The 40 raw-digit stages were run in full only for the beam event; for the cosmic and atmospheric events only the first of them was run.

## Known limits and open points

- **The jobs differ only in subrun.** The jobscript sets `source.firstSubRun` to the job counter, and the art modules seed from run, subrun and event, so events differ between jobs of one workflow. The counter restarts in every workflow: two workflows of the same spec would repeat the same events. Run each sample as one workflow.
- **Wire-Cell's random numbers start from the same fixed seeds in every `lar` process** (`seeds: [0,1,2,3,4]` in `pgrapher/common/tools.jsonnet`; larwirecell does not seed from art). The noise and charge fluctuations of every stage of every job therefore start from the same generator state. The number of random draws before the noise depends on the event's deposits, so the waveforms are not copies of each other, but they are not independent in the strict sense either. Not fixed; the user has been told.
- **The truth check is not part of the grid job** (`SimChunkMergeCheck` writes no file, and every grid stage must). It passed with 0 errors on the gpvm for all three generators.
- **In the cosmic check event the muon left nothing in the TPC**, so Geant4 with a muon crossing the detector has not been measured. Chunk 0 has 0.8 GB of headroom.
- **Not verified:** anything on the grid; the service change in a real job; more than one event per job (do not raise `events_per_job`); a reader of the output files; the back tracker on them.
- **Do not use `daq.fnal.gov`** for this work, and leave the DAQ HDF5 writer aside: the user asked for `raw::RawDigit` (and `recob::Wire`) output only.
- **Deleting a run directory or the area needs the user's say-so.** `runs/e2e-1` holds 3.5 GB on the code volume.
