////////////////////////////////////////////////////////////////////////
// Class:       SimChunkMerger
// Plugin Type: producer
// File:        SimChunkMerger_module.cc
//
// Merges the Geant4 products of one event that was simulated in several
// "chunks": largeant run several times, each time on a different set of
// generator products and under its own module label, so that no single
// Geant4 job has to hold all the primaries of a full far detector event
// with radiological backgrounds.
//
// For the list of input module labels it writes one of each of
//   std::vector<simb::MCParticle>
//   art::Assns<simb::MCTruth, simb::MCParticle, sim::GeneratedParticleInfo>
//   sim::ParticleAncestryMap
//   std::vector<sim::SimEnergyDeposit>   (one per configured instance name)
//
// Geant4 numbers its tracks from 1 in every chunk, so the track ids of
// chunk i are moved by i * TrackIDOffsetStep (the sign of an id is kept;
// 0 and sim::NoParticleId are left alone). A primary keeps Mother() == 0.
//
// With Prune: true only the particles that are ancestors of an energy
// deposit in one of the merged deposit collections are kept, together
// with their association rows and ancestry-map entries. The daughter
// lists of the kept particles are not edited, so they can name particles
// that were pruned (simb::MCParticle already allows daughters that are
// not in the particle list).
//
// With PruneInstances only the deposits of the instances named there decide
// which particles are kept. Deposits of the other instances are merged all
// the same, and the particle their track id names may not be stored.
//
// With StorePrunedParticles those particles, and their ancestors, go into a
// small table instead (track id, PDG code, mother, start point and time,
// kinetic energy, MCTruth): see PrunedParticles.h. A particle is in the
// MCParticle list or in the table, never in both.
//
// With ReleaseInputs: true each input product is dropped from memory as
// soon as it has been merged, so the peak is the merged products plus
// one chunk. This only works for products read from the input file.
////////////////////////////////////////////////////////////////////////

#include "art/Framework/Core/EDProducer.h"
#include "art/Framework/Core/ModuleMacros.h"
#include "art/Framework/Principal/Event.h"
#include "art/Framework/Principal/Handle.h"
#include "art/Persistency/Common/PtrMaker.h"
#include "canvas/Persistency/Common/Assns.h"
#include "canvas/Persistency/Common/FindOneP.h"
#include "canvas/Utilities/Exception.h"
#include "canvas/Utilities/InputTag.h"
#include "fhiclcpp/types/Atom.h"
#include "fhiclcpp/types/Sequence.h"
#include "messagefacility/MessageLogger/MessageLogger.h"

#include "dunecore/DAQTriggerSim/FDSimMerge/PrunedParticles.h"
#include "lardataobj/Simulation/GeneratedParticleInfo.h"
#include "lardataobj/Simulation/ParticleAncestryMap.h"
#include "lardataobj/Simulation/SimEnergyDeposit.h"
#include "lardataobj/Simulation/sim.h"
#include "nusimdata/SimulationBase/MCParticle.h"
#include "nusimdata/SimulationBase/MCTruth.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace dune {
  class SimChunkMerger;
}

class dune::SimChunkMerger : public art::EDProducer {
public:
  struct Config {
    fhicl::Sequence<std::string> InputLabels{
      fhicl::Name("InputLabels"),
      fhicl::Comment("Module labels of the Geant4 chunks, in the order that fixes their offsets")};
    fhicl::Atom<int> TrackIDOffsetStep{
      fhicl::Name("TrackIDOffsetStep"),
      fhicl::Comment("Track ids of chunk i are moved by i times this; must exceed every id"),
      10000000};
    fhicl::Sequence<std::string> EnergyDepositInstances{
      fhicl::Name("EnergyDepositInstances"),
      fhicl::Comment("Instance names of the sim::SimEnergyDeposit collections to merge"),
      std::vector<std::string>{"LArG4DetectorServicevolTPCActive"}};
    fhicl::Atom<bool> Prune{
      fhicl::Name("Prune"),
      fhicl::Comment("Keep only particles that are ancestors of a merged energy deposit"),
      true};
    fhicl::Sequence<std::string> PruneInstances{
      fhicl::Name("PruneInstances"),
      fhicl::Comment("Energy deposit instances that decide which particles Prune keeps (empty: all)"),
      std::vector<std::string>{}};
    fhicl::Atom<bool> StorePrunedParticles{
      fhicl::Name("StorePrunedParticles"),
      fhicl::Comment("Write a small table of the pruned particles that made deposits of the "
                     "instances not in PruneInstances"),
      false};
    fhicl::Atom<bool> ReleaseInputs{
      fhicl::Name("ReleaseInputs"),
      fhicl::Comment("Drop each input product from memory once it is merged"),
      true};
  };
  using Parameters = art::EDProducer::Table<Config>;

  explicit SimChunkMerger(Parameters const& params);

  void produce(art::Event& e) override;

private:
  using Particles = std::vector<simb::MCParticle>;
  using Deposits = std::vector<sim::SimEnergyDeposit>;
  using TruthAssns = art::Assns<simb::MCTruth, simb::MCParticle, sim::GeneratedParticleInfo>;

  std::vector<std::string> const fInputLabels;
  int const fStep;
  std::vector<std::string> const fInstances;
  bool const fPrune;
  bool const fStorePruned;
  bool const fRelease;
  std::vector<bool> fKeepsParticles; // for each of fInstances: its deposits keep their particles

  int offsetId(int id, int offset) const;
  void checkId(int id, std::string const& label) const;
};

dune::SimChunkMerger::SimChunkMerger(Parameters const& params)
  : EDProducer{params}
  , fInputLabels{params().InputLabels()}
  , fStep{params().TrackIDOffsetStep()}
  , fInstances{params().EnergyDepositInstances()}
  , fPrune{params().Prune()}
  , fStorePruned{params().StorePrunedParticles()}
  , fRelease{params().ReleaseInputs()}
{
  if (fInputLabels.empty())
    throw art::Exception(art::errors::Configuration) << "SimChunkMerger: InputLabels is empty\n";
  if (fStep <= 0)
    throw art::Exception(art::errors::Configuration)
      << "SimChunkMerger: TrackIDOffsetStep must be positive\n";
  if (static_cast<long long>(fStep) * static_cast<long long>(fInputLabels.size()) >
      static_cast<long long>(std::numeric_limits<int>::max()))
    throw art::Exception(art::errors::Configuration)
      << "SimChunkMerger: " << fInputLabels.size() << " chunks of " << fStep
      << " track ids do not fit in an int\n";
  if (fPrune && fInstances.empty())
    throw art::Exception(art::errors::Configuration)
      << "SimChunkMerger: Prune needs at least one energy deposit instance\n";

  auto const pruneInstances = params().PruneInstances();
  if (fStorePruned && (!fPrune || pruneInstances.empty()))
    throw art::Exception(art::errors::Configuration)
      << "SimChunkMerger: StorePrunedParticles needs Prune and PruneInstances\n";
  for (auto const& instance : pruneInstances)
    if (std::find(fInstances.begin(), fInstances.end(), instance) == fInstances.end())
      throw art::Exception(art::errors::Configuration)
        << "SimChunkMerger: " << instance
        << " in PruneInstances is not one of EnergyDepositInstances\n";
  for (auto const& instance : fInstances)
    fKeepsParticles.push_back(
      pruneInstances.empty() ||
      std::find(pruneInstances.begin(), pruneInstances.end(), instance) != pruneInstances.end());

  for (auto const& label : fInputLabels) {
    consumes<Particles>(label);
    consumes<TruthAssns>(label);
    mayConsume<sim::ParticleAncestryMap>(label);
    for (auto const& instance : fInstances)
      consumes<Deposits>(art::InputTag{label, instance});
  }

  produces<Particles>();
  produces<TruthAssns>();
  produces<sim::ParticleAncestryMap>();
  for (auto const& instance : fInstances)
    produces<Deposits>(instance);
  if (fStorePruned)
    PrunedParticleColumns{}.forEach([this](char const* name, [[maybe_unused]] auto& column) {
      produces<std::decay_t<decltype(column)>>(name);
    });
}

int dune::SimChunkMerger::offsetId(int id, int offset) const
{
  if (id == 0 || id == sim::NoParticleId) return id;
  return id > 0 ? id + offset : id - offset;
}

void dune::SimChunkMerger::checkId(int id, std::string const& label) const
{
  if (id == sim::NoParticleId) return;
  if (std::abs(id) >= fStep)
    throw art::Exception(art::errors::LogicError)
      << "SimChunkMerger: track id " << id << " in " << label
      << " does not fit in TrackIDOffsetStep " << fStep << "\n";
}

void dune::SimChunkMerger::produce(art::Event& e)
{
  auto particles = std::make_unique<Particles>();
  auto assns = std::make_unique<TruthAssns>();
  std::map<int, std::set<int>> ancestry;
  PrunedParticleColumns table;
  std::map<art::Ptr<simb::MCTruth>, int> truthRow; // row of table.truthTag
  std::vector<std::unique_ptr<Deposits>> deposits;
  for (std::size_t j = 0; j < fInstances.size(); ++j)
    deposits.push_back(std::make_unique<Deposits>());

  art::PtrMaker<simb::MCParticle> const makeParticlePtr{e};
  constexpr std::size_t dropped = std::numeric_limits<std::size_t>::max();

  for (std::size_t i = 0; i < fInputLabels.size(); ++i) {
    auto const& label = fInputLabels[i];
    int const offset = static_cast<int>(i) * fStep;

    // Energy deposits first: they say which particles to keep.
    std::unordered_set<int> seeds;
    std::unordered_set<int> tableSeeds; // from deposits that do not keep their particles
    std::size_t nDeposits = 0;
    for (std::size_t j = 0; j < fInstances.size(); ++j) {
      art::InputTag const tag{label, fInstances[j]};
      auto handle = e.getHandle<Deposits>(tag);
      if (!handle)
        throw art::Exception(art::errors::ProductNotFound)
          << "SimChunkMerger: no energy deposits " << tag << "\n";
      auto& out = *deposits[j];
      out.reserve(out.size() + handle->size());
      for (auto const& d : *handle) {
        checkId(d.TrackID(), label);
        checkId(d.OrigTrackID(), label);
        out.emplace_back(d.NumPhotons(),
                         d.NumElectrons(),
                         d.ScintYieldRatio(),
                         d.Energy(),
                         d.Start(),
                         d.End(),
                         d.T0(),
                         d.T1(),
                         offsetId(d.TrackID(), offset),
                         d.PdgCode(),
                         offsetId(d.OrigTrackID(), offset));
        if (fPrune && d.TrackID() != 0 && d.TrackID() != sim::NoParticleId) {
          if (fKeepsParticles[j])
            seeds.insert(std::abs(d.TrackID()));
          else if (fStorePruned)
            tableSeeds.insert(std::abs(d.TrackID()));
        }
      }
      nDeposits += handle->size();
      if (fRelease) handle.removeProduct();
    }

    auto particleHandle = e.getHandle<Particles>(label);
    if (!particleHandle)
      throw art::Exception(art::errors::ProductNotFound)
        << "SimChunkMerger: no MCParticles from " << label << "\n";
    auto const& input = *particleHandle;

    // Which particles to keep: with pruning, the deposit makers and their ancestors.
    std::vector<char> keep(input.size(), fPrune ? 0 : 1);
    // For the table: the makers of the other deposits and their ancestors, if not kept.
    std::vector<char> tabled(input.size(), 0);
    std::unordered_map<int, std::size_t> indexOfId;
    std::size_t nSeedsMissing = 0;
    if (fPrune) {
      indexOfId.reserve(input.size());
      for (std::size_t k = 0; k < input.size(); ++k)
        indexOfId.emplace(input[k].TrackId(), k);
      auto const markWithAncestors = [&](std::unordered_set<int> const& makers,
                                         std::vector<char>& mark) {
        for (int const maker : makers) {
          int id = maker;
          bool first = true;
          while (id > 0) {
            auto const found = indexOfId.find(id);
            if (found == indexOfId.end()) {
              if (first) ++nSeedsMissing;
              break;
            }
            if (keep[found->second] || mark[found->second]) break;
            mark[found->second] = 1;
            id = input[found->second].Mother();
            first = false;
          }
        }
      };
      markWithAncestors(seeds, keep);
      markWithAncestors(tableSeeds, tabled); // needs the complete keep
    }

    std::vector<std::size_t> newIndex(input.size(), dropped);
    std::size_t nKept = 0;
    for (char const k : keep)
      if (k) ++nKept;
    particles->reserve(particles->size() + nKept);
    for (std::size_t k = 0; k < input.size(); ++k) {
      if (!keep[k]) continue;
      auto const& p = input[k];
      checkId(p.TrackId(), label);
      particles->emplace_back(p, offset);
      auto& merged = particles->back();
      // The offset constructor moves every mother id, so a primary's 0 becomes the
      // offset, and it does not copy the polarization.
      if (p.Mother() <= 0) merged.SetMother(p.Mother());
      merged.SetPolarization(p.Polarization());
      newIndex[k] = particles->size() - 1;
    }

    // Chunks come in the order of their offsets, so sorting each one sorts the table.
    std::vector<std::size_t> tableInputs;
    for (std::size_t k = 0; k < input.size(); ++k)
      if (tabled[k]) tableInputs.push_back(k);
    std::sort(tableInputs.begin(), tableInputs.end(), [&input](std::size_t a, std::size_t b) {
      return input[a].TrackId() < input[b].TrackId();
    });

    std::size_t nNoTruth = 0;
    {
      art::FindOneP<simb::MCTruth, sim::GeneratedParticleInfo> const truthOf(
        particleHandle, e, label);
      for (std::size_t k = 0; k < input.size(); ++k) {
        if (newIndex[k] == dropped) continue;
        auto const& truth = truthOf.at(k);
        auto const info = truthOf.data(k);
        if (truth.isNull() || !info.isValid()) {
          ++nNoTruth;
          continue;
        }
        assns->addSingle(truth, makeParticlePtr(newIndex[k]), info.ref());
      }
      for (std::size_t const k : tableInputs) {
        auto const& p = input[k];
        checkId(p.TrackId(), label);
        if (p.NumberTrajectoryPoints() == 0)
          throw art::Exception(art::errors::LogicError)
            << "SimChunkMerger: particle " << p.TrackId() << " of " << label
            << " has no start point\n";
        table.trackID.push_back(offsetId(p.TrackId(), offset));
        table.pdg.push_back(p.PdgCode());
        table.mother.push_back(p.Mother() > 0 ? offsetId(p.Mother(), offset) : 0);
        table.x.push_back(static_cast<float>(p.Vx()));
        table.y.push_back(static_cast<float>(p.Vy()));
        table.z.push_back(static_cast<float>(p.Vz()));
        table.t.push_back(p.T());
        table.kineticEnergy.push_back(static_cast<float>(p.E() - p.Mass()));
        int row = -1;
        int truthParticle = -1;
        auto const& truth = truthOf.at(k);
        if (truth.isNull()) {
          ++nNoTruth;
        }
        else {
          auto const [it, isNew] =
            truthRow.try_emplace(truth, static_cast<int>(table.truthTag.size()));
          if (isNew) {
            table.truthTag.push_back(tagOfPtr(e, truth));
            table.truthKey.push_back(static_cast<int>(truth.key()));
          }
          row = it->second;
          auto const info = truthOf.data(k);
          if (info.isValid() && info.ref().hasGeneratedParticleIndex())
            truthParticle = static_cast<int>(info.ref().generatedParticleIndex());
        }
        table.truth.push_back(row);
        table.truthParticle.push_back(truthParticle);
      }
    }

    std::size_t nAncestors = 0;
    auto ancestryHandle = e.getHandle<sim::ParticleAncestryMap>(label);
    if (ancestryHandle) {
      for (auto const& [ancestor, descendants] : ancestryHandle->GetMap()) {
        if (fPrune) {
          auto const found = indexOfId.find(std::abs(ancestor));
          if (found == indexOfId.end() || !keep[found->second]) continue;
        }
        auto& out = ancestry[offsetId(ancestor, offset)];
        for (int const descendant : descendants)
          out.insert(offsetId(descendant, offset));
        ++nAncestors;
      }
      if (fRelease) ancestryHandle.removeProduct();
    }

    if (fRelease) {
      auto assnsHandle = e.getHandle<TruthAssns>(label);
      if (assnsHandle) assnsHandle.removeProduct();
      particleHandle.removeProduct();
    }

    mf::LogInfo("SimChunkMerger")
      << label << ": offset " << offset << ", kept " << nKept << " of " << newIndex.size()
      << " particles, " << tableInputs.size() << " more in the table, " << nDeposits
      << " deposits, " << nAncestors << " ancestry entries, "
      << nSeedsMissing << " deposit ids without a particle, " << nNoTruth
      << " kept or table particles without an MCTruth";
  }

  mf::LogInfo("SimChunkMerger") << "merged " << fInputLabels.size() << " chunks into "
                                << particles->size() << " particles and " << assns->size()
                                << " association rows";

  e.put(std::move(particles));
  e.put(std::move(assns));
  e.put(std::make_unique<sim::ParticleAncestryMap>(ancestry));
  for (std::size_t j = 0; j < fInstances.size(); ++j)
    e.put(std::move(deposits[j]), fInstances[j]);
  if (fStorePruned)
    table.forEach([&e](char const* name, auto& column) {
      e.put(std::make_unique<std::decay_t<decltype(column)>>(std::move(column)), name);
    });
}

DEFINE_ART_MODULE(dune::SimChunkMerger)
