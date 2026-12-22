// total uncompressed bytes of every trigger primitive branch (one per Wire-Cell step) of an art file
#include "TFile.h"
#include "TTree.h"
#include "TBranch.h"
#include "TObjArray.h"
#include <string>
#include <cstdio>
void tpcount(const char* f) {
  TFile* fi = TFile::Open(f);
  TTree* t = (TTree*)fi->Get("Events");
  TObjArray* b = t->GetListOfBranches();
  for (int i = 0; i < b->GetEntries(); i++) {
    TBranch* br = (TBranch*)b->At(i);
    std::string n = br->GetName();
    if (n.find("TriggerPrimitives") != std::string::npos)
      printf("TP %s %lld %lld\n", n.c_str(), (long long)br->GetTotBytes("*"), (long long)br->GetZipBytes("*"));
  }
}
