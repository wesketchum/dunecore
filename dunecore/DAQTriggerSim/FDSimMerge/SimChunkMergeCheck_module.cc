////////////////////////////////////////////////////////////////////////
// Class:       SimChunkMergeCheck
// Plugin Type: analyzer
// File:        SimChunkMergeCheck_module.cc
//
// Consistency check of one Geant4 particle list with its MCTruth
// associations and energy deposits, written for the output of
// SimChunkMerger but usable on plain largeant output as a reference.
//
// It prints one line per quantity, each starting with "SIMCHUNKCHECK",
// and counts as errors: repeated or non-positive track ids, a mother
// that is not in the list, a particle without an MCTruth, a primary
// whose MCTruth particle does not match it (PDG code, start position,
// energy), a secondary whose MCTruth differs from its mother's, and an
// energy deposit whose particle is not in the list. With FailOnError
// the job throws at the first event that has any.
////////////////////////////////////////////////////////////////////////

#include "art/Framework/Core/EDAnalyzer.h"
#include "art/Framework/Core/ModuleMacros.h"
#include "art/Framework/Principal/Event.h"
#include "art/Framework/Principal/Handle.h"
#include "canvas/Persistency/Common/FindOneP.h"
#include "canvas/Utilities/Exception.h"
#include "canvas/Utilities/InputTag.h"
#include "fhiclcpp/types/Atom.h"
#include "fhiclcpp/types/Sequence.h"

#include "lardataobj/Simulation/GeneratedParticleInfo.h"
#include "lardataobj/Simulation/ParticleAncestryMap.h"
#include "lardataobj/Simulation/SimEnergyDeposit.h"
#include "lardataobj/Simulation/sim.h"
#include "nusimdata/SimulationBase/MCParticle.h"
#include "nusimdata/SimulationBase/MCTruth.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace dune {
  class SimChunkMergeCheck;
}

class dune::SimChunkMergeCheck : public art::EDAnalyzer {
public:
  struct Config {
    fhicl::Atom<art::InputTag> ParticleLabel{
      fhicl::Name("ParticleLabel"),
      fhicl::Comment("Producer of the MCParticles, their MCTruth associations and ancestry map")};
    fhicl::Sequence<art::InputTag> DepositLabels{
      fhicl::Name("DepositLabels"),
      fhicl::Comment("sim::SimEnergyDeposit collections whose track ids must be in the list")};
    fhicl::Atom<bool> FailOnError{fhicl::Name("FailOnError"), true};
  };
  using Parameters = art::EDAnalyzer::Table<Config>;

  explicit SimChunkMergeCheck(Parameters const& params);

  void analyze(art::Event const& e) override;

private:
  art::InputTag const fParticleLabel;
  std::vector<art::InputTag> const fDepositLabels;
  bool const fFailOnError;
};

dune::SimChunkMergeCheck::SimChunkMergeCheck(Parameters const& params)
  : EDAnalyzer{params}
  , fParticleLabel{params().ParticleLabel()}
  , fDepositLabels{params().DepositLabels()}
  , fFailOnError{params().FailOnError()}
{}

void dune::SimChunkMergeCheck::analyze(art::Event const& e)
{
  std::string const tag = "SIMCHUNKCHECK " + fParticleLabel.label() + " ";
  std::size_t nErrors = 0;

  auto const particleHandle = e.getValidHandle<std::vector<simb::MCParticle>>(fParticleLabel);
  auto const& particles = *particleHandle;

  std::unordered_map<int, std::size_t> indexOfId;
  indexOfId.reserve(particles.size());
  std::size_t nRepeated = 0, nNonPositive = 0, nPrimaries = 0;
  for (std::size_t k = 0; k < particles.size(); ++k) {
    int const id = particles[k].TrackId();
    if (id <= 0) ++nNonPositive;
    if (!indexOfId.emplace(id, k).second) ++nRepeated;
    if (particles[k].Mother() == 0) ++nPrimaries;
  }
  std::size_t nMotherMissing = 0, nDaughters = 0, nDaughtersMissing = 0;
  for (auto const& p : particles) {
    if (p.Mother() != 0 && indexOfId.count(p.Mother()) == 0) ++nMotherMissing;
    for (int d = 0; d < p.NumberDaughters(); ++d) {
      ++nDaughters;
      if (indexOfId.count(p.Daughter(d)) == 0) ++nDaughtersMissing;
    }
  }
  nErrors += nRepeated + nNonPositive + nMotherMissing;
  std::cout << tag << "particles " << particles.size() << " primaries " << nPrimaries
            << " repeated_ids " << nRepeated << " non_positive_ids " << nNonPositive
            << " mothers_not_in_list " << nMotherMissing << " daughter_ids " << nDaughters
            << " daughter_ids_not_in_list " << nDaughtersMissing << "\n";

  // MCTruth associations: a primary must match the generator particle it came from,
  // and every other particle must have the MCTruth of its mother.
  art::FindOneP<simb::MCTruth, sim::GeneratedParticleInfo> const truthOf(
    particleHandle, e, fParticleLabel);
  std::size_t nNoTruth = 0, nPrimaryNoIndex = 0, nPrimaryMismatch = 0, nSecondaryMismatch = 0;
  std::size_t nPdgMismatch = 0, nPositionMismatch = 0, nMomentumMismatch = 0, nEnergyMismatch = 0;
  int nExamples = 0;
  std::set<art::Ptr<simb::MCTruth>> truths;
  for (std::size_t k = 0; k < particles.size(); ++k) {
    auto const& p = particles[k];
    auto const& truth = truthOf.at(k);
    if (truth.isNull()) {
      ++nNoTruth;
      continue;
    }
    truths.insert(truth);
    if (p.Mother() == 0) {
      auto const info = truthOf.data(k);
      if (!info.isValid() || !info.ref().hasGeneratedParticleIndex()) {
        ++nPrimaryNoIndex;
        continue;
      }
      auto const index = static_cast<int>(info.ref().generatedParticleIndex());
      if (index >= truth->NParticles()) {
        ++nPrimaryMismatch;
        continue;
      }
      auto const& g = truth->GetParticle(index);
      bool const samePdg = g.PdgCode() == p.PdgCode();
      bool const samePosition = std::abs(g.Vx() - p.Vx()) < 1e-3 &&
                                std::abs(g.Vy() - p.Vy()) < 1e-3 &&
                                std::abs(g.Vz() - p.Vz()) < 1e-3;
      bool const sameMomentum = std::abs(g.P() - p.P()) < 1e-6 * (1. + std::abs(g.P()));
      bool const sameEnergy = std::abs(g.E() - p.E()) < 1e-6 * (1. + std::abs(g.E()));
      if (!samePdg) ++nPdgMismatch;
      if (!samePosition) ++nPositionMismatch;
      if (!sameMomentum) ++nMomentumMismatch;
      if (!sameEnergy) ++nEnergyMismatch;
      if (!(samePdg && samePosition && sameMomentum)) ++nPrimaryMismatch;
      if (!(samePdg && samePosition && sameMomentum && sameEnergy) && nExamples < 8) {
        ++nExamples;
        std::cout << tag << "example id " << p.TrackId() << " pdg " << p.PdgCode() << "/"
                  << g.PdgCode() << " x " << p.Vx() << "/" << g.Vx() << " y " << p.Vy() << "/"
                  << g.Vy() << " z " << p.Vz() << "/" << g.Vz() << " P " << p.P() << "/" << g.P()
                  << " E " << p.E() << "/" << g.E() << " mass " << p.Mass() << "/" << g.Mass()
                  << " status " << g.StatusCode() << " index " << index << " of "
                  << truth->NParticles() << "\n";
      }
    }
    else {
      auto const mother = indexOfId.find(p.Mother());
      if (mother != indexOfId.end() && truthOf.at(mother->second) != truth) ++nSecondaryMismatch;
    }
  }
  nErrors += nNoTruth + nPrimaryNoIndex + nPrimaryMismatch + nSecondaryMismatch;
  std::cout << tag << "particles_without_truth " << nNoTruth << " truth_products "
            << truths.size() << " primaries_without_generator_index " << nPrimaryNoIndex
            << " primaries_not_matching_generator " << nPrimaryMismatch << " (pdg "
            << nPdgMismatch << " position " << nPositionMismatch << " momentum "
            << nMomentumMismatch << ") energy_only_differs "
            << nEnergyMismatch << " secondaries_with_other_truth_than_mother "
            << nSecondaryMismatch << "\n";

  std::unordered_set<int> depositIds;
  for (auto const& label : fDepositLabels) {
    auto const& deposits = e.getProduct<std::vector<sim::SimEnergyDeposit>>(label);
    double energy = 0., electrons = 0.;
    std::size_t nNegative = 0, nMissing = 0;
    for (auto const& d : deposits) {
      energy += d.Energy();
      electrons += d.NumElectrons();
      if (d.TrackID() < 0) ++nNegative;
      if (d.TrackID() == sim::NoParticleId) continue;
      int const id = std::abs(d.TrackID());
      depositIds.insert(id);
      if (indexOfId.count(id) == 0) ++nMissing;
    }
    nErrors += nMissing;
    std::cout << tag << "deposits " << label.encode() << " " << deposits.size() << " energy_MeV "
              << energy << " electrons " << electrons << " negative_ids " << nNegative
              << " deposits_without_particle " << nMissing << "\n";
  }

  // How many particles lead to a deposit: the deposit makers and their ancestors.
  std::unordered_set<int> contributing;
  for (int const seed : depositIds) {
    int id = seed;
    while (id > 0 && contributing.insert(id).second) {
      auto const found = indexOfId.find(id);
      if (found == indexOfId.end()) {
        contributing.erase(id);
        break;
      }
      id = particles[found->second].Mother();
    }
  }
  std::cout << tag << "deposit_track_ids " << depositIds.size()
            << " particles_leading_to_a_deposit " << contributing.size() << "\n";

  art::InputTag const ancestryTag{fParticleLabel.label(), "", fParticleLabel.process()};
  auto const ancestryHandle = e.getHandle<sim::ParticleAncestryMap>(ancestryTag);
  if (ancestryHandle) {
    std::size_t nDescendants = 0, nAncestorMissing = 0;
    for (auto const& [ancestor, descendants] : ancestryHandle->GetMap()) {
      nDescendants += descendants.size();
      if (indexOfId.count(std::abs(ancestor)) == 0) ++nAncestorMissing;
    }
    std::cout << tag << "ancestry_entries " << ancestryHandle->GetMap().size() << " descendants "
              << nDescendants << " ancestors_not_in_list " << nAncestorMissing << "\n";
  }
  else {
    std::cout << tag << "no sim::ParticleAncestryMap\n";
  }

  std::cout << tag << "errors " << nErrors << std::endl;
  if (fFailOnError && nErrors > 0)
    throw art::Exception(art::errors::DataCorruption)
      << "SimChunkMergeCheck: " << nErrors << " inconsistencies in " << fParticleLabel << "\n";
}

DEFINE_ART_MODULE(dune::SimChunkMergeCheck)
