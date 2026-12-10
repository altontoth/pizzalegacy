/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tutorial/steps/Chapters.h"

#include <vector>

#include "core/restaurant/Restaurant.h"
#include "core/state/GameState.h"
#include "core/state/UIState.h"
#include "core/tutorial/TutorialStep.h"
#include "core/tutorial/steps/StepHelpers.h"

namespace core::tutorial::steps {

namespace {

bool restaurant_open(const GameState& gs) {
  const auto* restaurant = the_restaurant(gs);
  return restaurant && restaurant->wants_open();
}

} // namespace

std::vector<Step> opening_steps() {
  return {
      Step{
          .name = "open_restaurant",
          .text = "Tables, an oven, a pizza on the menu, a chef, a waiter "
                  "and stock: that is everything. Click the key and confirm "
                  "to open your restaurant.",
          .screen = on_screen<RestaurantViewState>,
          .target = "Open/close",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition = restaurant_open,
      },
      Step{
          .name = "the_end",
          .text = "Your restaurant is open, but with a single pizza on the "
                  "menu you won't get many customers. Add a few more "
                  "standard pizzas, and try a creation of your own as well. "
                  "Also buy a new floor under Furnishing, and keep an eye "
                  "on Capacity so you know what is lacking.",
          .click_filter = ClickFilter::target_only(),
      },
  };
}

} // namespace core::tutorial::steps
