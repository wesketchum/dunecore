"""Deposits of ias.root (modules ias_<vol>_<chunk>) to a compressed npz, in the area environment.
usage: extract.py ias.root out.npz   columns: x y z (cm, mid point), e (MeV), nph (fast+slow scintillation photons),
nel (electrons), vol (0 active, 1 cryostat, 2 enclosure), chunk, tid, pdg"""
import sys, re, numpy as np, ROOT
ROOT.gROOT.SetBatch(True)
for lib in ['libnusimdata_SimulationBase','liblardataobj_Simulation','libCore','libPhysics','libGenVector']:
    ROOT.gSystem.Load(lib)
ROOT.gInterpreter.Declare(r'''
#include <vector>
#include "lardataobj/Simulation/SimEnergyDeposit.h"
namespace ox { std::vector<float> x,y,z,e,nph,nel; std::vector<int> tid,pdg;
 void clear(){x.clear();y.clear();z.clear();e.clear();nph.clear();nel.clear();tid.clear();pdg.clear();}
 void add(std::vector<sim::SimEnergyDeposit> const& v){ for(auto const& d: v){ x.push_back(d.MidPointX()); y.push_back(d.MidPointY()); z.push_back(d.MidPointZ());
   e.push_back(d.Energy()); nph.push_back(d.NumPhotons()); nel.push_back(d.NumElectrons()); tid.push_back(d.TrackID()); pdg.push_back(d.PdgCode()); } } }
''')
f = ROOT.TFile.Open(sys.argv[1]); t = f.Get('Events'); t.GetEntry(0)
cols = {k: [] for k in 'x y z e nph nel tid pdg vol chunk'.split()}
vid = {'act': 0, 'cry': 1, 'enc': 2}
for b in t.GetListOfBranches():
    m = re.search(r'SimEnergyDeposits_ias(act|cry|enc)(\d+)_', b.GetName())
    if not m: continue
    ROOT.ox.clear(); ROOT.ox.add(getattr(t, b.GetName()).product())
    n = len(ROOT.ox.x)
    for k in 'x y z e nph nel tid pdg'.split(): cols[k].append(np.array(getattr(ROOT.ox, k), dtype=np.float32 if k not in ('tid', 'pdg') else np.int32))
    cols['vol'].append(np.full(n, vid[m.group(1)], np.int8)); cols['chunk'].append(np.full(n, int(m.group(2)), np.int8))
    print(b.GetName(), n, flush=True)
np.savez_compressed(sys.argv[2], **{k: np.concatenate(v) for k, v in cols.items()})
