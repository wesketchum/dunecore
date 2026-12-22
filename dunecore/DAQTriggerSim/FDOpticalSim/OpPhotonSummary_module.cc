// OpPhotonSummary: writes, for one set of sim::SimPhotonsLite (and optionally
// sim::OpDetBacktrackerRecord and sim::OpDetDivRec) collections, the photons per optical
// detector and their arrival-time distribution to a text file, one line per bin, so that
// two configurations of the photon simulation (for example one job against detector groups
// in several jobs) can be compared outside art.
//
// Lines: <Name> <kind> <key> <value>
//   kind lite_chan / btr_chan / btr_entries / pe_chan : key = optical detector, value = count
//   kind lite_tcoarse / btr_tcoarse / pe_tcoarse      : key = 1 us bin (floor(t/1000 ns)), value = count
//   kind lite_tfine                                  : key = 1 ns bin within [FineMin, FineMax) ns
// and one line "<Name> lite_hash N" / "<Name> btr_hash N": an order-independent checksum of every
// (detector, time, count) and every (detector, time, track, photons, energy, x, y, z) entry,
// equal for two sets of collections only if they hold the same entries.
// With MergedHash: true also "<Name> lite_merged_hash N" and "<Name> btr_merged_hash N": the same
// checksums after summing the photons of all the listed collections per (detector, ns) and per
// (detector, ns, track), so that light split over several collections (fast and slow) can be
// compared with the same light in one collection.
#include "art/Framework/Core/EDAnalyzer.h"
#include "art/Framework/Core/ModuleMacros.h"
#include "art/Framework/Principal/Event.h"
#include "art/Framework/Principal/Handle.h"
#include "canvas/Utilities/InputTag.h"
#include "fhiclcpp/ParameterSet.h"
#include "lardataobj/Simulation/OpDetBacktrackerRecord.h"
#include "lardataobj/Simulation/SimPhotons.h"
#include "dunecore/DuneObj/OpDetDivRec.h"
#include "messagefacility/MessageLogger/MessageLogger.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace fdsim {

  class OpPhotonSummary : public art::EDAnalyzer {
  public:
    explicit OpPhotonSummary(fhicl::ParameterSet const& p);
    void analyze(art::Event const& e) override;
    void endJob() override;

  private:
    std::string fName;
    std::vector<art::InputTag> fLiteTags, fBTRTags, fDivRecTags;
    int fFineMin, fFineMax;
    std::string fOutFile;
    bool fMerged;
    std::map<std::string, std::map<long, double>> fCounts;
    std::uint64_t fLiteHash = 0, fBTRHash = 0, fLiteMergedHash = 0, fBTRMergedHash = 0;
  };

  namespace {
    std::uint64_t mix(std::uint64_t h, std::uint64_t x)
    {
      x += 0x9E3779B97F4A7C15ULL + h;
      x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
      x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
      return x ^ (x >> 31);
    }
    std::uint64_t bits(float f)
    {
      std::uint32_t u;
      std::memcpy(&u, &f, sizeof u);
      return u;
    }
  }

  OpPhotonSummary::OpPhotonSummary(fhicl::ParameterSet const& p)
    : EDAnalyzer{p}
    , fName{p.get<std::string>("Name")}
    , fLiteTags{p.get<std::vector<art::InputTag>>("SimPhotonsLiteTags", {})}
    , fBTRTags{p.get<std::vector<art::InputTag>>("BacktrackerTags", {})}
    , fDivRecTags{p.get<std::vector<art::InputTag>>("DivRecTags", {})}
    , fFineMin{p.get<int>("FineMin", -100)}
    , fFineMax{p.get<int>("FineMax", 2000)}
    , fOutFile{p.get<std::string>("OutFile")}
    , fMerged{p.get<bool>("MergedHash", false)}
  {}

  void OpPhotonSummary::analyze(art::Event const& e)
  {
    auto coarse = [](double t_ns) { return static_cast<long>(std::floor(t_ns / 1000.)); };
    for (auto const& tag : fLiteTags) {
      auto const& v = *e.getValidHandle<std::vector<sim::SimPhotonsLite>>(tag);
      for (auto const& ph : v) {
        for (auto const& [t, n] : ph.DetectedPhotons) {
          fCounts["lite_chan"][ph.OpChannel] += n;
          fCounts["lite_tcoarse"][coarse(t)] += n;
          if (t >= fFineMin && t < fFineMax) fCounts["lite_tfine"][t] += n;
          fLiteHash += mix(mix(mix(0, ph.OpChannel), t), n);
        }
      }
    }
    for (auto const& tag : fBTRTags) {
      auto const& v = *e.getValidHandle<std::vector<sim::OpDetBacktrackerRecord>>(tag);
      for (auto const& btr : v) {
        for (auto const& [t, sdps] : btr.timePDclockSDPsMap()) {
          for (auto const& sdp : sdps) {
            fCounts["btr_chan"][btr.OpDetNum()] += sdp.numPhotons;
            fCounts["btr_entries"][btr.OpDetNum()] += 1;
            fCounts["btr_tcoarse"][coarse(t)] += sdp.numPhotons;
            std::uint64_t h = mix(mix(mix(0, btr.OpDetNum()), static_cast<std::int64_t>(t)), sdp.trackID);
            for (float f : {sdp.numPhotons, sdp.energy, sdp.x, sdp.y, sdp.z}) h = mix(h, bits(f));
            fBTRHash += h;
          }
        }
      }
    }
    if (fMerged) {
      std::map<std::pair<int, int>, long> lite;
      for (auto const& tag : fLiteTags)
        for (auto const& ph : *e.getValidHandle<std::vector<sim::SimPhotonsLite>>(tag))
          for (auto const& [t, n] : ph.DetectedPhotons)
            lite[{ph.OpChannel, t}] += n;
      for (auto const& [k, n] : lite)
        fLiteMergedHash += mix(mix(mix(0, k.first), k.second), n);
      std::map<std::tuple<int, std::int64_t, int>, double> btr;
      for (auto const& tag : fBTRTags)
        for (auto const& b : *e.getValidHandle<std::vector<sim::OpDetBacktrackerRecord>>(tag))
          for (auto const& [t, sdps] : b.timePDclockSDPsMap())
            for (auto const& sdp : sdps)
              btr[{b.OpDetNum(), static_cast<std::int64_t>(t), sdp.trackID}] += sdp.numPhotons;
      for (auto const& [k, n] : btr)
        fBTRMergedHash += mix(mix(mix(mix(0, std::get<0>(k)), std::get<1>(k)), std::get<2>(k)),
                              static_cast<std::int64_t>(std::llround(n)));
    }
    for (auto const& tag : fDivRecTags) {
      auto const& v = *e.getValidHandle<std::vector<sim::OpDetDivRec>>(tag);
      for (auto const& dr : v) {
        for (auto const& tc : dr.GetTimeChans()) {
          double n = 0;
          for (auto const& ph : tc.phots) n += ph.phot;
          fCounts["pe_chan"][dr.OpDetNum()] += n;
          fCounts["pe_tcoarse"][coarse(tc.time)] += n;
        }
      }
    }
  }

  void OpPhotonSummary::endJob()
  {
    std::ofstream out(fOutFile);
    for (auto const& [kind, m] : fCounts)
      for (auto const& [key, val] : m)
        out << fName << ' ' << kind << ' ' << key << ' ' << val << '\n';
    if (!fLiteTags.empty()) out << fName << " lite_hash " << fLiteHash << '\n';
    if (!fBTRTags.empty()) out << fName << " btr_hash " << fBTRHash << '\n';
    if (fMerged && !fLiteTags.empty()) out << fName << " lite_merged_hash " << fLiteMergedHash << '\n';
    if (fMerged && !fBTRTags.empty()) out << fName << " btr_merged_hash " << fBTRMergedHash << '\n';
    mf::LogInfo("OpPhotonSummary") << "wrote " << fOutFile;
  }

} // namespace fdsim

DEFINE_ART_MODULE(fdsim::OpPhotonSummary)
