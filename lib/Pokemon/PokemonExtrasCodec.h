#pragma once

// Byte layout of /.crosspoint/pokemon-extras-{a,b}.bin (docs/extras/PLAN.md).
//
//   header   magic "PKEX" (4) | version u8 | payloadBytes u16 | sequence u32
//   payload  the ExtrasState fields, little-endian, in declaration order,
//            fixed-size arrays written in full (see PokemonExtrasCodec.cpp)
//   trailer  CRC32 (PokemonCrc32) over header + payload
//
// Versioning is append-only: a later version only adds fields at the end of
// the payload and bumps `version`; it must still decode every older version
// (missing tail fields take their ExtrasState defaults). This build writes
// version 6 and reads versions 1 to 6. A file with a newer version is
// reported as DecodeStatus::NewerVersion so the store can refuse to overwrite
// it with older data (for example after flashing an older extras build).
//
// History:
//   1  the first eight features
//   2  featureMask high byte (switches 8-15)
//   3  rivalPointWon
//   4  traders
//   5  Safari Zone: counted books, tickets, the open visit
//   6  awards: earned, told, given
//
// Adding version N (each change that appends data raises it by exactly one):
//   1. Set EXTRAS_STORE_VERSION to N.
//   2. Add the new ExtrasState members. Their default must be the right value
//      for a file that does not have them yet.
//   3. Add EXTRAS_PAYLOAD_VN_BYTES (version N-1 plus the new fields), extend
//      extrasPayloadBytes(), and add visitVN() for the new fields only, called
//      after the earlier visitors when version >= N. Never edit an earlier
//      visitor or size.
//   4. A new switch takes the next free featureMask bit. Older files already
//      hold it as On; to start one Off, clear it when decoding version < N.
//   5. In PokemonExtrasCodecTest, keep every older version's fixture and add
//      one for version N-1, written by the encoder before the change.
//   6. The file may grow. From this rule on, a build reads a file of up to
//      EXTRAS_FILE_READ_MAX_BYTES (8192) in full and only the header of a
//      larger one, so it is safe with any larger file from a newer version.
//      Builds up to commit 1d4f438 are safe only up to 2,048 bytes: they treat
//      a larger file as corrupt and would write over it. Never move the magic,
//      version or sequence in the header. A version whose file passes the read
//      limit must raise the limit so that it can read its own file.
//
// The .cpp compiles to nothing unless CROSSINK_POKEMON_EXTRAS is defined.

#include <array>
#include <cstddef>
#include <cstdint>

#include "PokemonExtras.h"

namespace pokemon::extras {

constexpr uint8_t EXTRAS_STORE_VERSION = 6;
constexpr size_t EXTRAS_HEADER_BYTES = 11;
constexpr size_t EXTRAS_CRC_BYTES = 4;

// Version 1 payload, field by field (kept next to the encoder for review):
//   featureMask low byte 1, rngState 4                               =   5
//   eggs: species 2, pages 2, flags 1, misses 1, pendingHatch 4      =  10
//   streaks: remainder 2, milestone 2, day 4                         =   8
//   book boss: count 2, hashes 128x4, heldBoss 2, ribbons 2          = 518
//   kindle: count 1, marks 64x(4+2), noticeMinutes 2                 = 387
//   post-game: passes 1, anchor 4, rematch 13, best 2, seed 4, wins 2 =  26
//   day care: recordId 4, remainder 1                                =   5
//   quests: anchor 4, ids 3, progress 3x2, done 1, rewarded 1        =  15
constexpr size_t EXTRAS_PAYLOAD_V1_BYTES = 5 + 10 + 8 + 518 + 387 + 26 + 5 + 15;  // 974
constexpr size_t EXTRAS_FILE_V1_BYTES = EXTRAS_HEADER_BYTES + EXTRAS_PAYLOAD_V1_BYTES + EXTRAS_CRC_BYTES;  // 989
// Version 2 appends: featureMask high byte 1.
constexpr size_t EXTRAS_PAYLOAD_V2_BYTES = EXTRAS_PAYLOAD_V1_BYTES + 1;  // 975
// Version 3 appends: rivalPointWon 1.
constexpr size_t EXTRAS_PAYLOAD_V3_BYTES = EXTRAS_PAYLOAD_V2_BYTES + 1;  // 976
// Version 4 appends traders: anchor 4, asked record 4, asked species 2,
// offered species 2, offered gender 1, pending 1.
constexpr size_t EXTRAS_PAYLOAD_V4_BYTES = EXTRAS_PAYLOAD_V3_BYTES + 14;  // 990
// Version 5 appends the Safari Zone:
//   books: count 2, hashes 128x4                                      = 514
//   tickets: misses 1, tickets 1                                      =   2
//   visit: balls 1, number 1, species 2, level 1, gender 1, shiny 1,
//          mood 1, pendingRecord 4                                    =  12
constexpr size_t EXTRAS_PAYLOAD_V5_BYTES = EXTRAS_PAYLOAD_V4_BYTES + 514 + 2 + 12;  // 1518
// Version 6 appends the awards: earned 2, told 2, given 2.
constexpr size_t EXTRAS_PAYLOAD_V6_BYTES = EXTRAS_PAYLOAD_V5_BYTES + 6;  // 1524

// The exact payload size of a version this build reads, or 0.
constexpr size_t extrasPayloadBytes(const uint8_t version) {
  if (version == 1) return EXTRAS_PAYLOAD_V1_BYTES;
  if (version == 2) return EXTRAS_PAYLOAD_V2_BYTES;
  if (version == 3) return EXTRAS_PAYLOAD_V3_BYTES;
  if (version == 4) return EXTRAS_PAYLOAD_V4_BYTES;
  if (version == 5) return EXTRAS_PAYLOAD_V5_BYTES;
  if (version == 6) return EXTRAS_PAYLOAD_V6_BYTES;
  return 0;
}

// Size of the file this build writes.
constexpr size_t EXTRAS_FILE_BYTES =
    EXTRAS_HEADER_BYTES + extrasPayloadBytes(EXTRAS_STORE_VERSION) + EXTRAS_CRC_BYTES;  // 1539
static_assert(extrasPayloadBytes(EXTRAS_STORE_VERSION) != 0);
// Largest file the store reads in full. Of a larger one it reads only the header
// (decodeNewerExtrasHeader), to tell a newer build's file from a damaged one.
constexpr size_t EXTRAS_FILE_READ_MAX_BYTES = 8192;
static_assert(EXTRAS_FILE_BYTES <= EXTRAS_FILE_READ_MAX_BYTES);

using ExtrasFileBytes = std::array<uint8_t, EXTRAS_FILE_BYTES>;

enum class DecodeStatus : uint8_t {
  Ok = 0,
  Invalid = 1,       // wrong magic/size/CRC, or the state fails validateExtrasState: treat as empty extras
  NewerVersion = 2,  // written by a newer extras build: keep the file, do not overwrite it
  OutOfMemory = 3,   // says nothing about the file: the store must not treat it as empty
};

// Fails if `sequence` is 0 (reserved for "no valid slot yet") or `state`
// fails validateExtrasState. `output` is untouched on failure.
bool encodeExtrasFile(const ExtrasState& state, uint32_t sequence, ExtrasFileBytes& output);

// Decodes and verifies a file of exactly `size` bytes. On Ok, `output` and
// `sequence` are set; otherwise both are untouched. On NewerVersion,
// `sequence` is still set (header and CRC were valid) so the store can pick
// the newest slot.
DecodeStatus decodeExtrasFile(const uint8_t* data, size_t size, ExtrasState& output, uint32_t& sequence);

// For a file too large to read and CRC-check. True, with `sequence` set, if the
// EXTRAS_HEADER_BYTES at `header` are an extras header of a newer version.
bool decodeNewerExtrasHeader(const uint8_t* header, uint32_t& sequence);

}  // namespace pokemon::extras
