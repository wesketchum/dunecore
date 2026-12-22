#!/bin/bash
# Generation and Geant4 chunks of the chain on the trial geometry, every sensitive volume kept and
# chunk 0 split by source class, exactly as the outside-light study did on v6
# (AI -- outside-light_gen_g4.sh) but with gen_nu_lar33_28.fcl / gen_rad_lar33_28.fcl and the
# geometry override geom_lar33_28.fcl in every step. Run in <area>/runs/<dir> (default dir: trial).
# Then IonAndScint per chunk and volume (make_ias.py) and the deposit table (extract.py).
set -u
AREA=${AREA:-$(cd ../.. && pwd)}
VD=$AREA/srcs/dunecore/dunecore/DAQTriggerSim/FDDAQWriter/fullsim/vd
CH=$VD/chain
GT=$VD/geomtrial
GEO=$AREA/srcs/dunecore/dunecore/Geometry/gdml
export FHICL_FILE_PATH=$PWD:$CH:$VD:$FHICL_FILE_PATH
export FW_SEARCH_PATH=$GEO:$FW_SEARCH_PATH
STEP=${STEP:-0.4}
run() { tag=$1; shift; /usr/bin/time -v lar "$@" > $tag.log 2>&1; s=$?; printf '%-8s exit %d peak %s GB wall %s\n' $tag $s $(awk '/Maximum resident/{printf "%.2f",$NF*1024/1e9}' $tag.log) "$(grep 'Elapsed (wall' $tag.log | sed 's/.*: //')" | tee -a summary.txt; [ $s -eq 0 ] || { tail -20 $tag.log; exit 1; }; }
[ -f gen.root ] || { run gen_nu -c gen_nu_lar33_28.fcl -n 1 -o gen_first.root; run gen_rad -c gen_rad_lar33_28.fcl -s gen_first.root -o gen.root; rm -f gen_first.root; }
large=$(sed -n 's/^# large: //p' $CH/gen_rad_lar33_28.fcl)
cat > chunks.txt <<EOT
nu generator
materials K40GenInAnode U238ChainGenInAnode Th232ChainGenInAnode K40GenInCathode U238ChainGenInCathode Th232ChainGenInCathode
lar_bulk Kr85GenInLAr Ar42GenInLAr K42From42ArGenInLAr Rn222ChainRn222GenInLAr Rn222ChainPo218GenInLAr Rn222ChainPb214GenInLAr Rn222ChainBi214GenInLAr Rn222ChainPb210GenInLAr Rn220ChainPb212GenInLAr Rn222ChainGenInPDS
mesh K42From42ArGenInCathodeMeshFull Rn222ChainFromPo218GenInCathodeMeshFull Rn222ChainFromPb214GenInCathodeMeshFull Rn222ChainFromBi214GenInCathodeMeshFull Rn222ChainFromPb210GenInCathodeMeshFull Rn222ChainFromBi210GenInCathodeMeshFull Rn220ChainFromPb212GenInCathodeMeshFull
foam_n foamGammasAtLArFull CavernwallNeutronsAtLArFull CryostatNGammasAtLArFull CavernNGammasAtLArFull
EOT
for l in $large; do echo "$l $l" >> chunks.txt; done
k=0; in=gen.root
while read name labels; do
  inputs=$(printf '"%s", ' $labels | sed 's/, $//')
  cat > g4c$k.fcl <<EOT
#include "g4_dunevd10kt_tpconly.fcl"
#include "geom_lar33_28_g4.fcl"
process_name: G4c$k
services.LArG4Detector.stepLimits: [ 0.4, $STEP ]
physics.producers.largeantc$k: { module_type: "larg4Main"  enableVisualization: false  macroPath: ".:./macros"  visMacro: "vis.mac"
  inputCollections: [ $inputs ] }
physics.simulate: [ largeantc$k ]
outputs.out1.outputCommands: [ "keep *" ]
EOT
  run g4c$k -c g4c$k.fcl -s $in -o g4c$k.root
  [ $in != gen.root ] && rm -f $in
  in=g4c$k.root; echo "$k $name" >> chunk_names.txt
  k=$((k+1))
done < chunks.txt
mv $in g4all.root
ls -la g4all.root
# IonAndScint per chunk and volume (the chunks stay separate: track ids restart in every chunk)
python3 $GT/make_ias.py $k > ias_all.fcl
sed -i 's|^process_name: G4IAS|#include "geom_lar33_28_g4.fcl"\nprocess_name: G4IAS|' ias_all.fcl
run ias -c ias_all.fcl -s g4all.root -o ias.root
