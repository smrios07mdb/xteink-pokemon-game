#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

// Post-game (docs/extras/features/06-post-game.md): gym rematches and the Battle
// Tower, plus the trainer battle start that the rival shares with the tower.

#include <I18n.h>
#include <PokemonExtrasPostGame.h>

#include <algorithm>
#include <cstdio>

#include "../PokemonActivity.h"
#include "ExtrasScreenHelpers.h"
#include "pokemon/PokemonExtrasStore.h"

using pokemon::extras::ui::itemName;
using pokemon::extras::ui::speciesName;
using pokemon::extras::ui::trainerClassName;

bool PokemonActivity::postGameShown() const {
  return pokemon::extras::postGameAvailable(pokemon::devicePokemonExtrasStore().state(), snapshot_.state);
}

uint8_t PokemonActivity::partyTopLevel() const {
  uint8_t top = 0;
  for (int slot = 0; slot < snapshot_.partyCount; ++slot) {
    top = std::max(top, pokemon::levelForXp(snapshot_.party[slot].totalXp));
  }
  return top;
}

// M5: the row after the Champion opens the Battle Tower; a beaten gym
// is a rematch once post-game is open.
bool PokemonActivity::openPostGameRow(const uint8_t gymIndex) {
  if (postGameShown() && gymIndex > pokemon::GYM_COUNT) {
    setScreen(Screen::Tower);
    return true;
  }
  if (postGameShown() &&
      pokemon::gymProgressFor(snapshot_.state.battleProgress, gymIndex) == pokemon::GymProgress::Defeated) {
    askRematch(gymIndex);
    return true;
  }
  return false;
}

// M5: "Rematch" (and the wins so far) on the subtitle line, which
// spans the row, so long leader names are not cut.
void PokemonActivity::rematchRow(const int local, const uint8_t gymIndex) {
  rows_[local].value = nullptr;
  const uint8_t wins = pokemon::extras::rematchWinsFor(pokemon::devicePokemonExtrasStore().state(), gymIndex);
  char rematch[40];
  if (wins > 0) {
    snprintf(rematch, sizeof(rematch), tr(STR_POKEMON_REMATCH_WINS), static_cast<unsigned>(wins));
  } else {
    snprintf(rematch, sizeof(rematch), "%s", tr(STR_POKEMON_REMATCH));
  }
  // Replaces "Elite Four"/"Champion": the list order already says it.
  snprintf(values_[local].data(), values_[local].size(), "%s", rematch);
  rows_[local].subtitle = values_[local].data();
}

void PokemonActivity::askRematch(const uint8_t gymIndex) {
  if (firstUsablePartySlot() < 0) {
    showMessage(tr(STR_POKEMON_NO_USABLE_POKEMON), Screen::GymList);
    return;
  }
  const uint8_t passes = pokemon::devicePokemonExtrasStore().state().battlePasses;
  if (passes == 0) {
    showMessage(tr(STR_POKEMON_NO_BATTLE_PASS), Screen::GymList);
    return;
  }
  const pokemon::GymData* gym = pokemon::gymData(gymIndex);
  snprintf(message_, sizeof(message_), tr(STR_POKEMON_REMATCH_QUESTION), gym == nullptr ? "?" : gym->leaderName,
           static_cast<unsigned>(passes));
  confirmRematchGym_ = gymIndex;
  setScreen(Screen::RematchConfirm);
}

void PokemonActivity::confirmRematch() {
  const uint8_t gymIndex = confirmRematchGym_;
  confirmRematchGym_ = 0;
  if (selected_ != 0 || gymIndex == 0) {
    setScreen(Screen::GymList, gymIndex > 0 ? gymIndex - 1 : 0);
    return;
  }
  startRematch(gymIndex);
}

void PokemonActivity::startRematch(const uint8_t gymIndex) {
  if (firstUsablePartySlot() < 0) {
    showMessage(tr(STR_POKEMON_NO_USABLE_POKEMON), Screen::GymList);
    return;
  }
  if (pokemon::devicePokemonExtrasStore().state().battlePasses == 0) {
    showMessage(tr(STR_POKEMON_NO_BATTLE_PASS), Screen::GymList);
    return;
  }
  if (!pokemon::extras::buildRematchTeam(gymIndex, partyTopLevel(), playerStarterSpecies(), rematchTeam_)) {
    showMessage(tr(STR_POKEMON_NOT_APPLICABLE), Screen::GymList);
    return;
  }
  // The pass is spent (and saved) before the battle starts.
  const pokemon::ServiceStatus status = service_.beginExtrasRematch(gymIndex);
  if (status == pokemon::ServiceStatus::NotApplicable) {
    showMessage(tr(STR_POKEMON_NO_BATTLE_PASS), Screen::GymList);
    return;
  }
  if (status != pokemon::ServiceStatus::Ok) {
    showMessage(tr(STR_POKEMON_SAVE_ERROR), Screen::GymList);
    return;
  }
  rematchGym_ = gymIndex;
  if (!enterGymBattle(gymIndex)) {
    rematchGym_ = 0;
    showMessage(tr(STR_POKEMON_SAVE_ERROR), Screen::GymList);
  }
}

// M5: a rematch never marks the gym, a badge or the Hall of Fame.
void PokemonActivity::finishRematch(const uint8_t gymIndex, const bool won) {
  rematchGym_ = 0;
  if (won) service_.noteExtrasRematchWin(gymIndex);
  if (!refreshSnapshot()) return;
  if (!won) {
    showMessage(tr(STR_POKEMON_GYM_CHALLENGE_LOST), Screen::GymList);
    return;
  }
  const pokemon::GymData* gym = pokemon::gymData(gymIndex);
  char line[96];
  snprintf(line, sizeof(line), tr(STR_POKEMON_REMATCH_WON), gym == nullptr ? "?" : gym->leaderName);
  showMessage(line, Screen::GymList);
}

// Rows: Battle Passes, best run, [this run], then the actions: Start (no
// run), or Next battle and Leave (a run is on).
int PokemonActivity::towerRowCount() const {
  return pokemon::extras::towerRunActive(pokemon::devicePokemonExtrasStore().state()) ? 5 : 3;
}

void PokemonActivity::towerRowLabel(const int index, char* out, const size_t size) const {
  const auto& state = pokemon::devicePokemonExtrasStore().state();
  const bool active = pokemon::extras::towerRunActive(state);
  out[0] = '\0';
  if (index == 0) {
    snprintf(out, size, tr(STR_POKEMON_TOWER_PASSES), static_cast<unsigned>(state.battlePasses));
  } else if (index == 1) {
    snprintf(out, size, tr(STR_POKEMON_TOWER_BEST), static_cast<unsigned>(pokemon::extras::towerBestStreak(state)));
  } else if (!active) {
    snprintf(out, size, "%s", tr(STR_POKEMON_TOWER_START));
  } else if (index == 2) {
    snprintf(out, size, tr(STR_POKEMON_TOWER_RUN), static_cast<unsigned>(state.towerRunWins),
             static_cast<unsigned>(pokemon::extras::towerLevel(state.towerRunWins)));
  } else if (index == 3) {
    snprintf(out, size, "%s", tr(STR_POKEMON_TOWER_NEXT));
  } else {
    snprintf(out, size, "%s", tr(STR_POKEMON_TOWER_LEAVE));
  }
}

void PokemonActivity::activateTowerRow() {
  const auto& state = pokemon::devicePokemonExtrasStore().state();
  const bool active = pokemon::extras::towerRunActive(state);
  const int startRow = 2;
  const int nextRow = 3;
  const int leaveRow = 4;
  if (!active && selected_ == startRow) {
    if (firstUsablePartySlot() < 0) {
      showMessage(tr(STR_POKEMON_NO_USABLE_POKEMON), Screen::Tower);
      return;
    }
    const pokemon::ServiceStatus status = service_.beginExtrasTowerRun();
    if (status == pokemon::ServiceStatus::NotApplicable) {
      showMessage(tr(STR_POKEMON_NO_BATTLE_PASS), Screen::Tower);
      return;
    }
    if (status != pokemon::ServiceStatus::Ok || !enterTowerBattle()) {
      showMessage(tr(STR_POKEMON_SAVE_ERROR), Screen::Tower);
    }
    return;
  }
  if (active && selected_ == nextRow) {
    if (firstUsablePartySlot() < 0) {
      showMessage(tr(STR_POKEMON_NO_USABLE_POKEMON), Screen::Tower);
    } else if (!enterTowerBattle()) {
      showMessage(tr(STR_POKEMON_SAVE_ERROR), Screen::Tower);
    }
    return;
  }
  if (active && selected_ == leaveRow) {
    uint16_t wins = 0;
    if (service_.endExtrasTowerRun(wins) != pokemon::ServiceStatus::Ok) {
      showMessage(tr(STR_POKEMON_SAVE_ERROR), Screen::Tower);
      return;
    }
    char line[96];
    snprintf(line, sizeof(line), tr(STR_POKEMON_TOWER_OVER), static_cast<unsigned>(wins),
             static_cast<unsigned>(pokemon::extras::towerBestStreak(pokemon::devicePokemonExtrasStore().state())));
    showMessage(line, Screen::Tower);
  }
  // The info rows do nothing.
}

bool PokemonActivity::enterTowerBattle() {
  pokemon::extras::TowerOpponent opponent{};
  if (!pokemon::extras::towerOpponent(pokemon::devicePokemonExtrasStore().state(), opponent)) return false;
  roadTeam_ = opponent.team;
  roadTrainerClass_ = opponent.classId;
  towerBattle_ = true;
  rivalPoint_ = 0;
  return enterExtrasTrainerBattle(/*healCharges=*/0);
}

bool PokemonActivity::enterExtrasTrainerBattle(const uint8_t healCharges) {
  const int slot = firstUsablePartySlot();
  if (slot < 0 || !setupBattlePlayer(slot)) {
    towerBattle_ = false;
    rivalPoint_ = 0;
    return false;
  }
  gymChallengeIndex_ = ROAD_TRAINER_INDEX;
  rematchGym_ = 0;
  gymChallengeTeamProgress_ = 0;
  for (size_t i = 0; i < pokemon::MAX_GYM_TEAM_SIZE; ++i) gymTeamOrder_[i] = static_cast<uint8_t>(i);
  gymBench_ = {};
  setupGymOpponent(0, challengeTeam()[0], /*preserveSideEffects=*/false);
  opponentHealChargesRemaining_ = healCharges;
  forcedBattleSwitch_ = false;
  battleRunAttempts_ = 0;
  char sentOut[96];
  snprintf(sentOut, sizeof(sentOut), tr(STR_POKEMON_SENT_OUT), challengeTrainerName(),
           speciesName(battleOpponent_.speciesId));
  char go[64];
  snprintf(go, sizeof(go), tr(STR_POKEMON_GO), speciesName(battlePlayer_.speciesId));
  snprintf(battleLog_, sizeof(battleLog_), "%s\n%s", sentOut, go);
  setScreen(Screen::Battle);
  return true;
}

uint32_t PokemonActivity::teamVictoryXp(const std::span<const pokemon::GymTeamMember> team) const {
  if (battlePartySlot_ < 0 || battlePartySlot_ >= snapshot_.partyCount) return 0;
  const uint8_t playerLevel = pokemon::levelForXp(snapshot_.party[battlePartySlot_].totalXp);
  uint32_t xp = 0;
  for (const pokemon::GymTeamMember& member : team) xp += pokemon::battleVictoryXp(member.level, playerLevel);
  return xp;
}

uint16_t PokemonActivity::playerStarterSpecies() {
  if (snapshot_.state.starterSpeciesId != 0) return snapshot_.state.starterSpeciesId;
  pokemon::PokemonRecord starter{};  // createStarter() always gives it record 1
  return service_.readRecord(1, starter) == pokemon::ServiceStatus::Ok ? starter.speciesId : 0;
}

void PokemonActivity::finishTowerBattle(const bool won, const bool playerAlsoFainted) {
  const char* trainerName = trainerClassName(roadTrainerClass_);
  const pokemon::TrainerTeam beaten = roadTeam_;
  towerBattle_ = false;
  gymChallengeIndex_ = 0;
  gymChallengeTeamProgress_ = 0;
  char line[192];
  int length = 0;
  if (won) {
    // XP like a gym: battleVictoryXp for each of the trainer's Pokemon, to
    // the one that finished the battle (road-trainer faints gave EVs only).
    // The service pays it only once the win itself is saved.
    const bool hasFighter = battlePartySlot_ >= 0 && battlePartySlot_ < snapshot_.partyCount;
    const uint32_t recordId = hasFighter ? snapshot_.party[battlePartySlot_].recordId : 0;
    const uint32_t xp = teamVictoryXp({beaten.members.data(), beaten.count});  // 0 without a fighter
    pokemon::extras::TowerWin win{};
    uint8_t reward = 0;
    if (service_.noteExtrasTowerWin(recordId, xp, win, reward) != pokemon::ServiceStatus::Ok) {
      showMessage(tr(STR_POKEMON_SAVE_ERROR), Screen::Tower);
      return;
    }
    if (!refreshSnapshot()) return;
    length = snprintf(line, sizeof(line), tr(STR_POKEMON_TRAINER_DEFEATED), trainerName);
    if (length > 0 && static_cast<size_t>(length) < sizeof(line)) {
      length += snprintf(line + length, sizeof(line) - length, "\n");
      length += snprintf(line + length, sizeof(line) - length, tr(STR_POKEMON_TOWER_WIN), static_cast<unsigned>(win.wins));
    }
    if (reward != 0 && length > 0 && static_cast<size_t>(length) < sizeof(line)) {
      length += snprintf(line + length, sizeof(line) - length, "\n");
      length += snprintf(line + length, sizeof(line) - length, tr(STR_POKEMON_TRAINER_LEFT_ITEM), trainerName,
                         itemName(static_cast<pokemon::EvolutionItem>(reward)));
    }
    if (length > 0 && static_cast<size_t>(length) < sizeof(line)) {
      snprintf(line + length, sizeof(line) - length, "\n%s", tr(STR_POKEMON_TOWER_HEALED));
    }
  } else {
    uint16_t wins = 0;
    if (service_.endExtrasTowerRun(wins) != pokemon::ServiceStatus::Ok) {
      showMessage(tr(STR_POKEMON_SAVE_ERROR), Screen::Tower);
      return;
    }
    if (!refreshSnapshot()) return;
    length = snprintf(line, sizeof(line), "%s", tr(STR_POKEMON_GYM_CHALLENGE_LOST));
    if (length > 0 && static_cast<size_t>(length) < sizeof(line)) {
      length += snprintf(line + length, sizeof(line) - length, "\n");
      snprintf(line + length, sizeof(line) - length, tr(STR_POKEMON_TOWER_OVER), static_cast<unsigned>(wins),
               static_cast<unsigned>(pokemon::extras::towerBestStreak(pokemon::devicePokemonExtrasStore().state())));
    }
  }
  (void)playerAlsoFainted;  // the tower heals between battles; the loss line says enough
  showMessage(line, Screen::Tower);
}

#endif
