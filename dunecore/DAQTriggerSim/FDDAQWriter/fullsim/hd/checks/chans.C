#include <cstdio>
#include <set>
#include <string>
#include <vector>
#include "TBranch.h"
#include "TFile.h"
#include "TTree.h"
#include "canvas/Persistency/Common/Wrapper.h"
#include "lardataobj/RawData/RawDigit.h"

void chans(const char* fname)
{
  TFile f(fname);
  TTree* t = (TTree*)f.Get("Events");
  std::string bname;
  TIter it(t->GetListOfBranches());
  while (TBranch* b = (TBranch*)it()) {
    std::string n = b->GetName();
    if (n.find("raw::RawDigits_") == 0) bname = n;
  }
  art::Wrapper<std::vector<raw::RawDigit>>* w = nullptr;
  t->SetBranchAddress(bname.c_str(), &w);
  for (Long64_t e = 0; e < t->GetEntries(); ++e) {
    t->GetEntry(e);
    const auto& d = *w->product();
    unsigned lo = 4000000000u, hi = 0;
    std::set<unsigned> apas;
    double pedsum = 0;
    size_t ns = 0;
    for (const auto& r : d) {
      if (r.Channel() < lo) lo = r.Channel();
      if (r.Channel() > hi) hi = r.Channel();
      apas.insert(r.Channel() / 2560);
      pedsum += r.GetPedestal();
      ns = r.Samples();
    }
    printf("CHANS %s entry %lld branch %s: digits %zu samples %zu channels %u-%u apas %zu (first %u last %u) mean ped %.1f\n",
           fname, e, bname.c_str(), d.size(), ns, lo, hi, apas.size(), *apas.begin(), *apas.rbegin(), pedsum / d.size());
  }
}
