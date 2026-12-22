"""Write ias_all.fcl: IonAndScint on every Geant4 chunk and every sensitive volume, one module each
(chunk labels largeantc<k>; the track ids restart in every chunk, so the chunks stay separate).
usage: make_ias.py NCHUNKS > ias_all.fcl   (needs the fcl search path of the chain, as ionandscint.fcl)"""
import sys
n = int(sys.argv[1])
vols = {"act": "LArG4DetectorServicevolTPCActive", "cry": "LArG4DetectorServicevolCryostat", "enc": "LArG4DetectorServicevolEnclosureTPC"}
print('#include "g4_dunevd10kt_tpconly.fcl"\nprocess_name: G4IAS')
mods = []
for k in range(n):
    for v, inst in vols.items():
        m = "ias%s%d" % (v, k)
        mods.append(m)
        print('physics.producers.%s: { module_type: "IonAndScint"  ISCalcAlg: "Correlated"  InputModuleLabels: ["largeantc%d"]  Instances: "%s" }' % (m, k, inst))
print('physics.simulate: [ %s ]' % ", ".join(mods))
print('outputs.out1.outputCommands: [ "drop *", "keep *_ias*_*_*" ]')
print('outputs.out1.fileName: "ias.root"')
