#!/bin/bash
# One event of the full dunevd10kt detector (beam neutrino plus radiologicals), simulated as a
# chain of lar processes that each stay well under 2 GB.
#
#   run_chain.sh [-V geometry] [-F on|off] [-O on|off] [-s seed] [-g generator fcl] [-a anodes per Wire-Cell step] [-n number of anodes]
#                [-p photon detector groups] [-L library file or directory] [-X on|off] [-w grid spec name] stage [stage ...]
#
# -F  the field outside the active volume in IonAndScint (larsim OutsideField: Formula, CageMargin 2.8 cm,
#     MaxField 1 kV/cm): on by default with -V lar33_28, off with -V v6 (so old samples are reproduced) and
#     whenever it is not given. It changes only deposits outside the active volume; the chain's IonAndScint step
#     reads only the volTPCActive deposits unless -O on is given, so without -O it changes nothing (see the note).
# -O  carry the energy deposits outside the active volume (volCryostat and volEnclosureTPC) to sim.root, as
#     their own product IonAndScintOut; off by default. The particle list stays the same: a particle that
#     deposits only outside the active volume is not in it, but in a small table beside it (products
#     largeant:Pruned*, see FDSimMerge/PrunedParticles.h) under the track id its deposits keep.
#     The optical stage reads IonAndScintOut only with -L. The sim stage notes its -O in
#     outside_deposits.txt, and the optical stage with -L stops when its own -O differs.
# -L  argon light from this photon library instead of the semi-analytical model (optical stage): the folded
#     library of the full detector, whose grid and folding are set in photon_library_lar33_28.fcl. With -O on
#     the light of the outside deposits is simulated too. Not with -l. Give the one file of the whole
#     library, or a directory of one file per group of optical_groups16.txt (photon_library_g00.root to
#     photon_library_g15.root, in the order of its lines; not with -p or -G). -w needs the directory.
# -X  xenon light (semi-analytical, active volume only): off by default. With -X on the argon efficiencies
#     are the release's for 10 ppm of xenon (0.65 of all argon light, 0.31 of that for slow light); with -X off
#     they are those of pure argon, without either factor.
# -s  fixed seeds for the generator, Geant4 and IonAndScint steps (NuRandomService autoIncrement, base seed N).
#     Without -s the event seeds come from the clock (art's timestamp plugin), so every run is a different event.
# -V  the detector geometry of every step: lar33_28 (the default) is the corrected one, 33 cm of liquid
#     above the top anode, 49 cm of gas, 28 cm of liquid below the bottom anode
#     (dunevd10kt_3view_30deg_v6_refactored_lar33_28.gdml, made by the generator script with
#     -liqtop 33 -gas 49 -floor 28); v6 is the original geometry (gas from the anode up, 106 cm of
#     liquid below the bottom anode), that of the samples made before. Their light also needs -X on, and
#     even then their waveforms are not reproduced: they had dark noise added three times, now once.
#     The option sets together the three
#     GDML file names (Geometry, AuxDetGeometry, LArG4Detector) in every step and the cavern-wall
#     planes of the radiological generators (gen_rad.fcl for v6, gen_rad_lar33_28.fcl), through
#     geom_<V>.fcl and geom_<V>_geo.fcl: a job cannot be half switched (-g gen_cosmic.fcl also takes
#     gen_cosmic_lar33_28.fcl, whose muon box follows the smaller enclosure). The TPCs, CRPs, optical
#     detectors and the cathode are at the same coordinates in both, so the Wire-Cell wire file, the
#     optical detector map and the trigger primitive settings are the same.
#
# -g  the first step's configuration: gen_nu.fcl (beam neutrino, the default), gen_atm.fcl
#     (atmospheric neutrino) or gen_cosmic.fcl (one MUSUN muon). Radiologicals are always added.
# -w  run nothing: write every step's configuration into the current directory, with copies
#     of the fcl files they include, and grid_steps.json, the grid_tarball and grid_test steps
#     of the dunesw job service for the same chain under the given spec name.
#     The directory must be <area>/runs/<name>. With -L the group files are copied there too, to go
#     as data_files of the grid_tarball step (tarballs of their own, needing the job service's support
#     for data_files); a job finds them on FW_SEARCH_PATH.
#
# Stages:
#   sim   generation (2 steps), Geant4 in chunks (12 steps), merge and prune, IonAndScint
#         -> sim.root: all MCTruth, the MCParticles that lead to charge in the TPC, deposits
#   raw   Wire-Cell without signal processing, on sim.root
#         -> event_raw.root: sim.root plus one raw::RawDigit and one sim::SimChannel
#            collection per anode (tpcrawdecoder:daq<k>, simpleSC<k>), digits Fibonacci-compressed,
#            and the trigger primitives of each step's anodes (absolute running sum, one
#            collection per step: tpmakerTPCAbsRunningSum::detsimraw<first anode>)
#   wire  Wire-Cell with signal processing and no raw digits, on sim.root
#         -> event_wire.root: sim.root plus recob::Wire (gauss<k>, wiener<k>) and
#            sim::SimChannel collections per anode
#   optical  photon simulation of the TPC active volume on sim.root, in groups of optical
#         detectors: -p groups of consecutive detector numbers (default 6), or -G FILE with one
#         group per line (detector numbers and ranges a-b, separated by spaces; every detector
#         once). Argon light (and xenon light with -X on) with PDFastSimPARGroup (the release's
#         semi-analytical model, one group per step), then per group the SiPM response and the
#         digitiser (the release's detsim modules). Dark noise is added once per detector.
#         With -L argon light comes from PDFastSimPVS and the library, by default in the 16 groups
#         of optical_groups16.txt (chosen so that a group needs few library channels), one step for
#         the active volume and with -O on one for the deposits outside it. The arrival times are
#         the library's too. The digitiser of a group adds up all its light before it triggers.
#         Argon light is stored as fast and slow light separately (SplitComponents) and each
#         gets its own SiPM step with a fixed efficiency (Correction 0.65 fast, 0.65 x 0.31 =
#         0.2015 slow) instead of the release's "late light" rule, which takes everything more
#         than 10 ns after a detector's first photon in the event as slow light (with many
#         deposits in an event, almost all light). -l restores the release's rule (its argon
#         efficiencies are those with xenon only with -X on).
#         -> sim.root, replaced, with per group g<k>: sim::SimPhotonsLite and
#            sim::OpDetBacktrackerRecord (PDFastSimAr:g<k>Fast and :g<k>Slow, or :g<k> with -l;
#            PDFastSimXe:g<k>), sim::OpDetDivRec (sipmArFastG<k>, sipmArSlowG<k>, or
#            sipmAr10ppmG<k> with -l; sipmXe10ppmG<k>) and raw::OpDetWaveform (opdigi10ppmG<k>).
#            With -L the argon light is PDFastSimArFastG<k> and PDFastSimArSlowG<k>, and
#            PDFastSimArFastOutG<k> and PDFastSimArSlowOutG<k> from outside (SiPM: sipmAr...G<k>).
#            Run it before raw or wire (run_chain.sh sim optical raw) to have both in one file.
#            Not simulated without -L and -O on: light from outside the active volume (the
#            release's photon-library modules are made for the 1x8x14 geometry).
#
# Every step reads the output of the step before it as its primary input. art then copies
# the earlier products to the new file without loading them (fast cloning), so a step holds
# only what it makes. For that to work a step must read all the events of its input, must
# not switch output files (outputs.out1.fileProperties is erased) and has its own process name.
#
# Run it in an empty directory, with this directory and its parent (fullsim/vd) left where
# they are. Needs dunecore with SimChunkMerger, and larwirecell with wclsRandom and (for the
# raw stage) the wclsFrameSaver "compression" option and dunetrigger with a TP maker that reads
# compressed digits and the VD absolute running sum makers. Each step's log is <tag>.log; chain_summary.txt has one
# line per step with its exit status, peak memory and wall time.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
VD=$(dirname "$HERE")
per_step=""
nanodes=320
pdgroups=""
groupfile=""
library=""
xenon=off
latelight=0
gen=gen_nu.fcl
geometry=lar33_28
outfield=""
outdeps=off
seed=""
write=""
usage="usage: run_chain.sh [-V lar33_28|v6] [-F on|off] [-O on|off] [-s seed] [-g generator fcl] [-a anodes per step] [-n anodes] [-p photon detector groups | -G group file] [-l] [-L library file or directory] [-X on|off] [-w grid spec name] sim|optical|raw|wire ..."
while getopts "a:n:g:p:G:lL:X:w:V:F:O:s:" opt; do
  case $opt in
    V) geometry=$OPTARG ;;
    F) outfield=$OPTARG ;;
    O) outdeps=$OPTARG ;;
    s) seed=$OPTARG ;;
    a) per_step=$OPTARG ;;
    n) nanodes=$OPTARG ;;
    g) gen=$OPTARG ;;
    p) pdgroups=$OPTARG ;;
    G) groupfile=$OPTARG ;;
    l) latelight=1 ;;
    L) library=$OPTARG ;;
    X) xenon=$OPTARG ;;
    w) write=$OPTARG ;;
    *) echo "$usage"; exit 2 ;;
  esac
done
shift $((OPTIND - 1))
[ $# -gt 0 ] || { echo "$usage"; exit 2; }
[ -f "$HERE/$gen" ] || { echo "run_chain.sh: no $gen in $HERE"; exit 2; }
# the geometry: files that set every GDML name, and the radiological generator that goes with it
case $geometry in
  v6) radfcl=gen_rad.fcl ;;
  lar33_28) radfcl=gen_rad_lar33_28.fcl ;;
  *) echo "run_chain.sh: unknown geometry $geometry (lar33_28 or v6)"; exit 2 ;;
esac
# the outside field: default on for the corrected geometry, off for v6
if [ -z "$outfield" ]; then [ "$geometry" = v6 ] && outfield=off || outfield=on; fi
case $outfield in on | off) ;; *) echo "run_chain.sh: -F on or off"; exit 2 ;; esac
case $outdeps in on | off) ;; *) echo "run_chain.sh: -O on or off"; exit 2 ;; esac
case $xenon in on | off) ;; *) echo "run_chain.sh: -X on or off"; exit 2 ;; esac
libdir="" # set when -L is a directory of per-group library files
group_library() { printf 'photon_library_g%02d.root' "$1"; } # group_library <group index>
if [ -n "$library" ]; then
  [ -e "$library" ] || { echo "run_chain.sh: no photon library $library"; exit 2; }
  [ "$geometry" = lar33_28 ] || { echo "run_chain.sh: -L needs -V lar33_28, the geometry of the library"; exit 2; }
  [ $latelight = 0 ] || { echo "run_chain.sh: -L and -l do not go together"; exit 2; }
  library=$(readlink -f "$library")
  if [ -d "$library" ]; then
    libdir=$library
    [ -z "$pdgroups$groupfile" ] || { echo "run_chain.sh: -L <directory> has the groups of optical_groups16.txt: not with -p or -G"; exit 2; }
    for k in $(seq 0 $(($(grep -cvE '^[[:space:]]*(#|$)' "$HERE/optical_groups16.txt") - 1))); do
      [ -f "$libdir/$(group_library $k)" ] || { echo "run_chain.sh: no $(group_library $k) in $libdir"; exit 2; }
    done
  else
    [ -z "$write" ] || { echo "run_chain.sh: -w needs -L <directory of per-group library files>"; exit 2; }
  fi
  [ -n "$pdgroups$groupfile" ] || groupfile=$HERE/optical_groups16.txt
fi
pdgroups=${pdgroups:-6}
seedline=""
[ -n "$seed" ] && seedline="services.NuRandomService: { policy: \"autoIncrement\"  baseSeed: $seed  checkRange: false }"
geomg4=geom_$geometry.fcl         # steps with the generators or Geant4 (also LArG4Detector)
geomgeo=geom_${geometry}_geo.fcl  # all other steps (Geometry and AuxDetGeometry)
# a generator fcl may have a version for the geometry (gen_cosmic_lar33_28.fcl: the muon box follows the enclosure)
genfcl=$gen
[ -f "$HERE/${gen%.fcl}_$geometry.fcl" ] && genfcl=${gen%.fcl}_$geometry.fcl
for f in $genfcl $geomg4 $geomgeo $radfcl; do [ -f "$HERE/$f" ] || { echo "run_chain.sh: no $f in $HERE"; exit 2; }; done
export FHICL_FILE_PATH=$PWD:$HERE:$VD:$FHICL_FILE_PATH
export FW_SEARCH_PATH=$PWD:${FW_SEARCH_PATH:-}
wirecell_path_base=${WIRECELL_PATH:-}
if [ -n "$write" ]; then
  case $PWD in */runs/*) ;; *) echo "run_chain.sh -w: run it in <area>/runs/<name>"; exit 2 ;; esac
  : > stages.txt
fi

step() { # step <tag> -c <fcl> <lar arguments>: run one lar process, record it, stop the chain if it fails
  local tag=$1
  shift
  if [ -n "$write" ]; then # the grid job runs the same steps in this order
    echo "$tag $2" >> stages.txt
    return 0
  fi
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

  printf '#include "%s"\n#include "%s"\n%s\n' "$genfcl" "$geomg4" "$seedline" > gen0.fcl
  printf '#include "%s"\n%s\n' "$radfcl" "$seedline" > rad0.fcl
  step gen -c gen0.fcl -n 1 -o gen_first.root
  step rad -c rad0.fcl -s gen_first.root -o gen.root
  rm -f gen_first.root

  # Geant4: the first generator (label "generator") with the small sources, then each large source on its own.
  local k=0 in=gen.root labels="" inputs
  for chunk in "generator $small" $large; do
    inputs=$(quoted $chunk)
    cat > g4c$k.fcl <<EOF
#include "g4_dunevd10kt_tpconly.fcl"
#include "$geomg4"
$seedline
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
  # saveMemoryObjectThreshold: 0 makes art free ROOT's buffer of each product once it is read or
  # written; by default it keeps them all to the end of the event (merge: 1.44 GB instead of 0.94).
  cat > merge.fcl <<EOF
#include "simchunkmerger.fcl"
process_name: G4Merge
services: { TimeTracker: {}  MemoryTracker: {} }
source: { module_type: RootInput  saveMemoryObjectThreshold: 0 }
physics: {
  producers: { largeant: @local::dune_sim_chunk_merger }
  simulate: [ largeant ]
  stream1: [ out1 ]
  trigger_paths: [ simulate ]
  end_paths: [ stream1 ]
}
physics.producers.largeant.InputLabels: [ $labels ]
outputs: { out1: { module_type: RootOutput  fileName: "merged.root"  compressionLevel: 1
  saveMemoryObjectThreshold: 0
  outputCommands: [ "keep *", "drop *_largeantc*_*_*" ] } }
EOF
  if [ $outdeps = on ]; then
    cat >> merge.fcl <<EOF
physics.producers.largeant.EnergyDepositInstances: [ "LArG4DetectorServicevolTPCActive", "LArG4DetectorServicevolCryostat", "LArG4DetectorServicevolEnclosureTPC" ]
physics.producers.largeant.PruneInstances: [ "LArG4DetectorServicevolTPCActive" ]
physics.producers.largeant.StorePrunedParticles: true
EOF
  fi
  step merge -c merge.fcl -s $in -o merged.root
  rm -f $in

  # The back-tracking services would load the whole particle list, which this step does not use.
  cat > ionandscint.fcl <<EOF
#include "g4_dunevd10kt_tpconly.fcl"
#include "$geomg4"
$seedline
process_name: G4IonAndScint
services.ParticleInventoryService: @erase
services.BackTrackerService: @erase
services.PhotonBackTrackerService: @erase
source.saveMemoryObjectThreshold: 0
outputs.out1.saveMemoryObjectThreshold: 0
physics.producers.IonAndScint.InputModuleLabels: [ "largeant" ]
physics.simulate: [ IonAndScint ]
outputs.out1.outputCommands: [ "keep *", "drop sim::SimEnergyDeposits_largeant_*_*" ]
EOF
  if [ $outfield = on ]; then
    echo 'physics.producers.IonAndScint.OutsideField: { Mode: "Formula"  CageMargin: 2.8  MaxField: 1.0 }' >> ionandscint.fcl
  fi
  if [ $outdeps = on ]; then
    cat >> ionandscint.fcl <<EOF
physics.producers.IonAndScintOut: @local::physics.producers.IonAndScint
physics.producers.IonAndScintOut.Instances: "LArG4DetectorServicevolCryostat;LArG4DetectorServicevolEnclosureTPC"
physics.simulate: [ IonAndScint, IonAndScintOut ]
EOF
  fi
  step ionscint -c ionandscint.fcl -s merged.root -o sim.root
  rm -f merged.root
  [ -n "$write" ] || echo $outdeps > outside_deposits.txt # for the optical stage, maybe a later call

  cat > check.fcl <<EOF
#include "simchunkmerger.fcl"
process_name: SimCheck
source: { module_type: RootInput }
physics: { analyzers: { check: @local::dune_sim_chunk_merge_check }  e: [ check ]  end_paths: [ e ] }
physics.analyzers.check.DepositLabels: [ "IonAndScint" ]
EOF
  if [ $outdeps = on ]; then
    echo 'physics.analyzers.check.TableDepositLabels: [ "IonAndScintOut" ]' >> check.fcl
  fi
  # The check writes no file, so it is not a step of the grid job.
  [ -n "$write" ] && return 0
  step check -c check.fcl -s sim.root
  grep -h SIMCHUNKCHECK check.log | grep -v example | tee -a chain_summary.txt
}

wirecell_config() { # wirecell_config raw|wire <overlay>: the Wire-Cell configuration of a mode, as
  # files in the current directory that refer to each other by base name (a grid job gets them
  # in one flat directory). fdsimchain-<mode>.jsonnet is the release's entry point with its
  # imports of the modified files redirected; everything else still comes from the release.
  local mode=$1 dir=$HERE/$2/pgrapher/experiment/dune10kt-vd
  local rel=pgrapher/experiment/dune10kt-vd/wcls-fdvd-sim-sigproc top="" d part
  local IFS=:
  for d in $wirecell_path_base; do
    [ -f "$d/$rel.jsonnet" ] && { top=$d/$rel.jsonnet; break; }
  done
  unset IFS
  [ -n "$top" ] || { echo "run_chain.sh: $rel.jsonnet is not on WIRECELL_PATH"; exit 1; }
  cp "$top" "fdsimchain-$mode.jsonnet"
  chmod u+w "fdsimchain-$mode.jsonnet"
  # Wire-Cell's own Random starts every process from the same fixed seeds. wclsRandom is seeded
  # at each event from run, subrun and event, then the first anode of the step, so noise and
  # charge fluctuations differ between events, jobs and steps, and a job can be repeated.
  sed -i "s|^local tools_base = tools_maker(params);|local tools_base = tools_maker(params) { random: { type: 'wclsRandom', name: '', data: { generator: 'default', seeds: [fcl_params.process_anode_indices[0]] } } };|" "fdsimchain-$mode.jsonnet"
  grep -q "type: 'wclsRandom'" "fdsimchain-$mode.jsonnet" ||
    { echo "run_chain.sh: $top does not make its tools as expected"; exit 1; }
  for part in common multi; do
    [ -f "$dir/wcls-fdvd-sim-sigproc-$part.jsonnet" ] || continue
    cp "$dir/wcls-fdvd-sim-sigproc-$part.jsonnet" "fdsimchain-$mode-$part.jsonnet"
    sed -i "s,'$rel-$part.jsonnet','fdsimchain-$mode-$part.jsonnet'," "fdsimchain-$mode.jsonnet"
    grep -q "'fdsimchain-$mode-$part.jsonnet'" "fdsimchain-$mode.jsonnet" ||
      { echo "run_chain.sh: $top does not import $rel-$part.jsonnet as expected"; exit 1; }
  done
}

# Anodes 0-159 are in the bottom drift volume, 160-319 in the top one (anode k is TPCs 2k and 2k+1).
first_top_anode=160

tpg_config() { # tpg_config <fcl> <first anode> <last anode>: add trigger primitive generation
  # (dunetrigger, absolute running sum) on the digits the step makes. The maker's default tag
  # tpcrawdecoder:daq.* has no process name, so it matches only the newest process that made
  # such digits: this step. Top and bottom electronics have different noise and so different
  # thresholds (trigger_primitive_makers_vd_cfg.fcl): a step must not mix the two.
  local fcl=$1 first=$2 last=$3 maker
  if [ "$last" -lt "$first_top_anode" ]; then
    maker=tpmakerTPC_ABSRunningSum_vd_bottom
  elif [ "$first" -ge "$first_top_anode" ]; then
    maker=tpmakerTPC_ABSRunningSum_vd_top
  else
    echo "run_chain.sh: the step of anodes $first-$last mixes bottom and top; use an -a that divides $first_top_anode"
    exit 2
  fi
  # A prolog file must be included before the first line that is not prolog.
  sed -i '0,/^#include/s//#include "trigger_primitive_makers_vd_cfg.fcl"\n#include/' "$fcl"
  cat >> "$fcl" <<EOF
physics.producers.tpmakerTPCAbsRunningSum: @local::$maker
physics.simulate: [ @sequence::physics.simulate, tpmakerTPCAbsRunningSum ]
EOF
}

wirecell_stage() { # wirecell_stage raw|wire
  local mode=$1 per overlay extra level
  if [ "$mode" = raw ]; then
    per=${per_step:-8}; overlay=nosp_fibonacci; extra=""; level=0
  else
    per=${per_step:-16}; overlay=sp; extra="--no-rawdigits"; level=1
  fi
  [ -n "$write" ] || [ -f sim.root ] || { echo "run_chain.sh: no sim.root here; run the sim stage first"; exit 1; }
  wirecell_config "$mode" "$overlay"
  export WIRECELL_PATH=$PWD:$wirecell_path_base
  local in=sim.root first last tag
  for first in $(seq 0 "$per" $((nanodes - 1))); do
    last=$((first + per - 1))
    [ "$last" -ge "$nanodes" ] && last=$((nanodes - 1))
    tag=$(printf '%s%03d' "$mode" "$first")
    python3 "$VD/make-multisim-fcl.py" --base detsim_dunevd10kt_rawdigits.fcl --producer tpcrawdecoder $extra "$first-$last" -o "$tag.fcl" 2> /dev/null
    # nosp_fibonacci has no signal processing, so no spsignals converters
    [ "$mode" = raw ] && sed -i 's/, "wclsFrameSaver:spsignals[0-9]*"//' "$tag.fcl"
    [ "$mode" = raw ] && tpg_config "$tag.fcl" "$first" "$last"
    cat >> "$tag.fcl" <<EOF
#include "$geomgeo"
process_name: detsim$tag
physics.producers.tpcrawdecoder.wcls_main.configs: [ "fdsimchain-$mode.jsonnet" ]
# wclsRandom first: it is seeded from the event before anything else runs
physics.producers.tpcrawdecoder.wcls_main.inputers: [ "wclsRandom:", "wclsSimDepoSetSource:" ]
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
  [ -n "$write" ] && return 0
  mv $in event_$mode.root
  root -l -b -q "$HERE/branch_sizes.C(\"event_$mode.root\")" 2>&1 | grep SIZES | tee -a chain_summary.txt
}

sipm_config() { # sipm_config <fcl> <module label> <input tag> ar|xe <efficiency Correction, or "" for the release's rule>
  cat >> $1 <<EOF
physics.producers.$2: @local::dunefdvd_xarapuca_$4_xe10ppm
physics.producers.$2.InputTag: "$3"
EOF
  if [ -n "$5" ]; then
    cat >> $1 <<EOF
physics.producers.$2.Correction: $5
physics.producers.$2.LateLightCorrection: @erase
physics.producers.$2.LateLightBoundary: @erase
EOF
  fi
  [ -n "$sipms" ] && echo "physics.producers.$2.DarkNoiseRate: 0" >> $1
  sipms="$sipms${sipms:+ }$2"
}

# Optical detectors of dunevd10kt (geo::GeometryCore::NOpDets() with the full geometry).
nopdets=672

optical_stage() {
  [ -n "$write" ] || [ -f sim.root ] || { echo "run_chain.sh: no sim.root here; run the sim stage first"; exit 1; }
  # Without the sim stage's -O the light of the outside deposits would be left out without a word.
  # (With -w all stages come from this call, so from one -O.)
  if [ -z "$write" ] && [ -n "$library" ] && [ -f outside_deposits.txt ] && [ "$(cat outside_deposits.txt)" != $outdeps ]; then
    echo "run_chain.sh: sim.root here was made with -O $(cat outside_deposits.txt), this optical stage has -O $outdeps"
    exit 2
  fi
  # The release's WireReadout for dunevd10kt maps optical detectors with the ProtoDUNE-VD table
  # (40 detectors; geometry_dune.fcl marks the right one as still to be made), so detectors 40
  # and up have no readout channel and the digitiser crashes. FDVD_PDS_Mapping_identity_672.json
  # (dunecore/ChannelMap, installed on FW_SEARCH_PATH with the build, so grid jobs find it) has
  # one readout channel per detector, numbered as the detectors.
  cat > optical_services.fcl <<EOF
# Services of standard_g4_dunevd10kt.fcl without the photon library, the back trackers and Geant4.
#include "$geomgeo"
services.PhotonVisibilityService: @erase
services.ParticleInventoryService: @erase
services.BackTrackerService: @erase
services.PhotonBackTrackerService: @erase
services.LArG4Detector: @erase
services.PhysicsList: @erase
services.PhysicsListHolder: @erase
services.ActionHolder: @erase
services.DetectorHolder: @erase
services.MCTruthEventAction: @erase
services.ParticleListAction: @erase
services.LArVoxelCalculator: @erase
services.LArFFT: @erase
services.SignalShapingServiceDUNE: @erase
services.TFileService.fileName: "optical_hist.root"
services.WireReadout.PDMapTool.MappingFile: "FDVD_PDS_Mapping_identity_672.json"
outputs.out1.outputCommands: [ "keep *" ]
EOF
  local in=sim.root k first last tag species S split per=$(( (nopdets + pdgroups - 1) / pdgroups ))
  # Group k as a fhicl list in groups[k]: from -G (lines of numbers and ranges a-b), or
  # -p groups of consecutive detector numbers. Every detector must be in exactly one group.
  local -a groups=()
  if [ -n "$groupfile" ]; then
    [ -f "$groupfile" ] || { echo "run_chain.sh: no group file $groupfile"; exit 2; }
    while read -r line; do
      line=${line%%#*}; [ -n "${line// }" ] || continue
      groups+=("$(for t in $line; do case $t in *-*) seq ${t%-*} ${t#*-} ;; *) echo $t ;; esac; done | paste -sd, -)")
    done < "$groupfile"
  else
    for k in $(seq 0 $((pdgroups - 1))); do
      first=$((k * per)); last=$((first + per - 1)); [ $last -ge $nopdets ] && last=$((nopdets - 1))
      groups+=("$(seq -s, $first $last)")
    done
  fi
  pdgroups=${#groups[@]}
  local all=$(printf '%s\n' "${groups[@]}" | tr , '\n' | sort -n)
  [ "$(echo "$all" | uniq | wc -l)" -eq $nopdets ] && [ "$(echo "$all" | wc -l)" -eq $nopdets ] \
    && [ "$(echo "$all" | head -1)" -eq 0 ] && [ "$(echo "$all" | tail -1)" -eq $((nopdets - 1)) ] \
    || { echo "run_chain.sh: the optical detector groups must hold detectors 0 to $((nopdets - 1)) once each"; exit 2; }
  if [ $latelight = 1 ]; then split=false; else split=true; fi
  # Argon light from the library: fast and slow light, inside and (with -O on) outside deposits.
  # The library is found on FW_SEARCH_PATH, which starts with this directory.
  local where W shift seeds libfile species_list=ar
  if [ -n "$library" ]; then
    species_list=""
    [ -n "$libdir" ] || ln -sfn "$library" photon_library.root
    for k in $(seq 0 $((pdgroups - 1))); do
      libfile=photon_library.root
      if [ -n "$libdir" ]; then
        libfile=$(group_library $k)
        # a grid job gets a copy from the tarball (it takes plain files only); here a link is enough
        if [ -n "$write" ]; then
          cp --remove-destination "$libdir/$libfile" "$libfile" || exit 1
        else
          ln -sfn "$libdir/$libfile" "$libfile"
        fi
      fi
      for where in in out; do
        if [ $where = in ]; then W=""; shift=0; else W=Out; shift=10; [ $outdeps = on ] || continue; fi
        tag=optlib$k$where
        # Without -s the seeds come from the event, the process name and the module label.
        seeds=""
        [ -n "$seed" ] && seeds="services.NuRandomService: { policy: \"autoIncrement\"  baseSeed: $((seed + 100000 + 20 * k + shift))  checkRange: false }"
        cat > $tag.fcl <<EOF
#include "standard_g4_dunevd10kt.fcl"
#include "optical_services.fcl"
#include "photon_library_lar33_28.fcl"
$seeds
process_name: OptLib$k$where
# only the library channels this group needs are loaded
services.PhotonVisibilityService.LibraryFile: "$libfile"
services.PhotonVisibilityService.Mapping.OpDetList: [ ${groups[$k]} ]
physics.producers: {
  PDFastSimArFast${W}G$k: @local::standard_pdfastsim_pvs
  PDFastSimArSlow${W}G$k: @local::standard_pdfastsim_pvs
}
physics.producers.PDFastSimArFast${W}G$k: {
  @table::physics.producers.PDFastSimArFast${W}G$k
  SimulationLabel: "IonAndScint$W"
  ScintTimeTool: @local::dunevd_pdfastsim_par_ar.ScintTimeTool
  DoFastComponent: true
  DoSlowComponent: false
  IncludePropTime: false
  TimeFromLibrary: true
  LibraryGroupVelocity: 13.0
  OpDetList: [ ${groups[$k]} ]
}
physics.producers.PDFastSimArSlow${W}G$k: {
  @table::physics.producers.PDFastSimArFast${W}G$k
  DoFastComponent: false
  DoSlowComponent: true
}
physics.simulate: [ PDFastSimArFast${W}G$k, PDFastSimArSlow${W}G$k ]
source.saveMemoryObjectThreshold: 0
outputs.out1.saveMemoryObjectThreshold: 0
EOF
        step $tag -c $tag.fcl -s $in -o $tag.root
        [ $in != sim.root ] && rm -f $in
        in=$tag.root
      done
    done
  fi
  [ $xenon = on ] && species_list="$species_list xe"
  # Light from the semi-analytical model: every step simulates all detectors with the same random
  # numbers (seeded from the event and BaseSeed) and stores only its group, so the groups together
  # are one simulation.
  for species in $species_list; do
    if [ $species = ar ]; then S=Ar; else S=Xe; fi
    for k in $(seq 0 $((pdgroups - 1))); do
      tag=opt$species$k
      cat > $tag.fcl <<EOF
#include "standard_g4_dunevd10kt.fcl"
#include "optical_services.fcl"
process_name: Opt$S$k
physics.producers: { PDFastSim$S: @local::dunevd_pdfastsim_par_$species }
physics.producers.PDFastSim$S.module_type: "PDFastSimPARGroup"
physics.producers.PDFastSim$S.BaseSeed: 20261219
physics.producers.PDFastSim$S.SeedSalt: "$species"
physics.producers.PDFastSim$S.Instance: "g$k"
physics.producers.PDFastSim$S.OpDetList: [ ${groups[$k]} ]
physics.producers.PDFastSim$S.SplitComponents: $( [ $species = ar ] && echo $split || echo false )
physics.simulate: [ PDFastSim$S ]
EOF
      step $tag -c $tag.fcl -s $in -o $tag.root
      [ $in != sim.root ] && rm -f $in
      in=$tag.root
    done
  done
  # SiPM response and digitiser, one group per step: the release's sipmAr10ppm, sipmXe10ppm
  # and opdigi10ppm (workflow_detsim_dunevd10kt.fcl) on that group's collections, one SiPM module
  # per collection. Fast argon light: the release's efficiency (QE 0.027 x Correction 0.65), no
  # late-light rule; slow argon light: the release's late-light factor 0.31 applied to all of it.
  # SIPMOpSensorSim adds dark noise to every detector with a record in its input, so only the
  # first module, on the largest collection, has it.
  # Those are for argon with 10 ppm of xenon; without xenon light (-X off) argon has neither factor.
  local sipms fast=0.65 slow=0.2015 late=""
  [ $xenon = off ] && { fast=1.0; slow=1.0; late=1.0; }
  for k in $(seq 0 $((pdgroups - 1))); do
    tag=optdet$k
    cat > $tag.fcl <<EOF
#include "workflow_detsim_dunevd10kt.fcl"
#include "standard_g4_dunevd10kt.fcl"
#include "optical_services.fcl"
process_name: OptDet$k
physics.producers: { opdigi10ppmG$k: @local::standard_vddaphne_xe10ppm }
EOF
    sipms=""
    if [ $latelight = 1 ]; then
      sipm_config $tag.fcl sipmAr10ppmG$k "PDFastSimAr:g$k" ar "$late"
    elif [ -z "$library" ]; then
      sipm_config $tag.fcl sipmArSlowG$k "PDFastSimAr:g${k}Slow" ar $slow
      sipm_config $tag.fcl sipmArFastG$k "PDFastSimAr:g${k}Fast" ar $fast
    else
      sipm_config $tag.fcl sipmArSlowG$k "PDFastSimArSlowG$k" ar $slow
      sipm_config $tag.fcl sipmArFastG$k "PDFastSimArFastG$k" ar $fast
      if [ $outdeps = on ]; then
        sipm_config $tag.fcl sipmArSlowOutG$k "PDFastSimArSlowOutG$k" ar $slow
        sipm_config $tag.fcl sipmArFastOutG$k "PDFastSimArFastOutG$k" ar $fast
      fi
    fi
    [ $xenon = on ] && sipm_config $tag.fcl sipmXe10ppmG$k "PDFastSimXe:g$k" xe ""
    cat >> $tag.fcl <<EOF
physics.producers.opdigi10ppmG$k.InputTags: [ $(quoted $sipms) ]
physics.simulate: [ ${sipms// /, }, opdigi10ppmG$k ]
EOF
    step $tag -c $tag.fcl -s $in -o $tag.root
    [ $in != sim.root ] && rm -f $in
    in=$tag.root
  done
  [ -n "$write" ] && return 0
  rm -f optical_hist.root
  mv $in sim.root
  root -l -b -q "$HERE/branch_sizes.C(\"sim.root\")" 2>&1 | grep SIZES | tee -a chain_summary.txt
}

echo "== geometry $geometry (generator $genfcl, planes $radfcl, GDML names from $geomg4 / $geomgeo); outside field $outfield; outside deposits $outdeps; photon library ${library:-none}; xenon $xenon; seeds ${seed:-from the clock}" | tee -a chain_summary.txt
for stage in "$@"; do
  echo "== stage $stage  $(date '+%Y-%m-%d %H:%M:%S')" | tee -a chain_summary.txt
  case $stage in
    sim) sim_stage ;;
    optical) optical_stage ;;
    raw | wire) wirecell_stage $stage ;;
    *) echo "run_chain.sh: unknown stage $stage"; exit 2 ;;
  esac
done
if [ -z "$write" ]; then
  ls -la ./*.root
  exit 0
fi

# -w: everything a grid job needs, in this directory, and the job service's steps for it.
for f in "$HERE"/*.fcl "$VD"/*.fcl; do
  [ -f "$(basename "$f")" ] || cp "$f" .
done
python3 - "$write" "runs/${PWD##*/runs/}" "${libdir:+library}" <<'PY'
import glob, json, sys
name, rel = sys.argv[1], sys.argv[2]
stages = [dict(zip(("label", "fcl"), line.split())) for line in open("stages.txt")]
files = sorted(glob.glob("*.fcl") + glob.glob("*.jsonnet") + glob.glob("*.json"))
data = sorted(glob.glob("photon_library_g*.root")) if sys.argv[3] else []
tarball = {"files": ["%s/%s" % (rel, f) for f in files], "products": True}
if data: # tarballs of their own, not sent again when only the code or the fcl files change
    tarball["data_files"] = ["%s/%s" % (rel, f) for f in data]
steps = [{"grid_tarball": tarball},
         {"grid_test": {"name": name, "events": 1,
                        "stages": [{"fcl": s["fcl"], "label": s["label"]} for s in stages]}}]
json.dump(steps, open("grid_steps.json", "w"), indent=1)
print("run_chain.sh: %d stages, %d files to ship, steps in grid_steps.json" % (len(stages), len(files) + len(data)))
PY
