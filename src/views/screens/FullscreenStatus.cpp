/*
 * SPDX-FileCopyrightText: 2024 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "views/screens/FullscreenStatus.h"
#include "core/events/MilestoneId.h"
#include "core/state/GameState.h"
#include "engine/DisplayConstants.h"
#include "engine/FormatCompat.h"
#include "engine/gfx/Blit.h"
#include "engine/gfx/Color.h"
#include "engine/input/InputManager.h"
#include "engine/ui/InteractionEvent.h"
#include "resources/FontManager.h"

#include <cstdint>

namespace {

constexpr uint8_t override_text_slot = 253;
constexpr uint8_t override_shadow_slot = 254;

constexpr BackgroundColors
background_colors(core::events::ZwBackground background) {
  using enum core::events::ZwBackground;
  switch (background) {
  case BEGGING:
  case FORCED_LABOR:
  case EXECUTED:
  case BALANCE:
  case KIDNAPPED:
  case SWIM_WITH_FISHES:
  case RICH:
    return {.override_palette = true,
            .fg = override_text_slot,
            .shadow = override_shadow_slot,
            .fill = 240};
  case PRISON:
    return {.override_palette = false, .fg = 31, .shadow = 40, .fill = 32};
  case RESTAURANT:
    // Slot 240 is green in this palette; 191 is its darkest color.
    return {.override_palette = false, .fg = 1, .shadow = 2, .fill = 191};
  case POSITION:
    return {.override_palette = false, .fg = 1, .shadow = 11, .fill = 32};
  case PIZZA:
    return {.override_palette = false, .fg = 1, .shadow = 2, .fill = 224};
  case NONE:
    break;
  }
  return {};
}

} // namespace

FullscreenStatus::FullscreenStatus(GameContext& context, GameState& state,
                                   core::events::MilestoneId msg_id,
                                   std::function<void()> on_dismiss)
    : View(context, state), typewriter_(context_.font), message_id_(msg_id),
      listener_(context_.input->register_listener(*this)),
      on_dismiss_(std::move(on_dismiss)), background_([&]() -> const Surface& {
        const auto& msg_data = state_.career_log().get_data(msg_id);
        assert(state_.career_log().has_fullscreen(msg_id));
        return context_.vga->get(
            compat::format("gfx/zw{}", static_cast<int>(msg_data.background)));
      }()),
      colors_(
          background_colors(state_.career_log().get_data(msg_id).background)) {

  text_ = state_.career_log().fullscreen_text(msg_id).value_or("");

  constexpr ViewPoint text_origin{40, 288};
  constexpr int wrap_width = 562;
  TextStyle ts{.color = colors_.fg,
               .align = TextAnchor::Start,
               .shadow =
                   ShadowStyle{
                       .offset = {-2, 2},
                       .color = colors_.shadow,
                   },
               .line_spacing = 4};
  typewriter_.set_text(text_, text_origin, FontFace::ASTANDAR, ts, wrap_width);
  typewriter_.set_char_delay(1);
  typewriter_.start();

  interactions_.create_persistent_item(
      ViewRect{0, 0, DisplayConstants::SCREEN_WIDTH,
               DisplayConstants::SCREEN_HEIGHT},
      "fullscreen_status_dismiss", [this](views::ui::InteractionEvent ie) {
        if (ie.type == views::ui::InteractionEvent::Type::Click &&
            ie.button == views::ui::MouseButton::Left) {
          if (typewriter_.is_complete()) {
            dismiss();
          }
          else {
            typewriter_.skip_to_end();
            mark_dirty();
          }
        }
      });
}

void FullscreenStatus::tick() {
  if (typewriter_.tick()) {
    mark_dirty();
  }
}

void FullscreenStatus::render(const RenderContext& ctx) {
  ctx.surface->fill(colors_.fill);
  gfx::blit::blit_with_palette(*ctx.surface, background_);
  if (colors_.override_palette) {
    auto& pal = ctx.surface->colors();
    pal[override_text_slot] = gfx::Color{.r = 240, .g = 240, .b = 240};
    pal[override_shadow_slot] = gfx::Color{.r = 48, .g = 48, .b = 48};
    pal[colors_.fill] = gfx::Color{.r = 0, .g = 0, .b = 0};
  }
  typewriter_.render(*ctx.surface);
}

bool FullscreenStatus::on_action(const input::ActionEvent& ev) {
  if (!ev.state.pressed) {
    return false;
  }

  if (typewriter_.is_complete()) {
    dismiss();
  }
  else {
    typewriter_.skip_to_end();
    mark_dirty();
  }
  return true;
}

void FullscreenStatus::dismiss() {
  state_.ui().pop();
  if (on_dismiss_) {
    on_dismiss_();
  }
}
