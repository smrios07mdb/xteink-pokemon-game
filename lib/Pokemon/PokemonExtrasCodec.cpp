#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

#include "PokemonExtrasCodec.h"

#include <memory>
#include <new>

#include "PokemonCrc32.h"

namespace pokemon::extras {
namespace {

constexpr uint8_t MAGIC[4] = {'P', 'K', 'E', 'X'};
constexpr uint32_t CRC_INITIAL = 0xFFFFFFFFU;

void write16(uint8_t* bytes, const size_t offset, const uint16_t value) {
  bytes[offset] = static_cast<uint8_t>(value);
  bytes[offset + 1] = static_cast<uint8_t>(value >> 8U);
}

void write32(uint8_t* bytes, const size_t offset, const uint32_t value) {
  bytes[offset] = static_cast<uint8_t>(value);
  bytes[offset + 1] = static_cast<uint8_t>(value >> 8U);
  bytes[offset + 2] = static_cast<uint8_t>(value >> 16U);
  bytes[offset + 3] = static_cast<uint8_t>(value >> 24U);
}

uint16_t read16(const uint8_t* bytes, const size_t offset) {
  return static_cast<uint16_t>(bytes[offset] | (static_cast<uint16_t>(bytes[offset + 1]) << 8U));
}

uint32_t read32(const uint8_t* bytes, const size_t offset) {
  return static_cast<uint32_t>(bytes[offset]) | (static_cast<uint32_t>(bytes[offset + 1]) << 8U) |
         (static_cast<uint32_t>(bytes[offset + 2]) << 16U) | (static_cast<uint32_t>(bytes[offset + 3]) << 24U);
}

uint32_t fileCrc(const uint8_t* data, const size_t size) {
  return updatePokemonCrc32(CRC_INITIAL, data, size) ^ 0xFFFFFFFFU;
}

// One field list drives both directions, so the encoder and decoder cannot
// drift apart. Append new fields at the end only (and only in a new version).
class Writer {
 public:
  explicit Writer(uint8_t* bytes) : bytes_(bytes) {}
  void u8(const uint8_t& value) { bytes_[offset_++] = value; }
  void lowByte(const uint16_t& value) { bytes_[offset_++] = static_cast<uint8_t>(value); }
  void highByte(const uint16_t& value) { bytes_[offset_++] = static_cast<uint8_t>(value >> 8U); }
  void u16(const uint16_t& value) {
    write16(bytes_, offset_, value);
    offset_ += 2;
  }
  void u32(const uint32_t& value) {
    write32(bytes_, offset_, value);
    offset_ += 4;
  }
  size_t offset() const { return offset_; }

 private:
  uint8_t* bytes_;
  size_t offset_ = 0;
};

// Writes nothing: only measures the layout.
class Counter {
 public:
  void u8(const uint8_t&) { ++offset_; }
  void lowByte(const uint16_t&) { ++offset_; }
  void highByte(const uint16_t&) { ++offset_; }
  void u16(const uint16_t&) { offset_ += 2; }
  void u32(const uint32_t&) { offset_ += 4; }
  size_t offset() const { return offset_; }

 private:
  size_t offset_ = 0;
};

class Reader {
 public:
  explicit Reader(const uint8_t* bytes) : bytes_(bytes) {}
  void u8(uint8_t& value) { value = bytes_[offset_++]; }
  // One half of a u16; the other half keeps the value it already has.
  void lowByte(uint16_t& value) { value = static_cast<uint16_t>((value & 0xFF00U) | bytes_[offset_++]); }
  void highByte(uint16_t& value) {
    value = static_cast<uint16_t>((value & 0x00FFU) | (static_cast<uint16_t>(bytes_[offset_++]) << 8U));
  }
  void u16(uint16_t& value) {
    value = read16(bytes_, offset_);
    offset_ += 2;
  }
  void u32(uint32_t& value) {
    value = read32(bytes_, offset_);
    offset_ += 4;
  }
  size_t offset() const { return offset_; }

 private:
  const uint8_t* bytes_;
  size_t offset_ = 0;
};

template <typename IO, typename State>
void visitV1(IO& io, State& s) {
  io.lowByte(s.featureMask);
  io.u32(s.rngState);

  io.u16(s.eggSpeciesId);
  io.u16(s.eggPagesRemaining);
  io.u8(s.eggFlags);
  io.u8(s.eggMisses);
  io.u32(s.pendingHatchRecordId);

  io.u16(s.streakXpRemainderPermille);
  io.u16(s.lastRewardedStreakMilestone);
  io.u32(s.lastRewardedStreakDay);

  io.u16(s.rewardedBookCount);
  for (auto& hash : s.rewardedBookHashes) io.u32(hash);
  io.u16(s.heldBossSpeciesId);
  io.u16(s.ribbonCount);

  io.u8(s.kindleMarkCount);
  for (auto& mark : s.kindleMarks) {
    io.u32(mark.documentHash);
    io.u16(mark.highWaterPermille);
  }
  io.u16(s.kindlePendingNoticeMinutes);

  io.u8(s.battlePasses);
  io.u32(s.passMinuteAnchor);
  for (auto& wins : s.rematchWins) io.u8(wins);
  io.u16(s.towerBestStreak);
  io.u32(s.towerRunSeed);
  io.u16(s.towerRunWins);

  io.u32(s.dayCareRecordId);
  io.u8(s.dayCareMinuteRemainder);

  io.u32(s.questDayAnchor);
  for (auto& id : s.questIds) io.u8(id);
  for (auto& progress : s.questProgress) io.u16(progress);
  io.u8(s.questDoneMask);
  io.u8(s.questRewardedMask);
}

template <typename IO, typename State>
void visitV2(IO& io, State& s) {
  io.highByte(s.featureMask);
}

template <typename IO, typename State>
void visitV3(IO& io, State& s) {
  io.u8(s.rivalPointWon);
}

template <typename IO, typename State>
void visitV4(IO& io, State& s) {
  io.u32(s.tradeMinuteAnchor);
  io.u32(s.tradeAskedRecordId);
  io.u16(s.tradeAskedSpeciesId);
  io.u16(s.tradeOfferedSpeciesId);
  io.u8(s.tradeOfferedGender);
  io.u8(s.tradePending);
}

template <typename IO, typename State>
void visitV5(IO& io, State& s) {
  io.u16(s.safariBookCount);
  for (auto& hash : s.safariBookHashes) io.u32(hash);
  io.u8(s.safariMisses);
  io.u8(s.safariTickets);
  io.u8(s.safariBalls);
  io.u8(s.safariNumber);
  io.u16(s.safariSpeciesId);
  io.u8(s.safariLevel);
  io.u8(s.safariGender);
  io.u8(s.safariShiny);
  io.u8(s.safariMood);
  io.u32(s.safariPendingRecordId);
}

template <typename IO, typename State>
void visitV6(IO& io, State& s) {
  io.u16(s.awardsEarned);
  io.u16(s.awardsTold);
  io.u16(s.awardsGiven);
}

// Every version's fields, oldest first, up to `version`.
template <typename IO, typename State>
void visitFields(IO& io, State& s, const uint8_t version) {
  visitV1(io, s);
  if (version >= 2) visitV2(io, s);
  if (version >= 3) visitV3(io, s);
  if (version >= 4) visitV4(io, s);
  if (version >= 5) visitV5(io, s);
  if (version >= 6) visitV6(io, s);
}

}  // namespace

bool encodeExtrasFile(const ExtrasState& state, const uint32_t sequence, ExtrasFileBytes& output) {
  if (sequence == 0 || !validateExtrasState(state)) return false;
  constexpr size_t payloadBytes = extrasPayloadBytes(EXTRAS_STORE_VERSION);
  Counter counter;
  visitFields(counter, state, EXTRAS_STORE_VERSION);
  if (counter.offset() != payloadBytes) return false;  // layout constant out of date

  // Nothing below can fail, so the bytes go straight into `output`: a copy of
  // the file is too large for the task stacks. Every byte is written.
  for (size_t index = 0; index < 4; ++index) output[index] = MAGIC[index];
  output[4] = EXTRAS_STORE_VERSION;
  write16(output.data(), 5, static_cast<uint16_t>(payloadBytes));
  write32(output.data(), 7, sequence);
  Writer writer(output.data() + EXTRAS_HEADER_BYTES);
  visitFields(writer, state, EXTRAS_STORE_VERSION);

  const size_t crcOffset = EXTRAS_HEADER_BYTES + payloadBytes;
  write32(output.data(), crcOffset, fileCrc(output.data(), crcOffset));
  return true;
}

DecodeStatus decodeExtrasFile(const uint8_t* data, const size_t size, ExtrasState& output, uint32_t& sequence) {
  if (data == nullptr || size < EXTRAS_HEADER_BYTES + EXTRAS_CRC_BYTES) return DecodeStatus::Invalid;
  for (size_t index = 0; index < 4; ++index) {
    if (data[index] != MAGIC[index]) return DecodeStatus::Invalid;
  }
  const uint8_t version = data[4];
  const size_t payloadBytes = read16(data, 5);
  const uint32_t fileSequence = read32(data, 7);
  if (version == 0 || fileSequence == 0) return DecodeStatus::Invalid;
  if (size != EXTRAS_HEADER_BYTES + payloadBytes + EXTRAS_CRC_BYTES) return DecodeStatus::Invalid;

  const size_t crcOffset = EXTRAS_HEADER_BYTES + payloadBytes;
  if (read32(data, crcOffset) != fileCrc(data, crcOffset)) return DecodeStatus::Invalid;

  if (version > EXTRAS_STORE_VERSION) {
    sequence = fileSequence;
    return DecodeStatus::NewerVersion;
  }
  if (payloadBytes != extrasPayloadBytes(version)) return DecodeStatus::Invalid;

  // Validated before `output` changes. Heap, not stack: too large for the task stacks.
  const std::unique_ptr<ExtrasState> candidate(new (std::nothrow) ExtrasState());
  if (!candidate) return DecodeStatus::OutOfMemory;
  Reader reader(data + EXTRAS_HEADER_BYTES);
  visitFields(reader, *candidate, version);
  if (reader.offset() != payloadBytes) return DecodeStatus::Invalid;
  if (!validateExtrasState(*candidate)) return DecodeStatus::Invalid;

  output = *candidate;
  sequence = fileSequence;
  return DecodeStatus::Ok;
}

bool decodeNewerExtrasHeader(const uint8_t* header, uint32_t& sequence) {
  for (size_t index = 0; index < 4; ++index) {
    if (header[index] != MAGIC[index]) return false;
  }
  if (header[4] <= EXTRAS_STORE_VERSION) return false;
  sequence = read32(header, 7);
  return true;
}

}  // namespace pokemon::extras

#endif
