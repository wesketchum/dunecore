/* Write every raw digit of the first event, from all RawDigit collections, to a binary file:
   per channel a uint32 channel number, a uint32 sample count, then the samples as int16. */
#include <cstdio>
#include <string>
#include <vector>
#include "TBranch.h"
#include "TFile.h"
#include "TTree.h"
#include "canvas/Persistency/Common/Wrapper.h"
#include "lardataobj/RawData/RawDigit.h"

void alldigits(const char* fname, const char* outname)
{
  TFile f(fname);
  TTree* t = (TTree*)f.Get("Events");
  std::vector<std::string> names;
  TIter it(t->GetListOfBranches());
  while (TBranch* b = (TBranch*)it()) {
    std::string n = b->GetName();
    if (n.find("raw::RawDigits_") == 0) names.push_back(n);
  }
  FILE* out = fopen(outname, "wb");
  size_t nchan = 0;
  for (const auto& name : names) {
    art::Wrapper<std::vector<raw::RawDigit>>* w = nullptr;
    t->SetBranchAddress(name.c_str(), &w);
    t->GetEntry(0);
    for (const auto& r : *w->product()) {
      unsigned head[2] = {r.Channel(), (unsigned)r.ADCs().size()};
      fwrite(head, sizeof(unsigned), 2, out);
      fwrite(r.ADCs().data(), sizeof(short), r.ADCs().size(), out);
      ++nchan;
    }
    t->ResetBranchAddresses();
  }
  fclose(out);
  printf("ALLDIGITS %s: %zu collections, %zu channels -> %s\n", fname, names.size(), nchan, outname);
}
