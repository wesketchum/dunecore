////////////////////////////////////////////////////////////////////////
// DivRecByTrack: test analyzer. Sums the detected photons of sim::OpDetDivRec
// (the output of SIPMOpSensorSim) per (event, optical detector, track ID) and writes
// a TTree (Event, OpDet, TrackID, Photons). Used to measure the efficiency applied
// to each of several deposits in one event.
////////////////////////////////////////////////////////////////////////
#include "art/Framework/Core/EDAnalyzer.h"
#include "art/Framework/Core/ModuleMacros.h"
#include "art/Framework/Principal/Event.h"
#include "art/Framework/Services/Registry/ServiceHandle.h"
#include "art_root_io/TFileService.h"
#include "canvas/Utilities/InputTag.h"
#include "fhiclcpp/ParameterSet.h"
#include "dunecore/DuneObj/OpDetDivRec.h"
#include "TTree.h"
#include <map>
#include <utility>
#include <vector>

namespace dune {
  class DivRecByTrack : public art::EDAnalyzer {
  public:
    explicit DivRecByTrack(fhicl::ParameterSet const& p)
      : EDAnalyzer{p}, fTag{p.get<art::InputTag>("InputTag")}
    {
      art::ServiceHandle<art::TFileService> tfs;
      fTree = tfs->make<TTree>("DivRecByTrack", "detected photons per detector and track");
      fTree->Branch("Event", &fEvent, "Event/I");
      fTree->Branch("OpDet", &fOpDet, "OpDet/I");
      fTree->Branch("TrackID", &fTrack, "TrackID/I");
      fTree->Branch("Photons", &fPhotons, "Photons/D");
    }
    void analyze(art::Event const& e) override
    {
      fEvent = e.id().event();
      std::map<std::pair<int, int>, double> sum;
      for (auto const& rec : e.getProduct<std::vector<sim::OpDetDivRec>>(fTag))
        for (auto const& tc : rec.GetTimeChans())
          for (auto const& ph : tc.phots)
            sum[{rec.OpDetNum(), ph.trackID}] += ph.phot;
      for (auto const& [k, n] : sum) {
        fOpDet = k.first;
        fTrack = k.second;
        fPhotons = n;
        fTree->Fill();
      }
    }

  private:
    art::InputTag fTag;
    TTree* fTree;
    int fEvent = 0, fOpDet = 0, fTrack = 0;
    double fPhotons = 0.;
  };
}
DEFINE_ART_MODULE(dune::DivRecByTrack)
