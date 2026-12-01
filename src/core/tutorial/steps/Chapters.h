/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <vector>

#include "core/tutorial/TutorialStep.h"

namespace core::tutorial::steps {

std::vector<Step> city_map_steps();
std::vector<Step> furnishing_steps();
std::vector<Step> recipe_steps();
std::vector<Step> menu_steps();
std::vector<Step> staff_steps();
std::vector<Step> stock_steps();
std::vector<Step> capacity_steps();
std::vector<Step> opening_steps();

} // namespace core::tutorial::steps
