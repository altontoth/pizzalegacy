/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "core/save/legacy/LegacySave.h"

class GameState;
class GameContext;

// Loads an original .GAM save into the game. The factories build the cities
// as they do for a new game, and the save is then applied on top of them.
namespace save::legacy {

class LegacySaveLoader {
public:
  static void load(const LegacySave& save, GameState& state,
                   GameContext& context);
};

} // namespace save::legacy
