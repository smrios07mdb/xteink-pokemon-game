#include <cstdio>
#include <cstring>
#include <vector>

#include "PokemonCrc32.h"
#include "PokemonExtrasCodec.h"
#include "PokemonExtrasV1Fixture.h"
#include "PokemonExtrasV2Fixture.h"
#include "PokemonExtrasV3Fixture.h"
#include "PokemonExtrasV4Fixture.h"
#include "PokemonExtrasV5Fixture.h"

namespace {

using namespace pokemon::extras;

int failures = 0;

#define CHECK(condition)                                                                \
  do {                                                                                  \
    if (!(condition)) {                                                                 \
      std::fprintf(stderr, "%s:%d check failed: %s\n", __FILE__, __LINE__, #condition); \
      ++failures;                                                                       \
    }                                                                                   \
  } while (false)

uint16_t read16(const uint8_t* bytes, const size_t offset) {
  return static_cast<uint16_t>(bytes[offset] | (bytes[offset + 1] << 8));
}

uint32_t read32(const uint8_t* bytes, const size_t offset) {
  return static_cast<uint32_t>(bytes[offset]) | (static_cast<uint32_t>(bytes[offset + 1]) << 8U) |
         (static_cast<uint32_t>(bytes[offset + 2]) << 16U) | (static_cast<uint32_t>(bytes[offset + 3]) << 24U);
}

void write16(uint8_t* bytes, const size_t offset, const uint16_t value) {
  bytes[offset] = static_cast<uint8_t>(value);
  bytes[offset + 1] = static_cast<uint8_t>(value >> 8U);
}

void write32(uint8_t* bytes, const size_t offset, const uint32_t value) {
  for (size_t index = 0; index < 4; ++index) bytes[offset + index] = static_cast<uint8_t>(value >> (8U * index));
}

// Recomputes the trailing CRC so a test can craft a file that passes the CRC
// check and exercises the checks behind it.
void resign(std::vector<uint8_t>& file) {
  const size_t crcOffset = file.size() - EXTRAS_CRC_BYTES;
  write32(file.data(), crcOffset, pokemon::updatePokemonCrc32(0xFFFFFFFFU, file.data(), crcOffset) ^ 0xFFFFFFFFU);
}

std::vector<uint8_t> toVector(const ExtrasFileBytes& bytes) { return {bytes.begin(), bytes.end()}; }

// Every field set to a distinct, valid, non-default value.
ExtrasState populatedState() {
  ExtrasState s{};
  s.featureMask = 0x5AA5;
  s.rngState = 0x12345678U;
  s.eggSpeciesId = 147;  // Dratini
  s.eggPagesRemaining = 1199;
  s.eggFlags = EGG_FLAG_SHINY;
  s.eggMisses = 2;
  s.pendingHatchRecordId = 0x01020304U;
  s.streakXpRemainderPermille = 750;
  s.lastRewardedStreakMilestone = 14;
  s.lastRewardedStreakDay = 20406;
  s.rewardedBookCount = REWARDED_BOOK_CAPACITY;
  for (size_t index = 0; index < REWARDED_BOOK_CAPACITY; ++index) {
    s.rewardedBookHashes[index] = 0xB0000000U + static_cast<uint32_t>(index);
  }
  s.heldBossSpeciesId = 144;
  s.ribbonCount = 31;
  s.kindleMarkCount = KINDLE_MARK_CAPACITY;
  for (size_t index = 0; index < KINDLE_MARK_CAPACITY; ++index) {
    s.kindleMarks[index] = {0xC0000000U + static_cast<uint32_t>(index), static_cast<uint16_t>(index * 15)};
  }
  s.kindlePendingNoticeMinutes = 42;
  s.battlePasses = 3;
  s.passMinuteAnchor = 8000;
  for (size_t index = 0; index < GYM_REMATCH_COUNT; ++index) s.rematchWins[index] = static_cast<uint8_t>(index + 1);
  s.towerBestStreak = 27;
  s.towerRunSeed = 0xDEADBEEFU;
  s.towerRunWins = 4;
  s.dayCareRecordId = 77;
  s.dayCareMinuteRemainder = 1;
  s.questDayAnchor = 20406;
  s.questIds = {static_cast<uint8_t>(QuestKind::Read60), static_cast<uint8_t>(QuestKind::EggPages100),
                static_cast<uint8_t>(QuestKind::LevelUp)};
  s.questProgress = {60, 100, 0};
  s.questDoneMask = 0x03;
  s.questRewardedMask = 0x01;
  s.rivalPointWon = 3;
  s.tradeMinuteAnchor = 0x00ABCDEFU;
  s.tradeAskedRecordId = 321;
  s.tradeAskedSpeciesId = 64;
  s.tradeOfferedSpeciesId = 65;
  s.tradeOfferedGender = 1;
  s.tradePending = 1;
  s.safariBookCount = SAFARI_BOOK_CAPACITY;
  for (size_t index = 0; index < SAFARI_BOOK_CAPACITY; ++index) {
    s.safariBookHashes[index] = 0xD0000000U + static_cast<uint32_t>(index);
  }
  s.safariMisses = 2;
  s.safariTickets = 9;
  s.safariBalls = 11;
  s.safariNumber = 4;
  s.safariSpeciesId = 148;
  s.safariLevel = 33;
  s.safariGender = 2;
  s.safariShiny = 1;
  s.safariMood = 3;
  s.safariPendingRecordId = 0x0B0C0D0EU;
  s.awardsEarned = 0x0FFF;
  s.awardsTold = 0x0ABD;
  s.awardsGiven = 0x0235;
  return s;
}

// What a file older than version 5 leaves at its default.
void clearVersion5Fields(ExtrasState& s) {
  s.safariBookCount = 0;
  s.safariBookHashes = {};
  s.safariMisses = s.safariTickets = s.safariBalls = s.safariNumber = 0;
  s.safariSpeciesId = 0;
  s.safariLevel = s.safariGender = s.safariShiny = s.safariMood = 0;
  s.safariPendingRecordId = 0;
}

void clearVersion6Fields(ExtrasState& s) { s.awardsEarned = s.awardsTold = s.awardsGiven = 0; }

// populatedState() as a build before version 4 knew it.
ExtrasState populatedStateBeforeTraders() {
  ExtrasState s = populatedState();
  s.tradeMinuteAnchor = 0;
  s.tradeAskedRecordId = 0;
  s.tradeAskedSpeciesId = 0;
  s.tradeOfferedSpeciesId = 0;
  s.tradeOfferedGender = 0;
  s.tradePending = 0;
  clearVersion5Fields(s);
  clearVersion6Fields(s);
  return s;
}

void layoutConstantsAddUp() {
  CHECK(EXTRAS_PAYLOAD_V1_BYTES == 974);
  CHECK(EXTRAS_FILE_V1_BYTES == 989);
  CHECK(EXTRAS_PAYLOAD_V2_BYTES == 975);
  CHECK(EXTRAS_PAYLOAD_V3_BYTES == 976);
  CHECK(EXTRAS_PAYLOAD_V4_BYTES == 990);
  CHECK(EXTRAS_PAYLOAD_V5_BYTES == 1518);
  CHECK(EXTRAS_PAYLOAD_V6_BYTES == 1524);
  CHECK(EXTRAS_FILE_BYTES == 1539);
  CHECK(extrasPayloadBytes(1) == 974);
  CHECK(extrasPayloadBytes(2) == 975);
  CHECK(extrasPayloadBytes(3) == 976);
  CHECK(extrasPayloadBytes(4) == 990);
  CHECK(extrasPayloadBytes(5) == 1518);
  CHECK(extrasPayloadBytes(EXTRAS_STORE_VERSION) == 1524);
  CHECK(extrasPayloadBytes(0) == 0 && extrasPayloadBytes(EXTRAS_STORE_VERSION + 1) == 0);
  CHECK(EXTRAS_FILE_BYTES <= EXTRAS_FILE_READ_MAX_BYTES);
}

void populatedStateRoundTrips() {
  const ExtrasState original = populatedState();
  CHECK(validateExtrasState(original));
  ExtrasFileBytes bytes{};
  CHECK(encodeExtrasFile(original, 7, bytes));

  ExtrasState decoded{};
  uint32_t sequence = 0;
  CHECK(decodeExtrasFile(bytes.data(), bytes.size(), decoded, sequence) == DecodeStatus::Ok);
  CHECK(decoded == original);
  CHECK(sequence == 7);
}

void defaultStateRoundTrips() {
  const ExtrasState original{};
  ExtrasFileBytes bytes{};
  CHECK(encodeExtrasFile(original, 1, bytes));
  ExtrasState decoded = populatedState();  // prove decode overwrites everything
  uint32_t sequence = 0;
  CHECK(decodeExtrasFile(bytes.data(), bytes.size(), decoded, sequence) == DecodeStatus::Ok);
  CHECK(decoded == original);
  CHECK(sequence == 1);
}

// Pins the on-disk layout. If this fails, the format changed: that needs a
// version bump and an append-only change, never an edit to an older version.
void headerAndFieldOffsetsArePinned() {
  const ExtrasState state = populatedState();
  ExtrasFileBytes bytes{};
  CHECK(encodeExtrasFile(state, 0x0A0B0C0DU, bytes));
  const uint8_t* b = bytes.data();
  CHECK(std::memcmp(b, "PKEX", 4) == 0);
  CHECK(b[4] == 6);
  CHECK(read16(b, 5) == 1524);
  CHECK(read32(b, 7) == 0x0A0B0C0DU);

  const size_t p = EXTRAS_HEADER_BYTES;
  CHECK(b[p + 0] == 0xA5);                       // featureMask, low byte
  CHECK(read32(b, p + 1) == 0x12345678U);        // rngState
  CHECK(read16(b, p + 5) == 147);                // eggSpeciesId
  CHECK(read16(b, p + 7) == 1199);               // eggPagesRemaining
  CHECK(b[p + 9] == EGG_FLAG_SHINY);             // eggFlags
  CHECK(b[p + 10] == 2);                         // eggMisses
  CHECK(read32(b, p + 11) == 0x01020304U);       // pendingHatchRecordId
  CHECK(read16(b, p + 15) == 750);               // streakXpRemainderPermille
  CHECK(read16(b, p + 17) == 14);                // lastRewardedStreakMilestone
  CHECK(read32(b, p + 19) == 20406);             // lastRewardedStreakDay
  CHECK(read16(b, p + 23) == 128);               // rewardedBookCount
  CHECK(read32(b, p + 25) == 0xB0000000U);       // rewardedBookHashes[0]
  CHECK(read32(b, p + 25 + 127 * 4) == 0xB000007FU);  // rewardedBookHashes[127]
  CHECK(read16(b, p + 537) == 144);              // heldBossSpeciesId
  CHECK(read16(b, p + 539) == 31);               // ribbonCount
  CHECK(b[p + 541] == 64);                       // kindleMarkCount
  CHECK(read32(b, p + 542) == 0xC0000000U);      // kindleMarks[0].documentHash
  CHECK(read16(b, p + 542 + 63 * 6 + 4) == 945); // kindleMarks[63].highWaterPermille
  CHECK(read16(b, p + 926) == 42);               // kindlePendingNoticeMinutes
  CHECK(b[p + 928] == 3);                        // battlePasses
  CHECK(read32(b, p + 929) == 8000);             // passMinuteAnchor
  CHECK(b[p + 933] == 1 && b[p + 945] == 13);    // rematchWins[0], [12]
  CHECK(read16(b, p + 946) == 27);               // towerBestStreak
  CHECK(read32(b, p + 948) == 0xDEADBEEFU);      // towerRunSeed
  CHECK(read16(b, p + 952) == 4);                // towerRunWins
  CHECK(read32(b, p + 954) == 77);               // dayCareRecordId
  CHECK(b[p + 958] == 1);                        // dayCareMinuteRemainder
  CHECK(read32(b, p + 959) == 20406);            // questDayAnchor
  CHECK(b[p + 963] == 3 && b[p + 964] == 8 && b[p + 965] == 9);  // questIds
  CHECK(read16(b, p + 966) == 60 && read16(b, p + 968) == 100 && read16(b, p + 970) == 0);  // questProgress
  CHECK(b[p + 972] == 0x03);                     // questDoneMask
  CHECK(b[p + 973] == 0x01);                     // questRewardedMask
  CHECK(b[p + 974] == 0x5A);                     // featureMask, high byte (version 2)
  CHECK(b[p + 975] == 3);                        // rivalPointWon (version 3)
  CHECK(read32(b, p + 976) == 0x00ABCDEFU);      // tradeMinuteAnchor (version 4)
  CHECK(read32(b, p + 980) == 321);              // tradeAskedRecordId
  CHECK(read16(b, p + 984) == 64);               // tradeAskedSpeciesId
  CHECK(read16(b, p + 986) == 65);               // tradeOfferedSpeciesId
  CHECK(b[p + 988] == 1 && b[p + 989] == 1);     // tradeOfferedGender, tradePending
  CHECK(read16(b, p + 990) == 128);              // safariBookCount (version 5 from here)
  CHECK(read32(b, p + 992) == 0xD0000000U);      // safariBookHashes[0]
  CHECK(read32(b, p + 1500) == 0xD000007FU);     // safariBookHashes[127]
  CHECK(b[p + 1504] == 2);                       // safariMisses
  CHECK(b[p + 1505] == 9);                       // safariTickets
  CHECK(b[p + 1506] == 11);                      // safariBalls
  CHECK(b[p + 1507] == 4);                       // safariNumber
  CHECK(read16(b, p + 1508) == 148);             // safariSpeciesId
  CHECK(b[p + 1510] == 33);                      // safariLevel
  CHECK(b[p + 1511] == 2);                       // safariGender
  CHECK(b[p + 1512] == 1);                       // safariShiny
  CHECK(b[p + 1513] == 3);                       // safariMood
  CHECK(read32(b, p + 1514) == 0x0B0C0D0EU);     // safariPendingRecordId
  CHECK(read16(b, p + 1518) == 0x0FFF);       // awardsEarned (version 6)
  CHECK(read16(b, p + 1520) == 0x0ABD);       // awardsTold
  CHECK(read16(b, p + 1522) == 0x0235);       // awardsGiven
}

// A file the version 1 build wrote: every value and switch comes back, and the
// switches it never had start On.
void aVersion1FileKeepsEveryValueAndSwitch() {
  CHECK(EXTRAS_V1_FIXTURE[4] == 1);
  CHECK(sizeof(EXTRAS_V1_FIXTURE) == EXTRAS_FILE_V1_BYTES);

  ExtrasState expected = populatedStateBeforeTraders();
  expected.featureMask = 0xFFA5;  // the file's 0xA5, then eight new switches On
  expected.rivalPointWon = 0;     // not in the file
  ExtrasState decoded{};
  uint32_t sequence = 0;
  CHECK(decodeExtrasFile(EXTRAS_V1_FIXTURE, sizeof(EXTRAS_V1_FIXTURE), decoded, sequence) == DecodeStatus::Ok);
  CHECK(decoded == expected);
  CHECK(sequence == 7);

  // Writing it again as the current version changes nothing.
  ExtrasFileBytes upgraded{};
  CHECK(encodeExtrasFile(decoded, sequence + 1, upgraded));
  ExtrasState reread{};
  CHECK(decodeExtrasFile(upgraded.data(), upgraded.size(), reread, sequence) == DecodeStatus::Ok);
  CHECK(reread == expected);
}

// A file the version 2 build wrote: everything comes back, no rival battle won.
void aVersion2FileKeepsEveryValueAndSwitch() {
  CHECK(EXTRAS_V2_FIXTURE[4] == 2);
  ExtrasState expected = populatedStateBeforeTraders();
  expected.rivalPointWon = 0;
  ExtrasState decoded{};
  uint32_t sequence = 0;
  CHECK(decodeExtrasFile(EXTRAS_V2_FIXTURE, sizeof(EXTRAS_V2_FIXTURE), decoded, sequence) == DecodeStatus::Ok);
  CHECK(decoded == expected);
  CHECK(sequence == 7);
}

// A file the version 3 build wrote: everything comes back, no trader yet.
void aVersion3FileKeepsEveryValueAndSwitch() {
  CHECK(EXTRAS_V3_FIXTURE[4] == 3);
  ExtrasState decoded{};
  uint32_t sequence = 0;
  CHECK(decodeExtrasFile(EXTRAS_V3_FIXTURE, sizeof(EXTRAS_V3_FIXTURE), decoded, sequence) == DecodeStatus::Ok);
  CHECK(decoded == populatedStateBeforeTraders());
  CHECK(sequence == 7);
}

// A file the version 4 build wrote: everything comes back, and no tickets.
void aVersion4FileKeepsEveryValueAndSwitch() {
  CHECK(EXTRAS_V4_FIXTURE[4] == 4);
  ExtrasState expected = populatedState();
  clearVersion5Fields(expected);
  clearVersion6Fields(expected);
  ExtrasState decoded{};
  uint32_t sequence = 0;
  CHECK(decodeExtrasFile(EXTRAS_V4_FIXTURE, sizeof(EXTRAS_V4_FIXTURE), decoded, sequence) == DecodeStatus::Ok);
  CHECK(decoded == expected);
  CHECK(sequence == 7);
}

// A file the version 5 build wrote: everything comes back, no award yet.
void aVersion5FileKeepsEveryValueAndSwitch() {
  CHECK(EXTRAS_V5_FIXTURE[4] == 5);
  ExtrasState expected = populatedState();
  clearVersion6Fields(expected);
  ExtrasState decoded{};
  uint32_t sequence = 0;
  CHECK(decodeExtrasFile(EXTRAS_V5_FIXTURE, sizeof(EXTRAS_V5_FIXTURE), decoded, sequence) == DecodeStatus::Ok);
  CHECK(decoded == expected);
  CHECK(sequence == 7);
}

void everyVersion1SwitchByteIsKept() {
  for (int byte = 0; byte <= 0xFF; ++byte) {
    std::vector<uint8_t> file(EXTRAS_V1_FIXTURE, EXTRAS_V1_FIXTURE + sizeof(EXTRAS_V1_FIXTURE));
    file[EXTRAS_HEADER_BYTES] = static_cast<uint8_t>(byte);
    resign(file);
    ExtrasState decoded{};
    uint32_t sequence = 0;
    CHECK(decodeExtrasFile(file.data(), file.size(), decoded, sequence) == DecodeStatus::Ok);
    CHECK(decoded.featureMask == (0xFF00 | byte));
    for (uint8_t index = 0; index < FEATURE_CAPACITY; ++index) {
      const bool expected = index >= 8 || ((byte >> index) & 1) != 0;
      CHECK(isFeatureEnabled(decoded, static_cast<Feature>(index)) == expected);
    }
  }
}

// A switch added later reads On from a file written today.
void unusedSwitchesAreStoredOn() {
  ExtrasState state{};
  for (uint8_t index = 0; index < FEATURE_COUNT; ++index) {
    setFeatureEnabled(state, static_cast<Feature>(index), false);
  }
  ExtrasFileBytes bytes{};
  CHECK(encodeExtrasFile(state, 1, bytes));
  CHECK(bytes[EXTRAS_HEADER_BYTES] == 0x00);
  CHECK(bytes[EXTRAS_HEADER_BYTES + 974] == 0xC0);  // switches 8 to 13 are off; 14 and 15 are unused
}

void encodeRejectsZeroSequenceAndInvalidState() {
  const ExtrasFileBytes sentinel = [] {
    ExtrasFileBytes bytes{};
    bytes.fill(0xEE);
    return bytes;
  }();
  ExtrasFileBytes bytes = sentinel;
  CHECK(!encodeExtrasFile(ExtrasState{}, 0, bytes));
  CHECK(bytes == sentinel);

  ExtrasState invalid{};
  invalid.battlePasses = 9;
  CHECK(!encodeExtrasFile(invalid, 1, bytes));
  CHECK(bytes == sentinel);
}

void everySingleBitFlipIsRejected() {
  ExtrasFileBytes bytes{};
  CHECK(encodeExtrasFile(populatedState(), 3, bytes));
  int accepted = 0;
  for (size_t byte = 0; byte < bytes.size(); ++byte) {
    for (int bit = 0; bit < 8; ++bit) {
      ExtrasFileBytes corrupt = bytes;
      corrupt[byte] = static_cast<uint8_t>(corrupt[byte] ^ (1U << bit));
      ExtrasState decoded{};
      uint32_t sequence = 0;
      if (decodeExtrasFile(corrupt.data(), corrupt.size(), decoded, sequence) == DecodeStatus::Ok) ++accepted;
    }
  }
  CHECK(accepted == 0);
}

void truncatedOrPaddedFilesAreRejected() {
  ExtrasFileBytes bytes{};
  CHECK(encodeExtrasFile(populatedState(), 3, bytes));
  ExtrasState decoded{};
  uint32_t sequence = 0;
  CHECK(decodeExtrasFile(bytes.data(), bytes.size() - 1, decoded, sequence) == DecodeStatus::Invalid);
  CHECK(decodeExtrasFile(bytes.data(), 0, decoded, sequence) == DecodeStatus::Invalid);
  CHECK(decodeExtrasFile(nullptr, bytes.size(), decoded, sequence) == DecodeStatus::Invalid);

  std::vector<uint8_t> padded = toVector(bytes);
  padded.push_back(0);
  CHECK(decodeExtrasFile(padded.data(), padded.size(), decoded, sequence) == DecodeStatus::Invalid);
  CHECK(sequence == 0);
}

void wrongMagicOrZeroVersionOrZeroSequenceIsRejectedEvenWithAValidCrc() {
  ExtrasFileBytes bytes{};
  CHECK(encodeExtrasFile(ExtrasState{}, 5, bytes));

  std::vector<uint8_t> magic = toVector(bytes);
  magic[0] = 'X';
  resign(magic);
  std::vector<uint8_t> version = toVector(bytes);
  version[4] = 0;
  resign(version);
  std::vector<uint8_t> sequenceZero = toVector(bytes);
  write32(sequenceZero.data(), 7, 0);
  resign(sequenceZero);

  for (const auto* file : {&magic, &version, &sequenceZero}) {
    ExtrasState decoded{};
    uint32_t sequence = 0;
    CHECK(decodeExtrasFile(file->data(), file->size(), decoded, sequence) == DecodeStatus::Invalid);
  }
}

void aCrcValidButInvalidStateLeavesOutputUntouched() {
  ExtrasFileBytes bytes{};
  CHECK(encodeExtrasFile(ExtrasState{}, 5, bytes));
  std::vector<uint8_t> file = toVector(bytes);
  file[EXTRAS_HEADER_BYTES + 928] = 4;  // battlePasses above the cap of 3
  resign(file);

  const ExtrasState before = populatedState();
  ExtrasState decoded = before;
  uint32_t sequence = 99;
  CHECK(decodeExtrasFile(file.data(), file.size(), decoded, sequence) == DecodeStatus::Invalid);
  CHECK(decoded == before);
  CHECK(sequence == 99);
}

void aNewerVersionIsReportedNotDecoded() {
  // A future version with 8 more payload bytes appended.
  ExtrasFileBytes bytes{};
  CHECK(encodeExtrasFile(populatedState(), 41, bytes));
  std::vector<uint8_t> file(bytes.begin(), bytes.end() - EXTRAS_CRC_BYTES);
  file[4] = EXTRAS_STORE_VERSION + 1;
  write16(file.data(), 5, static_cast<uint16_t>(extrasPayloadBytes(EXTRAS_STORE_VERSION) + 8));
  for (int extra = 0; extra < 8; ++extra) file.push_back(0x5A);
  file.resize(file.size() + EXTRAS_CRC_BYTES);
  resign(file);

  const ExtrasState before{};
  ExtrasState decoded = before;
  uint32_t sequence = 0;
  CHECK(decodeExtrasFile(file.data(), file.size(), decoded, sequence) == DecodeStatus::NewerVersion);
  CHECK(decoded == before);
  CHECK(sequence == 41);

  // A newer version with a bad CRC is just corrupt.
  file[20] ^= 0x01;
  sequence = 0;
  CHECK(decodeExtrasFile(file.data(), file.size(), decoded, sequence) == DecodeStatus::Invalid);
  CHECK(sequence == 0);
}

void aKnownVersionWithTheWrongPayloadLengthIsRejected() {
  ExtrasFileBytes bytes{};
  CHECK(encodeExtrasFile(ExtrasState{}, 5, bytes));
  std::vector<uint8_t> current(bytes.begin(), bytes.end() - EXTRAS_CRC_BYTES);
  std::vector<uint8_t> version1(EXTRAS_V1_FIXTURE, EXTRAS_V1_FIXTURE + sizeof(EXTRAS_V1_FIXTURE) - EXTRAS_CRC_BYTES);
  std::vector<uint8_t> version2(EXTRAS_V2_FIXTURE, EXTRAS_V2_FIXTURE + sizeof(EXTRAS_V2_FIXTURE) - EXTRAS_CRC_BYTES);
  std::vector<uint8_t> version3(EXTRAS_V3_FIXTURE, EXTRAS_V3_FIXTURE + sizeof(EXTRAS_V3_FIXTURE) - EXTRAS_CRC_BYTES);
  std::vector<uint8_t> version4(EXTRAS_V4_FIXTURE, EXTRAS_V4_FIXTURE + sizeof(EXTRAS_V4_FIXTURE) - EXTRAS_CRC_BYTES);
  std::vector<uint8_t> version5(EXTRAS_V5_FIXTURE, EXTRAS_V5_FIXTURE + sizeof(EXTRAS_V5_FIXTURE) - EXTRAS_CRC_BYTES);
  for (std::vector<uint8_t> file : {current, version1, version2, version3, version4, version5}) {
    write16(file.data(), 5, static_cast<uint16_t>(read16(file.data(), 5) + 2));
    file.push_back(0);
    file.push_back(0);
    file.resize(file.size() + EXTRAS_CRC_BYTES);
    resign(file);
    ExtrasState decoded{};
    uint32_t sequence = 0;
    CHECK(decodeExtrasFile(file.data(), file.size(), decoded, sequence) == DecodeStatus::Invalid);
  }
}

void encodingIsDeterministic() {
  ExtrasFileBytes first{};
  ExtrasFileBytes second{};
  CHECK(encodeExtrasFile(populatedState(), 12, first));
  CHECK(encodeExtrasFile(populatedState(), 12, second));
  CHECK(first == second);
  ExtrasFileBytes nextSequence{};
  CHECK(encodeExtrasFile(populatedState(), 13, nextSequence));
  CHECK(first != nextSequence);
}

}  // namespace

int main() {
  layoutConstantsAddUp();
  populatedStateRoundTrips();
  defaultStateRoundTrips();
  headerAndFieldOffsetsArePinned();
  aVersion1FileKeepsEveryValueAndSwitch();
  aVersion2FileKeepsEveryValueAndSwitch();
  aVersion3FileKeepsEveryValueAndSwitch();
  aVersion4FileKeepsEveryValueAndSwitch();
  aVersion5FileKeepsEveryValueAndSwitch();
  everyVersion1SwitchByteIsKept();
  unusedSwitchesAreStoredOn();
  encodeRejectsZeroSequenceAndInvalidState();
  everySingleBitFlipIsRejected();
  truncatedOrPaddedFilesAreRejected();
  wrongMagicOrZeroVersionOrZeroSequenceIsRejectedEvenWithAValidCrc();
  aCrcValidButInvalidStateLeavesOutputUntouched();
  aNewerVersionIsReportedNotDecoded();
  aKnownVersionWithTheWrongPayloadLengthIsRejected();
  encodingIsDeterministic();
  if (failures == 0) std::printf("PokemonExtrasCodecTest: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
