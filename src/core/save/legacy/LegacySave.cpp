/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/save/legacy/LegacySave.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace save::legacy {

namespace {

constexpr int SESSION_TIME_BLOCK = 43;
constexpr int SESSION_DAY = 44;
constexpr int SESSION_MONTH = 45;
constexpr int SESSION_YEAR_LOW = 46;
constexpr int SESSION_YEAR_HIGH = 47;

constexpr std::size_t DEPOT_RECORD_STOCK = 0;
constexpr std::size_t DEPOT_RECORD_COST = 4;
constexpr std::size_t DEPOT_RECORD_LAST_PRICE = 6;
constexpr std::size_t DEPOT_RECORD_QUALITY = 8;

constexpr std::size_t AI_MENU_RECIPE = 0;
constexpr std::size_t AI_MENU_PRODUCTION_COUNTER = 1;
constexpr std::size_t AI_MENU_MAX_PRODUCTION = 2;
constexpr std::size_t AI_MENU_HISTORY = 4;
constexpr std::size_t AI_MENU_SLOT_SIZE = 18;

constexpr std::size_t MISSION_ACTIVE_FLAG = 0;
constexpr std::size_t MISSION_CLAN = 1;
constexpr std::size_t MISSION_TYPE = 2;
constexpr std::size_t MISSION_QUANTITY = 4;
constexpr std::size_t MISSION_RISK = 5;
constexpr std::size_t MISSION_CITY = 6;
constexpr std::size_t MISSION_ITEM = 7;
constexpr std::size_t MISSION_CASH = 8;
constexpr std::size_t MISSION_REWARD = 12;
constexpr std::size_t MISSION_BUSTED = 20;
constexpr std::size_t MISSION_PICKUP_X = 22;
constexpr std::size_t MISSION_PICKUP_Y = 23;
constexpr std::size_t MISSION_DROPOFF_X = 24;
constexpr std::size_t MISSION_DROPOFF_Y = 25;
constexpr std::size_t MISSION_PICKUP_MONTH = 26;
constexpr std::size_t MISSION_PICKUP_DAY = 27;
constexpr std::size_t MISSION_PICKUP_BLOCK = 28;
constexpr std::size_t MISSION_DROPOFF_MONTH = 29;
constexpr std::size_t MISSION_DROPOFF_DAY = 30;
constexpr std::size_t MISSION_DROPOFF_BLOCK = 31;
constexpr std::size_t MISSION_BANK_ACCOUNTS = 32;
constexpr std::size_t MISSION_LAUNDER_DONE = 48;

constexpr int MISSION_TYPE_FIRST = 1;
constexpr int MISSION_TYPE_LAST = 5;

constexpr std::size_t MILESTONE_IDS = 0;
constexpr std::size_t MILESTONE_DAYS = 1;
constexpr std::size_t MILESTONE_MONTHS = 2;
constexpr std::size_t MILESTONE_YEARS = 3;
constexpr int MILESTONE_YEAR_BASE = 1900;

constexpr std::size_t LOAN_PRINCIPAL = 0;
constexpr std::size_t LOAN_TERM_MONTHS = 4;
constexpr std::size_t LOAN_INTEREST_RATE = 5;
constexpr std::size_t LOAN_CITY = 6;
constexpr std::size_t LOAN_BANK = 7;
constexpr std::size_t LOAN_MONTHLY_PAYMENT = 8;
constexpr std::size_t LOAN_MONTHLY_PRINCIPAL = 12;
constexpr std::size_t LOAN_MONTHLY_INTEREST = 16;

constexpr std::size_t INVESTMENT_AMOUNT = 0;
constexpr std::size_t INVESTMENT_MONTHS_LEFT = 4;
constexpr std::size_t INVESTMENT_BANK = 5;
constexpr std::size_t INVESTMENT_RATE = 6;
constexpr std::size_t INVESTMENT_CITY = 7;

constexpr std::size_t TASTE_FAT = 0;
constexpr std::size_t TASTE_SWEET = 2;
constexpr std::size_t TASTE_SALTY = 4;
constexpr std::size_t TASTE_HOT = 6;
constexpr std::size_t TASTE_SPICY = 11;
constexpr std::size_t TASTE_ROW_SIZE = 12;

constexpr std::size_t BALANCE_PROPERTY = 0;
constexpr std::size_t BALANCE_MACHINES = 4;
constexpr std::size_t BALANCE_FURNITURE = 8;
constexpr std::size_t BALANCE_WEAPONS = 12;
constexpr std::size_t BALANCE_SUPPLIES = 16;
constexpr std::size_t BALANCE_CASH = 20;
constexpr std::size_t BALANCE_CAPITAL = 24;
constexpr std::size_t BALANCE_LOANS = 28;
constexpr std::size_t BALANCE_DELIVERY_DEBTS = 32;
constexpr std::size_t BALANCE_DEBTS = 36;
constexpr std::size_t BALANCE_PROFIT = 40;

} // namespace

int LegacyDepotStock::stolen_category() const {
  if (!broken_in()) {
    return -1;
  }
  int found = -1;
  for (int c = 0; c < DEPOT_CATEGORY_COUNT; ++c) {
    bool all_zero = true;
    for (int slot = 0; slot < DEPOT_SLOTS_PER_CATEGORY; ++slot) {
      int id = (c * DEPOT_SLOTS_PER_CATEGORY) + slot;
      if (detail::u16le(bytes, static_cast<std::size_t>(id) *
                                   DEPOT_RECORD_SIZE) != 0) {
        all_zero = false;
        break;
      }
    }
    if (all_zero) {
      if (found >= 0) {
        return -1; // more than one is empty
      }
      found = c;
    }
  }
  return found;
}

std::vector<LegacyDepotIngredient> LegacyDepotStock::ingredients() const {
  std::vector<LegacyDepotIngredient> out;
  for (int id = 0; id < DEPOT_INGREDIENT_COUNT; ++id) {
    std::size_t o = static_cast<std::size_t>(id) * DEPOT_RECORD_SIZE;
    int kg = detail::u16le(bytes, o + DEPOT_RECORD_STOCK);
    if (kg <= 0) {
      continue;
    }
    out.push_back({id, kg * 1000, detail::u8(bytes, o + DEPOT_RECORD_QUALITY),
                   detail::u16le(bytes, o + DEPOT_RECORD_COST),
                   detail::u16le(bytes, o + DEPOT_RECORD_LAST_PRICE)});
  }
  return out;
}

LegacyDate LegacySave::date() const {
  LegacyDate d;
  d.block = session_byte(SESSION_TIME_BLOCK);
  d.day = session_byte(SESSION_DAY);
  d.month = session_byte(SESSION_MONTH);
  d.year =
      session_byte(SESSION_YEAR_LOW) | (session_byte(SESSION_YEAR_HIGH) << 8);
  return d;
}

std::array<int64_t, DAILY_PROFIT_DAYS>
LegacySave::daily_profit_history(int slot) const {
  std::array<int64_t, DAILY_PROFIT_DAYS> out{};
  for (int d = 0; d < DAILY_PROFIT_DAYS; ++d) {
    out[d] = detail::i32le(players.at(slot), PLAYER_DAILY_PROFITS + (d * 4));
  }
  return out;
}

std::array<int, NUM_CITIES> LegacySave::days_present(int slot) const {
  std::array<int, NUM_CITIES> out{};
  for (int city = 0; city < NUM_CITIES; ++city) {
    out[city] = detail::u8(players.at(slot), PLAYER_DAYS_PRESENT + city);
  }
  return out;
}

std::array<int64_t, LIQUIDITY_WEEKS> LegacySave::liquidity(int slot) const {
  std::array<int64_t, LIQUIDITY_WEEKS> out{};
  for (int w = 0; w < LIQUIDITY_WEEKS; ++w) {
    out[w] = detail::i32le(players.at(slot), PLAYER_LIQUIDITY + (w * 4));
  }
  return out;
}

std::array<int, NUM_WEAPON_TYPES> LegacySave::player_weapons(int slot) const {
  std::array<int, NUM_WEAPON_TYPES> out{};
  for (int i = 0; i < NUM_WEAPON_TYPES; ++i) {
    out[i] = detail::u8(players.at(slot), PLAYER_WEAPONS + i);
  }
  return out;
}

std::array<int64_t, NUM_WEAPON_TYPES>
LegacySave::player_weapon_unit_costs(int slot) const {
  std::array<int64_t, NUM_WEAPON_TYPES> out{};
  for (int i = 0; i < NUM_WEAPON_TYPES; ++i) {
    out[i] =
        detail::u32le(players.at(slot), PLAYER_WEAPON_UNIT_COSTS + (i * 4));
  }
  return out;
}

LegacyPlayerCharacter LegacySave::player_character(int slot) const {
  constexpr std::size_t first_name_len = 16;
  constexpr std::size_t last_name_len = 20;
  std::size_t base = static_cast<std::size_t>(slot) * PLAYER_CHARACTER_SIZE;
  LegacyPlayerCharacter pc;
  pc.first_name = detail::cstr(player_characters, base, first_name_len);
  pc.last_name =
      detail::cstr(player_characters, base + first_name_len, last_name_len);
  for (int i = 0; i < CHARACTER_STAT_COUNT; ++i) {
    pc.stats[i] = detail::u8(player_characters, base + CHARACTER_STATS + i);
  }
  return pc;
}

std::array<LegacyAiMenuSlot, AI_MENU_SLOTS>
LegacySave::ai_menu(int slot) const {
  const auto& c = players.at(slot);
  std::array<LegacyAiMenuSlot, AI_MENU_SLOTS> out{};
  for (int i = 0; i < AI_MENU_SLOTS; ++i) {
    std::size_t o =
        PLAYER_AI_MENU + (static_cast<std::size_t>(i) * AI_MENU_SLOT_SIZE);
    if (detail::u8(c, o + AI_MENU_RECIPE) == 0) {
      continue;
    }
    out[i].recipe_id = detail::u8(c, o + AI_MENU_RECIPE);
    out[i].production_counter = detail::u8(c, o + AI_MENU_PRODUCTION_COUNTER);
    out[i].max_production = detail::u8(c, o + AI_MENU_MAX_PRODUCTION);
    for (std::size_t d = 0; d < out[i].history.size(); ++d) {
      out[i].history[d] = detail::u16le(c, o + AI_MENU_HISTORY + (d * 2));
    }
  }
  return out;
}

std::optional<LegacyMafiaMission> LegacySave::mafia_mission(int slot) const {
  const auto record =
      detail::Bytes(players.at(slot)).subspan(PLAYER_MAFIA_MISSION);
  int type = detail::u8(record, MISSION_TYPE);
  if (type < MISSION_TYPE_FIRST || type > MISSION_TYPE_LAST) {
    return std::nullopt;
  }
  LegacyMafiaMission m;
  m.active_flag = detail::u8(record, MISSION_ACTIVE_FLAG);
  m.clan_index = detail::u8(record, MISSION_CLAN);
  m.mission_type = type;
  m.quantity = detail::u8(record, MISSION_QUANTITY);
  m.risk_pct = detail::u8(record, MISSION_RISK);
  m.city = detail::u8(record, MISSION_CITY);
  m.item_index = detail::u8(record, MISSION_ITEM);
  m.cash_amount = detail::u32le(record, MISSION_CASH);
  m.reward = detail::u32le(record, MISSION_REWARD);
  m.busted = detail::u16le(record, MISSION_BUSTED) != 0;
  m.pickup_tile = tile_index(detail::u8(record, MISSION_PICKUP_X),
                             detail::u8(record, MISSION_PICKUP_Y));
  m.dropoff_tile = tile_index(detail::u8(record, MISSION_DROPOFF_X),
                              detail::u8(record, MISSION_DROPOFF_Y));
  m.pickup_month = detail::u8(record, MISSION_PICKUP_MONTH);
  m.pickup_day = detail::u8(record, MISSION_PICKUP_DAY);
  m.pickup_block = detail::u8(record, MISSION_PICKUP_BLOCK);
  m.dropoff_month = detail::u8(record, MISSION_DROPOFF_MONTH);
  m.dropoff_day = detail::u8(record, MISSION_DROPOFF_DAY);
  m.dropoff_block = detail::u8(record, MISSION_DROPOFF_BLOCK);
  for (std::size_t i = 0; i < m.bank_accounts.size(); ++i) {
    m.bank_accounts[i] = static_cast<int>(
        detail::u32le(record, MISSION_BANK_ACCOUNTS + (i * 4)));
    m.launder_done[i] = detail::u8(record, MISSION_LAUNDER_DONE + i) != 0;
  }
  return m;
}

std::array<int64_t, NUM_CITIES>
LegacySave::weekly_city_profits(int slot) const {
  std::array<int64_t, NUM_CITIES> out{};
  for (int city = 0; city < NUM_CITIES; ++city) {
    out[city] = detail::i32le(players.at(slot),
                              PLAYER_WEEKLY_CITY_PROFITS + (city * 4));
  }
  return out;
}

std::vector<LegacyMilestone> LegacySave::milestones(int slot) const {
  std::vector<LegacyMilestone> out;
  std::size_t base =
      static_cast<std::size_t>(slot) * MILESTONE_SLOTS_PER_PLAYER;
  for (int i = 0; i < MILESTONE_SLOTS_PER_PLAYER; ++i) {
    std::size_t o = base + i;
    int id = detail::u8(milestone_log[MILESTONE_IDS], o);
    int year = detail::u8(milestone_log[MILESTONE_YEARS], o);
    if (id == 0 && year == 0) {
      continue;
    }
    out.push_back({id, detail::u8(milestone_log[MILESTONE_DAYS], o),
                   detail::u8(milestone_log[MILESTONE_MONTHS], o),
                   MILESTONE_YEAR_BASE + year});
  }
  return out;
}

std::vector<LegacyMilestone> LegacySave::mission_target() const {
  return milestones(NUM_CHAR_SLOTS);
}

std::vector<LegacyLoan> LegacySave::loans() const {
  std::vector<LegacyLoan> out;
  for (int player = 0; player < NUM_CHAR_SLOTS; ++player) {
    for (int slot = 0; slot < BANK_SLOTS_PER_PLAYER; ++slot) {
      std::size_t off =
          (((static_cast<std::size_t>(player) * BANK_SLOTS_PER_PLAYER) + slot) *
           LOAN_RECORD_SIZE);
      uint32_t principal = detail::u32le(loan_admin, off + LOAN_PRINCIPAL);
      if (principal == 0) {
        continue;
      }
      out.push_back({player, principal,
                     detail::u32le(loan_admin, off + LOAN_MONTHLY_PAYMENT),
                     detail::u32le(loan_admin, off + LOAN_MONTHLY_PRINCIPAL),
                     detail::u32le(loan_admin, off + LOAN_MONTHLY_INTEREST),
                     detail::u8(loan_admin, off + LOAN_TERM_MONTHS),
                     detail::u8(loan_admin, off + LOAN_INTEREST_RATE),
                     detail::u8(loan_admin, off + LOAN_CITY),
                     detail::u8(loan_admin, off + LOAN_BANK)});
    }
  }
  return out;
}

std::vector<LegacyInvestment> LegacySave::investments() const {
  std::vector<LegacyInvestment> out;
  for (int player = 0; player < NUM_CHAR_SLOTS; ++player) {
    for (int slot = 0; slot < BANK_SLOTS_PER_PLAYER; ++slot) {
      std::size_t off =
          (((static_cast<std::size_t>(player) * BANK_SLOTS_PER_PLAYER) + slot) *
           INVESTMENT_RECORD_SIZE);
      uint32_t amount =
          detail::u32le(bank_investments, off + INVESTMENT_AMOUNT);
      if (amount == 0) {
        continue;
      }
      out.push_back({player, amount,
                     detail::u8(bank_investments, off + INVESTMENT_MONTHS_LEFT),
                     detail::u8(bank_investments, off + INVESTMENT_BANK),
                     detail::u8(bank_investments, off + INVESTMENT_RATE),
                     detail::u8(bank_investments, off + INVESTMENT_CITY)});
    }
  }
  return out;
}

std::array<LegacyTasteRow, NUM_DEMOGRAPHICS>
LegacySave::customer_tastes() const {
  std::array<LegacyTasteRow, NUM_DEMOGRAPHICS> out{};
  for (int d = 0; d < NUM_DEMOGRAPHICS; ++d) {
    std::size_t o = static_cast<std::size_t>(d) * TASTE_ROW_SIZE;
    out[d] = {.fat = detail::u16le(taste_table, o + TASTE_FAT),
              .sweet = detail::u16le(taste_table, o + TASTE_SWEET),
              .salty = detail::u16le(taste_table, o + TASTE_SALTY),
              .hot = detail::u16le(taste_table, o + TASTE_HOT),
              .spicy = detail::u8(taste_table, o + TASTE_SPICY)};
  }
  return out;
}

LegacyBalanceSheet LegacySave::balance_sheet(int slot) const {
  auto base = static_cast<std::size_t>(slot) * FINANCE_RECORD_SIZE;
  auto at = [&](std::size_t off) { return detail::i32le(finance, base + off); };
  return {
      .property = at(BALANCE_PROPERTY),
      .machines = at(BALANCE_MACHINES),
      .furniture = at(BALANCE_FURNITURE),
      .weapons = at(BALANCE_WEAPONS),
      .supplies = at(BALANCE_SUPPLIES),
      .cash = at(BALANCE_CASH),
      .capital = at(BALANCE_CAPITAL),
      .loans = at(BALANCE_LOANS),
      .delivery_debts = at(BALANCE_DELIVERY_DEBTS),
      .debts = at(BALANCE_DEBTS),
      .profit = at(BALANCE_PROFIT),
  };
}

LegacyMonthFinance read_month_finance(detail::Bytes receipts,
                                      detail::Bytes expenditure) {
  LegacyMonthFinance m;
  for (std::size_t c = 0; c < m.receipts.size(); ++c) {
    m.receipts[c] = detail::i32le(receipts, (c + 1) * 4);
  }
  for (std::size_t c = 0; c < m.expenditure.size(); ++c) {
    m.expenditure[c] = detail::i32le(expenditure, (c + 1) * 4);
  }
  return m;
}

namespace {

// Each player's row is four 32-bit receipt values and ten expenditure values.
constexpr std::size_t MONTH_RECEIPTS_ROW = 16;
constexpr std::size_t MONTH_EXPENDITURE_ROW = 40;

LegacyMonthFinance player_month_finance(detail::Bytes receipts,
                                        detail::Bytes expenditure, int player) {
  const auto p = static_cast<std::size_t>(player);
  return read_month_finance(receipts.subspan(p * MONTH_RECEIPTS_ROW),
                            expenditure.subspan(p * MONTH_EXPENDITURE_ROW));
}

} // namespace

LegacyMonthFinance LegacySave::current_month_finance(int player) const {
  return player_month_finance(current_month_receipts, current_month_expenditure,
                              player);
}

LegacyMonthFinance LegacySave::previous_month_finance(int player) const {
  return player_month_finance(previous_month_receipts,
                              previous_month_expenditure, player);
}

} // namespace save::legacy
