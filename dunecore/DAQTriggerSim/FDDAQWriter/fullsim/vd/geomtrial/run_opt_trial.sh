#!/bin/bash
# The outside-light full optical runs on the trial geometry. Run in <optlib-v11 area>/runs/geom-trial.
# usage: run_opt_trial.sh MODE (common|boost|end) NJOBS EVENTS_PER_JOB SEEDBASE   jobs in parallel
# Same as AI -- outside-light_run_opt.sh, with the optical GDML of the trial geometry (trial_vd2022.gdml, made by
# optical_gdml.py from dunevd10kt_3view_30deg_v6_refactored_lar33_28.gdml). The LArSoft geometry services keep the v6
# file: the optical detectors are at identical positions and numbers (map identical to v6_vd2022_map.csv).
mode=$1; nj=$2; ne=$3; seed=$4
for j in $(seq 0 $((nj-1))); do
  tag=${mode}_$j
  cat > opt_$tag.fcl <<EOT
#include "optlib_v11_voxellist.fcl"
services.Geometry:       @local::dunevd10kt_geo
services.AuxDetGeometry: @local::dunevd10kt_auxdet_geo
services.LArG4Detector.gdmlFileName_: "trial_vd2022.gdml"
physics.producers.generator.SteeringFile: "src_${mode}_steer_$j.txt"
source.maxEvents: $ne
services.TFileService.fileName: "opt_${tag}_hist.root"
services.NuRandomService.baseSeed: $((seed + j))
EOT
  ( /usr/bin/time -v lar -c opt_$tag.fcl > opt_$tag.log 2>&1; echo "$tag exit $? $(grep 'Elapsed (wall' opt_$tag.log | sed 's/.*: //') $(awk '/Maximum resident/{printf "%.2f GB",$NF*1024/1e9}' opt_$tag.log)" >> opt_summary.txt ) &
done
wait
