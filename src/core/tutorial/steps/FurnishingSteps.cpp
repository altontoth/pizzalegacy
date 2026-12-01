/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tutorial/steps/Chapters.h"

#include <magic_enum/magic_enum.hpp>
#include <string>
#include <vector>

#include "core/factories/FurnitureFactory.h"
#include "core/factories/SupplierFactory.h"
#include "core/restaurant/Furniture.h"
#include "core/restaurant/PlacedFurniture.h"
#include "core/restaurant/Restaurant.h"
#include "core/restaurant/RestaurantLayout.h"
#include "core/restaurant/RestaurantTypes.h"
#include "core/state/GameState.h"
#include "core/state/UIState.h"
#include "core/supply/Supplier.h"
#include "core/tutorial/TutorialStep.h"
#include "core/tutorial/steps/StepHelpers.h"
#include "engine/FormatCompat.h"

namespace core::tutorial::steps {

namespace {

constexpr SupplierID supplier = SupplierID::SECOND_HAND_FURNITURE;
constexpr FurnitureType table = FurnitureType::ROUND_GRILL;
constexpr FurnitureType chair = FurnitureType::KITCHEN_WHITE;
constexpr int tables_wanted = 2;
constexpr int chairs_per_table = 2;
constexpr SupplierID oven_supplier = SupplierID::OVENS;
constexpr FurnitureType oven = FurnitureType::OVEN_SMALL;

const std::vector<std::string> allowed_room_items = {
    "rest_view_catchall", "furniture_ghost_tracker", "furn_R_", "scroll_edge_",
    "rmb_drag_scroller"};

const std::vector<std::string> allowed_kitchen_items = {
    "rest_view_catchall", "furniture_ghost_tracker", "furn_K_", "scroll_edge_",
    "rmb_drag_scroller"};

std::string supplier_item(SupplierID id) {
  return "supplier_" + SupplierFactory::create_supplier(id)->name();
}

std::string furniture_item(SupplierType type, FurnitureType furniture) {
  return compat::format("furniture_list.{}.{}", magic_enum::enum_name(type),
                        FurnitureFactory::create_furniture(furniture)->name());
}

int ordered(const GameState& gs, FurnitureType type) {
  const auto* list = gs.ui().top_as<FurnitureListState>();
  return list ? list->ordered(type) : 0;
}

bool shopping_for_kitchenware(const GameState& gs) {
  const auto* overview = gs.ui().top_as<CategoryOverviewState>();
  return overview && overview->type == SupplierType::KITCHENWARE;
}

bool tables_ready(const GameState& gs) {
  const auto* restaurant = the_restaurant(gs);
  if (!restaurant) {
    return false;
  }
  const auto& layout = *restaurant->layout();
  int ready = 0;
  for (const auto& placed : layout.placed_furniture()) {
    if (placed->furniture()->category() == FurnitureCategory::TABLE &&
        layout.linked_furniture_count(placed->id()) >= chairs_per_table) {
      ++ready;
    }
  }
  return ready >= tables_wanted;
}

bool oven_placed(const GameState& gs) {
  const auto* restaurant = the_restaurant(gs);
  return restaurant && restaurant->count_ovens() > 0;
}

} // namespace

std::vector<Step> furnishing_steps() {
  return {
      Step{
          .name = "open_furnishing",
          .text = "This is your restaurant. It is still empty, so let's get "
                  "some tables and chairs in. Click the Furnishings button.",
          .screen = on_screen<RestaurantViewState>,
          .target = "Furnishing",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "furniture",
          .text = "There are four categories of furnishings you can shop, you "
                  "can explore this later. For now, click Furniture.",
          .screen = on_screen<PurchasingState>,
          .target = "Furniture",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "shop",
          .text = "You get an overview of stats about your current furniture. "
                  "Click Shop to see a list of furniture vendors.",
          .screen = on_screen<CategoryOverviewState>,
          .target = "Shop",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "supplier",
          .text = "We don't have a lot of money (see the bottom of the status "
                  "panel for your current cash), so let's go with some 2nd "
                  "Hand Furniture. You can get better furniture once we get "
                  "some money coming in.",
          .screen = on_screen<SupplierListState>,
          .target = supplier_item(supplier),
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "order_tables",
          .text = "Click the Round Grill table twice to order two. A left "
                  "click increases the count, a right click decreases it.",
          .screen = on_screen<FurnitureListState>,
          .target = furniture_item(SupplierType::FURNITURE, table),
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return ordered(gs, table) >= tables_wanted;
              },
      },
      Step{
          .name = "order_chairs",
          .text = "Every table needs chairs. Click the Kitchen White chair "
                  "four times.",
          .screen = on_screen<FurnitureListState>,
          .target = furniture_item(SupplierType::FURNITURE, chair),
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return ordered(gs, chair) >= tables_wanted * chairs_per_table;
              },
      },
      Step{
          .name = "buy",
          .text = "Click BUY.",
          .screen = on_screen<FurnitureListState>,
          .target = "BUY",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "pay",
          .text = "This is the invoice. Click anywhere on it to pay so the "
                  "furniture will be delivered to your restaurant.",
          .screen = on_screen<FurnitureListState>,
          .target = ActivePopup{},
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<RestaurantViewState>();
              },
      },
      Step{
          .name = "place_furniture",
          .text =
              "Time to lay out your restaurant. A left click places an item, "
              "a right click rotates it. A chair only counts when it "
              "touches a table. A chair will automatically rotate to face the "
              "table you place it in contact with. You can switch between the "
              "tables and chairs with the arrows in the input panel, or by "
              "scrolling your mouse. Now place the tables and chairs.",
          .screen = on_screen<RestaurantViewState>,
          .click_filter = ClickFilter::allow(
              with(allowed_room_items, {"Next item", "Previous item"})),
          .panel = PanelPlace::Top,
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.restaurant_placement().empty();
              },
      },
      Step{
          .name = "kitchenware_now",
          .text = "Alright, the next thing we definitely need, is an oven."
                  " Click Kitchenware to go shopping.",
          .screen = on_screen<CategoryOverviewState>,
          .target = "Kitchenware",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition = shopping_for_kitchenware,
          .skip_if = [](const GameState& gs) { return !tables_ready(gs); },
      },
      Step{
          .name = "back_to_restaurant",
          .text = "Not every table has two chairs yet. Click Back to return "
                  "to the restaurant and fix that.",
          .screen = on_screen<CategoryOverviewState>,
          .target = "Back",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<RestaurantViewState>();
              },
          .skip_if = tables_ready,
      },
      Step{
          .name = "fix_chairs",
          .text = "Click a chair, click it again to pick it up, then put it "
                  "down touching a table.",
          .screen = on_screen<RestaurantViewState>,
          .click_filter = ClickFilter::allow(allowed_room_items),
          .panel = PanelPlace::Top,
          .completion = Completion::Condition,
          .condition = tables_ready,
          .skip_if = tables_ready,
      },
      Step{
          .name = "oven_furnishing",
          .text =
              "Guests can sit down now, that means it's time to get an oven."
              " Click Furnishing again to buy an oven.",
          .screen = on_screen<RestaurantViewState>,
          .target = "Furnishing",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
          .skip_if = shopping_for_kitchenware,
      },
      Step{
          .name = "kitchenware",
          .text = "This time click Kitchenware.",
          .screen = on_screen<PurchasingState>,
          .target = "Kitchenware",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
          .skip_if = shopping_for_kitchenware,
      },
      Step{
          .name = "oven_shop",
          .text = "Click Shop to see the vendors.",
          .screen = on_screen<CategoryOverviewState>,
          .target = "Shop",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "oven_supplier",
          .text = "Pick Ovens.",
          .screen = on_screen<SupplierListState>,
          .target = supplier_item(oven_supplier),
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "order_oven",
          .text = "Click Oven small once. It's faster than the grill and has a "
                  "higher quality, which your customers will appreciate.",
          .screen = on_screen<FurnitureListState>,
          .target = furniture_item(SupplierType::KITCHENWARE, oven),
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) { return ordered(gs, oven) >= 1; },
      },
      Step{
          .name = "buy_oven",
          .text = "Click BUY.",
          .screen = on_screen<FurnitureListState>,
          .target = "BUY",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "pay_oven",
          .text = "Click the invoice to pay for the oven.",
          .screen = on_screen<FurnitureListState>,
          .target = ActivePopup{},
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<RestaurantViewState>();
              },
      },
      Step{
          .name = "place_oven",
          .text = "Ovens go in the kitchen, so this is where you are now. "
                  "Left click to put the oven down anywhere inside the "
                  "walls.",
          .screen = on_screen<RestaurantViewState>,
          .click_filter = ClickFilter::allow(allowed_kitchen_items),
          .panel = PanelPlace::Top,
          .completion = Completion::Condition,
          .condition = oven_placed,
      },
      Step{
          .name = "oven_back_to_restaurant",
          .text = "The oven is in. Click Back to return to the restaurant.",
          .screen = on_screen<CategoryOverviewState>,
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
