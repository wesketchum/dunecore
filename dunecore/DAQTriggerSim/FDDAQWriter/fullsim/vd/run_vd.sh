#!/bin/bash
# Simulate the raw digits of the full dunevd10kt detector in groups of Wire-Cell anodes
# (CRUs) and write them to one DAQ HDF5 file.
#   run_vd.sh <g4 file> [anodes per group] [detsim jobs at once] [number of anodes]
# Run in the directory holding detsim_dunevd10kt_rawdigits.fcl, make-multisim-fcl.py and
# nosp/ (the Wire-Cell multi-sim configuration without signal processing).
set -u
g4=$1
per_group=${2:-16}
parallel=${3:-4}
nanodes=${4:-320}
export FHICL_FILE_PATH=.:$FHICL_FILE_PATH
export WIRECELL_PATH=$PWD/nosp:$WIRECELL_PATH

firsts=""
for first in $(seq 0 "$per_group" $((nanodes - 1))); do
  last=$((first + per_group - 1))
  [ "$last" -ge "$nanodes" ] && last=$((nanodes - 1))
  tag=$(printf 'a%03d' "$first")
  python3 make-multisim-fcl.py --base detsim_dunevd10kt_rawdigits.fcl --producer tpcrawdecoder "$first-$last" -o "detsim_${tag}.fcl" 2> /dev/null
  # no signal processing in nosp/, so no spsignals converters
  sed -i 's/, "wclsFrameSaver:spsignals[0-9]*"//' "detsim_${tag}.fcl"
  {
    echo "outputs.out1.fileName: \"detsim_${tag}_evt%#.root\""
    echo "services.TFileService.fileName: \"detsim_${tag}_hist.root\""
  } >> "detsim_${tag}.fcl"
  firsts="$firsts $first"
done

run_one() {
  tag=$(printf 'a%03d' "$1")
  /usr/bin/time -v lar -c "detsim_${tag}.fcl" -s "$2" > "detsim_${tag}.log" 2>&1
  status=$?
  echo "DETSIM $tag exit $status $(grep -E 'Maximum resident' "detsim_${tag}.log") $(grep -E 'Elapsed' "detsim_${tag}.log")"
  return $status
}
export -f run_one

if ! printf '%s\n' $firsts | xargs -P "$parallel" -I{} bash -c "run_one {} $g4"; then
  echo "DETSIM failed"
  exit 1
fi

# The writer needs all the groups of one event before the next event.
first_tag=$(printf 'a%03d' "${firsts%% *}")
first_tag=$(printf 'a%03d' "$(echo $firsts | cut -d' ' -f1)")
nevt=$(ls detsim_${first_tag}_evt*.root | wc -l)
: > writer_inputs.txt
for evt in $(seq 1 "$nevt"); do
  for first in $firsts; do
    echo "detsim_$(printf 'a%03d' "$first")_evt${evt}.root" >> writer_inputs.txt
  done
done

/usr/bin/time -v lar -c fddaqwriter_dunevd10kt.fcl -S writer_inputs.txt --no-output > writer.log 2>&1
status=$?
echo "WRITER exit $status $(grep -E 'Maximum resident' writer.log) $(grep -E 'Elapsed' writer.log)"
grep -E 'is written with|Dropping|only some' writer.log | cut -c1-200
ls -la *.hdf5
exit $status
