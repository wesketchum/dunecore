/* Print the world-coordinate extents of the volumes that fix where the
   radiological source planes and the radon x profile go. */
#include "TGeoManager.h"
#include "TGeoBBox.h"
#include "TGeoNode.h"
#include "TGeoVolume.h"
#include "TGeoMaterial.h"
#include "TString.h"
#include <cstdio>
#include <map>
#include <string>

void geoplanes(const char* gdml)
{
  TGeoManager::Import(gdml);
  struct Ext { double lo[3]; double hi[3]; int n; std::string mat; };
  std::map<std::string, Ext> seen;
  TGeoIterator next(gGeoManager->GetTopVolume());
  TGeoNode* node = nullptr;
  while ((node = next())) {
    TString name = node->GetVolume()->GetName();
    if (name.Contains("Wire") || name.Contains("OpDet")) { next.Skip(); continue; }
    bool wanted = name == "volCryostat" || name == "volCathode" || name == "volGaseousArgon" ||
                  name == "volSteelShell" || name == "volFoamPadding" || name == "volFieldCage" ||
                  name.BeginsWith("volTPCActive") || name.BeginsWith("volAPAFrameYSide") ||
                  name.BeginsWith("volG10Board");
    if (!wanted) continue;
    const TGeoMatrix* m = next.GetCurrentMatrix();
    TGeoBBox* box = (TGeoBBox*)node->GetVolume()->GetShape();
    double h[3] = {box->GetDX(), box->GetDY(), box->GetDZ()};
    const double* o = box->GetOrigin();
    double lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9};
    for (int c = 0; c < 8; ++c) {
      double loc[3], glob[3];
      for (int i = 0; i < 3; ++i) loc[i] = o[i] + (((c >> i) & 1) ? h[i] : -h[i]);
      m->LocalToMaster(loc, glob);
      for (int i = 0; i < 3; ++i) { if (glob[i] < lo[i]) lo[i] = glob[i]; if (glob[i] > hi[i]) hi[i] = glob[i]; }
    }
    /* One entry per volume name and x position, merged over y and z. */
    std::string key = std::string(name.Data());
    if (name != "volCryostat" && name != "volGaseousArgon" && name != "volSteelShell" && name != "volFoamPadding" && name != "volFieldCage")
      key = std::string(name.BeginsWith("volTPCActive") ? "volTPCActive" : name.Data()) + Form(" x=%+08.1f..%+08.1f", lo[0], hi[0]);
    auto it = seen.find(key);
    if (it == seen.end()) {
      Ext e; e.n = 1; e.mat = node->GetVolume()->GetMaterial()->GetName();
      for (int i = 0; i < 3; ++i) { e.lo[i] = lo[i]; e.hi[i] = hi[i]; }
      seen[key] = e;
    } else {
      it->second.n++;
      for (int i = 0; i < 3; ++i) { if (lo[i] < it->second.lo[i]) it->second.lo[i] = lo[i]; if (hi[i] > it->second.hi[i]) it->second.hi[i] = hi[i]; }
    }
  }
  for (auto const& [key, e] : seen)
    printf("GEO %-46s n=%5d mat=%-28s x %9.2f %9.2f  y %9.2f %9.2f  z %9.2f %9.2f\n", key.c_str(), e.n, e.mat.c_str(),
           e.lo[0], e.hi[0], e.lo[1], e.hi[1], e.lo[2], e.hi[2]);
}
