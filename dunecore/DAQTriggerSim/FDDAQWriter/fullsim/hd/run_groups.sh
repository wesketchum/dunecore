#!/bin/bash
# Simulate the raw digits of the full dune10kt HD detector in groups of APAs and
# write them to one DAQ HDF5 file.
#   run_groups.sh <g4 file> <first APAs, space separated in quotes> [APAs per group] [detsim jobs at once]
# Run in the directory holding detsim_dune10kt_apagroup_notpcsigproc.fcl and pgrapher/.
set -u
g4=$1
firsts=$2
count=${3:-12}
parallel=${4:-1}
export WIRECELL_PATH=$PWD:$WIRECELL_PATH

for first in $firsts; do
  tag=$(printf 'g%03d' "$first")
  {
    echo '#include "detsim_dune10kt_apagroup_notpcsigproc.fcl"'
    echo "physics.producers.tpcrawdecoder.wcls_main.structs.anode_first: $first"
    echo "physics.producers.tpcrawdecoder.wcls_main.structs.anode_count: $count"
    echo "outputs.out1.fileName: \"detsim_${tag}_evt%#.root\""
    echo "services.TFileService.fileName: \"detsim_${tag}_hist.root\""
  } > detsim_${tag}.fcl
done

run_one() {
  tag=$(printf 'g%03d' "$1")
  /usr/bin/time -v lar -c detsim_${tag}.fcl -s "$2" > detsim_${tag}.log 2>&1
  status=$?
  echo "DETSIM $tag exit $status $(grep -E 'Maximum resident' detsim_${tag}.log) $(grep -E 'Elapsed' detsim_${tag}.log)"
  return $status
}
export -f run_one

if ! printf '%s\n' $firsts | xargs -P "$parallel" -I{} bash -c "run_one {} $g4"; then
  echo "DETSIM failed"
  exit 1
fi

# The writer needs all the groups of one event before the next event.
nevt=$(ls detsim_$(printf 'g%03d' "${firsts%% *}")_evt*.root | wc -l)
: > writer_inputs.txt
for evt in $(seq 1 "$nevt"); do
  for first in $firsts; do
    echo "detsim_$(printf 'g%03d' "$first")_evt${evt}.root" >> writer_inputs.txt
  done
done

/usr/bin/time -v lar -c fdhddaqwriter_dune10kt_fullhd.fcl -S writer_inputs.txt --no-output > writer.log 2>&1
status=$?
echo "WRITER exit $status $(grep -E 'Maximum resident' writer.log) $(grep -E 'Elapsed' writer.log)"
grep -E 'is written with|Dropping' writer.log
ls -la *.hdf5
exit $status
