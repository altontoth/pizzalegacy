/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tutorial/TutorialSteps.h"

#include <algorithm>
#include <iterator>
#include <vector>

#include "core/tutorial/TutorialStep.h"
#include "core/tutorial/steps/Chapters.h"

namespace core::tutorial {

const std::vector<Step>& tutorial_steps() {
  static const std::vector<Step> all = [] {
    std::vector<Step> joined;
    for (const auto chapter :
         {steps::city_map_steps, steps::furnishing_steps, steps::recipe_steps,
          steps::menu_steps, steps::staff_steps, steps::stock_steps,
          steps::capacity_steps, steps::opening_steps}) {
      auto chapter_steps = chapter();
      std::ranges::move(chapter_steps, std::back_inserter(joined));
    }
    return joined;
  }();
  return all;
}

} // namespace core::tutorial
