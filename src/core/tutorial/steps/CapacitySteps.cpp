/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tutorial/steps/Chapters.h"

#include <vector>

#include "core/state/AnimatedStatsScreen.h"
#include "core/state/GameState.h"
#include "core/state/UIState.h"
#include "core/tutorial/TutorialStep.h"
#include "core/tutorial/steps/StepHelpers.h"

namespace core::tutorial::steps {

std::vector<Step> capacity_steps() {
  return {
      Step{
          .name = "open_stats",
          .text = "One more thing before you open. Click the button with "
                  "the two arrows, at the bottom right.",
          .screen = on_screen<RestaurantViewState>,
          .target = "Animated stats",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<AnimatedStatsState>();
              },
      },
      Step{
          .name = "open_capacity",
          .text = "Click Capacity.",
          .screen = on_screen<AnimatedStatsState>,
          .target = "Capacity",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                const auto* stats = gs.ui().top_as<AnimatedStatsState>();
                return stats && stats->screen == AnimatedStatsScreen::Capacity;
              },
      },
      Step{
          .name = "capacity",
          .text = "Each bar is how many guests that part of your restaurant "
                  "can handle in a day. From the top: your seats, your "
                  "stock, your chefs, your ovens and your waiters. The "
                  "shortest bar is the limiting factor for how many guests "
                  "you can serve in total. More chairs are useless if you "
                  "don't have the oven capacity to match.",
          .screen = on_screen<AnimatedStatsState>,
          .click_filter = ClickFilter::target_only(),
          .panel = PanelPlace::Bottom,
      },
      Step{
          .name = "leave_stats",
          .text = "Click Back to return to the restaurant.",
          .screen = on_screen<AnimatedStatsState>,
          .target = "Back",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<RestaurantViewState>();
              },
      },
  };
}

} // namespace core::tutorial::steps
