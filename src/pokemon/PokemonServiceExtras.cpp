#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

// Extras M2, M3 and M4 (docs/extras/M2-HOOKS.md, M3-HOOKS.md, M4-HOOKS.md):
// the PokemonService members that tie the pure rules in
// lib/Pokemon/PokemonExtras{Rules,Eggs,Quests,Kindle,Boss,Safari} to the two stores. Kept out of
// PokemonService.cpp so upstream merges touch as little as possible there.
//
// Hard limits (docs/extras/SAVE-SAFETY.md):
//   R3  the main save changes only through awardFixedXp(), an ordinary
//       wild Encounter (streak milestone, book boss), a hatch or a Safari catch appended like a
//       catch, quest items and the boss's balls put in the bag the way
//       upstream's own drops are, and synced reading through creditMinutes().
//       One approved exception: a trade the player confirmed twice replaces
//       one boxed record (acceptExtrasTrade());
//   R4  reading statistics are only read (PokemonExtrasHooks);
//   R5  everything here is best effort: a missing, corrupt or unwritable
//       extras file never fails a main-save operation;
//   R6  main save first, then extras. The exceptions record their intent in
//       extras first, so a crash loses and never duplicates: the milestone
//       encounter, the egg hatch, quest rewards, the Kindle mark, the book
//       boss, a trade and the Safari catch (see each below).

#include <Logging.h>

#include <algorithm>
#include <array>
#include <memory>
#include <new>

#include "PokemonExtrasHooks.h"
#include "PokemonExtrasStore.h"
#include "PokemonService.h"

namespace pokemon {
namespace {

// A book boss keeps the plain odds; awards only raise the wild and Safari ones.
constexpr uint32_t BOSS_SHINY_DENOMINATOR = extras::BASE_SHINY_DENOMINATOR;

using StatePtr = std::unique_ptr<extras::ExtrasState>;

// ~1 KB: heap, not the reader task's stack (same as PokemonExtrasStore).
// nullptr too while the extras files cannot be read: a copy of the defaults,
// committed once the card reads again, would replace all extras progress.
StatePtr copyExtrasState(PokemonExtrasStore& extrasStore) {
  if (!extrasStore.readable()) return nullptr;
  return StatePtr(new (std::nothrow) extras::ExtrasState(extrasStore.state()));
}

enum class RecordLookup : uint8_t { Found, Missing, ReadFailed };

// readRecord() cannot tell "no such record" from a failed read, and only the
// first may empty the Day Care slot.
RecordLookup lookupRecord(const PokemonStore& store, const uint32_t recordId, PokemonRecord& output) {
  const std::array<uint32_t, 1> ids{recordId};
  std::array<PokemonRecord, 1> records{};
  if (!store.readRecords(ids, records)) return RecordLookup::ReadFailed;
  if (records[0].recordId != recordId) return RecordLookup::Missing;
  output = records[0];
  return RecordLookup::Found;
}

}  // namespace

void PokemonService::applyExtrasAfterCredit(const uint16_t minutes, const uint8_t bookProgressPercent,
                                            const uint32_t lifetimeMinutesBefore, const uint8_t leaderLevelBefore) {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly()) return;
  settleExtrasPendingHatch();
  settleExtrasPendingTrade();
  const bool streaksOn = extrasStore.isFeatureEnabled(extras::Feature::Streaks);
  const bool eggsOn = extrasStore.isFeatureEnabled(extras::Feature::Eggs);
  const bool questsOn = extrasStore.isFeatureEnabled(extras::Feature::DailyQuests);
  // Page turns with Eggs off never count toward a later egg.
  if (!eggsOn) extrasEggPagesPending_ = 0;
  // M4: the open book's Kindle mark, and a boss still held for delivery.
  const bool markOn = extrasOpenBookHash_ != 0 && extrasStore.isFeatureEnabled(extras::Feature::KindleCredit);
  const bool bossWaiting =
      extrasStore.isFeatureEnabled(extras::Feature::BookBoss) && extras::hasHeldBoss(extrasStore.state());
  // M5: Battle Passes accrue once the Champion is beaten (checked below).
  const bool postGameOn = extrasStore.isFeatureEnabled(extras::Feature::PostGame);
  const bool tradersOn = extrasStore.isFeatureEnabled(extras::Feature::Traders);
  // Nothing to do: no stats read, no extras write, nothing in the main save.
  if (!streaksOn && !eggsOn && !questsOn && !markOn && !bossWaiting && !postGameOn && !tradersOn &&
      extrasStore.state().dayCareRecordId == 0) {
    return;
  }

  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) {
    LOG_ERR("PokemonService", "Extras unreadable or out of memory: not applied");
    return;
  }

  PokemonState mainState{};
  if (!store_.loadState(mainState) || mainState.partyRecordIds[0] == 0) return;
  const uint32_t leaderId = mainState.partyRecordIds[0];
  const extras::StreakInput streak = streaksOn ? readExtrasStreakInput() : extras::StreakInput{};
  // The XP granted below must not write extras on its own (grantXp()).
  extrasCreditActive_ = true;
  struct CreditFlagReset {
    bool& flag;
    ~CreditFlagReset() { flag = false; }
  } creditFlagReset{extrasCreditActive_};

  // Streak bonus XP. Granted first; the new remainder is saved afterwards, so
  // a crash in between can lose the fraction but never grant twice.
  const uint16_t previousXpRemainder = copy->streakXpRemainderPermille;
  const uint32_t bonusXp = extras::applyStreakBonus(*copy, streak, minutes);
  if (bonusXp > 0 && awardFixedXp(leaderId, bonusXp) != ServiceStatus::Ok) {
    LOG_ERR("PokemonService", "Failed to grant streak bonus XP");
    copy->streakXpRemainderPermille = previousXpRemainder;
  }

  // Streak milestone: one rare wild encounter. The intent goes into extras
  // BEFORE the main save: a crash in between loses that one encounter, and
  // can never queue two. No room in the queue: nothing is marked and the next
  // checkpoint tries again.
  const uint16_t milestone = extras::dueStreakMilestone(*copy, streak);
  if (milestone != 0 && store_.loadState(mainState) && extras::hasEncounterRoom(mainState)) {
    const uint16_t previousMilestone = copy->lastRewardedStreakMilestone;
    const uint32_t previousMilestoneDay = copy->lastRewardedStreakDay;
    extras::markStreakMilestoneRewarded(*copy, streak, milestone);
    MainCommit queued = MainCommit::NotWritten;
    if (extrasStore.commit(*copy)) {
      PokemonState state{};
      PokemonRecord leader{};
      if (store_.loadState(state) && store_.readRecord(leaderId, leader) &&
          extras::queueRareEncounter(state, levelForXp(leader.totalXp), bookProgressPercent, random_)) {
        // queueRareEncounter() appended it, so it is the last event.
        PendingEvent& encounter = state.pendingEvents[pendingEventCount(state) - 1U];
        // A wild encounter like any other, so the awards' odds apply.
        encounter.isShiny =
            random_.below(random_.context, extras::wildShinyDenominator(extrasStore.state(), state)) == 0;
        queued = commitMainForExtras(state);
      }
      if (queued != MainCommit::Written) LOG_ERR("PokemonService", "Failed to queue the streak milestone encounter");
    }
    if (queued == MainCommit::NotWritten) {
      copy->lastRewardedStreakMilestone = previousMilestone;
      copy->lastRewardedStreakDay = previousMilestoneDay;
    }
  }

  // Day Care: half the lead's reading XP, never past the lead's level.
  if (copy->dayCareRecordId != 0 && store_.loadState(mainState)) {
    PokemonRecord resident{};
    const RecordLookup lookup = lookupRecord(store_, copy->dayCareRecordId, resident);
    if (lookup == RecordLookup::Missing || extras::isInParty(mainState, copy->dayCareRecordId)) {
      extras::clearDayCare(*copy);  // stale slot, cleared silently
    } else if (lookup == RecordLookup::Found) {
      PokemonRecord leader{};
      if (store_.readRecord(leaderId, leader)) {
        const uint8_t previousMinuteRemainder = copy->dayCareMinuteRemainder;
        const uint32_t dayCareXp =
            extras::applyDayCareMinutes(*copy, minutes, resident.totalXp, levelForXp(leader.totalXp));
        if (dayCareXp > 0 && awardFixedXp(resident.recordId, dayCareXp) != ServiceStatus::Ok) {
          LOG_ERR("PokemonService", "Failed to grant Day Care XP");
          copy->dayCareMinuteRemainder = previousMinuteRemainder;
        }
      }
    }
  }

  // M3. Egg pages (M3-HOOKS section 3): the forward turns since the last
  // checkpoint, counted toward the held egg. Pages past 0 are dropped.
  const uint32_t pagesToFlush = extrasEggPagesPending_;
  uint16_t eggPagesCounted = 0;
  if (pagesToFlush > 0) {
    eggPagesCounted = extras::applyEggPages(*copy, pagesToFlush);
    if (eggPagesCounted == 0) extrasEggPagesPending_ -= pagesToFlush;  // no egg to count them toward
  }

  // Egg find: one roll per hour of lifetime reading crossed. Extras only.
  if (eggsOn && store_.loadState(mainState)) {
    extras::rollEggFind(*copy, mainState,
                        extras::eggFindBoundariesCrossed(lifetimeMinutesBefore, mainState.lifetimeMinutes));
  }

  // Daily quests: rotation, reading minutes, egg pages, the lead's level-up.
  if (questsOn) {
    const StatePtr beforeQuests(new (std::nothrow) extras::ExtrasState(*copy));
    if (beforeQuests) {
      PokemonRecord leaderAfter{};
      const bool leveledUp =
          store_.readRecord(leaderId, leaderAfter) && levelForXp(leaderAfter.totalXp) > leaderLevelBefore;
      extras::QuestRewards expired{};
      extras::updateDailyQuests(*copy, readExtrasQuestClock(), extras::hasEgg(*copy), minutes, expired);
      extras::recordQuestEggPages(*copy, eggPagesCounted);
      if (leveledUp) extras::recordQuestLevelUp(*copy);
      // An expired set's ready rewards: extras first, then the bag.
      if (expired.count > 0 && !commitExtrasWithQuestItems(*beforeQuests, *copy, expired)) {
        LOG_ERR("PokemonService", "Failed to grant the rewards of the expired daily quests");
        // Rotation retried at the next checkpoint, unless the bag may hold them.
        if (*copy != extrasStore.state()) *copy = *beforeQuests;
      }
    }
  }

  // M4, Kindle credit: pages read here raise the open book's mark (only
  // upward; noteLocalProgress() does nothing with the toggle off), so a later
  // sync never credits them again. No write unless the mark moved.
  if (markOn) extras::noteLocalProgress(*copy, extrasOpenBookHash_, extrasOpenBookPermille_);

  // M5: Battle Passes from lifetime minutes (read only). Nothing changes
  // before the Champion is beaten, so no write until then.
  if (postGameOn && store_.loadState(mainState)) extras::accrueBattlePasses(*copy, mainState);

  // Traders: drops an offer whose Pokemon is gone, else looks for the next one
  // every TRADE_INTERVAL_MINUTES. Extras only.
  if (tradersOn && store_.loadState(mainState)) {
    extras::TradeOffer offer{};
    if (extras::isTradeOpen(*copy)) {
      PokemonRecord asked{};
      const RecordLookup lookup = lookupRecord(store_, copy->tradeAskedRecordId, asked);
      if (lookup != RecordLookup::ReadFailed && !extras::readTradeOffer(*copy, mainState, asked, offer)) {
        extras::closeTrade(*copy, mainState);
      }
    } else if (extras::isTraderDue(*copy, mainState)) {
      extras::TradeSearch search(*copy, mainState);
      const auto consider = [](void* context, const PokemonRecord& record) {
        static_cast<extras::TradeSearch*>(context)->consider(record);
      };
      if (store_.visitRecords(consider, &search)) search.finish();
    }
  }

  if (*copy != extrasStore.state() && !extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to save extras after reading credit");
  }
  // The RAM page counter is cleared only once its pages are in the file.
  if (eggPagesCounted > 0 && *copy == extrasStore.state()) {
    extrasEggPagesPending_ = extrasEggPagesPending_ > pagesToFlush ? extrasEggPagesPending_ - pagesToFlush : 0;
  }
  // M4, book boss: a boss held because the queue was full goes in now if
  // there is room. After the commit above: it changes the extras file itself.
  if (bossWaiting) deliverHeldExtrasBoss();
}

void PokemonService::settleExtrasPendingHatch() {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  const uint32_t pendingId = extrasStore.state().pendingHatchRecordId;
  if (pendingId == 0 || extrasStore.readOnly() || !store_.isReady()) return;
  PokemonRecord record{};
  const RecordLookup lookup = lookupRecord(store_, pendingId, record);
  if (lookup == RecordLookup::ReadFailed) return;  // unsure: try again next time, never guess
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return;
  const extras::PendingHatch outcome =
      extras::resolvePendingHatch(*copy, lookup == RecordLookup::Found ? &record : nullptr);
  if (outcome != extras::PendingHatch::None && !extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to settle a pending egg hatch");
  }
}

void PokemonService::applyExtrasQuestEvent(uint8_t (*event)(extras::ExtrasState&, bool), const bool argument) {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly() || !extrasStore.isFeatureEnabled(extras::Feature::DailyQuests)) return;
  settleExtrasPendingHatch();
  if (!extras::hasQuestSet(extrasStore.state())) return;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return;
  if (event(*copy, argument) != 0 && !extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to save daily quest progress");
  }
}

PokemonService::MainCommit PokemonService::commitMainForExtras(const PokemonState& state,
                                                               const RecordMutation& mutation) {
  if (store_.commit(state, mutation)) return MainCommit::Written;
  // Heap: this runs below the reader task's reading checkpoint.
  const std::unique_ptr<PokemonState> saved(new (std::nothrow) PokemonState());
  if (!saved || store_.begin() != StoreBeginResult::Ready || !store_.loadState(*saved)) return MainCommit::Unknown;
  // `state` still has the sequence it was loaded with; a commit raises it.
  if (saved->sequence == state.sequence) return MainCommit::NotWritten;
  saved->sequence = state.sequence;
  return *saved == state ? MainCommit::Written : MainCommit::NotWritten;
}

bool PokemonService::commitExtrasWithQuestItems(const extras::ExtrasState& before, const extras::ExtrasState& after,
                                                const extras::QuestRewards& items) {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (!extrasStore.commit(after)) return false;
  if (items.count == 0) return true;
  PokemonState state{};
  bool granted = false;
  MainCommit saved = MainCommit::NotWritten;
  if (store_.loadState(state)) {
    for (uint8_t index = 0; index < items.count; ++index) {
      // A full count drops that one item (grantQuestItem() leaves it out).
      granted = extras::grantQuestItem(state, items.itemIds[index]) || granted;
    }
    saved = granted ? commitMainForExtras(state) : MainCommit::Written;
  }
  if (saved == MainCommit::Written) return true;
  // The bag write failed: put the rewards back. A crash before this line, or a
  // save that cannot be opened to check, loses them; nothing can give them twice.
  if (saved == MainCommit::NotWritten && !extrasStore.commit(before)) {
    LOG_ERR("PokemonService", "Failed to restore daily quest rewards");
  }
  return false;
}

void PokemonService::countExtrasEggPage() {
  if (!readingSessionActive_ || extrasEggPagesPending_ >= extras::EGG_MAX_PAGES) return;
  ++extrasEggPagesPending_;
}

void PokemonService::noteWildBattleWon() { applyExtrasQuestEvent(extras::recordQuestBattleWin, /*trainer=*/false); }

ServiceStatus PokemonService::refreshDailyQuests() {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly() || !extrasStore.isFeatureEnabled(extras::Feature::DailyQuests)) {
    return ServiceStatus::NotApplicable;
  }
  settleExtrasPendingHatch();
  const StatePtr before = copyExtrasState(extrasStore);
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!before || !copy) return ServiceStatus::StorageError;
  extras::QuestRewards expired{};
  if (!extras::updateDailyQuests(*copy, readExtrasQuestClock(), extras::hasEgg(*copy), 0, expired)) {
    return ServiceStatus::Ok;
  }
  return commitExtrasWithQuestItems(*before, *copy, expired) ? ServiceStatus::Ok : ServiceStatus::StorageError;
}

ServiceStatus PokemonService::claimQuestRewards(extras::QuestRewards& granted) {
  granted = {};
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly()) return ServiceStatus::NotApplicable;
  settleExtrasPendingHatch();
  if (extras::questRewardsReadyMask(extrasStore.state()) == 0) return ServiceStatus::NotApplicable;
  PokemonState state{};
  const ServiceStatus stateStatus = loadReadyState(state);
  if (stateStatus != ServiceStatus::Ok) return stateStatus;
  const StatePtr before = copyExtrasState(extrasStore);
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!before || !copy) return ServiceStatus::StorageError;
  const extras::QuestRewards rewards = extras::takeQuestRewards(*copy);
  if (rewards.count == 0) return ServiceStatus::NotApplicable;
  if (!commitExtrasWithQuestItems(*before, *copy, rewards)) {
    LOG_ERR("PokemonService", "Failed to claim daily quest rewards");
    return ServiceStatus::StorageError;
  }
  granted = rewards;
  return ServiceStatus::Ok;
}

bool PokemonService::hasRoomForCatch(const PokemonState& state) const {
  uint8_t partyCount = 0;
  for (const uint32_t partyRecordId : state.partyRecordIds) {
    if (partyRecordId != 0) ++partyCount;
  }
  return store_.recordCount() < 1024U && !catchBlockedByFullBox(partyCount, store_.recordCount());
}

void PokemonService::dropStaleEntries(const uint32_t recordId) {
  if (battleStore_.findEntry(recordId) != nullptr) battleStore_.removeEntry(recordId);
  if (movesetStore_.findEntry(recordId) != nullptr) movesetStore_.removeEntry(recordId);
  if (ivEvStore_.findEntry(recordId) != nullptr) ivEvStore_.removeEntry(recordId);
  clearPendingIvEvRoll(recordId);
}

ServiceStatus PokemonService::hatchReadyEgg(uint32_t& recordId, uint16_t& speciesId) {
  recordId = 0;
  speciesId = 0;
  PokemonState state{};
  const ServiceStatus stateStatus = loadReadyState(state);
  if (stateStatus != ServiceStatus::Ok) return stateStatus;
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly()) return ServiceStatus::NotApplicable;
  settleExtrasPendingHatch();
  if (!extrasStore.isFeatureEnabled(extras::Feature::Eggs) || !extras::isEggReadyToHatch(extrasStore.state())) {
    return ServiceStatus::NotApplicable;
  }
  // Same room rule as a catch: the egg waits at 0 pages while both are full.
  if (!hasRoomForCatch(state)) return ServiceStatus::BoxFull;

  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return ServiceStatus::StorageError;
  const uint16_t eggSpecies = copy->eggSpeciesId;
  const bool shiny = (copy->eggFlags & extras::EGG_FLAG_SHINY) != 0;
  const bool newToPokedex = !isSpeciesMarked(state.caughtSpecies, eggSpecies);

  // 1. Intent, in extras.
  const uint32_t newId = store_.nextRecordId();
  if (!extras::beginHatch(*copy, newId)) return ServiceStatus::NotApplicable;
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to save the egg hatch intent");
    return ServiceStatus::StorageError;
  }

  // 2. The record, appended to the main save exactly like a catch (R3).
  Gender gender = Gender::Unknown;
  chooseGenderForSpecies(eggSpecies, random_, gender);
  RecordMutation mutation{};
  const MainCommit appended = extras::buildHatchedRecord(*copy, state, newId, gender, "", mutation)
                                  ? commitMainForExtras(state, mutation)
                                  : MainCommit::NotWritten;
  if (appended != MainCommit::Written) {
    LOG_ERR("PokemonService", "Failed to append the hatched Pokemon");
    // Unknown: the hatch stays pending and is settled the next time.
    if (appended == MainCommit::NotWritten) {
      extras::resolvePendingHatch(*copy, nullptr);  // the egg stays ready
      if (!extrasStore.commit(*copy)) LOG_ERR("PokemonService", "Failed to clear the egg hatch intent");
    }
    return ServiceStatus::StorageError;
  }
  dropStaleEntries(newId);
  // Egg IVs before anything calls ensureIvEv() for this id, so the floor sticks.
  IvEvEntry ivEv{};
  ivEv.recordId = newId;
  extras::rollEggIvs(random_, shiny, ivEv.iv);
  if (!ivEvStore_.upsertEntry(ivEv)) {
    LOG_ERR("PokemonService", "Failed to persist hatched IVs for record %u", newId);
    cachePendingIvEvRoll(ivEv);  // ensureIvEv() retries with these, not a new roll
  }

  // 3. Done, in extras. A failure here is settled on the next extras use.
  extras::finishHatch(*copy);
  extras::recordQuestCatch(*copy, newToPokedex);
  if (!extrasStore.commit(*copy)) LOG_ERR("PokemonService", "Failed to clear the hatched egg");
  recordId = newId;
  speciesId = eggSpecies;
  return ServiceStatus::Ok;
}

void PokemonService::clearDayCareIfHolds(const uint32_t recordId) {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (recordId == 0 || extrasStore.state().dayCareRecordId != recordId) return;
  const StatePtr copy = copyExtrasState(extrasStore);
  // A failure leaves a stale slot, which applyExtrasAfterCredit() and
  // sendToDayCare() both empty when they next see it.
  if (!copy || !extras::clearDayCareIfHolds(*copy, recordId) || !extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to clear the Day Care slot");
  }
}

ServiceStatus PokemonService::sendToDayCare(const uint32_t recordId, extras::DayCareSendResult& result) {
  result = extras::DayCareSendResult::InvalidRecord;
  PokemonState state{};
  const ServiceStatus stateStatus = loadReadyState(state);
  if (stateStatus != ServiceStatus::Ok) return stateStatus;
  PokemonRecord record{};
  if (!store_.readRecord(recordId, record)) return ServiceStatus::NotFound;

  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return ServiceStatus::StorageError;
  if (copy->dayCareRecordId != 0 && copy->dayCareRecordId != recordId) {
    PokemonRecord resident{};
    if (lookupRecord(store_, copy->dayCareRecordId, resident) == RecordLookup::Missing ||
        extras::isInParty(state, copy->dayCareRecordId)) {
      extras::clearDayCare(*copy);
    }
  }
  result = extras::sendToDayCare(*copy, state, recordId);
  if (result != extras::DayCareSendResult::Sent) return ServiceStatus::Ok;
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to send a Pokemon to Day Care");
    return ServiceStatus::StorageError;
  }
  return ServiceStatus::Ok;
}

ServiceStatus PokemonService::takeFromDayCare() {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.state().dayCareRecordId == 0) return ServiceStatus::NotApplicable;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return ServiceStatus::StorageError;
  extras::clearDayCare(*copy);
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to take a Pokemon from Day Care");
    return ServiceStatus::StorageError;
  }
  return ServiceStatus::Ok;
}

// --- M4 -------------------------------------------------------------------

void PokemonService::setExtrasOpenBook(const uint32_t bookHash, const uint16_t permille) {
  extrasOpenBookHash_ = bookHash;
  extrasOpenBookPermille_ = permille > 1000 ? 1000 : permille;
}

uint16_t PokemonService::creditRemoteReading(const extras::KindleSync& sync) {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (sync.documentHash == 0 || extrasStore.readOnly() ||
      !extrasStore.isFeatureEnabled(extras::Feature::KindleCredit)) {
    return 0;
  }
  PokemonState mainState{};
  if (loadReadyState(mainState) != ServiceStatus::Ok || mainState.partyRecordIds[0] == 0) return 0;
  settleExtrasPendingHatch();

  // 1. The mark, in extras, BEFORE any minute reaches the main save: a crash
  // after this loses this sync's minutes and can never credit them twice.
  extras::KindleCredit credit{};
  {
    const StatePtr copy = copyExtrasState(extrasStore);
    if (!copy) return 0;
    credit = extras::applyKindleSync(*copy, sync);
    if (*copy != extrasStore.state() && !extrasStore.commit(*copy)) {
      LOG_ERR("PokemonService", "Failed to save the Kindle mark; nothing credited");
      return 0;
    }
  }
  if (credit.droppedMinutes != 0) {
    LOG_INF("PokemonService", "Kindle credit: guard dropped %u minutes (book %08lx)",
            static_cast<unsigned>(credit.droppedMinutes), static_cast<unsigned long>(sync.documentHash));
  }
  if (credit.minutes == 0) return 0;

  // 2. The minutes, through the normal reading path in chunks of at most an
  // hour, so the hourly rolls fire as they would have while reading. Queue
  // full: the rest is XP only, for the lead.
  const auto remotePercent = static_cast<uint8_t>(std::min<uint32_t>(100U, (sync.remotePermille + 5U) / 10U));
  uint16_t remaining = credit.minutes;
  uint16_t credited = 0;
  while (remaining > 0) {
    if (!store_.loadState(mainState) || mainState.partyRecordIds[0] == 0) break;
    const extras::KindleStep step = extras::nextKindleStep(remaining, extras::hasEncounterRoom(mainState));
    if (step.creditMinutes != 0) {
      if (!creditMinutes(step.creditMinutes, remotePercent)) break;
      remaining = static_cast<uint16_t>(remaining - step.creditMinutes);
      credited = static_cast<uint16_t>(credited + step.creditMinutes);
      continue;
    }
    if (step.xpOnlyMinutes != 0 && awardFixedXp(mainState.partyRecordIds[0], step.xpOnlyMinutes) == ServiceStatus::Ok) {
      credited = static_cast<uint16_t>(credited + step.xpOnlyMinutes);
    }
    break;
  }
  if (credited != credit.minutes) {
    LOG_ERR("PokemonService", "Kindle credit: %u of %u minutes went through", static_cast<unsigned>(credited),
            static_cast<unsigned>(credit.minutes));
  }

  // 3. Egg pages (and the egg-pages quest) and the notice, after the main save.
  const StatePtr after = copyExtrasState(extrasStore);
  if (!after) return credited;
  if (credit.pages > 0 && extrasStore.isFeatureEnabled(extras::Feature::Eggs)) {
    const uint16_t counted = extras::applyEggPages(*after, credit.pages);
    if (extrasStore.isFeatureEnabled(extras::Feature::DailyQuests)) extras::recordQuestEggPages(*after, counted);
  }
  extras::addKindleNotice(*after, credited);
  if (*after != extrasStore.state() && !extrasStore.commit(*after)) {
    LOG_ERR("PokemonService", "Failed to save egg pages and the notice after a Kindle credit");
  }
  return credited;
}

extras::BookFinishResult PokemonService::onExtrasBookFinished(const extras::BookFinish& book) {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (book.bookHash == 0 || extrasStore.readOnly() ||
      (!extrasStore.isFeatureEnabled(extras::Feature::BookBoss) &&
       !extrasStore.isFeatureEnabled(extras::Feature::Safari))) {
    return extras::BookFinishResult::Ignored;
  }
  PokemonState mainState{};
  if (loadReadyState(mainState) != ServiceStatus::Ok || mainState.partyRecordIds[0] == 0) {
    return extras::BookFinishResult::Ignored;  // no game yet: nothing to count toward
  }
  settleExtrasPendingHatch();
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return extras::BookFinishResult::Ignored;
  // The Safari Zone first: it asks whether Book boss counted this book before.
  // It draws from random_, so Book boss's own draws stay the same.
  extras::onSafariBookFinished(*copy, book, random_);
  const extras::BookFinishResult result = extras::onBookFinished(*copy, mainState, book);
  if (*copy == extrasStore.state()) return result;
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to save a finished book");
    return extras::BookFinishResult::Ignored;
  }
  if (result == extras::BookFinishResult::BossHeld) {
    extrasBossNoticePending_ = true;
    deliverHeldExtrasBoss();
  }
  return result;
}

bool PokemonService::deliverHeldExtrasBoss() {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly() || !extrasStore.isFeatureEnabled(extras::Feature::BookBoss) ||
      !extras::hasHeldBoss(extrasStore.state())) {
    return false;
  }
  PokemonState state{};
  if (loadReadyState(state) != ServiceStatus::Ok || state.partyRecordIds[0] == 0 ||
      !extras::hasEncounterRoom(state)) {
    return false;  // the boss stays held for the next checkpoint or menu visit
  }
  PokemonRecord leader{};
  if (!store_.readRecord(state.partyRecordIds[0], leader)) return false;

  // 1. Taken, in extras. A crash after this loses this boss, never queues two.
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return false;
  const uint16_t speciesId = extras::takeHeldBoss(*copy);
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to save the boss delivery");
    return false;
  }

  // 2. An ordinary wild Encounter and its balls, in the main save (R2, R3).
  const size_t pendingBefore = pendingEventCount(state);
  extras::BossReward reward{};
  MainCommit queued = MainCommit::NotWritten;
  if (extras::deliverBoss(state, speciesId, levelForXp(leader.totalXp), random_, reward)) {
    // Shininess at the plain odds, on the Encounter just queued.
    const size_t pendingCount = pendingEventCount(state);
    for (size_t index = pendingBefore; index < pendingCount && random_.below != nullptr; ++index) {
      PendingEvent& queuedEvent = state.pendingEvents[index];
      if (queuedEvent.kind == PendingEventKind::Encounter) {
        queuedEvent.isShiny = random_.below(random_.context, BOSS_SHINY_DENOMINATOR) == 0;
      }
    }
    queued = commitMainForExtras(state);
  }
  if (queued == MainCommit::Written) return true;

  // 3. The main save did not take it: hold the boss again. Unknown: it may be
  // in the queue, so it is not held a second time.
  LOG_ERR("PokemonService", "Failed to queue the book boss");
  if (queued == MainCommit::Unknown) return false;
  if (!extras::holdBoss(*copy, speciesId) || !extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to hold the book boss again");
  }
  return false;
}

bool PokemonService::takeExtrasBossNotice() {
  const bool pending = extrasBossNoticePending_;
  extrasBossNoticePending_ = false;
  return pending;
}

uint16_t PokemonService::takeExtrasKindleNotice() {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly() || extrasStore.state().kindlePendingNoticeMinutes == 0) return 0;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return 0;
  const uint16_t minutes = extras::takeKindleNotice(*copy);
  if (!extrasStore.commit(*copy)) return 0;  // shown on a later visit
  return minutes;
}

bool PokemonService::readDayCareRecord(PokemonRecord& output) {
  const uint32_t recordId = devicePokemonExtrasStore().state().dayCareRecordId;
  return recordId != 0 && readRecord(recordId, output) == ServiceStatus::Ok;
}

// --- M5 -------------------------------------------------------------------

ServiceStatus PokemonService::beginExtrasRematch(const uint8_t gymIndex) {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly()) return ServiceStatus::StorageError;
  PokemonState mainState{};
  if (!store_.loadState(mainState)) return ServiceStatus::StorageError;
  if (!extras::canRematch(extrasStore.state(), mainState, gymIndex)) return ServiceStatus::NotApplicable;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy || !extras::spendBattlePass(*copy)) return ServiceStatus::StorageError;
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to spend a Battle Pass");
    return ServiceStatus::StorageError;
  }
  return ServiceStatus::Ok;
}

void PokemonService::noteExtrasRematchWin(const uint8_t gymIndex) {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly()) return;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (copy && extras::recordRematchWin(*copy, gymIndex) && !extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to save the rematch win");
  }
  applyExtrasQuestEvent(extras::recordQuestBattleWin, /*trainer=*/true);
}

ServiceStatus PokemonService::beginExtrasTowerRun() {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly()) return ServiceStatus::StorageError;
  PokemonState mainState{};
  if (!store_.loadState(mainState)) return ServiceStatus::StorageError;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return ServiceStatus::StorageError;
  if (!extras::startTowerRun(*copy, mainState)) return ServiceStatus::NotApplicable;
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to start a Battle Tower run");
    return ServiceStatus::StorageError;
  }
  return ServiceStatus::Ok;
}

uint8_t PokemonService::grantExtrasTrainerItem(const uint8_t trainerLevel) {
  if (random_.below == nullptr) return 0;
  PokemonState state{};
  if (loadReadyState(state) != ServiceStatus::Ok) return 0;
  OwnedEvolutionNeeds needs{};
  if (!store_.loadOwnedEvolutionNeeds(needs)) needs = {};
  uint8_t itemId = 0;
  if (!grantTrainerReward(state, trainerLevel, needs, random_, itemId) || !store_.commit(state)) {
    LOG_ERR("PokemonService", "Failed to grant a trainer item");
    return 0;
  }
  return itemId;
}

ServiceStatus PokemonService::noteExtrasTowerWin(const uint32_t recordId, const uint32_t xp, extras::TowerWin& win,
                                                 uint8_t& rewardItemId) {
  rewardItemId = 0;
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly()) return ServiceStatus::StorageError;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return ServiceStatus::StorageError;
  if (!extras::recordTowerWin(*copy, win)) return ServiceStatus::NotApplicable;
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to save the Battle Tower win");
    return ServiceStatus::StorageError;
  }
  // Extras first, then the XP and the item (lose rather than duplicate, R6).
  if (xp > 0 && awardFixedXp(recordId, xp) != ServiceStatus::Ok) {
    LOG_ERR("PokemonService", "Failed to award the Battle Tower XP");
  }
  if (win.rewardDue) rewardItemId = grantExtrasTrainerItem(win.rewardLevel);
  applyExtrasQuestEvent(extras::recordQuestBattleWin, /*trainer=*/true);
  healExtrasTowerParty();
  return ServiceStatus::Ok;
}

ServiceStatus PokemonService::endExtrasTowerRun(uint16_t& wins) {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  wins = extrasStore.state().towerRunWins;
  if (!extras::towerRunActive(extrasStore.state())) return ServiceStatus::NotApplicable;
  if (extrasStore.readOnly()) return ServiceStatus::StorageError;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return ServiceStatus::StorageError;
  extras::endTowerRun(*copy);
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to end the Battle Tower run");
    return ServiceStatus::StorageError;
  }
  return ServiceStatus::Ok;
}

// --- Rival ----------------------------------------------------------------

uint8_t PokemonService::extrasRivalPoint(const PokemonState& mainState) const {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  return extrasStore.readOnly() ? 0 : extras::rivalPointWaiting(extrasStore.state(), mainState);
}

ServiceStatus PokemonService::noteExtrasRivalWin(const uint8_t point, const uint32_t recordId, const uint32_t xp,
                                                 const uint8_t rewardLevel, uint8_t& rewardItemId) {
  rewardItemId = 0;
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly()) return ServiceStatus::StorageError;
  PokemonState mainState{};
  if (!store_.loadState(mainState)) return ServiceStatus::StorageError;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return ServiceStatus::StorageError;
  if (!extras::recordRivalWin(*copy, mainState, point)) return ServiceStatus::NotApplicable;
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to save the rival win");
    return ServiceStatus::StorageError;
  }
  if (xp > 0 && awardFixedXp(recordId, xp) != ServiceStatus::Ok) {
    LOG_ERR("PokemonService", "Failed to award the rival XP");
  }
  rewardItemId = grantExtrasTrainerItem(rewardLevel);
  applyExtrasQuestEvent(extras::recordQuestBattleWin, /*trainer=*/true);
  return ServiceStatus::Ok;
}

// --- Awards ---------------------------------------------------------------

namespace {
// Skips the reading-stats read once every book award is already recorded.
uint32_t booksReadIfNeeded(const extras::ExtrasState& state) {
  constexpr uint16_t BOOK_AWARDS = extras::awardBit(extras::Award::Book1) | extras::awardBit(extras::Award::Books10) |
                                   extras::awardBit(extras::Award::Books25);
  return (state.awardsEarned & BOOK_AWARDS) == BOOK_AWARDS ? 0 : readExtrasBooksRead();
}
}  // namespace

void PokemonService::noteExtrasBookAwards() {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly() || !extrasStore.isFeatureEnabled(extras::Feature::Awards)) return;
  PokemonState mainState{};
  if (loadReadyState(mainState) != ServiceStatus::Ok || mainState.partyRecordIds[0] == 0) return;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return;
  if (extras::earnAwards(*copy, mainState, booksReadIfNeeded(*copy)) && !extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to save a book award");
  }
}

bool PokemonService::takeExtrasAwards(extras::AwardDelivery& delivery) {
  delivery = {};
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly() || !extrasStore.isFeatureEnabled(extras::Feature::Awards)) return false;
  PokemonState mainState{};
  if (loadReadyState(mainState) != ServiceStatus::Ok || mainState.partyRecordIds[0] == 0) return false;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return false;
  extras::earnAwards(*copy, mainState, booksReadIfNeeded(*copy));
  const extras::AwardDelivery taken = extras::takeAwards(*copy, mainState);
  if (*copy == extrasStore.state()) return false;

  // 1. Told and given, in extras. A crash after this loses an item, never
  // gives it twice.
  const uint16_t told = extrasStore.state().awardsTold;
  const uint16_t given = extrasStore.state().awardsGiven;
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to save the awards");
    return false;
  }

  // 2. The items, in one main-save write. Kept off the "items received" list,
  // which would name them a second time.
  if (taken.itemCount > 0) {
    const auto received = mainState.receivedItems;
    for (uint8_t index = 0; index < taken.itemCount; ++index) extras::grantQuestItem(mainState, taken.itemIds[index]);
    mainState.receivedItems = received;
    syncDashboardNotice(mainState);
    const MainCommit saved = commitMainForExtras(mainState);
    if (saved != MainCommit::Written) {
      LOG_ERR("PokemonService", "Failed to put the award items in the bag");
      if (saved == MainCommit::Unknown) return false;  // they may be in the bag
      copy->awardsTold = told;
      copy->awardsGiven = given;
      if (!extrasStore.commit(*copy)) LOG_ERR("PokemonService", "Failed to restore the awards");
      return false;
    }
  }
  delivery = taken;
  return taken.listed != 0;
}

uint16_t PokemonService::extrasEarnedAwards(const PokemonState& mainState, const uint32_t booksRead) const {
  return extras::earnedAwards(devicePokemonExtrasStore().state(), mainState, booksRead);
}

// --- Traders --------------------------------------------------------------

ServiceStatus PokemonService::peekExtrasTrade(const PokemonState& mainState, extras::TradeOffer& offer) {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  // An offer that could not be answered is not shown (as with the rival).
  if (extrasStore.readOnly() || !extras::isTradeOpen(extrasStore.state())) return ServiceStatus::NotApplicable;
  PokemonRecord asked{};
  if (lookupRecord(store_, extrasStore.state().tradeAskedRecordId, asked) == RecordLookup::ReadFailed) {
    return ServiceStatus::StorageError;
  }
  return extras::readTradeOffer(extrasStore.state(), mainState, asked, offer) ? ServiceStatus::Ok
                                                                              : ServiceStatus::NotApplicable;
}

ServiceStatus PokemonService::loadExtrasTrade(extras::TradeOffer& offer) {
  // From memory: without an offer the menu opens with no SD read for this.
  const extras::ExtrasState& extrasState = devicePokemonExtrasStore().state();
  if (extrasState.tradeAskedRecordId == 0 || !extras::isFeatureEnabled(extrasState, extras::Feature::Traders)) {
    return ServiceStatus::NotApplicable;
  }
  PokemonState mainState{};
  const ServiceStatus stateStatus = loadReadyState(mainState);
  if (stateStatus != ServiceStatus::Ok) return stateStatus;
  const ServiceStatus status = peekExtrasTrade(mainState, offer);
  if (status == ServiceStatus::NotApplicable) {
    PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
    if (!extrasStore.readOnly() && extras::isTradeOpen(extrasStore.state())) (void)declineExtrasTrade();
  }
  return status;
}

ServiceStatus PokemonService::declineExtrasTrade() {
  PokemonState mainState{};
  const ServiceStatus stateStatus = loadReadyState(mainState);
  if (stateStatus != ServiceStatus::Ok) return stateStatus;
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (!extras::isTradeOpen(extrasStore.state())) return ServiceStatus::NotApplicable;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return ServiceStatus::StorageError;
  extras::closeTrade(*copy, mainState);
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to end a trade offer");
    return ServiceStatus::StorageError;
  }
  return ServiceStatus::Ok;
}

ServiceStatus PokemonService::acceptExtrasTrade(const extras::TradeOffer& shown) {
  // The Pokemon as it is now, straight from the main save.
  extras::TradeOffer offer{};
  const ServiceStatus offerStatus = loadExtrasTrade(offer);
  if (offerStatus != ServiceStatus::Ok) return offerStatus;
  if (!(offer == shown)) return ServiceStatus::NotApplicable;
  PokemonState mainState{};
  if (!store_.loadState(mainState)) return ServiceStatus::StorageError;
  RecordMutation mutation{};
  if (!extras::buildTrade(offer, mainState, mutation)) return ServiceStatus::NotApplicable;

  // 1. Intent, in extras.
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  {
    const StatePtr copy = copyExtrasState(extrasStore);
    if (!copy || !extras::beginTrade(*copy)) return ServiceStatus::StorageError;
    if (!extrasStore.commit(*copy)) {
      LOG_ERR("PokemonService", "Failed to save the trade intent");
      return ServiceStatus::StorageError;
    }
  }

  // 2. One Replace under the same record id. A write reported as failed can
  // still be on the card, so then the save is opened again and says which
  // Pokemon it holds.
  if (!store_.commit(mainState, mutation)) {
    LOG_ERR("PokemonService", "Failed to write the trade");
    if (store_.begin() != StoreBeginResult::Ready) return ServiceStatus::StorageError;
  }
  PokemonRecord received{};
  const bool written = store_.readRecord(offer.asked.recordId, received) && received == mutation.record;

  // 3. Side files, then done in extras. A failure stays pending and is
  // finished the next time the save is used.
  settleExtrasPendingTrade();
  return written ? ServiceStatus::Ok : ServiceStatus::StorageError;
}

void PokemonService::settleExtrasPendingTrade() {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.state().tradePending == 0 || extrasStore.readOnly() || !store_.isReady()) return;
  const uint32_t recordId = extrasStore.state().tradeAskedRecordId;
  PokemonState mainState{};
  PokemonRecord record{};
  if (!store_.loadState(mainState)) return;
  const RecordLookup lookup = lookupRecord(store_, recordId, record);
  if (lookup == RecordLookup::ReadFailed) return;  // unsure: try again next time, never guess
  const bool written =
      extras::isTradeWritten(extrasStore.state(), lookup == RecordLookup::Found ? &record : nullptr);
  if (written && !resetTradedSideData(recordId)) {
    LOG_ERR("PokemonService", "Failed to clear old data of traded record %u", static_cast<unsigned>(recordId));
    return;
  }
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return;
  extras::settleTrade(*copy, mainState, written);
  if (!extrasStore.commit(*copy)) LOG_ERR("PokemonService", "Failed to settle a trade");
}

bool PokemonService::resetTradedSideData(const uint32_t recordId) {
  if (!battleStore_.isLoaded() || !movesetStore_.isLoaded() || !ivEvStore_.isLoaded()) return false;
  if (battleStore_.findEntry(recordId) != nullptr && !battleStore_.removeEntry(recordId)) return false;
  if (movesetStore_.findEntry(recordId) != nullptr && !movesetStore_.removeEntry(recordId)) return false;
  clearPendingIvEvRoll(recordId);
  // New hidden stats over the old ones in one write, no training kept.
  IvEvEntry fresh{};
  fresh.recordId = recordId;
  rollIvSet(random_, fresh.iv);
  if (ivEvStore_.upsertEntry(fresh)) return true;
  if (ivEvStore_.findEntry(recordId) != nullptr) return false;
  cachePendingIvEvRoll(fresh);  // nothing old there: ensureIvEv() retries with these
  return true;
}

// --- Safari Zone ----------------------------------------------------------

bool PokemonService::extrasSafariShown() const {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  return !extrasStore.readOnly() && extras::safariShown(extrasStore.state());
}

uint8_t PokemonService::leaderLevel(const PokemonState& state) const {
  PokemonRecord leader{};
  return state.partyRecordIds[0] != 0 && store_.readRecord(state.partyRecordIds[0], leader)
             ? levelForXp(leader.totalXp)
             : 0;
}

void PokemonService::settleExtrasSafariCatch() {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  const uint32_t pendingId = extrasStore.state().safariPendingRecordId;
  if (pendingId == 0 || extrasStore.readOnly()) return;
  PokemonState state{};
  PokemonRecord record{};
  if (loadReadyState(state) != ServiceStatus::Ok) return;
  const RecordLookup lookup = lookupRecord(store_, pendingId, record);
  if (lookup == RecordLookup::ReadFailed) return;  // unsure: try again next time, never guess
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return;
  extras::resolvePendingSafari(*copy, lookup == RecordLookup::Found ? &record : nullptr, state, leaderLevel(state),
                               random_);
  if (!extrasStore.commit(*copy)) LOG_ERR("PokemonService", "Failed to settle a pending Safari catch");
}

ServiceStatus PokemonService::beginExtrasSafari() {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly()) return ServiceStatus::NotApplicable;
  PokemonState state{};
  const ServiceStatus stateStatus = loadReadyState(state);
  if (stateStatus != ServiceStatus::Ok) return stateStatus;
  if (!hasRoomForCatch(state)) return ServiceStatus::BoxFull;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return ServiceStatus::StorageError;
  if (!extras::startSafariVisit(*copy, state, leaderLevel(state), random_)) return ServiceStatus::NotApplicable;
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to start a Safari visit");
    return ServiceStatus::StorageError;
  }
  return ServiceStatus::Ok;
}

ServiceStatus PokemonService::playExtrasSafari(const extras::SafariAction action, extras::SafariTurn& turn,
                                               uint32_t& recordId) {
  turn = {};
  recordId = 0;
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly()) return ServiceStatus::NotApplicable;
  settleExtrasPendingHatch();
  settleExtrasSafariCatch();
  PokemonState state{};
  const ServiceStatus stateStatus = loadReadyState(state);
  if (stateStatus != ServiceStatus::Ok) return stateStatus;
  if (action == extras::SafariAction::Ball && !hasRoomForCatch(state)) return ServiceStatus::BoxFull;
  const uint8_t level = leaderLevel(state);
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return ServiceStatus::StorageError;
  if (!extras::playSafariTurn(*copy, action, state, level, random_, turn)) return ServiceStatus::NotApplicable;
  const bool caught = turn.outcome == extras::SafariOutcome::Caught;

  // 1. The turn, in extras; for a catch, with the id its record will get.
  const uint32_t newId = caught ? store_.nextRecordId() : 0;
  if ((caught && !extras::beginSafariCatch(*copy, newId)) || !extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to save a Safari turn");
    return ServiceStatus::StorageError;
  }
  if (!caught) return ServiceStatus::Ok;

  // 2. The record, appended to the main save exactly like a catch (R3).
  const bool newToPokedex = !isSpeciesMarked(state.caughtSpecies, copy->safariSpeciesId);
  const bool shiny = copy->safariShiny != 0;
  RecordMutation mutation{};
  if (!extras::buildSafariRecord(*copy, state, mutation) || !store_.commit(state, mutation)) {
    LOG_ERR("PokemonService", "Failed to append a Safari catch");
    // A write reported as failed can still be on the card, so the save is
    // opened again and says whether it holds the catch. If it cannot be opened,
    // the catch stays pending and is settled the next time.
    if (store_.begin() == StoreBeginResult::Ready) settleExtrasSafariCatch();
    return ServiceStatus::StorageError;
  }
  dropStaleEntries(newId);
  ensureIvEv(newId, shiny);

  // 3. Done, in extras: the next Pokemon, or the end. A failure here is settled
  // on the next Safari use.
  turn.visitOver = extras::finishSafariCatch(*copy, state, level, random_);
  extras::recordQuestCatch(*copy, newToPokedex);
  if (!extrasStore.commit(*copy)) LOG_ERR("PokemonService", "Failed to finish a Safari catch");
  recordId = newId;
  return ServiceStatus::Ok;
}

ServiceStatus PokemonService::leaveExtrasSafari() {
  PokemonExtrasStore& extrasStore = devicePokemonExtrasStore();
  if (extrasStore.readOnly() || !extras::safariVisitOpen(extrasStore.state())) return ServiceStatus::NotApplicable;
  const StatePtr copy = copyExtrasState(extrasStore);
  if (!copy) return ServiceStatus::StorageError;
  extras::endSafariVisit(*copy);
  if (!extrasStore.commit(*copy)) {
    LOG_ERR("PokemonService", "Failed to leave the Safari Zone");
    return ServiceStatus::StorageError;
  }
  return ServiceStatus::Ok;
}

void PokemonService::healExtrasTowerParty() {
  PokemonState state{};
  if (!store_.loadState(state)) return;
  std::array<BattleRecordEntry, PARTY_SIZE> healedEntries{};
  size_t healedCount = 0;
  std::array<PokemonRecord, PARTY_SIZE> partyRecords{};
  store_.readRecords(std::span<const uint32_t>(state.partyRecordIds.data(), PARTY_SIZE),
                     std::span<PokemonRecord>(partyRecords.data(), PARTY_SIZE));
  for (size_t slot = 0; slot < PARTY_SIZE; ++slot) {
    const uint32_t recordId = state.partyRecordIds[slot];
    if (recordId == 0) continue;
    const BattleRecordEntry* existing = battleStore_.findEntry(recordId);
    if (existing == nullptr) continue;  // never fought: synthesizes at full HP/PP
    const PokemonRecord& record = partyRecords[slot];
    if (record.recordId != recordId) continue;
    const BaseStats* stats = baseStatsFor(record.speciesId);
    if (stats == nullptr) continue;
    const IvEvEntry ivEv = ensureIvEv(recordId);
    if (ivEv.recordId != recordId) continue;  // unreadable: its max HP is unknown
    constexpr size_t hpIndex = static_cast<size_t>(StatIndex::Hp);
    BattleRecordEntry healed = *existing;
    healed.currentHp = battleMaxHp(stats->hp, levelForXp(record.totalXp), ivEv.iv[hpIndex], ivEv.ev[hpIndex]);
    for (size_t moveSlot = 0; moveSlot < BATTLE_MOVE_SLOTS; ++moveSlot) {
      if (healed.moves[moveSlot] == 0) continue;
      const MoveData* move = moveData(healed.moves[moveSlot]);
      if (move != nullptr) healed.pp[moveSlot] = maxPpFor(move->pp, healed.ppUp[moveSlot]);
    }
    healed.status = Ailment::None;
    healed.statusTurns = 0;
    healed.toxicCounter = 0;
    if (healed == *existing) continue;
    healedEntries[healedCount++] = healed;
  }
  if (healedCount > 0) {
    battleStore_.upsertEntries(std::span<const BattleRecordEntry>(healedEntries.data(), healedCount));
  }
}

}  // namespace pokemon

#endif
