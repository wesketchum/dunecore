// Dump global bounding boxes of the main volumes of a GDML geometry, and optionally run the ROOT overlap check.
// usage: root -l -b -q 'geomdump.C("file.gdml","out.txt",overlap_checking)'
#include "TGeoManager.h"
#include "TGeoNode.h"
#include "TGeoVolume.h"
#include "TGeoMatrix.h"
#include "TGeoBBox.h"
#include "TGeoShape.h"
#include "TObjArray.h"
#include <cstdio>
#include <string>
static FILE* fout;
static bool want(const std::string& v) {
  static const char* w[] = {"volTPCActive","volTPC","volAnodePlate","volCathodeGrid","volOpDetSensitive","volOpDetSensitiveDouble",
                            "volArapuca","volArapucaDouble","volEnclosureTPC","volGaseousArgon","volCryostat","volWorld"};
  for (auto s : w) if (v == s) return true; return false; }
static void walk(TGeoNode* n, const TGeoHMatrix& m, const std::string& path) {
  TGeoVolume* v = n->GetVolume(); std::string vn = v->GetName();
  if (want(vn) && v->GetShape()->IsA()->InheritsFrom("TGeoBBox")) {
    TGeoBBox* b = (TGeoBBox*)v->GetShape(); double lo[3]={1e30,1e30,1e30}, hi[3]={-1e30,-1e30,-1e30};
    for (int i=0;i<8;i++){ double l[3]={b->GetOrigin()[0]+((i&1)?1:-1)*b->GetDX(), b->GetOrigin()[1]+((i&2)?1:-1)*b->GetDY(), b->GetOrigin()[2]+((i&4)?1:-1)*b->GetDZ()}, g[3];
      m.LocalToMaster(l,g); for(int k=0;k<3;k++){ if(g[k]<lo[k])lo[k]=g[k]; if(g[k]>hi[k])hi[k]=g[k]; } }
    fprintf(fout,"%s %.6f %.6f %.6f %.6f %.6f %.6f\n", path.c_str(), lo[0],hi[0],lo[1],hi[1],lo[2],hi[2]);
  }
  if (vn.find("volTPCPlane")==0 || vn.find("volFieldShaper")==0 || vn.find("volWire")==0 || vn.find("volSteel")==0 || vn.find("volFoam")==0 ) return; // many; not needed
  // (do not descend into the plane volumes holding wires)
  for (int i=0;i<v->GetNdaughters();i++){ TGeoNode* d=v->GetNode(i); TGeoHMatrix mm = m; mm.Multiply(d->GetMatrix()); walk(d, mm, path+"/"+d->GetName()+"#"+std::to_string(i)); }
}
void geomdump(const char* gdml, const char* out, int overlap=0) {
  TGeoManager::Import(gdml); fout = fopen(out,"w");
  TGeoHMatrix id; walk(gGeoManager->GetTopNode(), id, gGeoManager->GetTopNode()->GetName()); fclose(fout);
  if (overlap) { gGeoManager->SetCheckingOverlaps(); gGeoManager->CheckOverlaps(1e-4); TObjArray* ov = gGeoManager->GetListOfOverlaps();
    printf("OVERLAPS: %d\n", ov ? ov->GetEntriesFast() : -1);
    if (ov) for (int i=0;i<ov->GetEntriesFast() && i<200;i++){ TGeoOverlap* o=(TGeoOverlap*)ov->At(i); printf("OVL %s | %s | %s %.4g\n", o->GetFirstVolume()->GetName(), o->GetSecondVolume()->GetName(), o->IsOverlap()?"overlap":"extrusion", o->GetOverlap()); } }
}
