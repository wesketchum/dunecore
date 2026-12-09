////////////////////////////////////////////////////////////////////////
// Class:       FDHDDAQWriter
// Plugin Type: analyzer (Unknown Unknown)
// File:        FDHDDAQWriter_module.cc
//
//   Module to emulate DAQ-formatted writing of raw::RawDigits in 
//     HDF5 format
// Generated at Fri Aug 19 16:42:07 2022 by Thomas Junk using cetskelgen
// from  version .
//
// Updated December 2026 to write WIBEth frames in the current DAQ file
// layout (contact: Wesley Ketchum, wketchum@fnal.gov).
//
// Each art event becomes one TriggerRecord holding one WIBEth Fragment
// per electronics stream (64 channels).
//
// Known limitations:
//  - The simulation samples at 500 ns and the WIBEth readout at 512 ns
//    (32 ticks of the 62.5 MHz DAQ clock).  The samples are written
//    unchanged and labelled as 512 ns apart; nothing is resampled.
//  - The simulation has no absolute time.  Each record is stamped with
//    the wall-clock time at which it is written.
//  - Samples beyond the last whole 64-sample WIBEth frame are dropped.
//  - DAQ files have no subrun; the art subrun number is not stored.
////////////////////////////////////////////////////////////////////////

#include "art/Framework/Core/EDAnalyzer.h"
#include "art/Framework/Core/ModuleMacros.h"
#include "art/Framework/Principal/Event.h"
#include "art/Framework/Principal/Run.h"
#include "art/Framework/Services/Registry/ServiceHandle.h"
#include "canvas/Utilities/InputTag.h"
#include "cetlib_except/exception.h"
#include "fhiclcpp/ParameterSet.h"
#include "messagefacility/MessageLogger/MessageLogger.h"

#include "daqdataformats/v4_4_0/ComponentRequest.hpp"
#include "daqdataformats/v4_4_0/Fragment.hpp"
#include "daqdataformats/v4_4_0/FragmentHeader.hpp"
#include "daqdataformats/v4_4_0/SourceID.hpp"
#include "daqdataformats/v4_4_0/TriggerRecord.hpp"
#include "daqdataformats/v4_4_0/TriggerRecordHeader.hpp"
#include "detdataformats/DetID.hpp"
#include "detdataformats/wibeth/WIBEthFrame.hpp"
#include "dunecore/ChannelMap/TPCChannelMapService.h"
#include "dunecore/HDF5Utils/dunedaqhdf5utils3/HDF5RawDataFile.hpp"
#include "lardataobj/RawData/RawDigit.h"
#include "lardataobj/RawData/raw.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace {

  using WIBEthFrame = dunedaq::fddetdataformats::WIBEthFrame;

  constexpr size_t kChannelsPerStream = WIBEthFrame::s_num_channels;
  constexpr size_t kSamplesPerFrame = WIBEthFrame::s_time_samples_per_frame;
  // DAQ clock ticks (62.5 MHz) between WIBEth samples (512 ns) and between frames
  constexpr uint64_t kClockTicksPerSample = 32;
  constexpr uint64_t kClockTicksPerFrame = kClockTicksPerSample * kSamplesPerFrame;
  constexpr int kMaxADC = (1 << WIBEthFrame::s_bits_per_adc) - 1;

  // One electronics stream: the unit that fills a WIBEth frame and gets its own SourceID.
  struct Stream {
    uint32_t source_id = 0;
    unsigned int crate = 0;
    unsigned int slot = 0;
    unsigned int stream = 0;
    std::array<uint32_t, kChannelsPerStream> offline_channel{};
    size_t nMapped = 0; // how many of the 64 stream channels the input digits cover
  };

  uint64_t now_in_daq_clock_ticks()
  {
    auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::system_clock::now().time_since_epoch())
                .count();
    return static_cast<uint64_t>(ns) / 16; // 62.5 MHz: 16 ns per tick
  }
} // namespace

class FDHDDAQWriter : public art::EDAnalyzer {
public:
  explicit FDHDDAQWriter(fhicl::ParameterSet const& p);
  // The compiler-generated destructor is fine for non-base
  // classes without bare pointers or other resource use.

  // Plugins should not be copied or assigned.
  FDHDDAQWriter(FDHDDAQWriter const&) = delete;
  FDHDDAQWriter(FDHDDAQWriter&&) = delete;
  FDHDDAQWriter& operator=(FDHDDAQWriter const&) = delete;
  FDHDDAQWriter& operator=(FDHDDAQWriter&&) = delete;

  void analyze(art::Event const& e) override;
  void endRun(art::Run const& run) override;
  void endJob() override;

private:
  void buildStreams(std::vector<raw::RawDigit> const& digits);
  void openFile(uint32_t run);
  void closeFile();
  std::unique_ptr<dunedaq::daqdataformats::Fragment> makeFragment(
    Stream const& stream,
    std::vector<raw::RawDigit> const& digits,
    std::map<uint32_t, size_t> const& digit_index,
    size_t nFrames,
    uint64_t window_begin);

  art::InputTag fRawDigitLabel;
  std::string fFileNamePrefix;
  std::string fApplicationName;
  uint64_t fMaxFileSizeBytes; // 0: no limit
  uint64_t fTriggerType;
  unsigned int fDAQEthHeaderVersion;
  unsigned int fWIBEthHeaderVersion;

  std::unique_ptr<dunedaq::hdf5libs::HDF5RawDataFile> fFile;
  uint32_t fFileRun = 0;
  size_t fFileIndex = 0;
  std::vector<Stream> fStreams;
  bool fWarnedClamp = false;
  bool fWarnedDropped = false;
};

FDHDDAQWriter::FDHDDAQWriter(fhicl::ParameterSet const& p)
  : EDAnalyzer{p}
  , fRawDigitLabel{p.get<art::InputTag>("rawdigitlabel", "tpcrawdecoder:daq")}
  , fFileNamePrefix{p.get<std::string>("FileNamePrefix", "fdhdsim_raw")}
  , fApplicationName{p.get<std::string>("ApplicationName", "FDHDDAQWriter")}
  , fMaxFileSizeBytes{p.get<uint64_t>("MaxFileSizeMB", 0) * 1024 * 1024}
  , fTriggerType{p.get<uint64_t>("TriggerType", 1)}
  , fDAQEthHeaderVersion{p.get<unsigned int>("DAQEthHeaderVersion", 0)}
  , fWIBEthHeaderVersion{p.get<unsigned int>("WIBEthHeaderVersion", 5)}
{}

// SourceIDs only need to be unique, so they count up from 1 in (crate, slot, stream) order.
void FDHDDAQWriter::buildStreams(std::vector<raw::RawDigit> const& digits)
{
  art::ServiceHandle<dune::TPCChannelMapService> channelMap;

  std::map<std::tuple<unsigned int, unsigned int, unsigned int>, Stream> streams;
  for (auto const& digit : digits) {
    auto info = channelMap->GetChanInfoFromOfflChan(digit.Channel());
    if (!info.valid) {
      throw cet::exception("FDHDDAQWriter")
        << "Offline channel " << digit.Channel() << " is not in the electronics channel map";
    }
    if (info.streamchan >= kChannelsPerStream) {
      throw cet::exception("FDHDDAQWriter")
        << "Offline channel " << digit.Channel() << " maps to stream channel " << info.streamchan;
    }
    auto& s = streams[{info.crate, info.slot, info.stream}];
    s.crate = info.crate;
    s.slot = info.slot;
    s.stream = info.stream;
    s.offline_channel[info.streamchan] = digit.Channel();
    ++s.nMapped;
  }

  fStreams.clear();
  size_t nIncomplete = 0;
  for (auto& [key, s] : streams) {
    if (s.nMapped != kChannelsPerStream) {
      ++nIncomplete;
      continue;
    }
    s.source_id = fStreams.size() + 1;
    fStreams.push_back(s);
  }
  if (nIncomplete > 0) {
    mf::LogWarning("FDHDDAQWriter")
      << nIncomplete << " electronics streams have digits for only some of their " << kChannelsPerStream
      << " channels and are not written";
  }
  if (fStreams.empty()) {
    throw cet::exception("FDHDDAQWriter") << "No complete electronics stream in " << fRawDigitLabel;
  }
}

void FDHDDAQWriter::openFile(uint32_t run)
{
  std::ostringstream name;
  name << fFileNamePrefix << "_run" << std::setfill('0') << std::setw(6) << run << "_" << std::setw(4)
       << fFileIndex << ".hdf5";

  dunedaq::hdf5libs::hdf5rawdatafile::SrcIDGeoIDMap geo_id_map;
  for (auto const& s : fStreams) {
    dunedaq::hdf5libs::hdf5rawdatafile::GeoID geo_id;
    geo_id.det_id = static_cast<int>(dunedaq::detdataformats::DetID::Subdetector::kHD_TPC);
    geo_id.crate_id = s.crate;
    geo_id.slot_id = s.slot;
    geo_id.stream_id = s.stream;
    geo_id_map.push_back({s.source_id, geo_id});
  }

  // default layout parameters: TriggerRecord<6 digits>.<4 digits>/RawData/<SourceID>_<type>
  dunedaq::hdf5libs::hdf5filelayout::FileLayoutParams layout;

  // an existing file of the same name is replaced, as for art output files
  fFile = std::make_unique<dunedaq::hdf5libs::HDF5RawDataFile>(
    name.str(), run, fFileIndex, fApplicationName, layout, geo_id_map, ".writing", HighFive::File::Truncate);
  fFileRun = run;
  mf::LogInfo("FDHDDAQWriter") << "Opened " << name.str() << " with " << fStreams.size() << " WIBEth streams";
}

void FDHDDAQWriter::closeFile()
{
  fFile.reset(); // the destructor writes the closing attributes and removes the in-progress suffix
}

std::unique_ptr<dunedaq::daqdataformats::Fragment> FDHDDAQWriter::makeFragment(
  Stream const& stream,
  std::vector<raw::RawDigit> const& digits,
  std::map<uint32_t, size_t> const& digit_index,
  size_t nFrames,
  uint64_t window_begin)
{
  std::vector<WIBEthFrame> frames(nFrames);
  std::memset(static_cast<void*>(frames.data()), 0, nFrames * sizeof(WIBEthFrame));

  const size_t nSamples = nFrames * kSamplesPerFrame;
  std::vector<short> adcs;
  for (size_t chan = 0; chan < kChannelsPerStream; ++chan) {
    auto found = digit_index.find(stream.offline_channel[chan]);
    if (found == digit_index.end()) return nullptr;
    auto const& digit = digits[found->second];
    adcs.resize(digit.Samples());
    raw::Uncompress(digit.ADCs(), adcs, static_cast<int>(digit.GetPedestal() + 0.5), digit.Compression());
    for (size_t sample = 0; sample < nSamples; ++sample) {
      int adc = adcs[sample];
      if (adc < 0 || adc > kMaxADC) {
        if (!fWarnedClamp) {
          mf::LogWarning("FDHDDAQWriter")
            << "ADC value " << adc << " on channel " << digit.Channel()
            << " is outside the 14-bit WIBEth range and is clamped (reported once)";
          fWarnedClamp = true;
        }
        adc = std::clamp(adc, 0, kMaxADC);
      }
      frames[sample / kSamplesPerFrame].set_adc(chan, sample % kSamplesPerFrame, static_cast<uint16_t>(adc));
    }
  }

  for (size_t i = 0; i < nFrames; ++i) {
    auto& frame = frames[i];
    const uint64_t timestamp = window_begin + i * kClockTicksPerFrame;
    frame.daq_header.version = fDAQEthHeaderVersion;
    frame.daq_header.det_id = static_cast<uint64_t>(dunedaq::detdataformats::DetID::Subdetector::kHD_TPC);
    frame.daq_header.crate_id = stream.crate;
    frame.daq_header.slot_id = stream.slot;
    frame.daq_header.stream_id = stream.stream;
    frame.daq_header.seq_id = i & 0xFFF;
    frame.daq_header.block_length = sizeof(WIBEthFrame) / sizeof(WIBEthFrame::word_t) - 1;
    frame.daq_header.timestamp = timestamp;
    // the decoders require both COLDATA timestamps to equal the low 15 bits of the frame timestamp
    frame.header.colddata_timestamp_0 = timestamp & 0x7FFF;
    frame.header.colddata_timestamp_1 = timestamp & 0x7FFF;
    frame.header.link_valid = 3;
    frame.header.wib_sync = 1;
    frame.header.femb_sync = 3;
    frame.header.version = fWIBEthHeaderVersion;
    /* As in ProtoDUNE-HD data: streams 0-3 and 64-67 of a WIB carry channel 0-7. */
    frame.header.channel = ((stream.stream >> 6) << 2) | (stream.stream & 0x3);
  }

  return std::make_unique<dunedaq::daqdataformats::Fragment>(frames.data(), nFrames * sizeof(WIBEthFrame));
}

void FDHDDAQWriter::analyze(art::Event const& e)
{
  using namespace dunedaq::daqdataformats;

  auto const& digits = e.getProduct<std::vector<raw::RawDigit>>(fRawDigitLabel);
  if (digits.empty()) {
    throw cet::exception("FDHDDAQWriter") << "No raw digits in " << fRawDigitLabel;
  }

  std::map<uint32_t, size_t> digit_index;
  const size_t nSamples = digits.front().Samples();
  for (size_t i = 0; i < digits.size(); ++i) {
    if (digits[i].Samples() != nSamples) {
      throw cet::exception("FDHDDAQWriter")
        << "Raw digits have different numbers of samples: " << nSamples << " and " << digits[i].Samples();
    }
    digit_index[digits[i].Channel()] = i;
  }

  const size_t nFrames = nSamples / kSamplesPerFrame;
  if (nFrames == 0) {
    throw cet::exception("FDHDDAQWriter")
      << nSamples << " samples per channel is less than one WIBEth frame (" << kSamplesPerFrame << ")";
  }
  if (nSamples % kSamplesPerFrame != 0 && !fWarnedDropped) {
    mf::LogWarning("FDHDDAQWriter")
      << "Dropping the last " << nSamples % kSamplesPerFrame << " of " << nSamples
      << " samples per channel to write " << nFrames << " whole WIBEth frames (reported once)";
    fWarnedDropped = true;
  }

  // A DAQ file holds one run and a fixed set of sources.
  if (fFile && fFileRun != e.run()) {
    closeFile();
    fFileIndex = 0;
  }
  if (!fFile) {
    if (fStreams.empty()) buildStreams(digits);
    openFile(e.run());
  }

  const uint64_t window_begin = now_in_daq_clock_ticks();
  const uint64_t window_end = window_begin + nFrames * kClockTicksPerFrame;
  const uint64_t trigger_timestamp = window_begin;
  const uint16_t det_id = static_cast<uint16_t>(dunedaq::detdataformats::DetID::Subdetector::kHD_TPC);

  std::vector<std::unique_ptr<Fragment>> fragments;
  std::vector<ComponentRequest> requests;
  size_t nMissing = 0;
  for (auto const& stream : fStreams) {
    auto fragment = makeFragment(stream, digits, digit_index, nFrames, window_begin);
    if (!fragment) {
      ++nMissing;
      continue;
    }
    const SourceID source_id(SourceID::Subsystem::kDetectorReadout, stream.source_id);
    fragment->set_trigger_number(e.event());
    fragment->set_trigger_timestamp(trigger_timestamp);
    fragment->set_window_begin(window_begin);
    fragment->set_window_end(window_end);
    fragment->set_run_number(e.run());
    fragment->set_element_id(source_id);
    fragment->set_detector_id(det_id);
    fragment->set_type(FragmentType::kWIBEth);
    fragment->set_sequence_number(0);
    requests.emplace_back(source_id, window_begin, window_end);
    fragments.push_back(std::move(fragment));
  }
  if (nMissing > 0) {
    mf::LogWarning("FDHDDAQWriter")
      << "Event " << e.event() << ": " << nMissing
      << " streams present when the file was opened have no digits and are not written";
  }

  TriggerRecordHeader header(requests);
  header.set_trigger_number(e.event());
  header.set_trigger_timestamp(trigger_timestamp);
  header.set_run_number(e.run());
  header.set_trigger_type(fTriggerType);
  header.set_sequence_number(0);
  header.set_max_sequence_number(0);
  header.set_element_id(SourceID(SourceID::Subsystem::kTRBuilder, 0));

  TriggerRecord record(header);
  record.set_fragments(std::move(fragments));
  fFile->write(record);

  if (fMaxFileSizeBytes > 0 && fFile->get_recorded_size() >= fMaxFileSizeBytes) {
    closeFile();
    ++fFileIndex;
  }
}

void FDHDDAQWriter::endRun(art::Run const&)
{
  closeFile();
  fFileIndex = 0;
}

void FDHDDAQWriter::endJob()
{
  closeFile();
}

DEFINE_ART_MODULE(FDHDDAQWriter)
