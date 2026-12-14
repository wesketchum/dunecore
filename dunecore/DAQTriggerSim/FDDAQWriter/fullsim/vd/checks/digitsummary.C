/* For every raw::RawDigit collection of the first event: channel range, samples,
   pedestal, noise of a quiet channel and the largest excursion from pedestal. */
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "TBranch.h"
#include "TFile.h"
#include "TTree.h"
#include "canvas/Persistency/Common/Wrapper.h"
#include "lardataobj/RawData/RawDigit.h"

void digitsummary(const char* fname)
{
  TFile f(fname);
  TTree* t = (TTree*)f.Get("Events");
  std::vector<std::string> names;
  TIter it(t->GetListOfBranches());
  while (TBranch* b = (TBranch*)it()) {
    std::string n = b->GetName();
    if (n.find("raw::RawDigits_") == 0) names.push_back(n);
  }
  std::sort(names.begin(), names.end());
  for (const auto& name : names) {
    art::Wrapper<std::vector<raw::RawDigit>>* w = nullptr;
    t->SetBranchAddress(name.c_str(), &w);
    t->GetEntry(0);
    const auto& digits = *w->product();
    if (digits.empty()) { printf("DIGITS %s: empty\n", name.c_str()); continue; }
    unsigned lo = ~0u, hi = 0;
    int maxdev = 0;
    double rms_sum = 0;
    for (const auto& r : digits) {
      lo = std::min(lo, r.Channel());
      hi = std::max(hi, r.Channel());
      std::vector<short> v = r.ADCs();
      std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
      int med = v[v.size() / 2];
      double s2 = 0;
      for (short a : r.ADCs()) {
        int d = a - med;
        if (std::abs(d) > maxdev) maxdev = std::abs(d);
        s2 += d * d;
      }
      rms_sum += std::sqrt(s2 / r.ADCs().size());
    }
    printf("DIGITS %s: %zu channels %u..%u, %zu samples, pedestal %.0f (first channel), mean rms %.1f, largest excursion %d\n",
           name.c_str(), digits.size(), lo, hi, digits[0].ADCs().size(), digits[0].GetPedestal(), rms_sum / digits.size(), maxdev);
    t->ResetBranchAddresses();
  }
}
