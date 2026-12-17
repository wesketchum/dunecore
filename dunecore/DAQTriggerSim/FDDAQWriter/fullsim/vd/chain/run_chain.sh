#!/bin/bash
# One event of the full dunevd10kt detector (beam neutrino plus radiologicals), simulated as a
# chain of lar processes that each stay well under 2 GB.
#
#   run_chain.sh [-a anodes per Wire-Cell step] [-n number of anodes] stage [stage ...]
#
# Stages:
#   sim   generation (2 steps), Geant4 in chunks (12 steps), merge and prune, IonAndScint
#         -> sim.root: all MCTruth, the MCParticles that lead to charge in the TPC, deposits
#   raw   Wire-Cell without signal processing, on sim.root
#         -> event_raw.root: sim.root plus one raw::RawDigit and one sim::SimChannel
#            collection per anode (tpcrawdecoder:daq<k>, simpleSC<k>), digits Fibonacci-compressed
#   wire  Wire-Cell with signal processing and no raw digits, on sim.root
#         -> event_wire.root: sim.root plus recob::Wire (gauss<k>, wiener<k>) and
#            sim::SimChannel collections per anode
#
# Every step reads the output of the step before it as its primary input. art then copies
# the earlier products to the new file without loading them (fast cloning), so a step holds
# only what it makes. For that to work a step must read all the events of its input, must
# not switch output files (outputs.out1.fileProperties is erased) and has its own process name.
#
# Run it in an empty directory, with this directory and its parent (fullsim/vd) left where
# they are. Needs dunecore with SimChunkMerger; the raw stage needs larwirecell with the
# wclsFrameSaver "compression" option. Each step's log is <tag>.log; chain_summary.txt has one
# line per step with its exit status, peak memory and wall time.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
VD=$(dirname "$HERE")
per_step=""
nanodes=320
while getopts "a:n:" opt; do
  case $opt in
    a) per_step=$OPTARG ;;
    n) nanodes=$OPTARG ;;
    *) echo "usage: run_chain.sh [-a anodes per step] [-n anodes] sim|raw|wire ..."; exit 2 ;;
  esac
done
shift $((OPTIND - 1))
[ $# -gt 0 ] || { echo "usage: run_chain.sh [-a anodes per step] [-n anodes] sim|raw|wire ..."; exit 2; }
export FHICL_FILE_PATH=$PWD:$HERE:$VD:$FHICL_FILE_PATH
wirecell_path_base=${WIRECELL_PATH:-}

step() { # step <tag> <lar arguments>: run one lar process, record it, stop the chain if it fails
  local tag=$1
  shift
  /usr/bin/time -v lar "$@" > "$tag.log" 2>&1
  local status=$?
  local peak wall
  peak=$(awk '/Maximum resident/{printf "%.2f", $NF*1024/1e9}' "$tag.log")
  wall=$(grep 'Elapsed (wall clock)' "$tag.log" | sed 's/.*: //')
  printf '%-10s exit %d  peak %s GB  wall %s\n' "$tag" "$status" "$peak" "$wall" | tee -a chain_summary.txt
  if [ $status -ne 0 ]; then
    tail -30 "$tag.log"
    exit 1
  fi
}

quoted() { # quoted a b c -> "a", "b", "c"
  printf '"%s", ' "$@" | sed 's/, $//'
}

sim_stage() {
  local small large
  small=$(sed -n 's/^# small: //p' "$HERE/gen_rad.fcl")
  large=$(sed -n 's/^# large: //p' "$HERE/gen_rad.fcl")

  step gen_nu -c gen_nu.fcl -n 1 -o gen_nu.root
  step gen_rad -c gen_rad.fcl -s gen_nu.root -o gen.root
  rm -f gen_nu.root

  # Geant4: the neutrino with the small sources, then each large source on its own.
  local k=0 in=gen.root labels="" inputs
  for chunk in "generator $small" $large; do
    inputs=$(quoted $chunk)
    cat > g4c$k.fcl <<EOF
#include "g4_dunevd10kt_tpconly.fcl"
process_name: G4c$k
services.LArG4Detector.stepLimits: [ 0.4, 5.0 ]
physics.producers.largeantc$k: { module_type: "larg4Main"  enableVisualization: false  macroPath: ".:./macros"  visMacro: "vis.mac"
  inputCollections: [ $inputs ] }
physics.simulate: [ largeantc$k ]
outputs.out1.outputCommands: [ "keep *" ]
EOF
    step g4c$k -c g4c$k.fcl -s $in -o g4c$k.root
    rm -f $in
    in=g4c$k.root
    labels="$labels${labels:+, }\"largeantc$k\""
    k=$((k + 1))
  done

  # Merge the chunks into one particle list under the usual label, pruned to the ancestors
  # of energy deposits. A step of its own: with the Geant4 services loaded it is 0.5 GB more.
  cat > merge.fcl <<EOF
#include "simchunkmerger.fcl"
process_name: G4Merge
services: { TimeTracker: {}  MemoryTracker: {} }
source: { module_type: RootInput }
physics: {
  producers: { largeant: @local::dune_sim_chunk_merger }
  simulate: [ largeant ]
  stream1: [ out1 ]
  trigger_paths: [ simulate ]
  end_paths: [ stream1 ]
}
physics.producers.largeant.InputLabels: [ $labels ]
outputs: { out1: { module_type: RootOutput  fileName: "merged.root"  compressionLevel: 1
  outputCommands: [ "keep *", "drop *_largeantc*_*_*" ] } }
EOF
  step merge -c merge.fcl -s $in -o merged.root
  rm -f $in

  cat > ionandscint.fcl <<EOF
#include "g4_dunevd10kt_tpconly.fcl"
process_name: G4IonAndScint
physics.producers.IonAndScint.InputModuleLabels: [ "largeant" ]
physics.simulate: [ IonAndScint ]
outputs.out1.outputCommands: [ "keep *", "drop sim::SimEnergyDeposits_largeant_*_*" ]
EOF
  step ionscint -c ionandscint.fcl -s merged.root -o sim.root
  rm -f merged.root

  cat > check.fcl <<EOF
#include "simchunkmerger.fcl"
process_name: SimCheck
source: { module_type: RootInput }
physics: { analyzers: { check: @local::dune_sim_chunk_merge_check }  e: [ check ]  end_paths: [ e ] }
physics.analyzers.check.DepositLabels: [ "IonAndScint" ]
EOF
  step check -c check.fcl -s sim.root
  grep -h SIMCHUNKCHECK check.log | grep -v example | tee -a chain_summary.txt
}

wirecell_stage() { # wirecell_stage raw|wire
  local mode=$1 per overlay extra level
  if [ "$mode" = raw ]; then
    per=${per_step:-8}; overlay=nosp_fibonacci; extra=""; level=0
  else
    per=${per_step:-16}; overlay=sp; extra="--no-rawdigits"; level=1
  fi
  [ -f sim.root ] || { echo "run_chain.sh: no sim.root here; run the sim stage first"; exit 1; }
  export WIRECELL_PATH=$HERE/$overlay:$wirecell_path_base
  local in=sim.root first last tag
  for first in $(seq 0 "$per" $((nanodes - 1))); do
    last=$((first + per - 1))
    [ "$last" -ge "$nanodes" ] && last=$((nanodes - 1))
    tag=$(printf '%s%03d' "$mode" "$first")
    python3 "$VD/make-multisim-fcl.py" --base detsim_dunevd10kt_rawdigits.fcl --producer tpcrawdecoder $extra "$first-$last" -o "$tag.fcl" 2> /dev/null
    # nosp_fibonacci has no signal processing, so no spsignals converters
    [ "$mode" = raw ] && sed -i 's/, "wclsFrameSaver:spsignals[0-9]*"//' "$tag.fcl"
    cat >> "$tag.fcl" <<EOF
process_name: detsim$tag
# One anode at a time: with TbbFlow the peak depends on how many anodes are in flight.
physics.producers.tpcrawdecoder.wcls_main.params.engine: "Pgrapher"
physics.producers.tpcrawdecoder.wcls_main.apps: [ "Pgrapher" ]
# These services copy all MCParticles and MCTruths at every event; the simulation does not use them.
services.ParticleInventoryService: @erase
services.BackTrackerService: @erase
services.PhotonBackTrackerService: @erase
services.TFileService.fileName: "${tag}_hist.root"
outputs.out1.outputCommands: [ "keep *" ]
outputs.out1.compressionLevel: $level
outputs.out1.fileProperties: @erase
EOF
    step "$tag" -c "$tag.fcl" -s $in -o "$tag.root"
    rm -f "${tag}_hist.root"
    [ $in != sim.root ] && rm -f $in
    in=$tag.root
  done
  mv $in event_$mode.root
  root -l -b -q "$HERE/branch_sizes.C(\"event_$mode.root\")" 2>&1 | grep SIZES | tee -a chain_summary.txt
}

for stage in "$@"; do
  echo "== stage $stage  $(date '+%Y-%m-%d %H:%M:%S')" | tee -a chain_summary.txt
  case $stage in
    sim) sim_stage ;;
    raw | wire) wirecell_stage $stage ;;
    *) echo "run_chain.sh: unknown stage $stage"; exit 2 ;;
  esac
done
ls -la ./*.root
