#pragma once

#include <PokemonGame.h>
#include <PokemonStoreCodec.h>

#include <cstddef>
#include <cstdint>
#include <span>

namespace pokemon {

enum class StoreBeginResult : uint8_t {
  Empty,
  Ready,
  Corrupt,
  Unsupported,
};

enum class PcOrder : uint8_t {
  CatchDate,
  PokedexNumber,
  Alphabetical,
};

class PokemonStore {
 public:
  // A slot that exists but cannot be read (as opposed to one that reads as
  // damaged) reports Corrupt and leaves the store closed, so that the next call
  // tries again: falling back to the older slot would make the next commit()
  // overwrite the newer save. Only after UNREADABLE_BEGIN_LIMIT calls in a row,
  // counted across restarts, is that slot given up.
  StoreBeginResult begin();
#if defined(CROSSINK_POKEMON_EXTRAS)
  // Extras (Party sleep screen): opens the save for reading only. Unlike
  // begin() it never creates the data directory and never renames a legacy
  // save file, and commit()/reset() stay refused afterwards. Meant for a
  // short-lived local PokemonStore, not the device's shared one.
  StoreBeginResult beginReadOnly();
#endif
  bool isReady() const { return ready_; }
  uint32_t recordCount() const { return ready_ ? activeHeader_.recordCount : 0; }
  // The id a newly-created record should use. NOT recordCount() + 1 - once a
  // record can be removed (RecordMutationKind::Remove), recordCount() drops
  // but existing ids do not shift down, so ids are no longer dense and
  // recordCount() + 1 can collide with a still-live record. highestRecordId_
  // is tracked precisely because of this - see inspectSnapshot()'s own doc
  // comment in the .cpp.
  uint32_t nextRecordId() const { return highestRecordId_ + 1U; }
  bool loadState(PokemonState& output) const;
  bool readRecord(uint32_t recordId, PokemonRecord& output) const;
  // Looks up multiple record ids in a single forward scan of the file,
  // instead of one independent open+scan per id via readRecord() -
  // loadSnapshot()/healPartyOnRead() both used to do exactly that, once per
  // party member (see round 3 audit item
  // 3.1 and round4's item 3.2). recordIds and output must be the same
  // size - returns false (no writes at all) otherwise. A requested id of 0,
  // or one that doesn't exist in the file, leaves that slot's output entry
  // default-constructed (recordId == 0) - the same per-id "not found"
  // contract readRecord() already has, just resolved for every id in one
  // pass instead of N. The overall bool return is about the SCAN itself
  // (store not ready, or a decode error partway through) - a merely-missing
  // id is not a failure and does not stop other ids in the same call from
  // being found; callers check each output[i].recordId individually for
  // that.
  bool readRecords(std::span<const uint32_t> recordIds, std::span<PokemonRecord> output) const;
  bool loadOwnedEvolutionNeeds(OwnedEvolutionNeeds& output) const;
  bool readPcPage(PcOrder order, size_t offset, std::span<PokemonRecord> output, size_t& count) const;
#if defined(CROSSINK_POKEMON_EXTRAS)
  // Extras (traders): every record once, in id order, in one forward scan. The
  // visitor must not use the store. False when the scan stopped on a read error.
  bool visitRecords(void (*visit)(void* context, const PokemonRecord& record), void* context) const;
#endif
  bool commit(const PokemonState& state, const RecordMutation& mutation = {});
  bool reset();

 private:
  static constexpr uint8_t UNREADABLE_BEGIN_LIMIT = 10;

  bool writeSnapshot(const PokemonState& state, const RecordMutation& mutation, bool discardRecords);
  // Counts one more begin() that met an unreadable file; true once there have
  // been enough to stop waiting for it.
  bool giveUpOnUnreadable();
  void clearUnreadableCount();

  SnapshotHeader activeHeader_{};
  uint32_t highestRecordId_ = 0;
  bool activeIsA_ = false;
  bool ready_ = false;
  bool writable_ = false;
  uint8_t unreadableBegins_ = 0;
};

}  // namespace pokemon
