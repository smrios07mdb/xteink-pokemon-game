#if defined(CROSSINK_ENABLE_POKEMON) && defined(CROSSINK_POKEMON_EXTRAS)

// Awards (docs/extras/features/15-awards.md): the list, the message for new
// awards, and the box on the Trainer Card.

#include <I18n.h>
#include <PokemonExtrasAwards.h>
#include <PokemonUiLayout.h>

#include <algorithm>
#include <cstdio>

#include "../PokemonActivity.h"
#include "ExtrasScreenHelpers.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "pokemon/PokemonExtrasStore.h"

using pokemon::extras::ui::centered;
using pokemon::extras::ui::itemName;

namespace {
// "50 Pokemon caught", "10 hours read", ...: the number is the rule's own.
void awardName(const pokemon::extras::Award award, const uint32_t need, char* out, const size_t size) {
  using pokemon::extras::Award;
  const auto number = static_cast<unsigned>(need);
  switch (award) {
    case Award::Pokedex50:
    case Award::Pokedex100:
    case Award::Pokedex151:
      snprintf(out, size, tr(STR_POKEMON_AWARD_POKEDEX), number);
      return;
    case Award::Read10Hours:
    case Award::Read50Hours:
    case Award::Read100Hours:
      snprintf(out, size, tr(STR_POKEMON_AWARD_HOURS), number);
      return;
    case Award::Book1:
      snprintf(out, size, "%s", tr(STR_POKEMON_AWARD_BOOK_ONE));
      return;
    case Award::Books10:
    case Award::Books25:
      snprintf(out, size, tr(STR_POKEMON_AWARD_BOOKS), number);
      return;
    case Award::Badges8:
      snprintf(out, size, tr(STR_POKEMON_AWARD_BADGES), number);
      return;
    case Award::Champion:
      snprintf(out, size, "%s", tr(STR_POKEMON_AWARD_CHAMPION));
      return;
    case Award::RivalLast:
      snprintf(out, size, "%s", tr(STR_POKEMON_AWARD_RIVAL));
      return;
  }
}
}  // namespace

bool PokemonActivity::showAwards(const Screen returnScreen) {
  pokemon::extras::AwardDelivery delivery{};
  if (!service_.takeExtrasAwards(delivery)) return false;
  if (!refreshSnapshot()) return true;  // it showed the error
  showMessage("", returnScreen);
  awardDelivery_ = delivery;
  showingAwards_ = true;
  return true;
}

void PokemonActivity::openAwards() {
  if (!showAwards(Screen::Awards)) setScreen(Screen::Awards);
}

// One Awards row: the award, its progress or state, and "Reward: ..." under it.
void PokemonActivity::awardRowText(const int index, const std::span<char> name, const std::span<char> value,
                                   const std::span<char> subtitle) const {
  namespace extras = pokemon::extras;
  const auto award = static_cast<extras::Award>(index);
  const extras::ExtrasState& extrasState = pokemon::devicePokemonExtrasStore().state();
  const extras::AwardGoal goal = extras::awardGoal(award, extrasState, snapshot_.state, awardBooksRead_);
  awardName(award, goal.need, name.data(), name.size());
  const uint8_t itemId = extras::awardItem(award);
  if ((awardsEarned_ & extras::awardBit(award)) == 0) {
    snprintf(value.data(), value.size(), tr(STR_POKEMON_AWARD_PROGRESS),
             static_cast<unsigned>(std::min(goal.have, goal.need)), static_cast<unsigned>(goal.need));
  } else {
    snprintf(value.data(), value.size(), "%s",
             itemId != 0 && (extrasState.awardsGiven & extras::awardBit(award)) == 0
                 ? tr(STR_POKEMON_AWARD_WAITING)
                 : tr(STR_POKEMON_AWARD_DONE));
  }
  char reward[48];
  if (itemId != 0) {
    snprintf(reward, sizeof(reward), "%s", itemName(static_cast<pokemon::EvolutionItem>(itemId)));
  } else {
    snprintf(reward, sizeof(reward), tr(STR_POKEMON_AWARD_SHINY),
             static_cast<unsigned>(extras::awardShinyDenominator(award)));
  }
  snprintf(subtitle.data(), subtitle.size(), tr(STR_POKEMON_AWARD_REWARD), reward);
}

// "Awards 1/2" while the list needs more than one page.
const char* PokemonActivity::awardsTitle(char* out, const size_t size) const {
  const char* title = tr(STR_POKEMON_EXTRAS_AWARDS);
  const int pageSize = rowsPerPage();
  if (pageSize < pokemon::extras::AWARD_COUNT) {
    snprintf(out, size, "%s %d/%d", title, pageStart() / pageSize + 1,
             (pokemon::extras::AWARD_COUNT + pageSize - 1) / pageSize);
    return out;
  }
  return title;
}

// "Awards: 4 of 12" and a mark for each, framed so it reads as a button, under
// the card's text lines. Empty with Awards off.
Rect PokemonActivity::trainerCardAwardsRect() const {
  if (!pokemon::devicePokemonExtrasStore().isFeatureEnabled(pokemon::extras::Feature::Awards)) return Rect{};
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int contentTop = metrics.topPadding + TouchHeaderBackButton::height(metrics, mappedInput) + 14;
  int top = contentTop + renderer.getLineHeight(UI_12_FONT_ID) + 8 + renderer.getLineHeight(UI_10_FONT_ID) + 8;
  for (const char* line : {streakLine_, ribbonLine_, postGameLine_}) {
    if (line[0] != '\0') top += renderer.getLineHeight(UI_10_FONT_ID) + 4;
  }
  constexpr int height = 44;
  constexpr int margin = 8;
  return Rect{margin, top, renderer.getScreenWidth() - 2 * margin, height};
}

void PokemonActivity::renderTrainerCardAwards() {
  const Rect box = trainerCardAwardsRect();
  if (box.height == 0) return;
  renderer.drawRoundedRect(box.x, box.y, box.width, box.height, 1, 6, true);
  char line[48];
  snprintf(line, sizeof(line), tr(STR_POKEMON_AWARDS_LINE),
           static_cast<unsigned>(pokemon::extras::awardTally(awardsEarned_)),
           static_cast<unsigned>(pokemon::extras::AWARD_COUNT));
  constexpr int pad = 12;
  renderer.drawText(UI_10_FONT_ID, box.x + pad,
                    box.y + pokemon::pokemonCenteredOffset(box.height, renderer.getLineHeight(UI_10_FONT_ID)), line);
  constexpr int mark = 14;
  constexpr int gap = 5;
  int x = box.x + box.width - pad - pokemon::extras::AWARD_COUNT * (mark + gap) + gap;
  const int y = box.y + pokemon::pokemonCenteredOffset(box.height, mark);
  for (uint8_t index = 0; index < pokemon::extras::AWARD_COUNT; ++index, x += mark + gap) {
    if ((awardsEarned_ & pokemon::extras::awardBit(static_cast<pokemon::extras::Award>(index))) != 0) {
      renderer.fillRect(x, y, mark, mark, true);
    } else {
      renderer.drawRect(x, y, mark, mark);
    }
  }
}

// The awards message: one "award: reward" line each, in award order.
void PokemonActivity::renderAwardsMessage(const int contentTop) {
  centered(renderer, UI_12_FONT_ID, contentTop + 8, tr(STR_POKEMON_AWARDS_NEW), EpdFontFamily::BOLD);
  constexpr int lineHeight = 30;
  int y = contentTop + 52;
  const auto& extrasState = pokemon::devicePokemonExtrasStore().state();
  for (uint8_t index = 0; index < pokemon::extras::AWARD_COUNT; ++index) {
    const auto award = static_cast<pokemon::extras::Award>(index);
    const uint16_t bit = pokemon::extras::awardBit(award);
    if (((awardDelivery_.listed | awardDelivery_.waiting) & bit) == 0) continue;
    char name[48];
    awardName(award, pokemon::extras::awardGoal(award, extrasState, snapshot_.state, 0).need, name, sizeof(name));
    char reward[48];
    const uint8_t itemId = pokemon::extras::awardItem(award);
    if (itemId != 0) {
      snprintf(reward, sizeof(reward), "%s", itemName(static_cast<pokemon::EvolutionItem>(itemId)));
    } else {
      snprintf(reward, sizeof(reward), tr(STR_POKEMON_AWARD_SHINY),
               static_cast<unsigned>(pokemon::extras::awardShinyDenominator(award)));
    }
    char line[112];
    snprintf(line, sizeof(line),
             (awardDelivery_.waiting & bit) != 0 ? tr(STR_POKEMON_AWARD_BAG_FULL) : tr(STR_POKEMON_AWARD_ROW), name,
             reward);
    centered(renderer, UI_10_FONT_ID, y, line);
    y += lineHeight;
  }
  if (awardDelivery_.itemCount > 0) centered(renderer, UI_10_FONT_ID, y + 12, tr(STR_POKEMON_AWARDS_IN_BAG));
}

#endif
