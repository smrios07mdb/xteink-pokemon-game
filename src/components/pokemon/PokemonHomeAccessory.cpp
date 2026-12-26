#if defined(CROSSINK_ENABLE_POKEMON)

#include "PokemonHomeAccessory.h"

#include <I18n.h>
#include <PokemonDashboardLayout.h>
#include <PokemonSpecies.h>
#include <Utf8.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "CrossPointSettings.h"
#include "PokemonArt.h"
#include "components/UiAppHelpers.h"
#include "components/icons/homeExtraIcons.h"
#include "fontIds.h"

namespace pokemon {
namespace {

template <size_t Size>
const char* fit(const GfxRenderer& renderer, const int font, const char* source, const int width, char (&out)[Size],
                const EpdFontFamily::Style style = EpdFontFamily::REGULAR) {
  snprintf(out, Size, "%s", source == nullptr ? "" : source);
  int length = utf8SafeTruncateBuffer(out, static_cast<int>(strlen(out)));
  out[length] = '\0';
  while (length > 0 && renderer.getTextWidth(font, out, style) > width) {
    length = utf8SafeTruncateBuffer(out, length - 1);
    out[length] = '\0';
  }
  return out;
}

}  // namespace

bool pokemonHomeAccessorySupported(const uint8_t theme) {
  const auto selected = static_cast<CrossPointSettings::UI_THEME>(theme);
  return selected == CrossPointSettings::UI_THEME::CLASSIC || selected == CrossPointSettings::UI_THEME::MINIMAL ||
         selected == CrossPointSettings::UI_THEME::DASHBOARD || selected == CrossPointSettings::UI_THEME::LYRA ||
         selected == CrossPointSettings::UI_THEME::LYRA_3_COVERS ||
         selected == CrossPointSettings::UI_THEME::LYRA_CAROUSEL ||
         selected == CrossPointSettings::UI_THEME::ROUNDEDRAFF;
}

#if defined(CROSSINK_POKEMON_EXTRAS)
const char* pokemonWaitingLabel(const extras::WaitingSet waiting) {
  switch (extras::mostUrgentWaiting(waiting)) {
    case extras::Waiting::EggReady:
      return tr(STR_POKEMON_WAITING_EGG);
    case extras::Waiting::QuestReward:
      return tr(STR_POKEMON_WAITING_QUEST);
    case extras::Waiting::Trainer:
      return tr(STR_POKEMON_WAITING_TRAINER);
    case extras::Waiting::NewPokemon:
      return tr(STR_POKEMON_WAITING_NEW_POKEMON);
    case extras::Waiting::Evolution:
      return tr(STR_POKEMON_WAITING_EVOLUTION);
    case extras::Waiting::NewMove:
      return tr(STR_POKEMON_WAITING_MOVE);
    case extras::Waiting::Award:
    case extras::Waiting::AwardNoRoom:
      return tr(STR_POKEMON_WAITING_AWARD);
    case extras::Waiting::Trade:
      return tr(STR_POKEMON_WAITING_TRADE);
    case extras::Waiting::SafariTicket:
      return tr(STR_POKEMON_WAITING_SAFARI);
    case extras::Waiting::Rival:
      return tr(STR_POKEMON_WAITING_RIVAL);
    case extras::Waiting::Count:
      break;
  }
  return nullptr;
}
#endif

void drawPokemonHomeAccessory(const GfxRenderer& renderer, const PokemonDashboardSnapshot& snapshot,
                              const Rect bounds) {
  const DashboardLayout layout = pokemonDashboardLayout(bounds.width, bounds.height);
  if (!layout.valid) return;
  renderer.fillRect(bounds.x, bounds.y, bounds.width, bounds.height, false);
  if (snapshot.leader.recordId == 0) {
    // No starter yet: a Poke Ball and an invitation to pick one.
    const freeink::Icon& ball = bounds.height >= 64 ? icon_pokeball_64 : icon_pokeball_32;
    drawLucideIcon(renderer, ball, bounds.x + layout.sprite.x + (layout.sprite.width - ball.w) / 2,
                   bounds.y + (bounds.height - ball.h) / 2);
    const int textWidth = bounds.width - layout.identity.x - 6;
    char titleFit[40];
    char hintFit[48];
    renderer.drawText(UI_12_FONT_ID, bounds.x + layout.identity.x, bounds.y + 5,
                      fit(renderer, UI_12_FONT_ID, tr(STR_POKEMON), textWidth, titleFit, EpdFontFamily::BOLD), true,
                      EpdFontFamily::BOLD);
    renderer.drawText(UI_10_FONT_ID, bounds.x + layout.identity.x, bounds.y + bounds.height / 2 + 1,
                      fit(renderer, UI_10_FONT_ID, tr(STR_POKEMON_CHOOSE_STARTER), textWidth, hintFit));
    return;
  }
  const int spriteWidth = std::min(layout.sprite.width, layout.sprite.height * 4 / 3);
  const int spriteX = layout.sprite.x + (layout.sprite.width - spriteWidth) / 2;
  drawPokemonSpeciesArt(renderer, snapshot.leader.speciesId, true,
                        Rect{bounds.x + spriteX, bounds.y + layout.sprite.y, spriteWidth, layout.sprite.height});

  const SpeciesData* species = speciesData(snapshot.leader.speciesId);
  const char* speciesLabel = species == nullptr ? "???" : species->name;
  const LevelXpProgress progress = levelXpProgress(snapshot.leader.totalXp);
  char levelText[24];
  char xpText[40];
  snprintf(levelText, sizeof(levelText), "%s %u", tr(STR_POKEMON_LEVEL), progress.level);
  if (progress.required == 0) {
    snprintf(xpText, sizeof(xpText), "%s %s", tr(STR_POKEMON_EXP_SHORT), tr(STR_POKEMON_MAX));
  } else {
    snprintf(xpText, sizeof(xpText), "%s %lu / %lu", tr(STR_POKEMON_EXP_SHORT),
             static_cast<unsigned long>(progress.earned), static_cast<unsigned long>(progress.required));
  }

  const int top = bounds.y + 5;
  const int bottom = bounds.y + bounds.height / 2 + 1;
#if defined(CROSSINK_POKEMON_EXTRAS)
  // Something with a word is waiting: name and XP on the left, level and
  // "! Word" flush right, so the word never cuts into the numbers.
  if (const char* word = pokemonWaitingLabel(snapshot.waiting)) {
    char waitingText[48];
    snprintf(waitingText, sizeof(waitingText), "! %s", word);
    const int left = bounds.x + layout.identity.x;
    const int right = bounds.x + bounds.width - 22;  // the right edge of the Home menu rows
    const int levelWidth = renderer.getTextWidth(UI_10_FONT_ID, levelText);
    const int waitingWidth = renderer.getTextWidth(UI_10_FONT_ID, waitingText, EpdFontFamily::BOLD);
    const char* name = snapshot.leader.nickname[0] != '\0' ? snapshot.leader.nickname.data() : speciesLabel;
    char nameFit[40];
    char xpShort[40];
    renderer.drawText(UI_12_FONT_ID, left, top,
                      fit(renderer, UI_12_FONT_ID, name, right - left - levelWidth - 8, nameFit, EpdFontFamily::BOLD),
                      true, EpdFontFamily::BOLD);
    renderer.drawText(UI_10_FONT_ID, right - levelWidth, top, levelText);
    renderer.drawText(UI_10_FONT_ID, left, bottom,
                      fit(renderer, UI_10_FONT_ID, xpText, right - left - waitingWidth - 8, xpShort));
    renderer.drawText(UI_10_FONT_ID, right - waitingWidth, bottom, waitingText, true, EpdFontFamily::BOLD);
    return;
  }
#endif
  char speciesFit[40];
  char levelFit[24];
  char xpFit[40];
  renderer.drawText(UI_12_FONT_ID, bounds.x + layout.identity.x, top,
                    fit(renderer, UI_12_FONT_ID, speciesLabel, layout.identity.width, speciesFit, EpdFontFamily::BOLD),
                    true, EpdFontFamily::BOLD);
  if (snapshot.leader.nickname[0] != '\0') {
    char nicknameFit[40];
    renderer.drawText(
        UI_10_FONT_ID, bounds.x + layout.identity.x, bottom,
        fit(renderer, UI_10_FONT_ID, snapshot.leader.nickname.data(), layout.identity.width, nicknameFit));
  }
  renderer.drawText(UI_10_FONT_ID, bounds.x + layout.level.x, top,
                    fit(renderer, UI_10_FONT_ID, levelText, layout.level.width, levelFit));
  renderer.drawText(UI_10_FONT_ID, bounds.x + layout.xp.x, bottom,
                    fit(renderer, UI_10_FONT_ID, xpText, layout.xp.width, xpFit));
  if (snapshot.notice != DashboardNotice::None) {
    constexpr const char* indicator = "!";
    const int noticeX =
        bounds.x + layout.notice.x +
        (layout.notice.width - renderer.getTextWidth(UI_12_FONT_ID, indicator, EpdFontFamily::BOLD)) / 2;
    const int noticeY = bounds.y + (bounds.height - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
    renderer.drawText(UI_12_FONT_ID, noticeX, noticeY, indicator, true, EpdFontFamily::BOLD);
  }
}

}  // namespace pokemon

#endif
