#pragma once

#include <PokemonBattle.h>
#include <PokemonTracker.h>

#include <array>
#include <string_view>

#include "PokemonBattleStore.h"
#include "PokemonHallOfFameStore.h"
#include "PokemonIvEvStore.h"
#include "PokemonMovesetStore.h"
#include "PokemonStore.h"
#if defined(CROSSINK_POKEMON_EXTRAS)
#include <PokemonExtrasAwards.h>
#include <PokemonExtrasBoss.h>
#include <PokemonExtrasEggs.h>
#include <PokemonExtrasKindle.h>
#include <PokemonExtrasPostGame.h>
#include <PokemonExtrasRival.h>
#include <PokemonExtrasQuests.h>
#include <PokemonExtrasRules.h>
#include <PokemonExtrasSafari.h>
#include <PokemonExtrasTrade.h>
#include <PokemonExtrasWaiting.h>
#endif

namespace pokemon {

// The PC Box's own capacity - distinct from (and much smaller than)
// PokemonStore's total-record hard ceiling of 1024 (see
// PokemonService::resolveEncounter()'s own comment). POKEMON_IVEV_MAX_ENTRIES
// (PokemonIvEvStoreCodec.h) is deliberately this value PLUS PARTY_SIZE (518,
// not 512) - the true maximum number of simultaneously-live records is
// PARTY_SIZE in the party plus this many in the Box, since the catch gate
// only blocks once BOTH are full - so every live record always has room for
// a persisted IV/EV entry.
constexpr uint32_t PC_BOX_MAX_RECORDS = 512;

// The one place the "catch has nowhere to go" rule lives: a catch is only
// blocked once BOTH the party is full and the Box is at its cap (a full Box
// never blocks catching into an empty party slot). `totalRecords` counts every
// owned record, party included. resolveEncounter() enforces it; the battle UI
// calls the same function before spending a Ball so the two can never drift.
constexpr bool catchBlockedByFullBox(const size_t partyCount, const size_t totalRecords) {
  return partyCount >= PARTY_SIZE && totalRecords >= partyCount && totalRecords - partyCount >= PC_BOX_MAX_RECORDS;
}

enum class TeachMoveOutcome : uint8_t {
  Learned,
  AlreadyKnown,
  Incompatible,  // this species can't learn moveId via TM/HM at all (canLearnViaMachine == false)
  MovesetFull,   // caller must retry with a replaceSlot in [0, BATTLE_MOVE_SLOTS)
  Failed,
};

// Ether/Max Ether restore one move's PP (the player picks it), unlike
// Elixir/Max Elixir which restore every move.
constexpr bool restoresSingleMovePp(const uint8_t itemId) { return itemId == 25 || itemId == 26; }

struct ConsumableUse {
  // The move slot an Ether/Max Ether restores; required for those two, ignored otherwise.
  int moveSlot = -1;
  // Confusion is volatile: it only matters on the Pokemon currently fighting.
  // Anywhere else a persisted Confusion is stale, so it is dropped rather than
  // letting a Full Heal be spent "curing" it.
  bool confusionIsLive = false;
};

enum class UseConsumableOutcome : uint8_t {
  Applied,
  NotApplicable,
  Failed,
};

enum class ServiceStatus : uint8_t {
  Ok,
  Empty,
  AlreadyStarted,
  Invalid,
  NotFound,
  PartyFull,
  LastPokemon,
  NotApplicable,
  StorageError,
  // The party is full AND the PC Box is at its own PC_BOX_MAX_RECORDS cap -
  // there's nowhere left to put a new catch. Distinct from PartyFull (an
  // unrelated party-management error) so the UI can show a dedicated
  // "release some Pokemon first" message instead of a generic one.
  BoxFull,
};

struct PokemonSnapshot {
  PokemonState state{};
  std::array<PokemonRecord, PARTY_SIZE> party{};
  uint32_t ownedCount = 0;
  uint8_t partyCount = 0;
};

struct PokemonDashboardSnapshot {
  PokemonRecord leader{};
  PendingEvent pending{};
  DashboardNotice notice = DashboardNotice::None;
#if defined(CROSSINK_POKEMON_EXTRAS)
  extras::WaitingSet waiting = 0;  // the word next to the "!"
#endif
};

class PokemonService {
 public:
  PokemonService(PokemonStore& store, PokemonBattleStore& battleStore, PokemonIvEvStore& ivEvStore,
                 PokemonHallOfFameStore& hallOfFameStore, RandomSource random)
      : store_(store),
        battleStore_(battleStore),
        ivEvStore_(ivEvStore),
        hallOfFameStore_(hallOfFameStore),
        random_(random),
        tracker_(&PokemonService::creditFromTracker, this) {}

  bool beginReadingSession();
  void setBookProgressPercent(uint8_t percent);
  void onSuccessfulPageTurn(uint32_t nowMs);
  void checkpointIfDue(uint32_t nowMs);
  void flushOnExit(uint32_t nowMs);
  // Seconds of reading credited in the open session (0 with none open): the
  // simulator smoke test checks the reader really feeds the game.
  uint32_t sessionCreditedSeconds() const { return readingSessionActive_ ? tracker_.creditedSeconds() : 0; }

  bool creditMinutes(uint16_t minutes, uint8_t bookProgressPercent);

  ServiceStatus loadSnapshot(PokemonSnapshot& output);
  ServiceStatus createStarter(uint16_t speciesId, Gender gender, std::string_view nickname);
  ServiceStatus readRecord(uint32_t recordId, PokemonRecord& output);
  ServiceStatus renamePokemon(uint32_t recordId, std::string_view nickname);
  ServiceStatus movePartyMember(uint8_t fromSlot, uint8_t toSlot);
  ServiceStatus depositPokemon(uint32_t recordId);
  ServiceStatus withdrawPokemon(uint32_t recordId);
  // Permanently deletes a PC Box Pokemon (see pokemon::releaseRecord() for
  // the full rejection rules - party members and, indirectly, the leader
  // are never eligible). Also best-effort frees its battle-store and IV/EV
  // slots. NotApplicable if it's in the party or the pure-logic layer
  // otherwise rejects it; NotFound if recordId doesn't exist at all.
  ServiceStatus releasePokemon(uint32_t recordId);
  // Marks a species "seen" in the Pokedex directly - wild encounters
  // already do this the moment the encounter is generated
  // (finalizeEncounter(), before battle even starts), but a gym/Elite
  // Four/Champion trainer's fixed roster has no equivalent earlier step,
  // so PokemonActivity::setupBattleOpponent() calls this instead. A no-op
  // (still ServiceStatus::Ok) if the species is already marked.
  ServiceStatus markSpeciesSeen(uint16_t speciesId);
  ServiceStatus loadDashboardSnapshot(PokemonDashboardSnapshot& output);
  ServiceStatus readPcPage(PcOrder order, size_t offset, std::span<PokemonRecord> output, size_t& count);
  // `battleIvs`, when given, are the IVs the wild Pokemon fought with; a catch keeps
  // them instead of rolling new ones, so its stats don't change the moment it's caught.
  ServiceStatus resolveEncounter(EncounterChoice choice, uint32_t& caughtRecordId,
                                 const std::array<uint8_t, STAT_COUNT>* battleIvs = nullptr);
  ServiceStatus acknowledgeItem();
  // Ends the front Trainer event (PendingEventKind::Trainer) after its
  // battle, or when the player declines it. A won battle leaves an item
  // (grantTrainerReward()) in the bag in the same write; `rewardItemId` is
  // that item, or 0. `finisherRecordId`, the Pokemon that won the battle, gets
  // ROAD_TRAINER_VICTORY_XP in that same write, so a trainer that is still
  // waiting has never paid out yet.
  ServiceStatus resolveTrainer(bool won, uint8_t& rewardItemId, uint32_t finisherRecordId = 0);
  // Empties the "items received" summary once the player has seen it
  // (NotApplicable when it was already empty).
  ServiceStatus clearReceivedItems();
  ServiceStatus resolveEvolution(EvolutionChoice choice);
  // Resolves the front MoveLearn event (PendingEventKind::MoveLearn):
  // replaceSlot in [0, BATTLE_MOVE_SLOTS) teaches the move into that slot,
  // overwriting whatever was there; any other value (e.g. -1) skips
  // learning it. Either way, the pending event is dequeued.
  ServiceStatus resolveMoveLearn(int replaceSlot);
  ServiceStatus setEvolutionPrompts(uint32_t recordId, bool enabled);
  ServiceStatus useEvolutionItem(uint32_t recordId, EvolutionItem item);
  ServiceStatus reset();

  // Bag (items 7..POKEMON_ITEM_ID_MAX; the 6 evolution stones/Link Cable
  // stay reachable through readRecord()'s PokemonState.itemCounts as
  // before). Decrements by 1 (e.g. using a Potion or a TM); returns
  // NotApplicable if the item id is out of range or its count is already 0.
  ServiceStatus consumeBagItem(uint8_t itemId);

  // Gym/Elite Four progress. gymIndex is 1-8 for the gyms in challenge
  // order, 9-GYM_COUNT for the Elite Four. Enforces the linear unlock rule:
  // gym N requires gyms 1..N-1 already defeated; an Elite Four member
  // requires all 8 gym bits set. Badges are a display-only achievement -
  // this does not touch XP, encounter odds, or any PokemonGame.cpp rule.
  ServiceStatus markGymDefeated(uint8_t gymIndex);

  // Loads `recordId`'s live battle state (moves/PP/HP/status). If the
  // battle store has no entry for it (never fought, or the entry was lost
  // to corruption), synthesizes one from the record's current level and
  // species learnset at full HP/PP with no status, persists it, and
  // returns that - callers never need their own fallback path.
  ServiceStatus loadBattleEntry(uint32_t recordId, BattleRecordEntry& output);
  ServiceStatus saveBattleEntry(const BattleRecordEntry& entry);

  // Read-only lookup of a Pokemon's currently known moveset for display
  // (Summary screen): returns the persisted battle-store entry if one
  // exists, else what it WOULD synthesize to from the record's current
  // level/learnset - unlike loadBattleEntry, this never creates or
  // persists anything, so merely viewing a Pokemon never writes to SD.
  BattleRecordEntry peekBattleMoves(const PokemonRecord& record) const;

  // Teaches moveId to recordId via TM/HM. Checks canLearnViaMachine() first
  // (Stage 12 - a species can only learn the TMs/HMs real Pokemon Red allows,
  // not every move in the game). Learns straight into an empty move slot
  // when there is one; if the moveset is already full (and doesn't already
  // know the move), returns MovesetFull without changing anything - the
  // caller must then ask the player which slot to overwrite and retry with
  // replaceSlot in [0, BATTLE_MOVE_SLOTS) (Stage 12; mirrors resolveMoveLearn's
  // two-call shape).
  TeachMoveOutcome teachMove(uint32_t recordId, uint8_t moveId, int replaceSlot = -1);

  // Manual evolution through an already-met Level rule, without waiting for a
  // queued prompt. NotApplicable if the Pokemon has no such rule available.
  ServiceStatus evolveNow(uint32_t recordId);

  // Same operation as teachMove(), but also spends `itemId` from the bag as
  // part of it: resolves whether the move can be learned (and into which
  // slot) first, without writing anything, THEN consumes the item, THEN
  // writes the moveset - only ever spending the TM/HM once the move is known
  // to be learnable. AlreadyKnown/Incompatible/MovesetFull are all returned
  // with nothing consumed, same as teachMove(). If the moveset write still
  // fails after the item was spent (round 8 audit item C - a caller doing
  // teachMove() then a separate consumeBagItem() could keep the learned move
  // even if that second write failed), the item is handed back and Failed is
  // returned - same reasoning as usePpUp()/useVitamin().
  TeachMoveOutcome teachMoveAndConsumeItem(uint32_t recordId, uint8_t moveId, uint8_t itemId, int replaceSlot = -1);

  // Player-driven moveset management (Party > Actions > Moves): overwrites
  // one move slot with moveId unconditionally, at full PP. The caller (the
  // Moveset UI) is responsible for only ever offering moves the Pokemon can
  // actually learn (its own learnset, at or below its current level) and
  // that aren't already known in another slot - unlike teachMove/
  // resolveMoveLearn there is no AlreadyKnown/MovesetFull check here, since
  // the UI's own move-picker list already excludes both cases by construction.
  ServiceStatus learnMoveIntoSlot(uint32_t recordId, uint8_t slot, uint8_t moveId);

  // Clears one move slot to empty (Stage 12 - the Moveset screen's "Forget").
  // Refuses to clear a Pokemon's last remaining move (NotApplicable) - a
  // Pokemon always has at least one move in the real games too.
  ServiceStatus forgetMove(uint32_t recordId, uint8_t slot);

  // PP Up: raises `slot`'s max PP (see maxPpFor() in PokemonBattle.h),
  // 20% of the move's base PP per use, up to 3 uses. Returns NotApplicable
  // if the slot is empty or already at 3 uses (the caller should not have
  // offered it in that case, but this is checked regardless). If the slot's
  // current PP was already at its old max, it's topped up to the new max too
  // (a full move stays full); otherwise current PP is left untouched -
  // matches the real games exactly.
  ServiceStatus applyPpUp(uint32_t recordId, uint8_t slot);

  // Spends one PP Up from the bag and applies it to `slot` as one operation:
  // checks the slot can take it (NotApplicable, nothing written, if not),
  // consumes the item, then applies. The order matters - applying first and
  // consuming second meant a failed second write kept the boost without
  // spending the item. If the apply write fails after the item was consumed,
  // the item is handed back (best effort) and StorageError is returned.
  ServiceStatus usePpUp(uint32_t recordId, uint8_t slot);

  // Spends one EV vitamin (itemId in VITAMIN_ITEM_ID_FIRST..LAST) on recordId:
  // +VITAMIN_EV_PER_USE to the matching stat's EV (HP Up -> HP, Protein ->
  // Attack, Iron -> Defense, Calcium -> Special, Carbos -> Speed), capped at
  // 255. Returns NotApplicable, with nothing consumed, once that stat's EV is
  // already at VITAMIN_EV_CAP or more (battles can still push it higher).
  // Same order as usePpUp(): check, consume the item, apply, and hand the item
  // back if the apply write fails.
  ServiceStatus useVitamin(uint32_t recordId, uint8_t itemId);

  // Uses one Medicine-pocket item (ItemCategory::Medicine/StatusCure/
  // PPRestore/Candy - the "Bag > Medicine" category; Stone/Ball/Machine
  // items go through useEvolutionItem/teachMove/attemptBattleCatch
  // instead) on recordId. Medicine heals HP by effectValue and cures
  // curesAilment if set; StatusCure only cures; PPRestore restores
  // effectValue PP to every known move slot (Gen1's Ether/Elixir split by
  // single-vs-all move isn't modeled - both simply top up every slot, a
  // deliberate simplification); Candy adds one level's worth of XP and
  // may itself queue a MoveLearn event exactly like reading credit does,
  // but does NOT check for evolution (that only runs inside
  // creditMinutes() - a Candy-earned evolution is caught on the very next
  // reading credit instead of duplicating that private check here).
  // Returns NotApplicable when the item would have no effect (already at
  // full HP/PP, no matching status, already level 100) without consuming
  // anything. Does NOT itself touch the bag - UI callers that need the item
  // actually spent should use useConsumableAndConsumeItem() instead, which
  // gets the check/consume/apply ordering right; this bare version stays
  // around for callers (mid-battle item use, tests) that manage the bag
  // decrement themselves for other reasons.
  // `use` carries the two per-use details a few items need (see ConsumableUse).
  UseConsumableOutcome useConsumable(uint32_t recordId, uint8_t itemId, ConsumableUse use = {});

  // Same effect as useConsumable(), but also spends `itemId` from the bag as
  // part of it, in the right order: checks whether the item would have any
  // effect first (nothing written), THEN consumes the item, THEN applies the
  // effect - only ever spending the item once it's known to do something.
  // NotApplicable/Failed from that first check leaves the bag untouched. If
  // the effect's own write still fails after the item was spent (round 8
  // audit item C - a caller doing useConsumable() then a separate
  // consumeBagItem() could keep the healed HP/cured status/leveled-up Candy
  // even if that second write failed), the item is handed back and Failed is
  // returned - same reasoning as usePpUp()/useVitamin().
  UseConsumableOutcome useConsumableAndConsumeItem(uint32_t recordId, uint8_t itemId, ConsumableUse use = {});

  // Thin wrappers around the pure engine (PokemonBattle.h) using this
  // service's own RandomSource, so the UI layer never touches RNG directly -
  // consistent with how every PokemonGame.cpp rule is only ever invoked
  // through a PokemonService method.
  BattleTurnResult resolveBattleTurn(BattleCombatant& player, BattleCombatant& opponent, uint8_t playerMoveSlot,
                                     bool wildEncounter = false);
  // For a voluntary switch or mid-battle item use - both cost the whole
  // turn in Gen 1 (no Speed check), so only the opponent acts.
  BattleTurnResult resolveOpponentOnlyTurn(BattleCombatant& player, BattleCombatant& opponent);
  // Mirror image: the OPPONENT spent its turn on a trainer-AI heal or
  // voluntary switch, so only the player's own chosen move resolves.
  BattleTurnResult resolvePlayerOnlyTurn(BattleCombatant& player, BattleCombatant& opponent, uint8_t playerMoveSlot);
  bool attemptBattleCatch(const BattleCombatant& wild, BallKind ball);
  // Wild-battle-only run-away odds (see attemptRun()'s doc comment in
  // PokemonBattle.h) - a gym/Elite Four/Champion RUN is always an
  // unconditional forfeit at the UI layer and never calls this.
  bool attemptRunFromBattle(const BattleCombatant& player, const BattleCombatant& opponent, uint8_t attemptCount);
  // A gym/Elite Four/Champion trainer's fixed roster carries no gender of
  // its own (unlike a wild encounter's PendingEvent, already rolled at
  // encounter time) - rolls one by the species' real gender ratio so the
  // Battle HUD can still show it. Falls back to Gender::Unknown (shown as
  // nothing) if speciesId is invalid.
  Gender rollGenderFor(uint16_t speciesId);
  // A fresh, unpersisted IV roll for a wild encounter's own BattleCombatant
  // at fight time - a successful catch keeps it (resolveEncounter()'s
  // `battleIvs`). `shiny` selects rollShinyIvSet() (12-15
  // per stat) instead of the normal 0-15 roll.
  std::array<uint8_t, STAT_COUNT> rollWildIv(bool shiny = false);
  // Grants battleVictoryXp(opponentLevel, its own level) to recordId (the
  // Pokemon active when the battle was won), capped at MAXIMUM_TOTAL_XP same
  // as reading credit, and queues any move newly available from the level(s)
  // gained - a no-op for the XP/level part (still ServiceStatus::Ok) once
  // already at level 100. Also accumulates EVs from opponentSpeciesId's
  // per-stat EV yield (BaseStats::evHp/.../evSpeed), saturating at 255 per
  // stat - this part is NOT gated by the level-100 XP cap, matching how EVs
  // and XP are independent quantities in the real games. `evOnly` (a road
  // trainer's Pokemon, whose XP comes once per battle via awardFixedXp())
  // grants the EVs alone.
  ServiceStatus awardBattleXp(uint32_t recordId, uint8_t opponentLevel, bool evOnly,
                             uint16_t opponentSpeciesId);
  // Ends the front Encounter event after its Pokemon was knocked out: clears it
  // and grants the fighter's XP in one write, then the EVs. An encounter that
  // is still waiting after a failed write has never paid out yet.
  ServiceStatus finishWildKnockout(uint32_t fighterRecordId, uint8_t opponentLevel, uint16_t opponentSpeciesId);
  // Same for a caught one: resolveEncounter(Catch), and only then the XP/EVs.
  ServiceStatus finishWildCatch(uint32_t fighterRecordId, uint8_t opponentLevel, uint16_t opponentSpeciesId,
                                const std::array<uint8_t, STAT_COUNT>& battleIvs, uint32_t& caughtRecordId);
  // Grants a fixed amount of XP to recordId with the same level-up handling
  // as awardBattleXp() (moves to learn, evolution prompt, HP raised by the
  // max-HP gain) - a beaten road trainer's ROAD_TRAINER_VICTORY_XP.
  ServiceStatus awardFixedXp(uint32_t recordId, uint32_t xp);

  // A Pokemon's permanent IV/EV pair (see PokemonIvEvStoreCodec.h). Rolls a
  // fresh IV set (EV all 0) and persists it the first time this is called
  // for a given recordId - covers both a brand-new record (just caught/
  // picked as a starter) and backfilling a record created before this
  // mechanic existed (both cases look identical: no side-file entry yet).
  // While the IV/EV file cannot be read, returns an empty entry (recordId 0)
  // and rolls nothing: whether this Pokemon has one is unknown.
  // Best-effort: if persisting the fresh roll fails, the SAME rolled value
  // is still returned and reused on every subsequent call (see
  // pendingIvEvRolls_) rather than rolling a brand new one each time -
  // callers like the Party/Summary screens call this on every render, so
  // re-rolling on every failed attempt showed up as a Pokemon's displayed
  // max HP flickering between values on every redraw once the store's
  // write could genuinely fail under real-device heap pressure (see
  // CHANGELOG v0.18.x). Persistence itself is still retried each call, so
  // it catches up to disk as soon as a write succeeds. `shiny` (pass
  // isRecordShiny(record)) selects rollShinyIvSet() for a brand-new roll
  // instead of the normal one - only matters the very first time a shiny
  // record's IV/EV is looked up, since every later call finds the already-
  // persisted entry regardless of this flag.
  IvEvEntry ensureIvEv(uint32_t recordId, bool shiny = false);
  // True when the stored record is shiny - ensureIvEv() consults this itself so a first-time roll is right even if
  // the caller didn't pass `shiny`.
  bool recordIsShiny(uint32_t recordId);
  // Read-only: never rolls or persists anything, for display/HP-calc paths
  // that must not write just from being looked at (mirrors peekBattleMoves()
  // vs loadBattleEntry()). Returns a zero IV/EV entry if none exists yet -
  // exactly today's pre-this-feature stats, until the record's first real
  // battle/creation calls ensureIvEv() for real.
  IvEvEntry peekIvEv(uint32_t recordId) const;

  // Snapshots the current party (species, nickname, level, gender, shiny -
  // see HallOfFameMember) plus lifetimeMinutes into the Hall of Fame store,
  // the moment the Champion is defeated for the first time. Called only from
  // PokemonActivity::finishGymChallenge() when gymIndex == CHAMPION_GYM_INDEX
  // and the win is real; the gym itself can never be re-fought once
  // defeated, so this should only ever be reachable once per playthrough,
  // but this method is idempotent regardless - a second call is a no-op
  // (NotApplicable, nothing touched) rather than overwriting the frozen
  // snapshot. A party record that fails to read is skipped rather than
  // failing the whole capture (best-effort, matching upsertEntries()'s own
  // one-bad-entry-shouldn't-lose-the-rest philosophy) - vanishingly unlikely
  // right after a real battle win, but there's no reason a transient read
  // glitch here should cost the player their whole Hall of Fame entry.
  ServiceStatus captureHallOfFame();
  // Read-only: never writes. Returns a default (HallOfFameState{}, `cleared`
  // false) if no snapshot has ever been captured - callers check `.cleared`
  // rather than needing a separate "has one" query.
  HallOfFameState peekHallOfFame() const;

#if defined(CROSSINK_POKEMON_EXTRAS)
  // Extras M2 (docs/extras/M2-HOOKS.md), defined in PokemonServiceExtras.cpp.
  // Day Care state lives in the extras file only; none of these three writes
  // the main save.
  //
  // PC Box > a Pokemon > Send to Day Care. `result` says what happened; the
  // status is StorageError only when the extras file could not be written.
  // A slot left holding a record that no longer exists, or one that is back
  // in the Party, is emptied first.
  ServiceStatus sendToDayCare(uint32_t recordId, extras::DayCareSendResult& result);
  // Empties the Day Care slot (NotApplicable when it is already empty).
  ServiceStatus takeFromDayCare();
  // Read-only: the Pokemon in Day Care. False when the slot is empty or its
  // record cannot be read.
  bool readDayCareRecord(PokemonRecord& output);

  // Extras M3 (docs/extras/M3-HOOKS.md), also in PokemonServiceExtras.cpp.
  //
  // Pokemon menu open: hatches a ready egg. Appends it like a catch (SAVE-SAFETY
  // R3) in three commits: extras (intent), main save, extras (done); a crash in
  // between is settled on the next extras use, never two records from one egg.
  // NotApplicable: no egg ready (or Eggs off). BoxFull: Party and PC Box full,
  // the egg waits. Ok: `recordId`/`speciesId` are the new Pokemon.
  ServiceStatus hatchReadyEgg(uint32_t& recordId, uint16_t& speciesId);
  // A forward page turn in the reader. RAM only: counted toward the egg at the
  // next reading-credit checkpoint, never one SD write per page.
  void countExtrasEggPage();
  // Pokemon menu / Quests screen open: chooses or rotates the day's quests
  // (a new day may have begun) and grants the ready rewards of an expired set.
  ServiceStatus refreshDailyQuests();
  // Quests screen > Claim: every ready reward. Extras first, then the bag; a
  // failed bag write puts the rewards back. NotApplicable: nothing ready.
  ServiceStatus claimQuestRewards(extras::QuestRewards& granted);
  // A wild battle won (fainted or caught). Road trainers and gyms are counted
  // inside resolveTrainer() / markGymDefeated().
  void noteWildBattleWon();

  // Extras M4 (docs/extras/M4-HOOKS.md), also in PokemonServiceExtras.cpp.
  // Called through src/pokemon/PokemonExtrasHooks, never from a reader directly.
  //
  // The open book's id (extrasBookHash()) and position, RAM only; hash 0 = no
  // book open. At each credit checkpoint, with Kindle credit on, it keeps the
  // book's high-water mark current so a later sync never credits pages read
  // here (feature 5). Cleared by beginReadingSession() and flushOnExit().
  void setExtrasOpenBook(uint32_t bookHash, uint16_t permille);
  // A synced position was applied (feature 5): extras first (the mark), then
  // the minutes through creditMinutes() in chunks, XP only once the queue is
  // full, then egg pages and the "Read on another device" notice. Never
  // touches the firmware's reading stats (R4). Returns the minutes credited.
  uint16_t creditRemoteReading(const extras::KindleSync& sync);
  // A book went from not-completed to completed (feature 3 and the Safari
  // Zone). Counts it once ever for each, in one extras commit; a qualifying
  // book holds a boss, delivered right away when the queue has room, and may
  // give a Safari ticket. Extras-only until delivery. The result is Book boss's.
  extras::BookFinishResult onExtrasBookFinished(const extras::BookFinish& book);
  // Queues the held boss as an ordinary wild Encounter with its ball reward:
  // extras first (boss taken), then the main save; a failed main commit holds
  // it again. False when nothing was queued (none held, Book boss off, no
  // queue room, no save).
  bool deliverHeldExtrasBoss();
  // Pokemon menu visit, shown once each. The boss message is RAM only (set by
  // onExtrasBookFinished() on BossHeld); the Kindle minutes live in extras.
  bool takeExtrasBossNotice();
  uint16_t takeExtrasKindleNotice();

  // Extras M5 (docs/extras/M5-HOOKS.md), also in PokemonServiceExtras.cpp.
  // battleProgress is only read: a rematch never marks a gym, a badge or the
  // Hall of Fame. Passes accrue in applyExtrasAfterCredit().
  //
  // Gym list > a beaten gym: spends a Battle Pass and saves extras BEFORE the
  // battle (a crash or a forfeit loses the pass, never gives a free fight).
  // NotApplicable: post-game off/locked, gym not beaten, or no pass.
  ServiceStatus beginExtrasRematch(uint8_t gymIndex);
  // A rematch won: the per-gym counter (extras only) and the daily quest
  // trainer win. XP came through the battle flow already. Best effort.
  void noteExtrasRematchWin(uint8_t gymIndex);
  // Battle Tower > Start run: spends a pass, new run seed, saves extras.
  ServiceStatus beginExtrasTowerRun();
  // A tower battle won: extras first (wins, best streak), then `xp` to
  // `recordId` and on every 5th win one trainer item into the bag (main
  // commits), then the party is healed for the next battle. `rewardItemId`
  // 0 = none. A crash after the first commit loses the XP or the item, never
  // doubles them (R6); a win that could not be saved pays nothing.
  ServiceStatus noteExtrasTowerWin(uint32_t recordId, uint32_t xp, extras::TowerWin& win, uint8_t& rewardItemId);
  // A tower loss or Leave: the run ends (best streak kept). `wins` is the
  // run's win count before it ended.
  ServiceStatus endExtrasTowerRun(uint16_t& wins);

  // Extras rival (docs/extras/features/12-rival.md), also in
  // PokemonServiceExtras.cpp. The point he waits at, or 0; memory only. Always
  // 0 when the extras file cannot be written, since a win could not be kept.
  uint8_t extrasRivalPoint(const PokemonState& mainState) const;
  // A rival battle won: extras first (the point), then `xp` to `recordId` and
  // one trainer item, so a crash loses the reward, never doubles it (R6).
  // Badges, the Hall of Fame and the event queue are not touched.
  // NotApplicable: he does not wait at `point`. `rewardItemId` 0 = none.
  ServiceStatus noteExtrasRivalWin(uint8_t point, uint32_t recordId, uint32_t xp, uint8_t rewardLevel,
                                   uint8_t& rewardItemId);

  // Extras awards (docs/extras/features/15-awards.md), also in
  // PokemonServiceExtras.cpp. A book was marked finished: records any book
  // award, so Home can say so. Extras only.
  void noteExtrasBookAwards();
  // The Pokemon screen opened (or the Awards screen): records every award met
  // and hands over the rewards, extras first, then the bag. True when there is
  // something to tell; delivery.listed names it. The items are not added to the
  // "items received" list: the awards message names them.
  bool takeExtrasAwards(extras::AwardDelivery& delivery);
  // What the Trainer Card and the Awards screen show; memory only.
  uint16_t extrasEarnedAwards(const PokemonState& mainState, uint32_t booksRead) const;

  // Extras traders (docs/extras/features/13-traders.md), also in
  // PokemonServiceExtras.cpp. The one extra that may replace a Pokemon
  // (SAVE-SAFETY R3, R7).
  //
  // Menu and Trade screen: the offer waiting for an answer. An offer whose
  // Pokemon no longer fits is dropped here. NotApplicable: none.
  ServiceStatus loadExtrasTrade(extras::TradeOffer& offer);
  // The player said Trade, then Yes to `shown`. Checks the Pokemon again, then
  // extras (intent), one main-save Replace under the same record id, fresh
  // moves, battle state and hidden stats, extras (done). A crash in between is
  // settled the next time the save is opened. NotApplicable: the offer is no
  // longer what was shown; nothing in the main save changed.
  ServiceStatus acceptExtrasTrade(const extras::TradeOffer& shown);
  // "No thanks": extras only.
  ServiceStatus declineExtrasTrade();

  // Extras Safari Zone (docs/extras/features/14-safari-zone.md), also in
  // PokemonServiceExtras.cpp. Every step is saved, so an open visit survives
  // sleep and restart; drawing it reads devicePokemonExtrasStore().state().
  //
  // Whether the menu offers it. Memory only.
  bool extrasSafariShown() const;
  // Spends a ticket and opens the visit. BoxFull: no room for a catch, nothing
  // spent. NotApplicable: switched off, no ticket, or a visit already open.
  ServiceStatus beginExtrasSafari();
  // One Ball, Bait or Rock. BoxFull (Ball only): nothing spent. On a catch the
  // Pokemon joins the Party or Box like any catch and `recordId` is its id.
  ServiceStatus playExtrasSafari(extras::SafariAction action, extras::SafariTurn& turn, uint32_t& recordId);
  // Leave: the rest of the visit is gone.
  ServiceStatus leaveExtrasSafari();
  // Settles a Safari catch cut off between its commits. Call when the Pokemon
  // screen opens, before anything else can append a record.
  void settleExtrasSafariCatch();
#endif

 private:
  ServiceStatus prepareStore();
  ServiceStatus loadReadyState(PokemonState& output);
  BattleRecordEntry synthesizeBattleEntry(const PokemonRecord& record, const IvEvEntry& ivEv) const;
  // Inverse of consumeBagItem(): hands one `itemId` back to the bag, capped
  // at each counter's own max like the other refund paths (usePpUp()/
  // useVitamin()). Used by teachMoveAndConsumeItem()/
  // useConsumableAndConsumeItem() when the item was already spent but the
  // effect's own write then failed.
  ServiceStatus refundBagItem(uint8_t itemId);
  // Shared by teachMove()/teachMoveAndConsumeItem(): resolves AlreadyKnown/
  // Incompatible/MovesetFull, or the slot the move would land in, without
  // writing anything. Returns TeachMoveOutcome::Learned as a "proceed"
  // sentinel when a slot was found - the caller still has to do the actual
  // write.
  TeachMoveOutcome resolveTeachTarget(uint32_t recordId, uint8_t moveId, int replaceSlot, BattleRecordEntry& entry,
                                      int& targetSlot);
  // Shared by useConsumable()/useConsumableAndConsumeItem(): dryRun=true
  // stops just short of the one write useConsumable() would make (the
  // Candy/Medicine/StatusCure/PPRestore branches share this same read-then-
  // decide-then-write shape), so callers can check applicability before
  // touching the bag without duplicating all of that branching.
  UseConsumableOutcome useConsumableImpl(uint32_t recordId, uint8_t itemId, bool dryRun, ConsumableUse use);
  void healPartyOnRead(const PokemonState& state, uint16_t minutes, uint8_t previousMinuteRemainder);
  // awardBattleXp()/awardFixedXp()'s shared tail: commitXp() on the saved state.
  ServiceStatus grantXp(const PokemonRecord& record, uint32_t xpGained, uint16_t oldMaxHp);
  // Adds xpGained (capped at MAXIMUM_TOTAL_XP), queues moves/evolution for a
  // level gained, commits together with whatever the caller already changed in
  // `state`, then adds the EVs of `evSpeciesId` (0: none) and raises current HP
  // by the max-HP gain over `oldMaxHp`.
  ServiceStatus commitXp(PokemonState& state, PokemonRecord record, uint32_t xpGained, uint16_t oldMaxHp,
                         uint16_t evSpeciesId = 0);
  void addBattleEvs(uint32_t recordId, uint16_t opponentSpeciesId);
  uint16_t currentMaxHp(const PokemonRecord& record);
  // Every TRAINER_CHECK_MINUTES of lifetime reading, one chance of meeting a
  // road trainer (rollRoadTrainer()), levelled by the book's progress and
  // the party's average level (trainerLevelFor()). `leader` is the in-memory
  // leader, possibly just levelled up by this credit.
  void maybeQueueTrainer(PokemonState& state, const PokemonRecord& leader, uint32_t lifetimeMinutesBefore,
                         uint8_t bookProgressPercent);
  // Checks the leader's learnset for any move newly available between
  // previousLevel (exclusive) and currentLevel (inclusive): auto-fills an
  // empty move slot if there's room, or queues a MoveLearn event for the UI
  // to resolve if the moveset is already full. A Pokemon with no battle
  // entry yet is skipped - its first battle synthesizes an up-to-date
  // moveset for its current level already, so there is nothing to catch up.
  // persistMoves=false skips the battle-store write (used by dry-run probes,
  // which must not have side effects).
  void queueMoveLearnIfNeeded(PokemonState& state, const PokemonRecord& leader, uint8_t previousLevel,
                              uint8_t currentLevel, bool queuePrompts = true, bool persistMoves = true);
  // Every write of a BattleRecordEntry goes through here. The battle store
  // (party-sized, HP/PP/status) is always written; the moveset store (moves +
  // PP Ups, PC Box included) is kept in step with it, but is only CREATED for
  // a Pokemon once its moveset is actually customised (movesetChanged), never
  // for a default one - and once an entry exists it is updated whenever
  // moves/PP Ups differ. A failure to sync the moveset store is logged but
  // not returned: the battle store, which the UI reads first, has the data.
  bool persistBattleEntry(const BattleRecordEntry& entry, bool movesetChanged);
  // A level-up adds its max-HP gain to current HP as well (real Gen 1). Only touches
  // an existing battle entry of a Pokemon that is still standing; one without an entry
  // synthesizes at full HP anyway. Best-effort like the other battle-store writes here.
  void raiseCurrentHpByMaxHpGain(uint32_t recordId, uint16_t oldMaxHp, uint16_t newMaxHp);
  // Entries written before the moveset store existed may hold customised
  // movesets with no copy there yet; copies them across. Called right before a
  // battle-store eviction, the only place such an entry can otherwise be lost.
  void backfillMovesetStoreFromBattleStore();
  static bool creditFromTracker(void* context, uint16_t minutes, uint8_t bookProgressPercent);
  IvEvEntry* findPendingIvEvRoll(uint32_t recordId);
  void cachePendingIvEvRoll(const IvEvEntry& entry);
  void clearPendingIvEvRoll(uint32_t recordId);
#if defined(CROSSINK_POKEMON_EXTRAS)
  // creditMinutes()'s extras tail: streak bonus XP, the streak milestone
  // encounter and Day Care XP (M2); egg pages, the egg find and the daily
  // quests (M3). Best effort (SAVE-SAFETY R5): it reports
  // nothing back and never changes what creditMinutes() returns.
  void applyExtrasAfterCredit(uint16_t minutes, uint8_t bookProgressPercent, uint32_t lifetimeMinutesBefore,
                              uint8_t leaderLevelBefore);
  // After a boxed Pokemon went to the Party or was released.
  void clearDayCareIfHolds(uint32_t recordId);
  // M3: settles a hatch cut off between its commits (docs/extras/M3-HOOKS.md
  // section 1). Runs first in every extras entry point while one is pending.
  void settleExtrasPendingHatch();
  // Traders: reads the open offer without changing anything. NotApplicable:
  // none, or its Pokemon no longer fits. StorageError: could not tell.
  ServiceStatus peekExtrasTrade(const PokemonState& mainState, extras::TradeOffer& offer);
  // Finishes or clears a trade cut off between its writes. Runs whenever the
  // save is opened or used; one memory check when nothing is pending.
  void settleExtrasPendingTrade();
  // No old moves, battle state or hidden stats under a traded record id.
  bool resetTradedSideData(uint32_t recordId);
  // M3 quest events (section 5): load extras, apply, commit if changed. Best
  // effort: a failure never blocks the battle or catch that triggered it.
  void applyExtrasQuestEvent(uint8_t (*event)(extras::ExtrasState&, bool), bool argument);
  // A main-save commit whose failure decides whether something is given back.
  // A write reported as failed can still be on the card and be the newest save
  // after a restart, so then the save is opened again to see. Unknown: it could
  // not be opened; give nothing back (loss over duplication, R6).
  enum class MainCommit : uint8_t { Written, NotWritten, Unknown };
  MainCommit commitMainForExtras(const PokemonState& state, const RecordMutation& mutation = {});
  // Commits `after`; then, when `items` holds any, puts them in the bag. A bag
  // write that is not on the card commits `before` again (loss over duplication, R6).
  bool commitExtrasWithQuestItems(const extras::ExtrasState& before, const extras::ExtrasState& after,
                                  const extras::QuestRewards& items);
  // Forward page turns since the last credit that reached the extras file.
  uint32_t extrasEggPagesPending_ = 0;
  // Set while applyExtrasAfterCredit() runs: its own XP grants must not write
  // extras behind its back (it counts the lead's level-up itself).
  bool extrasCreditActive_ = false;
  // M4: the open book (setExtrasOpenBook()) and the boss message, RAM only.
  uint32_t extrasOpenBookHash_ = 0;
  uint16_t extrasOpenBookPermille_ = 0;
  bool extrasBossNoticePending_ = false;
  // M5: full HP/PP/status for every party member with a battle entry
  // (Battle Tower, between battles). Battle store only, best effort.
  void healExtrasTowerParty();
  // Room for one more Pokemon, in the Party or the Box: resolveEncounter()'s rule.
  bool hasRoomForCatch(const PokemonState& state) const;
  // Battle, moveset and IV entries left under a record id that is used again.
  void dropStaleEntries(uint32_t recordId);
  uint8_t leaderLevel(const PokemonState& state) const;
  // One road-trainer item into the bag (its own main commit); 0 = none.
  uint8_t grantExtrasTrainerItem(uint8_t trainerLevel);
#endif

  PokemonStore& store_;
  PokemonBattleStore& battleStore_;
  PokemonIvEvStore& ivEvStore_;
  PokemonHallOfFameStore& hallOfFameStore_;
  // Owned here rather than injected: the service is its only user, and a
  // per-service instance keeps every test's store state independent.
  PokemonMovesetStore movesetStore_;
  RandomSource random_{};
  PokemonTracker tracker_;
  bool readingSessionActive_ = false;
  // See ensureIvEv()'s doc comment - a small in-memory-only cache of rolled
  // IV/EV entries that haven't made it to ivEvStore_ yet, keyed by recordId.
  // 16 is comfortably above PARTY_SIZE (6) with headroom for the Party
  // screen, a Summary, and a battle setup all touching different records in
  // the same session; a full cache just evicts the oldest entry rather than
  // failing, which only brings back the (rare, pre-existing) reroll
  // possibility for whichever record gets evicted.
  static constexpr size_t PENDING_IV_EV_CAPACITY = 16;
  std::array<IvEvEntry, PENDING_IV_EV_CAPACITY> pendingIvEvRolls_{};
  size_t pendingIvEvCount_ = 0;
};

PokemonService& devicePokemonService();

}  // namespace pokemon
