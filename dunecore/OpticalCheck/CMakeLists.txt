cet_build_plugin(DivRecByTrack art::EDAnalyzer
  LIBRARIES PRIVATE
  dunecore::DuneObj
  art_root_io::TFileService_service
  art::Framework_Principal
  canvas::canvas
  fhiclcpp::fhiclcpp
  ROOT::Tree
)
