/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tutorial/steps/Chapters.h"

#include <string>
#include <variant>
#include <vector>

#include "core/food/BakeSession.h"
#include "core/food/Pizza.h"
#include "core/food/Recipe.h"
#include "core/food/StandardPizza.h"
#include "core/state/GameState.h"
#include "core/state/UIState.h"
#include "core/tutorial/TutorialStep.h"
#include "core/tutorial/steps/StepHelpers.h"
#include "engine/FormatCompat.h"

namespace core::tutorial::steps {

namespace {

using core::food::StandardPizza;

const std::string margherita_row{core::food::to_string(margherita)};
constexpr int imitation_wanted = 60;

const std::vector<std::string> baking_items = {
    "dd_",       "pizza fallback", "pizza_main_panel", "VEGETABLES",
    "MEAT",      "FRUIT",          "CHEESE",           "chopper",
    "Cook book", "Ingredients",    "View pizza",       "O.K."};

bool cook_book_open(const GameState& gs) {
  const auto* shown = pizza_screen(gs);
  return shown && shown->cook_book.has_value();
}

bool margherita_picked(const GameState& gs) {
  const auto* shown = pizza_screen(gs);
  return shown && shown->selected &&
         std::holds_alternative<StandardPizza>(*shown->selected) &&
         std::get<StandardPizza>(*shown->selected) == margherita;
}

bool baking_margherita(const GameState& gs, PizzaDesignMode mode) {
  const auto* design = gs.ui().top_as<PizzaDesignState>();
  return design && design->shown.mode == mode && design->bake &&
         design->bake->reference_id == margherita;
}

bool margherita_good_enough(const GameState& gs) {
  const auto* recipe = baked_margherita(gs);
  return recipe && recipe->pizza().imitation() >= imitation_wanted;
}

} // namespace

std::vector<Step> recipe_steps() {
  return {
      Step{
          .name = "open_recipes",
          .text = "Guests come for pizza, so you need a recipe. Click Recipe "
                  "list.",
          .screen = on_screen<RestaurantViewState>,
          .target = "Recipe list",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<PizzaDesignState>();
              },
      },
      Step{
          .name = "recipe_list",
          .text = "This is your recipe list. The first page holds the "
                  "standard pizzas from the cook book. You haven't baked any "
                  "of them yet. Let's start with a Pizza Margherita.",
          .screen = on_screen<PizzaDesignState>,
          .click_filter = ClickFilter::target_only(),
      },
      Step{
          .name = "pick_margherita",
          .text = "Click Pizza Margherita.",
          .screen = on_screen<PizzaDesignState>,
          .target = margherita_row,
          .click_filter = ClickFilter::allow({margherita_row}),
          .completion = Completion::Condition,
          .condition = margherita_picked,
      },
      Step{
          .name = "bake",
          .text = "Click Bake pizza to make your own Pizza Margherita.",
          .screen = on_screen<PizzaDesignState>,
          .target = "Bake pizza",
          .click_filter = ClickFilter::allow({margherita_row}),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return baking_margherita(gs, PizzaDesignMode::Design);
              },
      },
      Step{
          .name = "open_cook_book",
          .text = "Here is your pizza base. Click Cook book to see how the "
                  "cook book makes a Pizza Margherita.",
          .screen = on_screen<PizzaDesignState>,
          .target = "Cook book",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition = cook_book_open,
      },
      Step{
          .name = "read_cook_book",
          .text = "This is its page in the cook book: how much of each "
                  "ingredient goes on, in the order they go on, and three "
                  "pictures of the pizza being put together. Close it when "
                  "you have read it.",
          .screen = on_screen<PizzaDesignState>,
          .target = "button_Close",
          .panel = PanelPlace::Bottom,
          .completion = Completion::Condition,
          .condition = [](const GameState& gs) { return !cook_book_open(gs); },
      },
      Step{
          .name = "pizza_base",
          .text = "The four boxes at the top hold the ingredients: "
                  "vegetables, meat, fruit, and cheese with the herbs. Pick "
                  "one and click the pizza to put a piece down. A right-click "
                  "takes the last one off again, and the chopper at the "
                  "bottom left cuts a piece smaller.",
          .screen = on_screen<PizzaDesignState>,
          .click_filter = ClickFilter::target_only(),
      },
      Step{
          .name = "make_pizza",
          .text = "Now make your Pizza Margherita. Put the ingredients down "
                  "in the order the cook book lists them, as close to its "
                  "weights as you can. Cook book shows the page again, and "
                  "Ingredients shows your weights next to it. Click the "
                  "thumbs-up button when you are done, and the judges will "
                  "taste it.",
          .screen = on_screen<PizzaDesignState>,
          .click_filter = ClickFilter::allow(baking_items),
          .panel = PanelPlace::Bottom,
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<PizzaJudgesState>();
              },
      },
      Step{
          .name = "judges",
          .text = "The judges score how close your pizza comes to the cook "
                  "book. Click when they are done.",
          .screen = on_screen<PizzaJudgesState>,
          .panel = PanelPlace::Bottom,
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return baked_margherita(gs) &&
                       gs.ui().is_top<PizzaDesignState>();
              },
      },
      Step{
          .name = "bake_again",
          .text = compat::format(
              "Its imitation came out below {}%, which is too far from "
              "the cook book. Click Bake pizza and make it "
              "once more. The Cook book button there shows its page "
              "again.",
              imitation_wanted),
          .screen = on_screen<PizzaDesignState>,
          .completion = Completion::Condition,
          .condition = margherita_good_enough,
          .skip_if = margherita_good_enough,
      },
      Step{
          .name = "imitation",
          .text = "Your Pizza Margherita is on the recipe list now, and the "
                  "status panel shows it. Imitation, at the "
                  "bottom, is how close it came to the cook book. The closer "
                  "it is, the more guests like it.",
          .screen = on_screen<PizzaDesignState>,
          .target = "status_panel",
          .click_filter = ClickFilter::target_only(),
      },
  };
}

} // namespace core::tutorial::steps
