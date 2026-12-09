/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "core/save/legacy/LegacySave.h"

// Reads .GAM saves from the English DOS release of Pizza Tycoon. A save is the
// game's structs written one after another, some of them scrambled with their
// address in memory, and has no magic number or version.
namespace save::legacy {

class LegacySaveReader {
public:
  // Nullopt when the file is too short or ends early. A save can still parse
  // with bytes left over; LegacySave::consumed says how far it got.
  static std::optional<LegacySave> parse(std::span<const uint8_t> data);

  // Find the load base from the first static block and check the others
  // agree with it. Returns the load base, or nullopt without static blocks;
  // mismatch gets the name of the first block that doesn't agree.
  static std::optional<uint32_t> check_headers(const LegacySave& save,
                                               std::string* mismatch = nullptr);
};

} // namespace save::legacy
