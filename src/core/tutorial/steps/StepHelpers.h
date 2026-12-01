/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <string>
#include <vector>

#include "core/character/Player.h"
#include "core/city/City.h"
#include "core/city/Property.h"
#include "core/food/PlayerRecipes.h"
#include "core/food/Recipe.h"
#include "core/food/StandardPizza.h"
#include "core/restaurant/Restaurant.h"
#include "core/state/GameState.h"
#include "core/state/UIState.h"
#include "core/tutorial/TutorialSteps.h"

namespace core::tutorial::steps {

inline std::vector<std::string> with(std::vector<std::string> items,
                                     const std::vector<std::string>& more) {
  items.insert(items.end(), more.begin(), more.end());
  return items;
}

inline const Property* the_premise(const GameState& gs) {
  const auto* city = gs.active_city();
  return city ? city->property_by_index(tutorial_premise.index()) : nullptr;
}

inline const Restaurant* the_restaurant(const GameState& gs) {
  const auto* property = the_premise(gs);
  if (!property || !property->restaurant_id()) {
    return nullptr;
  }
  return gs.restaurant(*property->restaurant_id());
}

constexpr core::food::StandardPizza margherita =
    core::food::StandardPizza::PizzaMargherita;

inline const PizzaDesignShown* pizza_screen(const GameState& gs) {
  const auto* design = gs.ui().top_as<PizzaDesignState>();
  return design ? &design->shown : nullptr;
}

inline const core::food::Recipe* baked_margherita(const GameState& gs) {
  const auto* player = gs.active_player();
  if (!player) {
    return nullptr;
  }
  const auto& slot =
      player->recipes().standard[core::food::to_index(margherita)];
  return slot.created() ? &*slot.recipe : nullptr;
}

} // namespace core::tutorial::steps
