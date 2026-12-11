////////////////////////////////////////////////////////////////////////
// Class:       FDDAQWriter
// Plugin Type: analyzer
// File:        FDDAQWriter_module.cc
//
// Writes simulated far detector TPC raw::RawDigits to a DUNE-DAQ HDF5
// raw data file, for horizontal and vertical drift.  It generalises
// FDHDDAQWriter (contact: Wesley Ketchum, wketchum@fnal.gov).
//
// The electronics address of every channel (detector id, crate, slot,
// stream, channel in stream) comes from TPCChannelMapService.  Each
// stream of 64 channels becomes one Fragment: WIBEth frames for the
// horizontal drift and bottom vertical drift electronics, TDEEth frames
// for the top vertical drift electronics.  Consecutive art events with
// the same run and event number are written as one TriggerRecord, so a
// detector too large to simulate in one job can be given in pieces.
//
// Known limitations:
//  - The simulation samples at 500 ns.  Samples are written unchanged;
//    nothing is resampled.  TDEEth frames are stamped 2000 ticks of the
//    62.5 MHz DAQ clock apart (500 ns samples, as the top electronics),
//    WIBEth frames 2048 ticks apart (512 ns samples), so the WIBEth
//    samples are labelled 2.4% further apart than they were simulated.
//  - The simulation has no absolute time.  Each record is stamped with
//    the wall-clock time at which it is written.
//  - Samples beyond the last whole 64-sample frame are dropped.
//  - The TDEEth header fields have not been compared with real data.
////////////////////////////////////////////////////////////////////////

#include "art/Framework/Core/EDAnalyzer.h"
#include "art/Framework/Core/ModuleMacros.h"
#include "art/Framework/Principal/Event.h"
#include "art/Framework/Principal/Handle.h"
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
#include "detdataformats/tde/TDEEthFrame.hpp"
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
  using TDEEthFrame = dunedaq::fddetdataformats::TDEEthFrame;
  using Subdetector = dunedaq::detdataformats::DetID::Subdetector;

  static_assert(WIBEthFrame::s_num_channels == TDEEthFrame::s_num_channels);
  static_assert(WIBEthFrame::s_time_samples_per_frame == TDEEthFrame::s_time_samples_per_frame);
  static_assert(WIBEthFrame::s_bits_per_adc == TDEEthFrame::s_bits_per_adc);

  constexpr size_t kChannelsPerStream = WIBEthFrame::s_num_channels;
  constexpr size_t kSamplesPerFrame = WIBEthFrame::s_time_samples_per_frame;
  // DAQ clock ticks (62.5 MHz) from one frame to the next: 64 samples of 512 ns (WIBEth)
  // or of 500 ns (TDEEth), as the DAQ readout expects of each
  template <class Frame>
  constexpr uint64_t kClockTicksPerFrame = 2048;
  template <>
  constexpr uint64_t kClockTicksPerFrame<TDEEthFrame> = 2000;
  constexpr int kMaxADC = (1 << WIBEthFrame::s_bits_per_adc) - 1;

  // One electronics stream: the unit that fills a frame and gets its own SourceID.
  struct Stream {
    unsigned int detid = 0;
    unsigned int crate = 0;
    unsigned int slot = 0;
    unsigned int stream = 0;
    std::array<const raw::RawDigit*, kChannelsPerStream> digit{};
    size_t nMapped = 0; // how many of the 64 stream channels the input digits cover
  };

  using StreamKey_t = std::tuple<unsigned int, unsigned int, unsigned int, unsigned int>; // detid, crate, slot, stream

  struct PendingRecord {
    uint32_t run = 0;
    uint32_t event = 0;
    size_t nFrames = 0;
    uint64_t window_begin = 0;
    std::map<StreamKey_t, std::unique_ptr<dunedaq::daqdataformats::Fragment>> fragments;
  };

  uint64_t now_in_daq_clock_ticks()
  {
    auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::system_clock::now().time_since_epoch())
                .count();
    return static_cast<uint64_t>(ns) / 16; // 62.5 MHz: 16 ns per tick
  }

  bool uses_tde_frames(unsigned int detid)
  {
    return detid == static_cast<unsigned int>(Subdetector::kVD_TopTPC);
  }

  bool is_known_tpc(unsigned int detid)
  {
    return detid == static_cast<unsigned int>(Subdetector::kHD_TPC) ||
           detid == static_cast<unsigned int>(Subdetector::kVD_BottomTPC) ||
           detid == static_cast<unsigned int>(Subdetector::kVD_TopTPC);
  }
} // namespace

class FDDAQWriter : public art::EDAnalyzer {
public:
  explicit FDDAQWriter(fhicl::ParameterSet const& p);

  FDDAQWriter(FDDAQWriter const&) = delete;
  FDDAQWriter(FDDAQWriter&&) = delete;
  FDDAQWriter& operator=(FDDAQWriter const&) = delete;
  FDDAQWriter& operator=(FDDAQWriter&&) = delete;

  void analyze(art::Event const& e) override;
  void endJob() override;

private:
  std::vector<const raw::RawDigit*> collectDigits(art::Event const& e) const;
  std::vector<Stream> buildStreams(std::vector<const raw::RawDigit*> const& digits) const;
  void writeRecord();
  void openFile(uint32_t run);
  void closeFile();
  template <class Frame>
  std::unique_ptr<dunedaq::daqdataformats::Fragment> makeFragment(Stream const& stream,
                                                                  size_t nFrames,
                                                                  uint64_t window_begin);
  void fillHeader(WIBEthFrame& frame, Stream const& stream, uint64_t timestamp) const;
  void fillHeader(TDEEthFrame& frame, Stream const& stream, uint64_t timestamp) const;

  std::vector<art::InputTag> fRawDigitTags; // empty: every raw digit collection in the event
  std::string fRawDigitModuleLabel;         // with no tags given: only collections of this module ("" for any)
  std::string fFileNamePrefix;
  std::string fApplicationName;
  std::string fOperationalEnvironment;
  uint64_t fMaxFileSizeBytes; // 0: no limit
  uint64_t fTriggerType;
  unsigned int fDAQEthHeaderVersion;
  unsigned int fWIBEthHeaderVersion;
  unsigned int fTDEEthHeaderVersion;

  std::unique_ptr<dunedaq::hdf5libs::HDF5RawDataFile> fFile;
  uint32_t fFileRun = 0;
  size_t fFileIndex = 0;
  std::map<StreamKey_t, uint32_t> fSourceIDs;
  std::unique_ptr<PendingRecord> fPending;
  bool fWarnedClamp = false;
  bool fWarnedDropped = false;
};

FDDAQWriter::FDDAQWriter(fhicl::ParameterSet const& p)
  : EDAnalyzer{p}
  , fRawDigitTags{p.get<std::vector<art::InputTag>>("RawDigitTags", {})}
  , fRawDigitModuleLabel{p.get<std::string>("RawDigitModuleLabel", "tpcrawdecoder")}
  , fFileNamePrefix{p.get<std::string>("FileNamePrefix", "fdsim_raw")}
  , fApplicationName{p.get<std::string>("ApplicationName", "FDDAQWriter")}
  , fOperationalEnvironment{p.get<std::string>("OperationalEnvironment", "fdsim")}
  , fMaxFileSizeBytes{p.get<uint64_t>("MaxFileSizeMB", 0) * 1024 * 1024}
  , fTriggerType{p.get<uint64_t>("TriggerType", 1)}
  , fDAQEthHeaderVersion{p.get<unsigned int>("DAQEthHeaderVersion", 0)}
  , fWIBEthHeaderVersion{p.get<unsigned int>("WIBEthHeaderVersion", 5)}
  , fTDEEthHeaderVersion{p.get<unsigned int>("TDEEthHeaderVersion", 0)}
{}

std::vector<const raw::RawDigit*> FDDAQWriter::collectDigits(art::Event const& e) const
{
  std::vector<const raw::RawDigit*> digits;
  auto add = [&digits](std::vector<raw::RawDigit> const& collection) {
    for (auto const& digit : collection)
      digits.push_back(&digit);
  };
  if (!fRawDigitTags.empty()) {
    for (auto const& tag : fRawDigitTags)
      add(e.getProduct<std::vector<raw::RawDigit>>(tag));
  }
  else {
    // A per-anode simulation makes one collection per anode; take them all.
    for (auto const& handle : e.getMany<std::vector<raw::RawDigit>>()) {
      if (fRawDigitModuleLabel.empty() || handle.provenance()->moduleLabel() == fRawDigitModuleLabel) add(*handle);
    }
  }
  return digits;
}

std::vector<Stream> FDDAQWriter::buildStreams(std::vector<const raw::RawDigit*> const& digits) const
{
  art::ServiceHandle<dune::TPCChannelMapService> channelMap;

  std::map<StreamKey_t, Stream> streams;
  for (auto const* digit : digits) {
    auto info = channelMap->GetChanInfoFromOfflChan(digit->Channel());
    if (!info.valid) {
      throw cet::exception("FDDAQWriter")
        << "Offline channel " << digit->Channel() << " is not in the electronics channel map";
    }
    if (!is_known_tpc(info.detid)) {
      throw cet::exception("FDDAQWriter")
        << "Offline channel " << digit->Channel() << " has detector id " << info.detid
        << ", which is not a far detector TPC";
    }
    if (info.streamchan >= kChannelsPerStream) {
      throw cet::exception("FDDAQWriter")
        << "Offline channel " << digit->Channel() << " maps to stream channel " << info.streamchan;
    }
    auto& s = streams[{info.detid, info.crate, info.slot, info.stream}];
    s.detid = info.detid;
    s.crate = info.crate;
    s.slot = info.slot;
    s.stream = info.stream;
    if (s.digit[info.streamchan] != nullptr) {
      throw cet::exception("FDDAQWriter") << "Offline channel " << digit->Channel() << " is given more than once";
    }
    s.digit[info.streamchan] = digit;
    ++s.nMapped;
  }

  std::vector<Stream> complete;
  size_t nIncomplete = 0;
  for (auto const& [key, s] : streams) {
    if (s.nMapped != kChannelsPerStream) {
      ++nIncomplete;
      continue;
    }
    complete.push_back(s);
  }
  if (nIncomplete > 0) {
    mf::LogWarning("FDDAQWriter")
      << nIncomplete << " electronics streams have digits for only some of their " << kChannelsPerStream
      << " channels and are not written";
  }
  if (complete.empty()) { throw cet::exception("FDDAQWriter") << "No complete electronics stream in the raw digits"; }
  return complete;
}

void FDDAQWriter::openFile(uint32_t run)
{
  std::ostringstream name;
  name << fFileNamePrefix << "_run" << std::setfill('0') << std::setw(6) << run << "_" << std::setw(4)
       << fFileIndex << ".hdf5";

  dunedaq::hdf5libs::hdf5rawdatafile::SrcIDGeoIDMap geo_id_map;
  for (auto const& [key, source_id] : fSourceIDs) {
    dunedaq::hdf5libs::hdf5rawdatafile::GeoID geo_id;
    geo_id.det_id = std::get<0>(key);
    geo_id.crate_id = std::get<1>(key);
    geo_id.slot_id = std::get<2>(key);
    geo_id.stream_id = std::get<3>(key);
    geo_id_map.push_back({source_id, geo_id});
  }

  // default layout parameters: TriggerRecord<6 digits>.<4 digits>/RawData/<SourceID>_<type>
  dunedaq::hdf5libs::hdf5filelayout::FileLayoutParams layout;

  // an existing file of the same name is replaced, as for art output files
  fFile = std::make_unique<dunedaq::hdf5libs::HDF5RawDataFile>(
    name.str(), run, fFileIndex, fApplicationName, layout, geo_id_map, ".writing", HighFive::File::Truncate);
  // DAQ tools read this attribute to choose a channel map
  fFile->write_attribute("operational_environment", fOperationalEnvironment);
  fFileRun = run;
  mf::LogInfo("FDDAQWriter") << "Opened " << name.str() << " with " << fSourceIDs.size() << " streams";
}

void FDDAQWriter::closeFile()
{
  fFile.reset(); // the destructor writes the closing attributes and removes the in-progress suffix
}

void FDDAQWriter::fillHeader(WIBEthFrame& frame, Stream const& stream, uint64_t timestamp) const
{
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

void FDDAQWriter::fillHeader(TDEEthFrame& frame, Stream const& stream, uint64_t timestamp) const
{
  frame.header.version = fTDEEthHeaderVersion;
  frame.header.channel = stream.stream;
  frame.header.TAItime = timestamp;
}

template <class Frame>
std::unique_ptr<dunedaq::daqdataformats::Fragment> FDDAQWriter::makeFragment(Stream const& stream,
                                                                             size_t nFrames,
                                                                             uint64_t window_begin)
{
  std::vector<Frame> frames(nFrames);
  std::memset(static_cast<void*>(frames.data()), 0, nFrames * sizeof(Frame));

  const size_t nSamples = nFrames * kSamplesPerFrame;
  std::vector<short> adcs;
  for (size_t chan = 0; chan < kChannelsPerStream; ++chan) {
    auto const& digit = *stream.digit[chan];
    adcs.resize(digit.Samples());
    raw::Uncompress(digit.ADCs(), adcs, static_cast<int>(digit.GetPedestal() + 0.5), digit.Compression());
    for (size_t sample = 0; sample < nSamples; ++sample) {
      int adc = adcs[sample];
      if (adc < 0 || adc > kMaxADC) {
        if (!fWarnedClamp) {
          mf::LogWarning("FDDAQWriter")
            << "ADC value " << adc << " on channel " << digit.Channel()
            << " is outside the 14-bit range and is clamped (reported once)";
          fWarnedClamp = true;
        }
        adc = std::clamp(adc, 0, kMaxADC);
      }
      frames[sample / kSamplesPerFrame].set_adc(chan, sample % kSamplesPerFrame, static_cast<uint16_t>(adc));
    }
  }

  for (size_t i = 0; i < nFrames; ++i) {
    auto& frame = frames[i];
    const uint64_t timestamp = window_begin + i * kClockTicksPerFrame<Frame>;
    frame.daq_header.version = fDAQEthHeaderVersion;
    frame.daq_header.det_id = stream.detid;
    frame.daq_header.crate_id = stream.crate;
    frame.daq_header.slot_id = stream.slot;
    frame.daq_header.stream_id = stream.stream;
    frame.daq_header.seq_id = i & 0xFFF;
    frame.daq_header.block_length = sizeof(Frame) / sizeof(typename Frame::word_t) - 1;
    frame.daq_header.timestamp = timestamp;
    fillHeader(frame, stream, timestamp);
  }

  return std::make_unique<dunedaq::daqdataformats::Fragment>(frames.data(), nFrames * sizeof(Frame));
}

void FDDAQWriter::analyze(art::Event const& e)
{
  using namespace dunedaq::daqdataformats;

  const auto digits = collectDigits(e);
  if (digits.empty()) { throw cet::exception("FDDAQWriter") << "No raw digits in event " << e.event(); }

  const size_t nSamples = digits.front()->Samples();
  for (auto const* digit : digits) {
    if (digit->Samples() != nSamples) {
      throw cet::exception("FDDAQWriter")
        << "Raw digits have different numbers of samples: " << nSamples << " and " << digit->Samples();
    }
  }

  const size_t nFrames = nSamples / kSamplesPerFrame;
  if (nFrames == 0) {
    throw cet::exception("FDDAQWriter")
      << nSamples << " samples per channel is less than one frame (" << kSamplesPerFrame << ")";
  }
  if (nSamples % kSamplesPerFrame != 0 && !fWarnedDropped) {
    mf::LogWarning("FDDAQWriter")
      << "Dropping the last " << nSamples % kSamplesPerFrame << " of " << nSamples
      << " samples per channel to write " << nFrames << " whole frames (reported once)";
    fWarnedDropped = true;
  }

  if (fPending && (fPending->run != e.run() || fPending->event != e.event())) { writeRecord(); }
  if (!fPending) {
    fPending = std::make_unique<PendingRecord>();
    fPending->run = e.run();
    fPending->event = e.event();
    fPending->nFrames = nFrames;
    fPending->window_begin = now_in_daq_clock_ticks();
  }
  else if (fPending->nFrames != nFrames) {
    throw cet::exception("FDDAQWriter")
      << "Event " << e.event() << " has digits of " << nFrames << " and of " << fPending->nFrames << " frames";
  }

  const uint64_t window_begin = fPending->window_begin;
  for (auto const& stream : buildStreams(digits)) {
    const bool tde = uses_tde_frames(stream.detid);
    auto fragment = tde ? makeFragment<TDEEthFrame>(stream, nFrames, window_begin) :
                          makeFragment<WIBEthFrame>(stream, nFrames, window_begin);
    fragment->set_trigger_number(e.event());
    fragment->set_trigger_timestamp(window_begin);
    fragment->set_window_begin(window_begin);
    fragment->set_window_end(window_begin + nFrames * (tde ? kClockTicksPerFrame<TDEEthFrame> : kClockTicksPerFrame<WIBEthFrame>));
    fragment->set_run_number(e.run());
    fragment->set_detector_id(static_cast<uint16_t>(stream.detid));
    fragment->set_type(tde ? FragmentType::kTDEEth : FragmentType::kWIBEth);
    fragment->set_sequence_number(0);
    const StreamKey_t key{stream.detid, stream.crate, stream.slot, stream.stream};
    if (!fPending->fragments.emplace(key, std::move(fragment)).second) {
      throw cet::exception("FDDAQWriter")
        << "Event " << e.event() << " has detector " << stream.detid << " crate " << stream.crate << " slot "
        << stream.slot << " stream " << stream.stream << " more than once";
    }
  }
}

void FDDAQWriter::writeRecord()
{
  using namespace dunedaq::daqdataformats;

  const auto pending = std::move(fPending);

  // A DAQ file holds one run and a fixed set of sources.
  if (fFile && fFileRun != pending->run) {
    closeFile();
    fFileIndex = 0;
  }
  if (!fFile) {
    // SourceIDs only need to be unique, so they count up from 1 in (detector, crate, slot, stream) order.
    if (fSourceIDs.empty()) {
      uint32_t source_id = 0;
      for (auto const& entry : pending->fragments) {
        ++source_id;
        fSourceIDs[entry.first] = source_id;
      }
    }
    openFile(pending->run);
  }

  std::vector<std::unique_ptr<Fragment>> fragments;
  std::vector<ComponentRequest> requests;
  size_t nUnknown = 0;
  for (auto& [key, fragment] : pending->fragments) {
    auto found = fSourceIDs.find(key);
    if (found == fSourceIDs.end()) {
      ++nUnknown;
      continue;
    }
    const SourceID source_id(SourceID::Subsystem::kDetectorReadout, found->second);
    fragment->set_element_id(source_id);
    requests.emplace_back(source_id, fragment->get_window_begin(), fragment->get_window_end());
    fragments.push_back(std::move(fragment));
  }
  if (nUnknown > 0 || fragments.size() != fSourceIDs.size()) {
    mf::LogWarning("FDDAQWriter")
      << "Event " << pending->event << " is written with " << fragments.size() << " of the "
      << fSourceIDs.size() << " streams of the first record; " << nUnknown
      << " streams not in the first record are dropped";
  }

  TriggerRecordHeader header(requests);
  header.set_trigger_number(pending->event);
  header.set_trigger_timestamp(pending->window_begin);
  header.set_run_number(pending->run);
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

void FDDAQWriter::endJob()
{
  if (fPending) { writeRecord(); }
  closeFile();
}

DEFINE_ART_MODULE(FDDAQWriter)
