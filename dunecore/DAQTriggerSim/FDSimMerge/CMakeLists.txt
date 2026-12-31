art_make(MODULE_LIBRARIES
                        lardataobj::Simulation
                        nusimdata::SimulationBase
                        art::Framework_Core
                        art::Framework_Principal
                        art::Persistency_Common
                        canvas::canvas
                        messagefacility::MF_MessageLogger
                        fhiclcpp::fhiclcpp
                        cetlib_except::cetlib_except
                        ROOT::Physics
                        BASENAME_ONLY
)

install_headers()
install_fhicl()
install_source()
