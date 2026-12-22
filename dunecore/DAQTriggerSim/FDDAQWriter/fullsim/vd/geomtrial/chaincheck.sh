#!/bin/bash
# Checks on the corrected-geometry chain run: trigger primitive bytes per step, and a Geant4 overlap check.
# Run in <area>/runs/chain-lar33_28 (needs event_raw.root there).
A=$(cd ../.. && pwd)
CH=$A/srcs/dunecore/dunecore/DAQTriggerSim/FDDAQWriter/fullsim/vd/chain
for f in event_raw.root ../../../fdsim-chain-v11/runs/tpg-chain/raw000.root ../../../fdsim-chain-v11/runs/tpg-chain/raw008.root ../../../fdsim-chain-v11/runs/tpg-chain/raw160.root; do
  echo "FILE $f"
  root -l -b -q "tpcount.C(\"$f\")" 2>&1 | grep '^TP'
done > tp_counts.txt
wc -l tp_counts.txt
# Geant4 overlap check: one generated event, the generator's own deposits only, LArG4Detector.CheckOverlaps
mkdir -p ovl && cd ovl
export FHICL_FILE_PATH=$PWD:$CH:$(dirname $CH):$FHICL_FILE_PATH
printf '#include "gen_nu.fcl"\n#include "geom_lar33_28.fcl"\n' > gen0.fcl
lar -c gen0.fcl -n 1 -o gen.root > gen.log 2>&1; echo gen exit $?
cat > g4ovl.fcl <<EOT
#include "g4_dunevd10kt_tpconly.fcl"
#include "geom_lar33_28.fcl"
process_name: G4ovl
services.LArG4Detector.CheckOverlaps: true
services.LArG4Detector.stepLimits: [ 0.4, 5.0 ]
physics.producers.largeantovl: { module_type: "larg4Main"  enableVisualization: false  macroPath: ".:./macros"  visMacro: "vis.mac"  inputCollections: [ "generator" ] }
physics.simulate: [ largeantovl ]
outputs.out1.outputCommands: [ "keep *" ]
EOT
/usr/bin/time -v timeout 3000 lar -c g4ovl.fcl -s gen.root -o g4.root > g4ovl.log 2>&1; echo g4 exit $?
grep -E 'Maximum resident|Elapsed' g4ovl.log
grep -ci "overlap" g4ovl.log
grep -i "overlap" g4ovl.log | cut -c1-200 | sort | uniq -c | sort -rn | head -12
rm -f gen.root g4.root
