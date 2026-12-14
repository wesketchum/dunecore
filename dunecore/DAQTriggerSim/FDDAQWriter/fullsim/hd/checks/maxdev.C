#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#include "TBranch.h"
#include "TFile.h"
#include "TTree.h"
#include "canvas/Persistency/Common/Wrapper.h"
#include "lardataobj/RawData/RawDigit.h"

void maxdev(const char* fname, int threshold = 150)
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
  t->GetEntry(0);
  std::map<unsigned, int> maxdev;
  std::map<unsigned, int> nchan;
  for (const auto& r : *w->product()) {
    int ped = (int)(r.GetPedestal() + 0.5);
    int m = 0;
    for (short a : r.ADCs()) {
      int d = std::abs((int)a - ped);
      if (d > m) m = d;
    }
    unsigned apa = r.Channel() / 2560;
    if (m > maxdev[apa]) maxdev[apa] = m;
    if (m > threshold) ++nchan[apa];
  }
  for (const auto& [apa, m] : maxdev)
    if (m > threshold) printf("SIGNAL %s APA %u: max |ADC - pedestal| %d, channels above %d: %d\n", fname, apa, m, threshold, nchan[apa]);
}
