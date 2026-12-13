/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "engine/Endian.h"
#include "resources/util/TextEncoding.h"

// An original Pizza Tycoon .GAM save, decoded. Blocks are kept as bytes, with
// accessors for the fields we understand. Game types stay in the loader.
namespace save::legacy {

inline constexpr int NUM_CHAR_SLOTS = 8;
inline constexpr int NUM_CITIES = 10;
inline constexpr int NUM_DEMOGRAPHICS = 6;
inline constexpr int WEAPON_PRICE_COLUMNS = 4;
inline constexpr int PLAYER_RECORD_SIZE = 1199;
inline constexpr int DEPOT_BLOCK_SIZE = 970;
inline constexpr int DEPOT_INGREDIENT_COUNT = 96; // 10-byte records, ids 0..95
inline constexpr int DEPOT_CATEGORY_COUNT = 4;    // veg, meat, fruit, cheese
inline constexpr int DEPOT_SLOTS_PER_CATEGORY = 24;
inline constexpr int DEPOT_RECORD_SIZE = 10;
inline constexpr int DEPOT_CAPACITY_OFFSET = 960; // u32 total capacity, kg
inline constexpr int DEPOT_BREAK_IN_OFFSET = 969; // u8 break-in flag
inline constexpr int PLAYER_CHARACTER_SIZE = 104;
inline constexpr int FINANCE_RECORD_SIZE = 48;
inline constexpr int LOAN_RECORD_SIZE = 20;
inline constexpr int INVESTMENT_RECORD_SIZE = 8;
// Both bank tables give each player four slots.
inline constexpr int BANK_SLOTS_PER_PLAYER = 4;
inline constexpr int STAFF_RECORD_SIZE = 70;
// Age to motivation, in the same order in staff records (from +0x30) and
// player character records (from +0x52).
inline constexpr int CHARACTER_STAT_COUNT = 18;
inline constexpr int AI_MENU_SLOTS = 10;
inline constexpr int MILESTONE_SLOTS_PER_PLAYER = 100;
inline constexpr int NUM_WEAPON_TYPES = 8;
inline constexpr int NUM_RECEIPT_CATEGORIES = 3;
inline constexpr int NUM_EXPENDITURE_CATEGORIES = 8;
inline constexpr int NUM_POPULARITY_COMPONENTS = 8;
inline constexpr int NUM_REPUTATION_EVENTS = 4;
inline constexpr int HISTORY_DAYS = 7;
inline constexpr int DAILY_PROFIT_DAYS = 30;
inline constexpr int LIQUIDITY_WEEKS = 50;
inline constexpr int NEWSPAPER_FRAGMENT_COUNT = 5;
inline constexpr int NUM_POSTERS = 9;
inline constexpr int NUM_TV_ADS = 9;
inline constexpr int PIZZA_CHART_PLACES = 10;
inline constexpr int ECONOMY_HISTORY_DAYS = 60;
inline constexpr int CONTACT_CATEGORIES = 5;
inline constexpr int CONTACTS_PER_CATEGORY = 10;
inline constexpr int JOB_MARKET_SLOTS = 256;
inline constexpr int QUEUED_CALL_SLOTS = 4;
inline constexpr int LAUNDER_ACCOUNTS = 4;
inline constexpr int MILESTONE_ARRAYS = 4;
inline constexpr int AD_SLOT_COUNT = 4; // flyers, poster, newspaper, tv

inline constexpr std::size_t PLAYER_WEAPONS = 15;
inline constexpr std::size_t PLAYER_WEAPON_UNIT_COSTS = 23;
inline constexpr std::size_t PLAYER_DEPOT_POINTERS = 131;
inline constexpr std::size_t PLAYER_WEEKLY_CITY_PROFITS = 171;
inline constexpr std::size_t PLAYER_DAILY_PROFITS = 211;
inline constexpr std::size_t PLAYER_RECIPE_COUNT = 379;
inline constexpr std::size_t PLAYER_CHARACTER_ID = 382;
inline constexpr std::size_t PLAYER_AI_MENU = 383;
inline constexpr std::size_t PLAYER_DAYS_PRESENT = 563;
inline constexpr std::size_t PLAYER_AI_EXPANSION_COOLDOWN = 589;
inline constexpr std::size_t PLAYER_MAFIA_MISSION = 593;
inline constexpr std::size_t PLAYER_CHAIN_NAME = 645;
inline constexpr std::size_t PLAYER_CHAIN_NAME_LEN = 20;
inline constexpr std::size_t PLAYER_LIQUIDITY = 665;
inline constexpr std::size_t PLAYER_AWAY_STATE = 867;
inline constexpr std::size_t PLAYER_COMPETITION_WILLINGNESS = 868;
inline constexpr std::size_t PLAYER_QUEUED_CALLS = 1169;
inline constexpr std::size_t PLAYER_INSURANCE_CLAIM = 1193;

inline constexpr std::size_t CHARACTER_SCORE = 36;
inline constexpr std::size_t CHARACTER_AWARD_BITS = 48;
inline constexpr std::size_t CHARACTER_SOCIAL_SCORE = 52;
inline constexpr std::size_t CHARACTER_UNDERWORLD_SCORE = 54;
inline constexpr std::size_t CHARACTER_CRIMINAL_RECORD = 56;
inline constexpr std::size_t CHARACTER_STATS = 82;
inline constexpr std::size_t CHARACTER_DAY_START = 102;
inline constexpr std::size_t CHARACTER_DAY_END = 103;

// The holder of a premise nobody holds; player ids are 0-7.
inline constexpr uint8_t PREMISE_OWNER_UNOWNED = 8;

inline constexpr int TILES_PER_ROW = 160;

constexpr int tile_index(int x, int y) { return (y * TILES_PER_ROW) + x; }

// Little-endian reads that throw when they'd run past the end of a block.
namespace detail {

using Bytes = std::span<const uint8_t>;

inline void require(Bytes b, std::size_t off, std::size_t len) {
  if (off + len > b.size()) {
    throw std::out_of_range("legacy save read past end of block");
  }
}

inline uint8_t u8(Bytes b, std::size_t off) {
  require(b, off, 1);
  return b[off];
}

inline int i8(Bytes b, std::size_t off) {
  return static_cast<int8_t>(u8(b, off));
}

inline uint16_t u16le(Bytes b, std::size_t off) {
  require(b, off, 2);
  return endian::read_u16le(b.data() + off);
}

inline int16_t i16le(Bytes b, std::size_t off) {
  return static_cast<int16_t>(u16le(b, off));
}

inline uint32_t u32le(Bytes b, std::size_t off) {
  require(b, off, 4);
  return endian::read_u32le(b.data() + off);
}

inline int32_t i32le(Bytes b, std::size_t off) {
  return static_cast<int32_t>(u32le(b, off));
}

inline std::string cstr(Bytes b, std::size_t off, std::size_t max) {
  std::string s;
  for (std::size_t i = 0; i < max; ++i) {
    uint8_t c = u8(b, off + i);
    if (c == 0) {
      break;
    }
    s.push_back(static_cast<char>(c));
  }
  return text::convert_platform_text(s);
}

} // namespace detail

// A scrambled block's header, which is its address in memory at save time. A
// static block's header is its symbol plus the load base; a heap block's
// address changes from run to run, so it has no expected_symbol.
struct HeaderCheck {
  std::string name;
  uint32_t header = 0;
  std::optional<uint32_t> expected_symbol;
};

struct LegacyDate {
  int year = 0;
  int month = 0;
  int day = 0;
  int block = 0; // 0-143, 10-minute units
};

// A bank loan, amounts in whole dollars and terms in months.
struct LegacyLoan {
  int player = 0;
  uint32_t principal = 0;
  uint32_t monthly_payment = 0;
  uint32_t monthly_principal = 0;
  uint32_t monthly_interest = 0;
  uint8_t term_months = 0;
  uint8_t interest_rate = 0; // annual, percent
  uint8_t city = 0;
  uint8_t bank = 0; // bank index within the city
};

// Which of a restaurant's chef, waiter or manager lists names a staff member.
enum class LegacyStaffRole { Unassigned, Chef, Waiter, Manager };

// One line of a human restaurant's menu. A recipe UID below
// STANDARD_PIZZA_COUNT is a standard pizza; anything above is the player's own.
// An AI keeps its menu in its player record instead, see ai_menu().
struct LegacyMenuItem {
  int recipe_uid = 0;
  int quality = 20; // rewritten at the end of the day
  int price_cents = 0;
  int cost_cents = 0; // ingredient cost per pizza
  int week_sold = 0;  // pizzas sold since the last weekly settlement
};

// One day of a restaurant's history. The save keeps the last seven finished
// days, newest last; a restaurant younger than a week fills from the end.
struct LegacyDayStats {
  int guests = 0; // customers attracted, before the split across menu items
  int orders = 0;
  int sold = 0;
  int demand_dollars = 0; // total value of demanded orders
  int sales_dollars = 0;  // revenue from fulfilled orders
  int cogs_dollars = 0;   // ingredients used
  int64_t expenditure_dollars = 0;
};

// A running advertising campaign. Slots are flyers, poster, newspaper and TV.
struct LegacyCampaign {
  int city = 0;
  int player = 0;
  int slot = 0;
  int days_left = 0;
  int variant = 0;       // the channel's option; the format for a newspaper
  int effectiveness = 0; // percent
  int price = 0;         // as shown: per day for flyers, the total otherwise
  // The newspaper's chosen slogan fragments.
  std::array<int, NEWSPAPER_FRAGMENT_COUNT> newspaper_fragments{};
};

// Receipts and expenditure totals for one month, whole dollars.
struct LegacyMonthFinance {
  // sales, coin machines, missions
  std::array<int64_t, NUM_RECEIPT_CATEGORIES> receipts{};
  // staff..others
  std::array<int64_t, NUM_EXPENDITURE_CATEGORIES> expenditure{};
};

// A month's figures from a receipts row and an expenditure row. Each row leads
// with the total of the categories that follow it.
LegacyMonthFinance read_month_finance(detail::Bytes receipts,
                                      detail::Bytes expenditure);

// A restaurant from a city file. An AI's record is shorter, so the human-only
// fields keep their defaults.
struct LegacyRestaurant {
  int city = 0;
  int owner = 0;  // player id
  int number = 0; // the owner's restaurant number, which contracts name
  bool human = false;
  int tile = 0;
  int x = 0;
  int y = 0;
  uint8_t range_raw = 0;    // 49-200, seeded at 50
  uint8_t range_tiles = 0;  // floor(sqrt(range_raw)); 0 until the first tick
  int total_popularity = 0; // sum of the 8 popularity components
  // the 8 popularity components, in file order
  std::array<int, NUM_POPULARITY_COMPONENTS> popularity{};
  int demand_ratio = 0; // "Local share" on the status panel, percent
  std::array<int, NUM_DEMOGRAPHICS> customer_counts{};
  int stars = 0;
  // Calculated again every day, but the save keeps them too.
  int quality_rating = 70;
  std::array<uint8_t, NUM_DEMOGRAPHICS> furniture_appeal{};
  std::array<uint8_t, NUM_DEMOGRAPHICS> menu_factor{};
  std::array<uint8_t, NUM_DEMOGRAPHICS> competitive_strength{};
  // What AI sabotage (smelly cheese, laxatives, rats) has taken off pizza
  // quality, from -120 to 120. It doesn't recover.
  int sabotage_contamination = 0;
  uint8_t average_stock_quality = 0;
  // Reputation hits still wearing off, and how much each recovers a day.
  std::array<int, NUM_REPUTATION_EVENTS> event_reputation_penalties{};
  std::array<int, NUM_REPUTATION_EVENTS> event_reputation_recovery{};
  bool is_open = false;
  int16_t ai_days_banked = 0; // AI only
  // Days the restaurant stays shut after a closure by the mayor, the police or
  // an attack.
  int forced_closed_days = 0;

  // AI only. An AI restaurant shows the first ai_furniture_count items of the
  // prebuilt f/f%d.pc layout it was built from.
  int ai_floor_pattern = 0;
  int ai_tier = 0;
  int ai_revenue_per_customer = 0; // dollars
  int ai_layout_index = 0;
  int ai_furniture_count = 0;
  int ai_customers_per_day = 0;

  // Jukebox and TV track index (0 = off).
  int music_track = 0;
  int tv_channel = 0;

  // Manager settings as the staff screen stores them. Reactions are 0 do
  // nothing, 1 call me and 2 act yourself; behavior runs 0-6, merciless to
  // friendly.
  bool manager_shopping_if_needed = false;
  bool manager_change_prices = false;
  bool manager_overdraw_account = false;
  uint8_t manager_turnover_decrease = 0;
  uint8_t manager_turnover_increase = 0;
  uint8_t manager_supply_shortage = 0;
  uint8_t manager_staff_shortage = 0;
  uint8_t manager_behavior = 0;

  // The supplier the manager buys each ingredient category from. 0 means none
  // was picked, and the city's first supplier for the category is used.
  std::array<uint8_t, DEPOT_CATEGORY_COUNT> preferred_suppliers{};
  std::vector<LegacyMenuItem> menu;
  std::array<LegacyDayStats, HISTORY_DAYS> daily_history{};

  LegacyMonthFinance month;
  LegacyMonthFinance previous_month;
  // This week's ingredient purchases by category, whole dollars.
  std::array<int, DEPOT_CATEGORY_COUNT> week_ingredient_purchases{};

  // Stock and daily demand by ingredient id. The depot's "need" column adds up
  // the demand.
  struct IngredientRecord {
    uint8_t quality = 0;   // 0-100, on-hand weighted average
    uint8_t demand_kg = 0; // daily demand, kg
    int stock_grams = 0;   // the save counts in 10 g
    int price = 0;         // average price paid, cents per kg
  };
  std::array<IngredientRecord, DEPOT_INGREDIENT_COUNT> ingredient_stock{};

  int inspection_days = 0;
  bool first_inspection = false;
  int protection_timer = 0;
  bool protection_contacted = false;

  // A human restaurant's floor, furniture and ovens as a layout file, with its
  // premise's size in the header. Empty when nothing has been placed.
  std::vector<uint8_t> layout;
};

// A hired staff member from the city file.
struct LegacyStaff {
  int city = 0;
  std::string first_name;
  std::string last_name;
  int weekly_wage = 0;
  int pizzas_per_day = 0;
  std::array<uint8_t, CHARACTER_STAT_COUNT> stats{};

  // 0-99 for the original characters, 100-199 for their doubles.
  int character_id = -1;

  // The course being taken, 0-5 within the staff member's skill, or -1.
  int training_course = -1;
  int training_days_left = 0;

  // Sick and maternity leave count down in the course's day counter.
  int sick_days_left = 0;
  int maternity_days_left = 0;

  // The staff event rolled at the start of the day, or -1. Codes 101-106 are
  // late, sick, maternity, quit, raise and theft, and 110-114 the accidents.
  // Once it has fired the save adds 100, so those are left out.
  int daily_event_code = -1;

  // From the restaurant that lists this staff member; -1 when none does.
  int owner = -1;
  LegacyStaffRole role = LegacyStaffRole::Unassigned;
  int restaurant_tile = -1;
};

// A player's mafia mission.
struct LegacyMafiaMission {
  int active_flag = 0;  // package: 2 before the pickup, 1 after; 4 laundering
  int clan_index = 0;   // mafia clan the mission was taken from
  int mission_type = 0; // 1 package, 2 attack, 3 weapon, 4 launder, 5 invest
  int quantity = 0;     // weapons to acquire (type 3)
  int risk_pct = 0;
  int city = 0;
  int item_index = 0;      // the package, weapon or investment asked for
  int64_t cash_amount = 0; // dollars to launder or invest
  int64_t reward = 0;      // dollars paid on success
  bool busted = false;     // decided up front: the police are waiting
  int pickup_tile = 0;
  int dropoff_tile = 0;
  int pickup_month = 0, pickup_day = 0, pickup_block = 0;
  int dropoff_month = 0, dropoff_day = 0, dropoff_block = 0;
  std::array<int, LAUNDER_ACCOUNTS> bank_accounts{};
  std::array<bool, LAUNDER_ACCOUNTS> launder_done{};
};

// A mafia loan still to be paid back.
struct LegacyMafiaLoan {
  int city = 0;
  int player = 0;
  int clan = 0;
  int64_t principal = 0;
  int64_t repayment = 0;  // with interest
  int countdown_days = 0; // until it's due, 90 when taken out
};

// One entry of a player's CV. The id is a MilestoneId.
struct LegacyMilestone {
  int id = 0;
  int day = 0;
  int month = 0;
  int year = 0;
};

// A bank investment. The term is always two months, so the save only keeps
// how many are left.
struct LegacyInvestment {
  int player = 0;
  uint32_t amount = 0;
  uint8_t months_remaining = 0;
  uint8_t bank = 0; // bank index within the city
  uint8_t rate = 0; // annual, percent
  uint8_t city = 0;
};

// A premise, generated once with the city and kept in every save after that.
// Status is 0 not available, 1 for sale, 2 for rent and 3 both; a premise a
// player holds is bought or rented instead.
struct LegacyPremise {
  int city = 0;
  int tile = 0;
  uint8_t status = 0;
  uint8_t owner_or_tenant = 0;
  uint8_t realtor = 0;
  bool bought = false;
  int width = 0;
  int height = 0;
  int kitchen_width = 0;
  int kitchen_height = 0;
  int entrance_offset = 0;
  int kitchen_entry_offset = 0;
  uint32_t price = 0; // whole dollars
  // A depot keeps its weapon store where a shop keeps its customer pool, so
  // only one of these is read.
  std::array<int, NUM_DEMOGRAPHICS> potential_customers{};
  // one count per weapon type in Item order
  std::array<int, NUM_WEAPON_TYPES> weapons{};
};

// A city's ingredient trends, from -128 to 127. A marker's low 7 bits are the
// TrendDuration, and bit 0x80 is set while the trend is approaching.
struct LegacyIngredientTrends {
  std::array<int8_t, DEPOT_INGREDIENT_COUNT> current{};
  std::array<int8_t, DEPOT_INGREDIENT_COUNT> target{};
  std::array<uint8_t, DEPOT_INGREDIENT_COUNT> marker{};
};

// A supplier contract, in whole dollars and kilograms. The quantities follow
// the supplier's category in ingredient order.
struct LegacyContract {
  int city = 0;
  int player = 0;
  int restaurant_number = 0;
  int supplier_id = 0;
  std::array<int, DEPOT_SLOTS_PER_CATEGORY> kg_per_day{};
  int daily_sum = 0;
  int discount_pct = 0;
  int remaining_term = 0;
  int original_term = 0;
  int charge = 0;
  int penalty = 0;
  bool deliver_as_required = false;
};

// A supplier in one city, money in whole dollars. price_level and stock_kg
// are indexed by position in the supplier's category; a price level of 0
// means the supplier doesn't sell that ingredient.
struct LegacySupplier {
  int city = 0;
  int id = 0;
  std::array<int64_t, NUM_CHAR_SLOTS> total_spent{};
  std::array<int64_t, NUM_CHAR_SLOTS> outstanding_debt{};
  std::array<int, NUM_CHAR_SLOTS> last_contract_sum{};
  std::array<int, NUM_CHAR_SLOTS> contract_count{};
  std::array<int, NUM_CHAR_SLOTS> last_delivery_days{};
  std::array<int, NUM_CHAR_SLOTS> relationship_score{};
  std::array<int, NUM_CHAR_SLOTS> delivery_issues_flag{};
  int frustration = 0;
  std::array<int, DEPOT_SLOTS_PER_CATEGORY> price_level{};
  std::array<int, DEPOT_SLOTS_PER_CATEGORY> stock_kg{};
};

// A call waiting in a player's day: the mayor or the police ringing at a time
// block, about the restaurant on a tile if it's about one.
struct LegacyQueuedCall {
  int time_block = 0; // 0 for an empty slot
  int handler = 0;    // 0 mayor, 1 police
  int selector = 0;
  int tile = 0;
};

// A city's job market by character id: a MarketStatus, and a bit for each
// player the character won't work for again.
struct LegacyJobMarket {
  std::array<uint8_t, JOB_MARKET_SLOTS> status{};
  std::array<uint8_t, JOB_MARKET_SLOTS> blacklist{};
};

// The mayor's office in one city. The quarterly award is 0 most beautiful
// restaurant, 2 best investor, 4 golden bow tie or 5 transatlantic trade.
struct LegacyMayorOffice {
  uint32_t private_account = 0;
  uint32_t public_account = 0;
  std::array<int, NUM_CHAR_SLOTS> favor{};
  std::array<int32_t, NUM_CHAR_SLOTS> investment_activity{};
  uint8_t fee_paid_bits = 0;
  int appointment_day = 0;
  int award = 0;
  int announcement_day = 0;
  int winner_day = 0;
};

// A player's insurance policy in a city. The slot is the InsuranceType, and
// the company an index into the city's insurers.
struct LegacyInsurancePolicy {
  int city = 0;
  int player = 0;
  int slot = 0;
  int company = 0;
  int monthly_premium = 0; // dollars
  int max_coverage = 0;    // dollars
};

// A city's economy trend, with the last 60 days oldest first.
struct LegacyEconomyTrend {
  int current = 0;
  int goal = 0;
  int days_remaining = 0;
  int history_count = 0;
  std::array<int, ECONOMY_HISTORY_DAYS> history{};
};

// One row of a city's Top-10 pizza chart.
struct LegacyChartEntry {
  uint8_t previous_position = 0; // 0 = new entry
  uint8_t owner = 0;             // player id
  uint8_t recipe_ref = 0;        // recipe UID, or the AI pizza for an AI
};

// What a visited city's file keeps once for the whole city. refused_calls
// counts down days for each contact: realtors, banks, insurers, mayor and
// police, then mafia and arms dealers.
struct LegacyCity {
  int spoilage_rate = 0; // 8 during a heat wave
  int spoilage_weeks = 0;
  std::array<std::array<int, CONTACTS_PER_CATEGORY>, CONTACT_CATEGORIES>
      refused_calls{};
  std::array<int, NUM_POSTERS> poster_effectiveness{};
  std::array<int, NUM_POSTERS> poster_cost{}; // dollars
  std::array<int, NUM_TV_ADS> tv_effectiveness{};
  std::array<int, NUM_TV_ADS> tv_cost{}; // dollars
  int interest_rate = 0;
  LegacyEconomyTrend economy_trend;
  LegacyIngredientTrends ingredient_trends;
  std::array<LegacyChartEntry, PIZZA_CHART_PLACES> pizza_chart{};
  LegacyMayorOffice mayor_office;
  LegacyJobMarket job_market;
  // Advertising effectiveness by player and channel. It keeps wearing off
  // after a campaign ends.
  std::array<std::array<uint8_t, AD_SLOT_COUNT>, NUM_CHAR_SLOTS>
      ad_effectiveness{};
};

// One ingredient in a depot. Prices are cents per kilogram.
struct LegacyDepotIngredient {
  int id = 0;
  int stock_grams = 0; // the save counts in kg
  int quality = 0;     // 0-100
  int cost_cents = 0;  // average price paid
  int last_cents = 0;  // price paid last time
};

// A player's depot stock in one city.
struct LegacyDepotStock {
  int city = 0;
  std::vector<uint8_t> bytes; // DEPOT_BLOCK_SIZE

  uint32_t capacity_kg() const {
    return detail::u32le(bytes, DEPOT_CAPACITY_OFFSET);
  }

  // A break-in the player hasn't heard about yet. The stock is already gone.
  bool broken_in() const {
    return detail::u8(bytes, DEPOT_BREAK_IN_OFFSET) != 0;
  }

  // The category a break-in took: the one that's empty. -1 if none is, or if
  // more than one is.
  int stolen_category() const;

  // Ingredients with a non-zero stock, in id order.
  std::vector<LegacyDepotIngredient> ingredients() const;
};

// One demographic's taste profile, values 0-9.
struct LegacyTasteRow {
  int fat = 0;
  int sweet = 0;
  int salty = 0;
  int hot = 0;
  int spicy = 0;
};

// A player's character: the name they gave it and its stats as they are now.
struct LegacyPlayerCharacter {
  std::string first_name;
  std::string last_name;
  std::array<uint8_t, CHARACTER_STAT_COUNT> stats{};
};

// One of an AI player's ten menu slots. recipe_id is an AiPizzaId, 0 for an
// empty slot, and the history is a week of daily production, newest last.
struct LegacyAiMenuSlot {
  int recipe_id = 0;
  int production_counter = 0;
  int max_production = 0;
  std::array<int, HISTORY_DAYS> history{};
};

// A player's balance sheet in whole dollars, from block 8. The assets add up
// to the liabilities plus this year's profit, which is negative in a bad year.
struct LegacyBalanceSheet {
  int32_t property = 0;
  int32_t machines = 0;
  int32_t furniture = 0;
  int32_t weapons = 0;
  int32_t supplies = 0;
  int32_t cash = 0;
  int32_t capital = 0;
  int32_t loans = 0;
  int32_t delivery_debts = 0;
  int32_t debts = 0;
  int32_t profit = 0;
};

struct LegacySave {
  // Blocks are numbered in the order the file has them. The reader skips over
  // the ones we don't understand yet.
  uint8_t game_mode = 0;     // block 1, 0 free and 1 mission
  uint8_t human_players = 0; // block 2

  // Block 3: the date, current city and player, difficulty, visited cities and
  // the size of each city file. Offsets start at SESSION_BASE.
  std::vector<uint8_t> session;

  std::vector<uint8_t> marketshare; // block 4
  std::vector<uint8_t> taste_table; // block 5, customer taste profiles
  std::array<std::vector<uint8_t>, NUM_CHAR_SLOTS> players; // block 6
  std::vector<uint8_t> player_characters;                   // block 7
  std::vector<uint8_t> finance;                             // block 8
  // Blocks 9-12, the monthly overview. At the end of a month the current
  // month's pair is copied over the previous month's and cleared.
  std::vector<uint8_t> current_month_expenditure;
  std::vector<uint8_t> current_month_receipts;
  std::vector<uint8_t> previous_month_expenditure;
  std::vector<uint8_t> previous_month_receipts;
  std::vector<uint8_t> loan_admin;       // block 13
  std::vector<uint8_t> bank_investments; // block 14
  // Block 15: weapon prices, four columns per city. The low 7 bits are a
  // percentage and bit 0x80 is set while the price is going up.
  std::array<uint8_t,
             static_cast<std::size_t>(NUM_CITIES) * WEAPON_PRICE_COLUMNS>
      weapon_prices{};
  // Blocks 16-19: the CV as four byte arrays (id, day, month and year - 1900),
  // MILESTONE_SLOTS_PER_PLAYER entries per player.
  std::array<std::vector<uint8_t>, MILESTONE_ARRAYS> milestone_log;

  // Block 20, for each human player.
  std::vector<std::vector<std::vector<uint8_t>>> recipes;  // [player][recipe]
  std::vector<std::vector<LegacyDepotStock>> depot_stocks; // [player][depot]

  // Block 21, a city file for each visited city.
  std::array<std::vector<uint8_t>, NUM_CITIES> city_files;

  // Everything below is read from the city files.
  std::array<std::optional<LegacyCity>, NUM_CITIES> cities;
  std::vector<LegacyRestaurant> restaurants;
  std::vector<LegacyPremise> premises;
  std::vector<LegacyStaff> staff;
  std::vector<LegacyCampaign> campaigns;
  std::vector<LegacyMafiaLoan> mafia_loans; // a player has at most one
  std::vector<LegacyInsurancePolicy> insurance_policies;
  std::vector<LegacyContract> contracts;
  std::vector<LegacySupplier> suppliers;

  // Bytes the reader got through. Less than the file size means part of the
  // file wasn't understood.
  std::size_t consumed = 0;
  std::vector<HeaderCheck> header_checks;

  // Session fields, at their offsets in the file.
  static constexpr int SESSION_BASE = 30;
  uint8_t session_byte(int off) const {
    return detail::u8(session, off - SESSION_BASE);
  }
  uint32_t session_dword(int off) const {
    return detail::u32le(session, off - SESSION_BASE);
  }

  int current_city() const { return session_byte(SESSION_CURRENT_CITY); }
  int daily_profit_days() const {
    return session_byte(SESSION_DAILY_PROFIT_DAYS);
  }
  // The liquidity slot the next end of week writes, from 1 up to 49.
  int liquidity_week() const { return session_byte(SESSION_LIQUIDITY_WEEK); }
  int current_player() const { return session_byte(SESSION_CURRENT_PLAYER); }
  int difficulty() const { return session_byte(SESSION_DIFFICULTY); }
  // A visited city is one the save has a city file for.
  bool city_visited(int city) const {
    return session_byte(SESSION_VISITED_CITIES + city) != 0;
  }
  uint32_t city_file_size(int city) const {
    return session_dword(SESSION_CITY_FILE_SIZES + (4 * city));
  }

  LegacyDate date() const;

  // Per player; the slot is the player id.
  int character_id(int slot) const {
    return detail::u8(players.at(slot), PLAYER_CHARACTER_ID);
  }
  // Days an AI still waits before it looks for another restaurant.
  int ai_expansion_cooldown(int slot) const {
    return detail::u8(players.at(slot), PLAYER_AI_EXPANSION_COOLDOWN);
  }

  // 0 when the player is in the game, 2-28 the holiday days left, 100 plus the
  // jail days left, 200 and up once they are out of the game.
  int away_state(int slot) const {
    return detail::u8(players.at(slot), PLAYER_AWAY_STATE);
  }
  std::array<LegacyQueuedCall, QUEUED_CALL_SLOTS> queued_calls(int slot) const {
    std::array<LegacyQueuedCall, QUEUED_CALL_SLOTS> out{};
    const auto& c = players.at(slot);
    for (std::size_t i = 0; i < out.size(); ++i) {
      const std::size_t o = PLAYER_QUEUED_CALLS + (i * QUEUED_CALL_SIZE);
      out[i] = {.time_block = detail::u8(c, o + QUEUED_CALL_TIME),
                .handler = detail::u8(c, o + QUEUED_CALL_HANDLER),
                .selector = detail::u8(c, o + QUEUED_CALL_SELECTOR),
                .tile = tile_index(detail::u8(c, o + QUEUED_CALL_X),
                                   detail::u8(c, o + QUEUED_CALL_Y))};
    }
    return out;
  }

  // Days an AI still turns down a challenge after losing one.
  int competition_willingness(int slot) const {
    return detail::u8(players.at(slot), PLAYER_COMPETITION_WILLINGNESS);
  }
  // The insurance claim a player can still make, as InsuranceType plus one, or
  // 0 for none.
  int pending_insurance_claim(int slot) const {
    return detail::u8(players.at(slot), PLAYER_INSURANCE_CLAIM);
  }

  // The player's name and stats. character_id() only picks the portrait.
  LegacyPlayerCharacter player_character(int slot) const;

  // An AI player's menu. A human's menus are kept per restaurant, so this is
  // empty for them.
  std::array<LegacyAiMenuSlot, AI_MENU_SLOTS> ai_menu(int slot) const;

  std::string chain_name(int slot) const {
    return detail::cstr(players.at(slot), PLAYER_CHAIN_NAME,
                        PLAYER_CHAIN_NAME_LEN);
  }

  LegacyBalanceSheet balance_sheet(int slot) const;

  // Profit for each of the last 30 days, yesterday last, in whole dollars.
  std::array<int64_t, DAILY_PROFIT_DAYS> daily_profit_history(int slot) const;
  // Cash at each end of week this year, after the cash the year started with.
  std::array<int64_t, LIQUIDITY_WEEKS> liquidity(int slot) const;

  // The weapons a player has on them, in weapon_list order, 255 at most each.
  std::array<int, NUM_WEAPON_TYPES> player_weapons(int slot) const;
  // The average price paid for each weapon type, in whole dollars.
  std::array<int64_t, NUM_WEAPON_TYPES>
  player_weapon_unit_costs(int slot) const;

  // A player's mafia mission, if they have one.
  std::optional<LegacyMafiaMission> mafia_mission(int slot) const;

  // Block 4: turnover by player and city. Only the current city's is updated
  // each day, so the others are from the last time the player was there.
  int64_t turnover(int player, int city) const {
    std::size_t o = MARKET_TURNOVER +
                    (static_cast<std::size_t>(player) * NUM_CITIES * 4) +
                    (static_cast<std::size_t>(city) * 4);
    return detail::u32le(marketshare, o);
  }

  // Block 4: kilograms a player has shipped between their depots in different
  // cities.
  int64_t trade_activity(int player) const {
    const std::size_t o =
        MARKET_TRADE_ACTIVITY + (static_cast<std::size_t>(player) * 4);
    return detail::u32le(marketshare, o);
  }

  // Block 4: set once the floor-editing bonus has been announced.
  bool floor_editing_bonus_shown() const {
    return detail::u8(marketshare, MARKET_FLOOR_BONUS_SHOWN) != 0;
  }

  // Block 4: pizza competitions a human has won outright, in any city.
  int competition_count() const {
    return detail::u8(marketshare, MARKET_COMPETITION_COUNT);
  }

  // Block 4: pizza competition wins per player and city.
  int competition_wins(int player, int city) const {
    std::size_t o = MARKET_COMPETITION_WINS +
                    (static_cast<std::size_t>(player) * NUM_CITIES) +
                    static_cast<std::size_t>(city);
    return detail::u8(marketshare, o);
  }

  int social_score(int slot) const {
    return detail::u16le(player_characters, player_character_offset(slot) +
                                                CHARACTER_SOCIAL_SCORE);
  }
  // The time block tomorrow starts at and the one today ends at.
  int day_start_block(int slot) const {
    return detail::u8(player_characters,
                      player_character_offset(slot) + CHARACTER_DAY_START);
  }
  int day_end_block(int slot) const {
    return detail::u8(player_characters,
                      player_character_offset(slot) + CHARACTER_DAY_END);
  }
  int criminal_record(int slot) const {
    return detail::u16le(player_characters, player_character_offset(slot) +
                                                CHARACTER_CRIMINAL_RECORD);
  }
  int underworld_score(int slot) const {
    return detail::u16le(player_characters, player_character_offset(slot) +
                                                CHARACTER_UNDERWORLD_SCORE);
  }
  // Points from the milestones reached so far.
  int64_t score(int slot) const {
    return detail::u32le(player_characters,
                         player_character_offset(slot) + CHARACTER_SCORE);
  }
  // Two bits per award in AwardCategory order, holding its AwardLevel.
  uint32_t award_bits(int slot) const {
    return detail::u32le(player_characters,
                         player_character_offset(slot) + CHARACTER_AWARD_BITS);
  }

  // This week's profit by city, whole dollars. Only the current city's is
  // updated each day.
  std::array<int64_t, NUM_CITIES> weekly_city_profits(int slot) const;
  std::array<int, NUM_CITIES> days_present(int slot) const;

  // A row of the CV in the order the save has it. Rows 0-7 are the players'.
  std::vector<LegacyMilestone> milestones(int slot) const;

  // The career a mission game asks for. The save has it in place of a .mis
  // file name, once for each player in rows 8-15. Empty in a free game.
  std::vector<LegacyMilestone> mission_target() const;

  // Every player's bank loans.
  std::vector<LegacyLoan> loans() const;

  // Every player's bank investments.
  std::vector<LegacyInvestment> investments() const;

  // The customer taste profiles. The save has one set for the whole game.
  std::array<LegacyTasteRow, NUM_DEMOGRAPHICS> customer_tastes() const;

  // A player's monthly overview for this month and the last.
  LegacyMonthFinance current_month_finance(int player) const;
  LegacyMonthFinance previous_month_finance(int player) const;

private:
  static constexpr int SESSION_CURRENT_CITY = 31;
  static constexpr int SESSION_VISITED_CITIES = 33;
  static constexpr int SESSION_CURRENT_PLAYER = 54;
  static constexpr int SESSION_DIFFICULTY = 55;
  static constexpr int SESSION_DAILY_PROFIT_DAYS = 58;
  static constexpr int SESSION_LIQUIDITY_WEEK = 59;
  static constexpr int SESSION_CITY_FILE_SIZES = 61;
  static constexpr std::size_t QUEUED_CALL_SIZE = 6;
  static constexpr std::size_t QUEUED_CALL_TIME = 0;
  static constexpr std::size_t QUEUED_CALL_HANDLER = 2;
  static constexpr std::size_t QUEUED_CALL_SELECTOR = 3;
  static constexpr std::size_t QUEUED_CALL_X = 4;
  static constexpr std::size_t QUEUED_CALL_Y = 5;
  static constexpr std::size_t MARKET_TRADE_ACTIVITY = 80;
  static constexpr std::size_t MARKET_COMPETITION_COUNT = 112;
  static constexpr std::size_t MARKET_FLOOR_BONUS_SHOWN = 113;
  static constexpr std::size_t MARKET_COMPETITION_WINS = 114;
  static constexpr std::size_t MARKET_TURNOVER = 234;

  static std::size_t player_character_offset(int slot) {
    return static_cast<std::size_t>(slot) * PLAYER_CHARACTER_SIZE;
  }
};

} // namespace save::legacy
