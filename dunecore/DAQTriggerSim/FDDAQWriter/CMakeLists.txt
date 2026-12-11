include_directories("${dunedaqdataformats_DIR}/../../../include")
include_directories("${dunedetdataformats_DIR}/../../../include")
include_directories("${nlohmann_json_DIR}/../../../include")
include_directories("${HighFive_DIR}/../../../include")

art_make(MODULE_LIBRARIES
                        lardataobj::RawData
                        art::Framework_Core
                        art::Framework_Principal
                        art::Framework_Services_Registry
                        messagefacility::MF_MessageLogger
                        HDF5::HDF5
                        dunecore::ChannelMap_TPCChannelMapService_service
                        dunecore::dunedaqhdf5utils3
                        BASENAME_ONLY
)

install_fhicl()
install_source()
