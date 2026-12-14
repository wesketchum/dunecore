/* Print, for the first few TPCs, the x of each wire plane and the z range of the collection wires. */
#include "TGeoManager.h"
#include "TGeoBBox.h"
#include "TGeoNode.h"
#include "TGeoVolume.h"
#include "TString.h"
#include <cstdio>

void geowires(const char* gdml)
{
  TGeoManager::Import(gdml);
  TGeoIterator next(gGeoManager->GetTopVolume());
  TGeoNode* node = nullptr;
  int nplanes = 0, nactive = 0;
  while ((node = next())) {
    TString name = node->GetVolume()->GetName();
    if (name.Contains("OpDet") || name.Contains("Arapuca")) { next.Skip(); continue; }
    if (name.BeginsWith("volTPCActive") && nactive < 8) {
      const TGeoMatrix* m = next.GetCurrentMatrix();
      TGeoBBox* box = (TGeoBBox*)node->GetVolume()->GetShape();
      double loc[3] = {0, 0, 0}, glob[3];
      m->LocalToMaster(loc, glob);
      printf("ACTIVE %-22s centre x %9.3f y %9.3f z %9.3f  half x %7.3f y %7.3f z %7.3f\n", name.Data(), glob[0], glob[1], glob[2],
             box->GetDX(), box->GetDY(), box->GetDZ());
      ++nactive;
    }
    if (name.BeginsWith("volTPCPlane") && nplanes < 24) {
      const TGeoMatrix* m = next.GetCurrentMatrix();
      TGeoBBox* box = (TGeoBBox*)node->GetVolume()->GetShape();
      double loc[3] = {0, 0, 0}, glob[3];
      m->LocalToMaster(loc, glob);
      int nd = node->GetNdaughters();
      double zmin = 1e9, zmax = -1e9, z0 = 0, z1 = 0;
      for (int i = 0; i < nd; ++i) {
        TGeoNode* d = node->GetDaughter(i);
        double dl[3] = {0, 0, 0}, pl[3], dg[3];
        d->LocalToMaster(dl, pl);
        m->LocalToMaster(pl, dg);
        if (dg[2] < zmin) zmin = dg[2];
        if (dg[2] > zmax) zmax = dg[2];
        if (i == 0) z0 = dg[2];
        if (i == 1) z1 = dg[2];
      }
      printf("PLANE  %-22s centre x %9.3f y %9.3f z %9.3f  half x %6.3f  wires %4d  wire-centre z %9.3f .. %9.3f  first two %9.3f %9.3f\n",
             name.Data(), glob[0], glob[1], glob[2], box->GetDX(), nd, zmin, zmax, z0, z1);
      ++nplanes;
      next.Skip();
    }
  }
}
