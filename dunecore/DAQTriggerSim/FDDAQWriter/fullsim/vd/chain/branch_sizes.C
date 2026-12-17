// Print uncompressed and compressed size of each branch of the Events tree, summed by
// product type, for one art-ROOT file.
#include "TFile.h"
#include "TTree.h"
#include "TBranch.h"
#include <map>
#include <string>
#include <iostream>
void branch_sizes(const char* fname)
{
  TFile* f = TFile::Open(fname);
  TTree* t = (TTree*)f->Get("Events");
  std::map<std::string, std::pair<double, double>> bytype;
  std::map<std::string, int> count;
  double tot = 0, zip = 0;
  for (auto* o : *t->GetListOfBranches()) {
    TBranch* b = (TBranch*)o;
    std::string n = b->GetName();
    std::string ty = n.substr(0, n.find('_'));
    double tb = b->GetTotBytes("*"), zb = b->GetZipBytes("*");
    bytype[ty].first += tb;
    bytype[ty].second += zb;
    count[ty]++;
    tot += tb;
    zip += zb;
  }
  std::cout << "SIZES " << fname << " entries " << t->GetEntries() << " file " << f->GetSize() / 1e6 << " MB\n";
  for (auto& kv : bytype)
    std::cout << "SIZES   " << kv.first << " branches " << count[kv.first] << " raw_MB " << kv.second.first / 1e6
              << " zip_MB " << kv.second.second / 1e6 << "\n";
  std::cout << "SIZES   total raw_MB " << tot / 1e6 << " zip_MB " << zip / 1e6 << "\n";
}
