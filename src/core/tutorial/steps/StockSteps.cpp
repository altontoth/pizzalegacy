/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tutorial/steps/Chapters.h"

#include <algorithm>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "core/food/Ingredient.h"
#include "core/food/IngredientCategory.h"
#include "core/food/IngredientCategoryType.h"
#include "core/food/Pizza.h"
#include "core/food/Recipe.h"
#include "core/food/Topping.h"
#include "core/restaurant/Restaurant.h"
#include "core/restaurant/RestaurantInventory.h"
#include "core/state/GameState.h"
#include "core/state/UIState.h"
#include "core/tutorial/TutorialStep.h"
#include "core/tutorial/steps/StepHelpers.h"

namespace core::tutorial::steps {

namespace {

const std::vector<std::string> ordering_items = {"ingredient_", "Single Order",
                                                 "Back"};

bool on_stock_category(const GameState& gs, IngredientCategory category) {
  const auto* view = gs.ui().top_as<IngredientCategoryViewState>();
  return view && view->category == category;
}

bool on_a_stock_screen(const UIState& top) {
  return std::holds_alternative<IngredientCategoryViewState>(top) ||
         std::holds_alternative<IngredientSupplierListState>(top) ||
         std::holds_alternative<IngredientOrderState>(top);
}

bool margherita_stocked(const GameState& gs, IngredientCategory category) {
  const auto* restaurant = the_restaurant(gs);
  const auto* recipe = baked_margherita(gs);
  if (!restaurant || !recipe) {
    return false;
  }
  return std::ranges::all_of(
      recipe->pizza().toppings(), [&](const auto& topping) {
        const auto type = topping->ingredient()->type();
        if (core::food::CategoryRegistry::from_ingredient_id(
                static_cast<int>(type)) != category) {
          return true;
        }
        return restaurant->inventory().get_ingredient_stock(type)->quantity > 0;
      });
}

Step open_category(std::string name, std::string text, std::string button,
                   IngredientCategory category, ScreenMatch screen) {
  return Step{
      .name = std::move(name),
      .text = std::move(text),
      .screen = screen,
      .target = std::move(button),
      .click_filter = ClickFilter::target_only(),
      .completion = Completion::Condition,
      .condition =
          [category](const GameState& gs) {
            return on_stock_category(gs, category);
          },
  };
}

Step open_shop(std::string name, std::string text) {
  return Step{
      .name = std::move(name),
      .text = std::move(text),
      .screen = on_screen<IngredientCategoryViewState>,
      .target = "Shop",
      .click_filter = ClickFilter::target_only(),
      .completion = Completion::Condition,
      .condition =
          [](const GameState& gs) {
            return gs.ui().is_top<IngredientSupplierListState>();
          },
  };
}

Step pick_supplier(std::string name, std::string text) {
  return Step{
      .name = std::move(name),
      .text = std::move(text),
      .screen = on_screen<IngredientSupplierListState>,
      .click_filter = ClickFilter::allow({"supplier_", "Turn Page"}),
      .panel = PanelPlace::Bottom,
      .completion = Completion::Condition,
      .condition =
          [](const GameState& gs) {
            return gs.ui().is_top<IngredientOrderState>();
          },
  };
}

Step order(std::string name, std::string text, IngredientCategory category) {
  return Step{
      .name = std::move(name),
      .text = std::move(text),
      .screen = on_screen<IngredientOrderState>,
      .target = "Single Order",
      .click_filter = ClickFilter::allow(ordering_items),
      .panel = PanelPlace::Bottom,
      .completion = Completion::Condition,
      .condition =
          [category](const GameState& gs) {
            return margherita_stocked(gs, category);
          },
  };
}

} // namespace

std::vector<Step> stock_steps() {
  return {
      Step{
          .name = "open_stock",
          .text = "You have a recipe, an oven and people to do the work. "
                  "What is still missing is something to put on the pizza. "
                  "Click Stock.",
          .screen = on_screen<RestaurantViewState>,
          .target = "Stock",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<StockMainState>();
              },
      },
      open_category("stock_vegetables",
                    "This is the stock of this restaurant, split into the "
                    "same four groups as the ingredient boxes. The tomatoes "
                    "and olives come first. Click Vegetables.",
                    "Vegetables", IngredientCategory::VEGETABLES,
                    on_screen<StockMainState>),
      open_shop("vegetables_shop",
                "Each ingredient shows the quality of what you have, how "
                "much of it, and how many days that will last. Yours is "
                "empty. Click Shop to see who sells vegetables."),
      pick_supplier("vegetables_supplier",
                    "Suppliers differ in quality and price: better "
                    "ingredients cost more, and make a better pizza. Click "
                    "the one you want to buy from."),
      order("order_vegetables",
            "A left click on a row adds a kilogram, a right click takes one "
            "off. The ingredients your menu uses have a number under DAYS: "
            "how long the stock will last. Add tomatoes and olives for a "
            "few days, then click Single Order.",
            IngredientCategory::VEGETABLES),
      Step{
          .name = "back_to_stock",
          .text = "Now the cheese and the oregano. Click Back until you see "
                  "your stock of vegetables again.",
          .screen = on_a_stock_screen,
          .target = "Back",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<IngredientCategoryViewState>();
              },
      },
      open_category("stock_cheese",
                    "The tomatoes and olives are in. Click Cheese, which "
                    "has the herbs as well.",
                    "Cheese", IngredientCategory::CHEESE,
                    on_screen<IngredientCategoryViewState>),
      open_shop("cheese_shop", "Click Shop."),
      pick_supplier("cheese_supplier", "Pick a supplier."),
      order("order_cheese",
            "Add mozzarella, parmesan and oregano, then click Single Order.",
            IngredientCategory::CHEESE),
      Step{
          .name = "leave_stock",
          .text = "Everything your Pizza Margherita needs is in stock. "
                  "Click Back until you are in the restaurant again.",
          .screen = on_a_stock_screen,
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
