/* Write the pedestal-subtracted raw digits of one APA of the first event to a
   binary file: 2560 channels in channel order, each nticks int16 samples. */
#include <cstdio>
#include <string>
#include <vector>
#include "TBranch.h"
#include "TFile.h"
#include "TTree.h"
#include "canvas/Persistency/Common/Wrapper.h"
#include "lardataobj/RawData/RawDigit.h"

void dumpapa(const char* fname, unsigned apa, const char* outname)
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
  const unsigned nchan = 2560;
  size_t nticks = 0;
  std::vector<std::vector<short>> rows(nchan);
  for (const auto& r : *w->product()) {
    if (r.Channel() / nchan != apa) continue;
    int ped = (int)(r.GetPedestal() + 0.5);
    std::vector<short>& row = rows[r.Channel() % nchan];
    for (short a : r.ADCs()) row.push_back((short)(a - ped));
    nticks = row.size();
  }
  FILE* out = fopen(outname, "wb");
  size_t nfilled = 0;
  for (auto& row : rows) {
    if (row.size() == nticks && nticks > 0) ++nfilled;
    row.resize(nticks, 0);
    fwrite(row.data(), sizeof(short), nticks, out);
  }
  fclose(out);
  printf("DUMP %s APA %u: %zu channels, %zu ticks -> %s\n", fname, apa, nfilled, nticks, outname);
}
