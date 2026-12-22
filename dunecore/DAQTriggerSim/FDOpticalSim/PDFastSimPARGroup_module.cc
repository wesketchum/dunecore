////////////////////////////////////////////////////////////////////////
// Class:       PDFastSimPARGroup
// Plugin Type: producer
// File:        PDFastSimPARGroup_module.cc
//
// larsim's PDFastSimPAR (semi-analytical photon simulation, larsim v11_01_00,
// larsim/PhotonPropagation/PDFastSimPAR_module.cc) for one group of optical detectors, so that
// the photons of a large detector can be simulated in several lar processes that each hold
// only one group's sim::SimPhotonsLite and sim::OpDetBacktrackerRecord.
//
// Differences from PDFastSimPAR:
//  - OpDetGroup: [first, last] (inclusive), or OpDetList: [d1, d2, ...] (any detectors, in
//    any order; not both). Only these optical detectors are stored; the output collections
//    hold one entry per detector of the group in ascending detector number
//    (sim::SimPhotonsLite) or per detector of the group with photons
//    (sim::OpDetBacktrackerRecord), with the detector number in OpChannel / OpDetNum. Both
//    empty: all detectors, as PDFastSimPAR.
//  - SplitComponents (default false): fast and slow scintillation light are stored as two
//    sets of products, instances <Instance>Fast and <Instance>Slow (and "Reflected" +
//    <Instance>Fast / Slow), from the same random numbers, so that the SiPM step can apply
//    a different efficiency to each instead of guessing the component from arrival time.
//    Fast + Slow equals the output with SplitComponents false, photon by photon.
//  - Random numbers: the two engines are seeded at every event from run, subrun, event and
//    BaseSeed, not by NuRandomService. Every detector is simulated (all random numbers are
//    drawn in the same order whatever the group), and the group only selects what is stored.
//    So the steps of a chain that use the same BaseSeed and cover all detectors once give
//    together exactly what one step with all detectors gives.
//  - The products have the instance name Instance (and "Reflected" + Instance).
//  - The back-tracker helper of each detector is released as soon as it is converted.
//  - Only SimPhotonsLite output (UseLitePhotons must be true).
// The physics (visibilities, Poisson fluctuations, scintillation and propagation times) is
// PDFastSimPAR's, line by line.
////////////////////////////////////////////////////////////////////////

#include "larcore/CoreUtils/ServiceUtil.h"
#include "larcore/Geometry/Geometry.h"
#include "larcorealg/Geometry/BoxBoundedGeo.h"
#include "larcorealg/Geometry/OpDetGeo.h"
#include "larcoreobj/SimpleTypesAndConstants/geo_vectors.h"
#include "lardataobj/Simulation/OpDetBacktrackerRecord.h"
#include "lardataobj/Simulation/SimEnergyDeposit.h"
#include "lardataobj/Simulation/SimPhotons.h"
#include "larsim/IonizationScintillation/ISTPC.h"
#include "larsim/PhotonPropagation/OpticalPathTools/OpticalPath.h"
#include "larsim/PhotonPropagation/PropagationTimeModel.h"
#include "larsim/PhotonPropagation/ScintTimeTools/ScintTime.h"
#include "larsim/PhotonPropagation/SemiAnalyticalModel.h"

#include "art/Framework/Core/EDProducer.h"
#include "art/Framework/Core/ModuleMacros.h"
#include "art/Framework/Principal/Event.h"
#include "art/Framework/Principal/Handle.h"
#include "art/Utilities/make_tool.h"
#include "canvas/Utilities/Exception.h"
#include "canvas/Utilities/InputTag.h"
#include "fhiclcpp/ParameterSet.h"
#include "fhiclcpp/types/Atom.h"
#include "fhiclcpp/types/Comment.h"
#include "fhiclcpp/types/DelegatedParameter.h"
#include "fhiclcpp/types/Name.h"
#include "fhiclcpp/types/OptionalDelegatedParameter.h"
#include "fhiclcpp/types/Sequence.h"
#include "messagefacility/MessageLogger/MessageLogger.h"

#include "CLHEP/Random/JamesRandom.h"
#include "CLHEP/Random/RandPoissonQ.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace fdsim {
  class PDFastSimPARGroup : public art::EDProducer {
  public:
    struct Config {
      using Name = fhicl::Name;
      using Comment = fhicl::Comment;
      using DP = fhicl::DelegatedParameter;
      using ODP = fhicl::OptionalDelegatedParameter;
      const std::vector<int> default_TPCs{};
      const std::vector<unsigned int> default_group{};
      fhicl::Atom<art::InputTag> SimulationLabel{Name("SimulationLabel"),
                                                 Comment("SimEnergyDeposit label.")};
      fhicl::Atom<bool> DoFastComponent{Name("DoFastComponent"),
                                        Comment("Simulate slow scintillation light, default true"),
                                        true};
      fhicl::Atom<bool> DoSlowComponent{Name("DoSlowComponent"),
                                        Comment("Simulate slow scintillation light")};
      fhicl::Atom<bool> DoReflectedLight{Name("DoReflectedLight"),
                                         Comment("Simulate reflected visible light")};
      fhicl::Atom<bool> IncludeAnodeReflections{
        Name("IncludeAnodeReflections"),
        Comment("Simulate anode reflections, default false"),
        false};
      fhicl::Atom<bool> IncludePropTime{Name("IncludePropTime"),
                                        Comment("Simulate light propagation time")};
      fhicl::Atom<bool> GeoPropTimeOnly{
        Name("GeoPropTimeOnly"),
        Comment("Simulate light propagation time geometric approximation, default false"),
        false};
      fhicl::Atom<bool> UseLitePhotons{Name("UseLitePhotons"),
                                       Comment("Must be true: SimPhotonsLite/OpDetBTRs")};
      fhicl::Atom<bool> OpaqueCathode{Name("OpaqueCathode"),
                                      Comment("Photons cannot cross the cathode")};
      fhicl::Atom<bool> OnlyActiveVolume{
        Name("OnlyActiveVolume"),
        Comment("PAR fast sim usually only for active volume, default true"),
        true};
      fhicl::Sequence<int> RestrictedTPCs{Name("RestrictedTPCs"),
                                          Comment("Simulate for EDeps only in these TPCs.\nDefault "
                                                  "is empty which means simulate in all TPCs"),
                                          default_TPCs};
      fhicl::Atom<bool> OnlyOneCryostat{Name("OnlyOneCryostat"),
                                        Comment("Set to true if light is only supported in C:1")};
      DP ScintTimeTool{Name("ScintTimeTool"),
                       Comment("Tool describing scintillation time structure")};
      DP OpticalPathTool{
        Name("OpticalPathTool"),
        Comment(
          "Tool to determine visibility of optical detectors from scintillation emission points")};
      fhicl::Atom<bool> UseXeAbsorption{
        Name("UseXeAbsorption"),
        Comment("Use Xe absorption length instead of Ar, default false"),
        false};
      ODP VUVTiming{Name("VUVTiming"), Comment("Configuration for UV timing parameterization")};
      ODP VISTiming{Name("VISTiming"),
                    Comment("Configuration for visible timing parameterization")};
      DP VUVHits{Name("VUVHits"), Comment("Configuration for UV visibility parameterization")};
      ODP VISHits{Name("VISHits"),
                  Comment("Configuration for visibile visibility parameterization")};
      fhicl::Atom<bool> Verbose{Name("Verbose"), Comment("Print verbose information"), false};
      fhicl::Sequence<unsigned int> OpDetGroup{
        Name("OpDetGroup"),
        Comment("[first, last] optical detector stored (inclusive); empty: all"),
        default_group};
      fhicl::Sequence<unsigned int> OpDetList{
        Name("OpDetList"),
        Comment("optical detectors stored, as a list (not together with OpDetGroup)"),
        default_group};
      fhicl::Atom<bool> SplitComponents{
        Name("SplitComponents"),
        Comment("store fast and slow light as instances <Instance>Fast and <Instance>Slow"),
        false};
      fhicl::Atom<std::string> Instance{Name("Instance"),
                                        Comment("Instance name of the products"),
                                        ""};
      fhicl::Atom<unsigned long long> BaseSeed{
        Name("BaseSeed"),
        Comment("Combined with run, subrun and event to seed the engines at each event; the "
                "same in every group step of one simulation")};
      fhicl::Atom<std::string> SeedSalt{
        Name("SeedSalt"),
        Comment("Distinguishes simulations sharing a BaseSeed (e.g. argon and xenon light)"),
        ""};
    };
    using Parameters = art::EDProducer::Table<Config>;

    explicit PDFastSimPARGroup(Parameters const& config);
    void produce(art::Event&) override;

  private:
    void detectedNumPhotons(std::vector<int>& DetectedNumPhotons,
                            const std::vector<double>& OpDetVisibilities,
                            const int NumPhotons) const;

    void SimpleAddOpDetBTR(std::map<int, sim::OBTRHelper>& opbtr,
                           size_t channel,
                           int trackID,
                           int time,
                           double pos[3],
                           double edeposit,
                           int num_photons = 1);

    std::vector<geo::Point_t> opDetCenters() const;
    std::uint32_t eventSeed(art::Event const& event, std::uint64_t stream) const;

    // random numbers: owned here and seeded at each event (see eventSeed)
    std::unique_ptr<CLHEP::HepJamesRandom> fPhotonEngine;
    std::unique_ptr<CLHEP::HepJamesRandom> fScintTimeEngine;
    std::unique_ptr<CLHEP::RandPoissonQ> fRandPoissPhot;
    std::unique_ptr<phot::ScintTime> fScintTime;

    std::unique_ptr<phot::SemiAnalyticalModel> fVisibilityModel;
    std::unique_ptr<phot::PropagationTimeModel> fPropTimeModel;
    std::shared_ptr<phot::OpticalPath> fOpticalPath;

    geo::GeometryCore const& fGeom;
    larg4::ISTPC fISTPC;
    const size_t fNOpChannels;
    const int fNTPC;
    const std::vector<int> fRestrictedTPCs;
    const std::vector<geo::Point_t> fOpDetCenter;

    const art::InputTag fSimTag;
    const bool fDoFastComponent;
    const bool fDoSlowComponent;
    const bool fDoReflectedLight;
    const bool fIncludeAnodeReflections;
    const bool fIncludePropTime;
    const bool fGeoPropTimeOnly;
    const bool fOpaqueCathode;
    const bool fOnlyActiveVolume;
    const bool fOnlyOneCryostat;
    const bool fUseXeAbsorption;

    std::vector<size_t> fGroup; // stored detectors, ascending
    std::vector<bool> fInGroup;
    const bool fSplit;
    const std::string fInstance;
    const std::uint64_t fBaseSeed;
    std::uint64_t fSalt;
  };

  namespace {
    std::uint64_t splitmix64(std::uint64_t x)
    {
      x += 0x9E3779B97F4A7C15ULL;
      x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
      x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
      return x ^ (x >> 31);
    }
  }

  PDFastSimPARGroup::PDFastSimPARGroup(Parameters const& config)
    : art::EDProducer{config}
    , fPhotonEngine(std::make_unique<CLHEP::HepJamesRandom>())
    , fScintTimeEngine(std::make_unique<CLHEP::HepJamesRandom>())
    , fRandPoissPhot(std::make_unique<CLHEP::RandPoissonQ>(*fPhotonEngine))
    , fScintTime{art::make_tool<phot::ScintTime>(config().ScintTimeTool.get<fhicl::ParameterSet>())}
    , fOpticalPath{std::shared_ptr<phot::OpticalPath>(
        art::make_tool<phot::OpticalPath>(config().OpticalPathTool.get<fhicl::ParameterSet>()))}
    , fGeom(*(lar::providerFrom<geo::Geometry>()))
    , fISTPC{fGeom}
    , fNOpChannels(fGeom.NOpDets())
    , fNTPC(fGeom.NTPC())
    , fRestrictedTPCs(config().RestrictedTPCs())
    , fOpDetCenter(opDetCenters())
    , fSimTag(config().SimulationLabel())
    , fDoFastComponent(config().DoFastComponent())
    , fDoSlowComponent(config().DoSlowComponent())
    , fDoReflectedLight(config().DoReflectedLight())
    , fIncludeAnodeReflections(config().IncludeAnodeReflections())
    , fIncludePropTime(config().IncludePropTime())
    , fGeoPropTimeOnly(config().GeoPropTimeOnly())
    , fOpaqueCathode(config().OpaqueCathode())
    , fOnlyActiveVolume(config().OnlyActiveVolume())
    , fOnlyOneCryostat(config().OnlyOneCryostat())
    , fUseXeAbsorption(config().UseXeAbsorption())
    , fSplit(config().SplitComponents())
    , fInstance(config().Instance())
    , fBaseSeed(config().BaseSeed())
  {
    if (!config().UseLitePhotons())
      throw art::Exception(art::errors::Configuration)
        << "PDFastSimPARGroup supports only UseLitePhotons: true.\n";

    auto const group = config().OpDetGroup();
    auto const list = config().OpDetList();
    fInGroup.assign(fNOpChannels, false);
    if (!group.empty() && !list.empty())
      throw art::Exception(art::errors::Configuration)
        << "Give OpDetGroup or OpDetList, not both.\n";
    if (!list.empty()) {
      for (unsigned int d : list) {
        if (d >= fNOpChannels)
          throw art::Exception(art::errors::Configuration)
            << "OpDetList: detector " << d << " is not below " << fNOpChannels << ".\n";
        if (fInGroup[d])
          throw art::Exception(art::errors::Configuration)
            << "OpDetList: detector " << d << " appears twice.\n";
        fInGroup[d] = true;
      }
    }
    else if (group.empty())
      fInGroup.assign(fNOpChannels, true);
    else if (group.size() == 2 && group[0] <= group[1] && group[1] < fNOpChannels) {
      for (size_t i = group[0]; i <= group[1]; ++i)
        fInGroup[i] = true;
    }
    else
      throw art::Exception(art::errors::Configuration)
        << "OpDetGroup must be empty or [first, last] with first <= last < " << fNOpChannels
        << ".\n";
    for (size_t i = 0; i < fNOpChannels; ++i)
      if (fInGroup[i]) fGroup.push_back(i);
    fSalt = 0;
    for (char c : config().SeedSalt())
      fSalt = splitmix64(fSalt ^ static_cast<unsigned char>(c));

    fhicl::ParameterSet VUVHitsParams = config().VUVHits.get<fhicl::ParameterSet>();
    fhicl::ParameterSet VUVTimingParams;
    fhicl::ParameterSet VISHitsParams;
    fhicl::ParameterSet VISTimingParams;

    if (fIncludePropTime &&
        !config().VUVTiming.get_if_present<fhicl::ParameterSet>(VUVTimingParams)) {
      throw art::Exception(art::errors::Configuration)
        << "Propagation time simulation requested, but VUVTiming not specified.\n";
    }
    if ((fDoReflectedLight || fIncludeAnodeReflections) &&
        !config().VISHits.get_if_present<fhicl::ParameterSet>(VISHitsParams)) {
      throw art::Exception(art::errors::Configuration)
        << "Reflected light or anode reflections simulation requested, but VisHits not "
           "specified.\n";
    }
    if (fDoReflectedLight && fIncludePropTime &&
        !config().VISTiming.get_if_present<fhicl::ParameterSet>(VISTimingParams)) {
      throw art::Exception(art::errors::Configuration)
        << "Reflected light propagation time simulation requested, but VISTiming not "
           "specified.\n";
    }
    if (fGeom.Ncryostats() > 1U && !fOnlyOneCryostat) {
      throw art::Exception(art::errors::Configuration)
        << "Photon propagation via semi-analytic model is not supported yet"
        << " on detectors with more than one cryostat.";
    }

    fScintTime->initRand(*fScintTimeEngine);

    fVisibilityModel = std::make_unique<phot::SemiAnalyticalModel>(VUVHitsParams,
                                                                   VISHitsParams,
                                                                   fOpticalPath,
                                                                   fDoReflectedLight,
                                                                   fIncludeAnodeReflections,
                                                                   fUseXeAbsorption);

    if (fIncludePropTime)
      fPropTimeModel = std::make_unique<phot::PropagationTimeModel>(
        VUVTimingParams, VISTimingParams, *fScintTimeEngine, fDoReflectedLight, fGeoPropTimeOnly);

    std::vector<std::string> suffixes{""};
    if (fSplit) suffixes = {"Fast", "Slow"};
    for (auto const& suffix : suffixes) {
      produces<std::vector<sim::SimPhotonsLite>>(fInstance + suffix);
      produces<std::vector<sim::OpDetBacktrackerRecord>>(fInstance + suffix);
      if (fDoReflectedLight) {
        produces<std::vector<sim::SimPhotonsLite>>("Reflected" + fInstance + suffix);
        produces<std::vector<sim::OpDetBacktrackerRecord>>("Reflected" + fInstance + suffix);
      }
    }

    mf::LogInfo("PDFastSimPARGroup")
      << "Simulating all " << fNOpChannels << " optical detectors, storing " << fGroup.size()
      << " (" << fGroup.front() << " to " << fGroup.back() << ") as instance \"" << fInstance
      << "\"" << (fSplit ? ", fast and slow light separately" : "");
  }

  std::uint32_t PDFastSimPARGroup::eventSeed(art::Event const& event, std::uint64_t stream) const
  {
    std::uint64_t h = splitmix64(fBaseSeed ^ fSalt);
    h = splitmix64(h ^ event.run());
    h = splitmix64(h ^ event.subRun());
    h = splitmix64(h ^ event.event());
    h = splitmix64(h ^ stream);
    std::uint32_t seed = static_cast<std::uint32_t>(h & 0x7FFFFFFF);
    return seed == 0 ? 1 : seed;
  }

  void PDFastSimPARGroup::produce(art::Event& event)
  {
    std::uint32_t const seedPhoton = eventSeed(event, 1), seedTime = eventSeed(event, 2);
    fPhotonEngine->setSeed(seedPhoton, 0);
    fScintTimeEngine->setSeed(seedTime, 0);
    mf::LogInfo("PDFastSimPARGroup") << "Event seeds: photon " << seedPhoton << ", time "
                                     << seedTime;

    // Photons of every detector are counted in full-size vectors (an empty map per
    // detector), but only the group's detectors are filled.
    // With SplitComponents the slow light goes to the *_slow containers.
    std::vector<sim::SimPhotonsLite> dir_phlitcol(fNOpChannels), ref_phlitcol(fNOpChannels);
    std::vector<sim::SimPhotonsLite> dir_phlitcol_slow, ref_phlitcol_slow;
    for (unsigned int i = 0; i < fNOpChannels; i++) {
      dir_phlitcol[i].OpChannel = i;
      ref_phlitcol[i].OpChannel = i;
    }
    if (fSplit) {
      dir_phlitcol_slow = dir_phlitcol;
      ref_phlitcol_slow = ref_phlitcol;
    }
    std::map<int, sim::OBTRHelper> opbtr_helper, opbtr_helper_ref;
    std::map<int, sim::OBTRHelper> opbtr_helper_slow, opbtr_helper_ref_slow;

    auto const& edeps = *event.getValidHandle<std::vector<sim::SimEnergyDeposit>>(fSimTag);

    long num_stored = 0, num_all = 0;

    for (auto const& edepi : edeps) {
      int nphot_fast = edepi.NumFPhotons();
      int nphot_slow = edepi.NumSPhotons();

      if (!((nphot_fast > 0 && fDoFastComponent) || (nphot_slow > 0 && fDoSlowComponent))) continue;

      int trackID = edepi.TrackID();
      int nphot = edepi.NumPhotons();
      double edeposit = edepi.Energy() / nphot;
      double pos[3] = {edepi.MidPointX(), edepi.MidPointY(), edepi.MidPointZ()};
      geo::Point_t const ScintPoint = {pos[0], pos[1], pos[2]};

      if (fOnlyActiveVolume && !fISTPC.isScintInActiveVolume(ScintPoint)) continue;

      int scint_point_TPC = fGeom.PositionToTPCID(ScintPoint).TPC;
      auto in_valid_TPC = ((fRestrictedTPCs.size() == 0) ||
                           std::find(fRestrictedTPCs.begin(), fRestrictedTPCs.end(),
                                     scint_point_TPC) != fRestrictedTPCs.end());
      if (fOnlyActiveVolume && !(in_valid_TPC)) continue;

      // direct light
      std::vector<int> DetectedNumFast(fNOpChannels);
      std::vector<int> DetectedNumSlow(fNOpChannels);

      std::vector<double> OpDetVisibilities;
      fVisibilityModel->detectedDirectVisibilities(OpDetVisibilities, ScintPoint);
      detectedNumPhotons(DetectedNumFast, OpDetVisibilities, nphot_fast);
      detectedNumPhotons(DetectedNumSlow, OpDetVisibilities, nphot_slow);

      if (fIncludeAnodeReflections) {
        std::vector<int> AnodeDetectedNumFast(fNOpChannels);
        std::vector<int> AnodeDetectedNumSlow(fNOpChannels);
        std::vector<double> OpDetVisibilitiesAnode;
        fVisibilityModel->detectedReflectedVisibilities(OpDetVisibilitiesAnode, ScintPoint, true);
        detectedNumPhotons(AnodeDetectedNumFast, OpDetVisibilitiesAnode, nphot_fast);
        detectedNumPhotons(AnodeDetectedNumSlow, OpDetVisibilitiesAnode, nphot_slow);
        for (size_t i = 0; i < AnodeDetectedNumFast.size(); ++i)
          DetectedNumFast[i] += AnodeDetectedNumFast[i];
        for (size_t i = 0; i < AnodeDetectedNumSlow.size(); ++i)
          DetectedNumSlow[i] += AnodeDetectedNumSlow[i];
      }

      std::vector<int> ReflDetectedNumFast(fNOpChannels);
      std::vector<int> ReflDetectedNumSlow(fNOpChannels);
      if (fDoReflectedLight) {
        std::vector<double> OpDetVisibilitiesRefl;
        fVisibilityModel->detectedReflectedVisibilities(OpDetVisibilitiesRefl, ScintPoint, false);
        detectedNumPhotons(ReflDetectedNumFast, OpDetVisibilitiesRefl, nphot_fast);
        detectedNumPhotons(ReflDetectedNumSlow, OpDetVisibilitiesRefl, nphot_slow);
      }

      size_t DoReflected = (fDoReflectedLight) ? 1 : 0;
      for (size_t Reflected = 0; Reflected <= DoReflected; ++Reflected) {
        for (size_t channel = 0; channel < fNOpChannels; channel++) {

          if (fOpaqueCathode && !fOpticalPath->isOpDetVisible(ScintPoint, fOpDetCenter[channel]))
            continue;

          int ndetected_fast = DetectedNumFast[channel];
          int ndetected_slow = DetectedNumSlow[channel];
          if (Reflected) {
            ndetected_fast = ReflDetectedNumFast[channel];
            ndetected_slow = ReflDetectedNumSlow[channel];
          }
          if (!((ndetected_fast > 0 && fDoFastComponent) ||
                (ndetected_slow > 0 && fDoSlowComponent)))
            continue;

          // the random numbers of every detector are drawn, in PDFastSimPAR's order; only
          // the group's detectors are stored
          bool const store = fInGroup[channel];
          auto& phlit = Reflected ? ref_phlitcol[channel] : dir_phlitcol[channel];
          auto& helper = Reflected ? opbtr_helper_ref : opbtr_helper;
          auto& phlit_slow = !fSplit ? phlit :
                             Reflected ? ref_phlitcol_slow[channel] : dir_phlitcol_slow[channel];
          auto& helper_slow = !fSplit ? helper :
                              Reflected ? opbtr_helper_ref_slow : opbtr_helper_slow;

          std::vector<double> transport_time;
          if (fIncludePropTime) {
            transport_time.resize(ndetected_fast + ndetected_slow);
            fPropTimeModel->propagationTime(transport_time, ScintPoint, channel, Reflected);
          }

          if (ndetected_fast > 0 && fDoFastComponent) {
            for (int i = 0; i < ndetected_fast; ++i) {
              double dtime = edepi.StartT() + fScintTime->fastScintTime();
              if (fIncludePropTime) dtime += transport_time[i];
              int time = static_cast<int>(std::round(dtime));
              ++num_all;
              if (!store) continue;
              ++num_stored;
              ++phlit.DetectedPhotons[time];
              SimpleAddOpDetBTR(helper, channel, trackID, time, pos, edeposit, 1);
            }
          }
          if (ndetected_slow > 0 && fDoSlowComponent) {
            for (int i = 0; i < ndetected_slow; ++i) {
              double dtime = edepi.StartT() + fScintTime->slowScintTime();
              if (fIncludePropTime) dtime += transport_time[ndetected_fast + i];
              int time = static_cast<int>(std::round(dtime));
              ++num_all;
              if (!store) continue;
              ++num_stored;
              ++phlit_slow.DetectedPhotons[time];
              SimpleAddOpDetBTR(helper_slow, channel, trackID, time, pos, edeposit, 1);
            }
          }
        }
      }
    }

    // One collection entry per detector of the group; each back-tracker helper is converted
    // and released in turn.
    auto put = [&](std::vector<sim::SimPhotonsLite>& phlitcol,
                   std::map<int, sim::OBTRHelper>& helpers,
                   std::string const& instance) {
      auto phlit = std::make_unique<std::vector<sim::SimPhotonsLite>>();
      phlit->reserve(fGroup.size());
      for (size_t i : fGroup)
        phlit->push_back(std::move(phlitcol[i]));
      std::vector<sim::SimPhotonsLite>().swap(phlitcol);
      auto opbtr = std::make_unique<std::vector<sim::OpDetBacktrackerRecord>>();
      opbtr->reserve(helpers.size());
      for (auto it = helpers.begin(); it != helpers.end(); it = helpers.erase(it))
        opbtr->emplace_back(it->second);
      long entries = 0;
      for (auto const& btr : *opbtr)
        for (auto const& ts : btr.timePDclockSDPsMap())
          entries += ts.second.size();
      mf::LogInfo("PDFastSimPARGroup")
        << "instance \"" << instance << "\": " << phlit->size() << " SimPhotonsLite, "
        << opbtr->size() << " back-tracker records with " << entries << " entries";
      event.put(std::move(phlit), instance);
      event.put(std::move(opbtr), instance);
    };
    mf::LogInfo("PDFastSimPARGroup") << "detected photons: " << num_all << " in all detectors, "
                                     << num_stored << " stored";
    std::string const fast = fSplit ? "Fast" : "";
    put(dir_phlitcol, opbtr_helper, fInstance + fast);
    if (fDoReflectedLight) put(ref_phlitcol, opbtr_helper_ref, "Reflected" + fInstance + fast);
    if (fSplit) {
      put(dir_phlitcol_slow, opbtr_helper_slow, fInstance + "Slow");
      if (fDoReflectedLight)
        put(ref_phlitcol_slow, opbtr_helper_ref_slow, "Reflected" + fInstance + "Slow");
    }
  }

  void PDFastSimPARGroup::SimpleAddOpDetBTR(std::map<int, sim::OBTRHelper>& opbtr,
                                            size_t channel,
                                            int trackID,
                                            int time,
                                            double pos[3],
                                            double edeposit,
                                            int num_photons)
  {
    auto it = opbtr.find(channel);
    if (it == opbtr.end()) it = opbtr.emplace(channel, channel).first;
    it->second.AddScintillationPhotonsToMap(trackID, time, num_photons, pos, edeposit);
  }

  void PDFastSimPARGroup::detectedNumPhotons(std::vector<int>& DetectedNumPhotons,
                                             const std::vector<double>& OpDetVisibilities,
                                             const int NumPhotons) const
  {
    for (size_t i = 0; i < OpDetVisibilities.size(); ++i) {
      DetectedNumPhotons[i] = fRandPoissPhot->fire(OpDetVisibilities[i] * NumPhotons);
    }
  }

  std::vector<geo::Point_t> PDFastSimPARGroup::opDetCenters() const
  {
    std::vector<geo::Point_t> opDetCenter;
    for (size_t i = 0; i < fNOpChannels; ++i)
      opDetCenter.push_back(fGeom.OpDetGeoFromOpDet(i).GetCenter());
    return opDetCenter;
  }

} // namespace fdsim

DEFINE_ART_MODULE(fdsim::PDFastSimPARGroup)
