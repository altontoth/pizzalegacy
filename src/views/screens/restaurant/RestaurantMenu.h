/*
 * SPDX-FileCopyrightText: 2025 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <optional>

#include "core/common/Ids.h"
#include "core/restaurant/Restaurant.h"
#include "core/state/InterruptionRate.h"
#include "core/state/UIState.h"
#include "engine/input/TextSession.h"
#include "views/base/RestaurantSubView.h"

class RestaurantMenu : public RestaurantSubView,
                       public debug::AutoLabel<RestaurantMenu> {
public:
  RestaurantMenu(GameContext& context, GameState& state,
                 const RestaurantMenuState& menu_state);
  void tick() override;
  void render(const RenderContext& ctx) override;
  InterruptionRate interruption_rate() const override {
    return InterruptionRate::OnAction;
  }

private:
  void set_up_buttons();
  void render_menu_view(const RenderContext& ctx);
  void render_sales_view(const RenderContext& ctx);
  void render_customer_ratings_view(const RenderContext& ctx);

  void begin_price_edit(int row);
  void end_price_edit();
  void commit_price_edit();

  bool on_text(const input::TextEvent& ev) override;
  bool on_action(const input::ActionEvent& ev) override;
  void navigate_to_restaurant(core::RestaurantId new_id) override;

  static constexpr int max_price_input_length = 5;

  Restaurant* restaurant_;
  RestaurantMenuScreen current_screen_;
  int current_page_ = 0;
  std::optional<int> selected_row_;
  std::optional<int> editable_price_row_;
  std::string new_price_;
  std::optional<input::TextSession> text_session_;
};
