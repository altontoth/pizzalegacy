/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tutorial/steps/Chapters.h"

#include <vector>

#include "core/food/Recipe.h"
#include "core/restaurant/Menu.h"
#include "core/restaurant/Restaurant.h"
#include "core/state/GameState.h"
#include "core/state/UIState.h"
#include "core/tutorial/TutorialStep.h"
#include "core/tutorial/steps/StepHelpers.h"

namespace core::tutorial::steps {

namespace {

bool margherita_on_menu(const GameState& gs) {
  const auto* restaurant = the_restaurant(gs);
  const auto* recipe = baked_margherita(gs);
  return restaurant && recipe && restaurant->menu().find(recipe->id());
}

} // namespace

std::vector<Step> menu_steps() {
  return {
      Step{
          .name = "pizza_info",
          .text = "Before the pizza goes on the menu, see what it costs to "
                  "make. Click Pizza info.",
          .screen = on_screen<PizzaDesignState>,
          .target = "Pizza info",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                const auto* shown = pizza_screen(gs);
                return shown && shown->mode == PizzaDesignMode::Info;
              },
      },
      Step{
          .name = "ingredient_costs",
          .text = "Costs is what the ingredients for one pizza come to. You "
                  "haven't bought any ingredients yet, so for now it is "
                  "based on the price level of the city. It can change with "
                  "the quality of the ingredients you buy.",
          .screen = on_screen<PizzaDesignState>,
          .click_filter = ClickFilter::target_only(),
          .panel = PanelPlace::Bottom,
      },
      Step{
          .name = "transfer",
          .text = "Transfer puts the recipe on the menu of this restaurant. "
                  "Click it, type 8 for a price of 8 dollars and press "
                  "Enter.",
          .screen = on_screen<PizzaDesignState>,
          .target = "Transfer",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition = margherita_on_menu,
      },
      Step{
          .name = "on_the_menu",
          .text = "Your Pizza Margherita is on the menu. The Menu button in "
                  "the restaurant shows the menu, and lets you change a "
                  "price later.",
          .screen = on_screen<PizzaDesignState>,
          .click_filter = ClickFilter::target_only(),
      },
      Step{
          .name = "leave_recipes",
          .text = "Click Back until you are in the restaurant again.",
          .screen = on_screen<PizzaDesignState>,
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
