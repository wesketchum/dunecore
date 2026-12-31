////////////////////////////////////////////////////////////////////////
// File:        PrunedParticles.h
//
// The table SimChunkMerger writes with StorePrunedParticles: true, for
// particles that made energy deposits but are not in the simb::MCParticle
// list, and dune::TrackTruth, which looks a track id up in both.
//
// The table is a set of parallel std::vectors, one art product per column
// with the instance names of PrunedParticleColumns::forEach. They are
// plain vectors, so a file with the table can be read by any release.
// Rows are sorted by track id (always positive). Units: cm, ns, GeV.
////////////////////////////////////////////////////////////////////////
#ifndef DUNECORE_DAQTRIGGERSIM_FDSIMMERGE_PRUNEDPARTICLES_H
#define DUNECORE_DAQTRIGGERSIM_FDSIMMERGE_PRUNEDPARTICLES_H

#include "art/Framework/Principal/Event.h"
#include "art/Framework/Principal/Handle.h"
#include "canvas/Persistency/Common/FindOneP.h"
#include "canvas/Persistency/Common/Ptr.h"
#include "canvas/Persistency/Provenance/BranchDescription.h"
#include "canvas/Utilities/InputTag.h"

#include "lardataobj/Simulation/GeneratedParticleInfo.h"
#include "lardataobj/Simulation/sim.h"
#include "nusimdata/SimulationBase/MCParticle.h"
#include "nusimdata/SimulationBase/MCTruth.h"

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace dune {

  struct PrunedParticleColumns {
    std::vector<int> trackID;
    std::vector<int> pdg;
    std::vector<int> mother;          // 0: primary; else a track id (table or particle list)
    std::vector<float> x, y, z;       // start point
    std::vector<double> t;            // start time; a float would round it to 0.25 ns
    std::vector<float> kineticEnergy; // at the start point
    std::vector<int> truth;           // row of truthTag and truthKey, -1: none
    std::vector<int> truthParticle;   // index in the MCTruth, -1: none (secondaries)
    // One row per simb::MCTruth that is referred to:
    std::vector<std::string> truthTag; // art::InputTag::encode() of its product
    std::vector<int> truthKey;         // its position in that product

    /// Calls f(instance name, column) for every column.
    template <typename F>
    void forEach(F&& f)
    {
      f("PrunedTrackID", trackID);
      f("PrunedPdg", pdg);
      f("PrunedMother", mother);
      f("PrunedX", x);
      f("PrunedY", y);
      f("PrunedZ", z);
      f("PrunedT", t);
      f("PrunedKineticEnergy", kineticEnergy);
      f("PrunedTruth", truth);
      f("PrunedTruthParticle", truthParticle);
      f("PrunedTruthTag", truthTag);
      f("PrunedTruthKey", truthKey);
    }

    /// Row of a track id of either sign, or -1.
    int find(int id) const
    {
      if (id == 0 || id == sim::NoParticleId) return -1;
      auto const it = std::lower_bound(trackID.begin(), trackID.end(), std::abs(id));
      if (it == trackID.end() || *it != std::abs(id)) return -1;
      return static_cast<int>(it - trackID.begin());
    }
  };

  /// Reads the table; false if the event does not have all of it.
  inline bool readPrunedParticles(art::Event const& e,
                                  art::InputTag const& label,
                                  PrunedParticleColumns& table)
  {
    bool found = true;
    table.forEach([&](char const* name, auto& column) {
      auto const handle = e.getHandle<std::decay_t<decltype(column)>>(
        art::InputTag{label.label(), name, label.process()});
      if (handle)
        column = *handle;
      else
        found = false;
    });
    return found;
  }

  /// Input tag of the product a Ptr points into, without reading that product.
  template <typename T>
  std::string tagOfPtr(art::Event const& e, art::Ptr<T> const& ptr)
  {
    auto const description = e.getProductDescription(ptr.id());
    return description ? description->inputTag().encode() : std::string{};
  }

  /// From the track id of a deposit or a photon record to its particle and generator.
  /// Make one per event.
  class TrackTruth {
  public:
    struct Entry {
      int trackID;
      int pdg;
      int mother;
      double x, y, z, t;
      double kineticEnergy;
      std::string generator; // module label of the generator, empty if not known
      int truthParticle;     // index in the MCTruth, -1 for a secondary
      bool stored;           // true: in the MCParticle list; false: from the table
    };

    explicit TrackTruth(art::Event const& e, art::InputTag const& label = "largeant")
    {
      fHasTable = readPrunedParticles(e, label, fTable);
      auto const handle = e.getValidHandle<std::vector<simb::MCParticle>>(label);
      fParticles = handle.product();
      art::FindOneP<simb::MCTruth, sim::GeneratedParticleInfo> const truthOf(handle, e, label);
      std::unordered_map<unsigned int, std::string> labelOf;
      fIndex.reserve(fParticles->size());
      fOrigin.resize(fParticles->size());
      for (std::size_t k = 0; k < fParticles->size(); ++k) {
        fIndex.emplace((*fParticles)[k].TrackId(), k);
        auto const& truth = truthOf.at(k);
        if (truth.isNull()) continue;
        auto const [it, isNew] = labelOf.try_emplace(truth.id().value());
        if (isNew) it->second = art::InputTag{tagOfPtr(e, truth)}.label();
        fOrigin[k].generator = it->second;
        auto const info = truthOf.data(k);
        if (info.isValid() && info.ref().hasGeneratedParticleIndex())
          fOrigin[k].truthParticle = static_cast<int>(info.ref().generatedParticleIndex());
      }
    }

    bool hasTable() const { return fHasTable; }

    /// Takes an id of either sign (minus: a daughter that Geant4 did not store, |id| is its
    /// stored ancestor). Nothing for 0 (dark noise in sim::OpDetDivRec) and unknown ids.
    std::optional<Entry> find(int id) const
    {
      if (id == 0 || id == sim::NoParticleId) return std::nullopt;
      auto const it = fIndex.find(std::abs(id));
      if (it != fIndex.end()) {
        auto const& p = (*fParticles)[it->second];
        auto const& origin = fOrigin[it->second];
        return Entry{p.TrackId(),
                     p.PdgCode(),
                     p.Mother(),
                     p.Vx(),
                     p.Vy(),
                     p.Vz(),
                     p.T(),
                     p.E() - p.Mass(),
                     origin.generator,
                     origin.truthParticle,
                     true};
      }
      int const row = fTable.find(id);
      if (row < 0) return std::nullopt;
      int const truth = fTable.truth[row];
      return Entry{fTable.trackID[row],
                   fTable.pdg[row],
                   fTable.mother[row],
                   fTable.x[row],
                   fTable.y[row],
                   fTable.z[row],
                   fTable.t[row],
                   fTable.kineticEnergy[row],
                   truth < 0 ? std::string{} : art::InputTag{fTable.truthTag[truth]}.label(),
                   fTable.truthParticle[row],
                   false};
    }

  private:
    struct Origin {
      std::string generator;
      int truthParticle = -1;
    };
    std::vector<simb::MCParticle> const* fParticles = nullptr;
    std::unordered_map<int, std::size_t> fIndex;
    std::vector<Origin> fOrigin;
    PrunedParticleColumns fTable;
    bool fHasTable = false;
  };

} // namespace dune

#endif
