/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/save/legacy/LegacySaveReader.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include "core/factories/RestaurantLayoutFactory.h"
#include "engine/Logger.h"
#include "resources/util/ByteReader.h"
#include "resources/util/FileUtils.h"

namespace save::legacy {

namespace {

using fileutils::ByteReader;

// Where the static scrambled blocks live in the original executable. Their
// saved header is this address plus the load base.
constexpr uint32_t SYM_MARKETSHARE = 0x9C61C;
constexpr uint32_t SYM_PLAYER_RECORDS = 0x9808C;
constexpr uint32_t SYM_PLAYER_CHARACTERS = 0x9A60C;
constexpr uint32_t SYM_FINANCE = 0x83E64;
constexpr uint32_t SYM_CURRENT_EXPENDITURE = 0x84724;
constexpr uint32_t SYM_CURRENT_RECEIPTS = 0x83DE4;
constexpr uint32_t SYM_PREVIOUS_EXPENDITURE = 0x83FE4;
constexpr uint32_t SYM_PREVIOUS_RECEIPTS = 0x84224;
constexpr uint32_t SYM_LOAN_ADMIN = 0x842A4;
constexpr uint32_t SYM_INVESTMENTS = 0x84624;

// Block sizes, in the order the file has them.
constexpr std::size_t SESSION_SIZE = 71;
constexpr std::size_t MARKETSHARE_SIZE = 554;
constexpr std::size_t TASTE_TABLE_SIZE = 72;
constexpr std::size_t FINANCE_SIZE = 384;
constexpr std::size_t MONTH_EXPENDITURE_SIZE = 320;
constexpr std::size_t MONTH_RECEIPTS_SIZE = 128;
constexpr std::size_t LOAN_ADMIN_SIZE = 640;
constexpr std::size_t INVESTMENTS_SIZE = 256;
constexpr std::size_t BLOCK_15_SIZE = 40;
constexpr std::size_t MILESTONE_ARRAY_SIZE = 1600;

// A scrambled block's size on disk, with its 4-byte header.
constexpr std::size_t scrambled_size(std::size_t payload) {
  return 4 + payload;
}

// The smallest file that holds every block before the per-player and per-city
// ones.
constexpr std::size_t FIXED_HEADER_MIN =
    2 + scrambled_size(SESSION_SIZE) + scrambled_size(MARKETSHARE_SIZE) +
    TASTE_TABLE_SIZE + scrambled_size(PLAYER_RECORD_SIZE * NUM_CHAR_SLOTS) +
    scrambled_size(PLAYER_CHARACTER_SIZE * NUM_CHAR_SLOTS) +
    scrambled_size(FINANCE_SIZE) +
    (2 * scrambled_size(MONTH_EXPENDITURE_SIZE)) +
    (2 * scrambled_size(MONTH_RECEIPTS_SIZE)) +
    scrambled_size(LOAN_ADMIN_SIZE) + scrambled_size(INVESTMENTS_SIZE) +
    BLOCK_15_SIZE + (MILESTONE_ARRAYS * MILESTONE_ARRAY_SIZE);

// A scrambled block is its address in memory, then `size` bytes each stored as
// plain[i] + ((address >> 2) & 0xFF) + i.
std::pair<uint32_t, std::vector<uint8_t>> read_scrambled(ByteReader& r,
                                                         std::size_t size) {
  uint32_t header = r.u32le();
  unsigned key = (header >> 2) & 0xFF;
  std::vector<uint8_t> out(size);
  for (std::size_t i = 0; i < size; ++i) {
    unsigned enc = r.get();
    out[i] = static_cast<uint8_t>(enc - key - static_cast<unsigned>(i));
  }
  return {header, std::move(out)};
}

std::vector<uint8_t> read_plain(ByteReader& r, std::size_t size) {
  std::vector<uint8_t> out(size);
  r.read(out.data(), size);
  return out;
}

// The save leaves out the first bytes of each restaurant and supplier record.
constexpr std::size_t UNSAVED_RECORD_BYTES = 8;

// City file layout, in bytes on disk.
constexpr std::size_t CF_HUMAN_HDR = 70; // per human player
constexpr std::size_t CF_BEZ = 300;      // 15 path records
constexpr std::size_t CF_CITY_HEADER = 196;
constexpr std::size_t CF_PREMISE_COUNT_SIZE = 2;
constexpr std::size_t CF_SUPPLIER_REC = 311;
constexpr std::size_t CF_CITY_STATE = 1326;
constexpr std::size_t CF_PREMISE_RECORD = 48;
constexpr std::size_t CF_HUMAN_RESTAURANT = 2547;
constexpr std::size_t CF_AI_RESTAURANT = 155;
constexpr std::size_t CF_CONTRACT = 76;

// Offsets in the city state block.
constexpr std::size_t CS_TREND = 0;              // the economy trend
constexpr std::size_t CS_TREND_MARKERS = 86;     // one per ingredient
constexpr std::size_t CS_RESTAURANT_COUNTS = 70; // restaurants per player
constexpr std::size_t CS_CONTRACT_COUNTS = 78; // supplier contracts per player
constexpr std::size_t CS_INTEREST_RATE = 242;
constexpr std::size_t CS_STAFF_COUNT = 253;
constexpr std::size_t CS_MAFIA_LOANS = 314;
constexpr std::size_t CS_PIZZA_CHART = 506;
// Supplier record, at offsets in memory; on disk they're 8 lower.
constexpr std::size_t SUP_ID = 10;
constexpr std::size_t SUP_TOTAL_SPENT = 44;         // u32 per player
constexpr std::size_t SUP_LAST_DELIVERY_DAYS = 140; // u8 per player
constexpr std::size_t SUP_CONTRACT_COUNT = 148;     // u8 per player
constexpr std::size_t SUP_LAST_SUM = 156;           // u16 per player
constexpr std::size_t SUP_DEBT = 172;               // u32 per player
constexpr std::size_t SUP_RELATIONSHIP_SCORE = 204; // u8 per player
constexpr std::size_t SUP_DELIVERY_ISSUES = 212;    // u8 per player
constexpr std::size_t SUP_FRUSTRATION = 228;
constexpr std::size_t SUP_PRICE_LEVEL = 247; // u8 per ingredient
constexpr std::size_t SUP_STOCK = 271;       // u16 per ingredient

constexpr std::size_t CS_REFUSED_CALLS = 182; // u8 [category][instance]
constexpr std::size_t CS_SPOILAGE_RATE = 251;
constexpr std::size_t CS_SPOILAGE_WEEKS = 252;
constexpr std::size_t CS_POSTER_EFFECTIVENESS = 546;
constexpr std::size_t CS_POSTER_COST = 556; // u16
constexpr std::size_t CS_TV_EFFECTIVENESS = 576;
constexpr std::size_t CS_TV_COST = 586; // u16
constexpr std::size_t CS_MAYOR_PRIVATE_ACCOUNT = 254;
constexpr std::size_t CS_MAYOR_FAVOR = 258;
constexpr std::size_t CS_MAYOR_APPOINTMENT_DAY = 269;
constexpr std::size_t CS_MAYOR_INVESTMENT = 270;
constexpr std::size_t CS_MAYOR_AWARD = 302;
constexpr std::size_t CS_MAYOR_FEE_PAID = 305;
constexpr std::size_t CS_MAYOR_PUBLIC_ACCOUNT = 306;
constexpr std::size_t CS_MAYOR_WINNER_DAY = 310;
constexpr std::size_t CS_MAYOR_ANNOUNCEMENT_DAY = 311;
constexpr std::size_t CS_INSURANCE = 606;
constexpr std::size_t CS_ADVERTISING = 1006;
constexpr std::size_t INSURANCE_SLOTS = 5;
constexpr std::size_t INSURANCE_RECORD_SIZE = 10;
// job market and blacklist
constexpr std::size_t CF_JOB_ARRAYS = 2 * JOB_MARKET_SLOTS;

// Each mafia clan has a block of loans: eight principals, eight repayments,
// then eight u16 day counts. The clan is whichever block the loan is in.
constexpr std::size_t MAFIA_CLAN_SIZE = 96;
constexpr int MAFIA_CLAN_COUNT = 2;
constexpr std::size_t MAFIA_LOAN_AMT = 0;
constexpr std::size_t MAFIA_LOAN_DUE = 32;
constexpr std::size_t MAFIA_LOAN_CD = 64;

// Advertising, one record per channel and four per player: days left at +0,
// the variant at +1, effectiveness at +2 and the price at +8.
constexpr std::size_t AD_RECORD_SIZE = 10;
constexpr std::size_t AD_PLAYER_SIZE = AD_SLOT_COUNT * AD_RECORD_SIZE;
constexpr std::size_t AD_DAYS_LEFT = 0;
constexpr std::size_t AD_VARIANT = 1;
constexpr std::size_t AD_EFFECTIVENESS = 2;
constexpr std::size_t AD_SLOGAN = 3;
constexpr std::size_t AD_PRICE = 8;
constexpr int AD_NEWSPAPER_SLOT = 2;

constexpr std::size_t INSURANCE_ACTIVE = 0;
constexpr std::size_t INSURANCE_COMPANY = 1;
constexpr std::size_t INSURANCE_PREMIUM = 4;
constexpr std::size_t INSURANCE_COVERAGE = 6;

constexpr std::size_t TREND_CURRENT = 0;
constexpr std::size_t TREND_GOAL = 1;
constexpr std::size_t TREND_DAYS_REMAINING = 2;
constexpr std::size_t TREND_HISTORY_COUNT = 3;
constexpr std::size_t TREND_HISTORY = 4;

// Previous position at +0, player at +2 and the pizza at +3.
constexpr std::size_t CHART_ENTRY_SIZE = 4;
constexpr std::size_t CHART_PREVIOUS_POSITION = 0;
constexpr std::size_t CHART_OWNER = 2;
constexpr std::size_t CHART_RECIPE = 3;

constexpr std::size_t CONTRACT_SUPPLIER_ID = 0;
constexpr std::size_t CONTRACT_KG_PER_DAY = 4;
constexpr std::size_t CONTRACT_DAILY_SUM = 52;
constexpr std::size_t CONTRACT_DISCOUNT = 56;
constexpr std::size_t CONTRACT_REMAINING_TERM = 57;
constexpr std::size_t CONTRACT_CHARGE = 58;
constexpr std::size_t CONTRACT_PENALTY = 60;
constexpr std::size_t CONTRACT_AS_REQUIRED = 68;
constexpr std::size_t CONTRACT_RESTAURANT_NUMBER = 69;
constexpr std::size_t CONTRACT_ORIGINAL_TERM = 72;
constexpr std::size_t CONTRACT_PLAYER = 74;

// Hired staff come right after the city state block.
constexpr std::size_t CF_STAFF_WAGE = 36;         // u16, weekly
constexpr std::size_t CF_STAFF_PPD = 38;          // u16 pizzas a day
constexpr std::size_t CF_STAFF_TRAIN_ID = 40;     // u8
constexpr std::size_t CF_STAFF_CHARACTER_ID = 44; // u8
constexpr std::size_t CF_STAFF_TRAIN_DAYS = 46;   // u16 days left
constexpr std::size_t CF_STAFF_STATS = 48;
constexpr std::size_t CF_STAFF_NAME_LEN = 16;

// The course byte also holds the day's staff event. Once the event has fired
// the save adds 100 to it.
constexpr uint8_t STAFF_EVENT_CONSUMED_MIN = 201;
// A sick or maternity event that fired stays put while the staff member is off.
constexpr uint8_t STAFF_ON_SICK_LEAVE = 202;
constexpr uint8_t STAFF_ON_MATERNITY_LEAVE = 203;

// Restaurant record, at offsets in memory; on disk they're 8 lower. An AI's
// record ends before REST_AVERAGE_STOCK_QUALITY.
constexpr std::size_t REST_COORD = 8; // u32, x in bits 8-15, y in bits 0-7
constexpr std::size_t REST_RANGE_RAW = 14;
constexpr std::size_t REST_RANGE_TILES = 15;
constexpr std::size_t REST_STARS = 16;
constexpr std::size_t REST_NUMBER = 24;
constexpr std::size_t REST_AI_REVENUE_PER_CUSTOMER = 27; // u16
// Days to the mayor's inspection in the low 7 bits, and bit 0x80 set until the
// first one.
constexpr std::size_t REST_INSPECTION_TIMER = 25;
constexpr uint8_t REST_INSPECTION_FIRST_BIT = 0x80;
constexpr uint8_t REST_INSPECTION_DAYS_MASK = 0x7F;
// Days to the mafia's protection call. PROTECTION_UNCONTACTED is added until
// the mafia has called once, which is how a first demand is told apart.
constexpr std::size_t REST_PROTECTION_TIMER = 26;
constexpr int PROTECTION_UNCONTACTED = 200;
constexpr std::size_t REST_COMPETITIVE_STRENGTH = 33;
constexpr std::size_t REST_TOTAL_POPULARITY = 39; // i16
constexpr std::size_t REST_QUALITY_RATING = 41;
constexpr std::size_t REST_SABOTAGE_CONTAMINATION = 44;
constexpr std::size_t REST_POPULARITY = 49; // i8 per component
constexpr std::size_t REST_REPUTATION_PENALTIES = 57;
constexpr std::size_t REST_REPUTATION_RECOVERY = 61;
constexpr std::size_t REST_CUSTOMER_COUNTS = 69;
constexpr std::size_t REST_FURNITURE_APPEAL = 81;
constexpr std::size_t REST_MENU_FACTOR = 87;
// u16. An AI's record ends at 0xA3, so the other capacity figures are human
// only.
constexpr std::size_t REST_CUSTOMERS_PER_DAY = 113;
constexpr std::size_t REST_AI_DAYS_BANKED = 134; // i16
constexpr std::size_t REST_DEMAND_RATIO = 136;
constexpr std::size_t REST_FORCED_CLOSED_DAYS = 137;
constexpr std::size_t REST_IS_OPEN = 151;
// AI only.
constexpr std::size_t REST_AI_FLOOR_PATTERN = 159;
constexpr std::size_t REST_AI_TIER = 160;
constexpr std::size_t REST_AI_LAYOUT_INDEX = 161;
constexpr std::size_t REST_AI_FURNITURE_COUNT = 162;
constexpr std::size_t REST_AVERAGE_STOCK_QUALITY = 895;
// The monthly overview, see read_month_finance.
constexpr std::size_t REST_MONTH_EXPENDITURE = 267;
constexpr std::size_t REST_MONTH_RECEIPTS = 315;
constexpr std::size_t REST_PREVIOUS_MONTH_EXPENDITURE = 339;
constexpr std::size_t REST_WEEK_INGREDIENT_PURCHASES = 2541; // u16 per category
constexpr std::size_t REST_PREVIOUS_MONTH_RECEIPTS = 387;
constexpr std::size_t REST_MUSIC_TRACK = 955;
constexpr std::size_t REST_TV_CHANNEL = 956;

constexpr std::size_t REST_MENU_COUNT = 492;
constexpr std::size_t REST_MENU_ENTRIES = 504;
constexpr std::size_t REST_MENU_ENTRY_SIZE = 16;
// In a menu entry.
constexpr std::size_t REST_MENU_QUALITY = 0;    // u8
constexpr std::size_t REST_MENU_UID = 4;        // u8
constexpr std::size_t REST_MENU_PRICE = 8;      // u16 cents, today's price
constexpr std::size_t REST_MENU_COST = 10;      // u16 cents
constexpr std::size_t REST_MENU_WEEK_SOLD = 14; // u16

// By ingredient id: u8 quality, u8 demand in kg, u16 stock in 10 g and u16
// average price.
constexpr std::size_t REST_INGREDIENT_ARRAY = 957;
constexpr std::size_t REST_INGREDIENT_RECORD_SIZE = 6;
constexpr std::size_t REST_INGREDIENT_QUALITY = 0;
constexpr std::size_t REST_INGREDIENT_DEMAND = 1;
constexpr std::size_t REST_INGREDIENT_STOCK = 2;
constexpr std::size_t REST_INGREDIENT_PRICE = 4;
constexpr int GRAMS_PER_STOCK_UNIT = 10;

// The last seven days, newest last. All u16 but the u32 expenditure.
constexpr std::size_t REST_HISTORY_ORDERS = 167;
constexpr std::size_t REST_HISTORY_SOLD = 181;
constexpr std::size_t REST_HISTORY_DEMAND = 195;
constexpr std::size_t REST_HISTORY_SALES = 209;
constexpr std::size_t REST_HISTORY_EXPENDITURE = 223;
constexpr std::size_t REST_HISTORY_COGS = 251;
constexpr std::size_t REST_HISTORY_GUESTS = 411;

// The floor block, in the order a layout file keeps it: vendor, tile pattern
// and per-demographic popularity.
constexpr std::size_t REST_FLOOR = 923;
constexpr std::size_t REST_FLOOR_SIZE = 11;

// Furniture and ovens, in the layout file's record format.
constexpr std::size_t REST_FURNITURE_COUNT = 897;
constexpr std::size_t REST_FURNITURE_LIST = 1533;
constexpr std::size_t REST_OVEN_COUNT = 494;
constexpr std::size_t REST_OVEN_LIST = 2433;

// The restaurant's staff, as 1-based indices into the city's hired staff.
constexpr std::size_t REST_CHEF_COUNT = 447;
constexpr std::size_t REST_CHEF_IDS = 449;
constexpr std::size_t REST_WAITER_COUNT = 448;
constexpr std::size_t REST_WAITER_IDS = 455;
constexpr std::size_t REST_MANAGER_ID = 461;
constexpr int REST_STAFF_IDS_MAX = 6;

// Manager settings, a byte each in the order the staff screen lists them.
constexpr std::size_t REST_MGR_SHOPPING = 475;
constexpr std::size_t REST_MGR_CHANGE_PRICES = 476;
constexpr std::size_t REST_MGR_OVERDRAW = 477;
constexpr std::size_t REST_MGR_TURNOVER_DOWN = 478;
constexpr std::size_t REST_MGR_TURNOVER_UP = 479;
constexpr std::size_t REST_MGR_SUPPLY_SHORTAGE = 480;
constexpr std::size_t REST_MGR_STAFF_SHORTAGE = 481;
constexpr std::size_t REST_MGR_BEHAVIOR = 482;
constexpr std::size_t REST_PREFERRED_SUPPLIERS = 2549;

// Premise record, at offsets on disk. The six bytes from PREMISE_WIDTH are a
// layout file's header, in the same order.
constexpr std::size_t PREMISE_X = 0;
constexpr std::size_t PREMISE_Y = 1;
constexpr std::size_t PREMISE_KIND = 2;
// The player who bought the premise, or PREMISE_OWNER_UNOWNED plus the
// realtor who still owns it.
constexpr std::size_t PREMISE_BUYER = 3;
// The player holding the premise, or PREMISE_OWNER_UNOWNED when nobody is.
constexpr std::size_t PREMISE_OWNER_OR_TENANT = 4;
constexpr std::size_t PREMISE_STATUS = 5;
constexpr std::size_t PREMISE_REALTOR = 7;
constexpr std::size_t PREMISE_WIDTH = 12;
constexpr std::size_t PREMISE_HEIGHT = 13;
constexpr std::size_t PREMISE_KWIDTH = 14;
constexpr std::size_t PREMISE_KHEIGHT = 15;
constexpr std::size_t PREMISE_DOOR = 16;
constexpr std::size_t PREMISE_KDOOR = 17;
constexpr std::size_t PREMISE_LAYOUT_HEADER_SIZE = 6;
constexpr std::size_t PREMISE_PRICE = 20;
// A shop keeps its potential-customer pool where a depot keeps its weapons.
constexpr std::size_t PREMISE_DEMAND = 32;
constexpr std::size_t PREMISE_WEAPONS = 32;
constexpr uint8_t PREMISE_RESTAURANT = 8;
constexpr uint8_t PREMISE_DEPOT = 9;
constexpr uint8_t PREMISE_SHOP = 10;

struct CityWalk {
  std::size_t supplier_start = 0;
  std::size_t supplier_count = 0;
  std::array<uint8_t, NUM_CHAR_SLOTS> restaurant_counts{};
  std::array<uint8_t, NUM_CHAR_SLOTS> contract_counts{};
  std::size_t restaurants_start = 0;
  std::size_t premise_count = 0;
  std::size_t city_state = 0;
  std::size_t staff_count = 0;
};

// The premise records sit directly before the restaurants.
std::size_t premises_start(const CityWalk& walk) {
  return walk.restaurants_start - (walk.premise_count * CF_PREMISE_RECORD);
}

// Find where things are in a city file. The save doesn't say how many
// suppliers a city has, so try each count until the staff, restaurants and
// contracts after them end exactly at the end of the file.
std::optional<CityWalk> walk_city_file(const std::vector<uint8_t>& cf,
                                       int human_players) {
  std::size_t city_header = (human_players * CF_HUMAN_HDR) + CF_BEZ;
  if (city_header + CF_PREMISE_COUNT_SIZE > cf.size()) {
    return std::nullopt;
  }
  std::size_t premise_count = detail::u16le(cf, city_header);
  std::size_t base = city_header + CF_CITY_HEADER;

  std::optional<CityWalk> found;
  for (std::size_t n = 0;; ++n) {
    std::size_t city_state = base + (n * CF_SUPPLIER_REC);
    if (city_state + CF_CITY_STATE + CF_JOB_ARRAYS > cf.size()) {
      break;
    }
    std::array<uint8_t, NUM_CHAR_SLOTS> restaurant_counts{};
    std::array<uint8_t, NUM_CHAR_SLOTS> contract_counts{};
    for (int p = 0; p < NUM_CHAR_SLOTS; ++p) {
      restaurant_counts[p] =
          detail::u8(cf, city_state + CS_RESTAURANT_COUNTS + p);
      contract_counts[p] = detail::u8(cf, city_state + CS_CONTRACT_COUNTS + p);
    }
    std::size_t staff_count = detail::u8(cf, city_state + CS_STAFF_COUNT);
    std::size_t restaurants_start =
        city_state + CF_CITY_STATE + (STAFF_RECORD_SIZE * staff_count) +
        CF_JOB_ARRAYS + (premise_count * CF_PREMISE_RECORD);

    std::size_t end = restaurants_start;
    for (int p = 0; p < NUM_CHAR_SLOTS; ++p) {
      end += restaurant_counts[p] *
             (p < human_players ? CF_HUMAN_RESTAURANT : CF_AI_RESTAURANT);
    }
    for (int p = 0; p < human_players; ++p) {
      end += contract_counts[p] * CF_CONTRACT;
    }

    if (restaurants_start <= cf.size() && end == cf.size()) {
      if (found) {
        return std::nullopt; // more than one supplier count fits
      }
      found = CityWalk{.supplier_start = base,
                       .supplier_count = n,
                       .restaurant_counts = restaurant_counts,
                       .contract_counts = contract_counts,
                       .restaurants_start = restaurants_start,
                       .premise_count = premise_count,
                       .city_state = city_state,
                       .staff_count = staff_count};
    }
  }
  return found;
}

struct RestaurantRecord {
  const std::vector<uint8_t>& cf;
  std::size_t start;

  std::size_t at(std::size_t mem) const {
    return start + mem - UNSAVED_RECORD_BYTES;
  }
  uint8_t u8(std::size_t mem) const { return detail::u8(cf, at(mem)); }
  int i8(std::size_t mem) const { return detail::i8(cf, at(mem)); }
  uint16_t u16(std::size_t mem) const { return detail::u16le(cf, at(mem)); }
  int16_t i16(std::size_t mem) const { return detail::i16le(cf, at(mem)); }
  uint32_t u32(std::size_t mem) const { return detail::u32le(cf, at(mem)); }
  detail::Bytes from(std::size_t mem) const {
    return detail::Bytes(cf).subspan(at(mem));
  }
};

void read_restaurant_timers(const RestaurantRecord& rec, LegacyRestaurant& r) {
  int inspection = rec.u8(REST_INSPECTION_TIMER);
  r.inspection_days = inspection & REST_INSPECTION_DAYS_MASK;
  r.first_inspection = (inspection & REST_INSPECTION_FIRST_BIT) != 0;
  int protection = rec.u8(REST_PROTECTION_TIMER);
  r.protection_contacted = protection < PROTECTION_UNCONTACTED;
  // Before the first call the save counts the days still to wait, while our
  // timer is read before the day counts it down, so ours is one higher.
  r.protection_timer = r.protection_contacted
                           ? protection
                           : protection - PROTECTION_UNCONTACTED + 1;
}

void read_restaurant_status(const RestaurantRecord& rec, LegacyRestaurant& r) {
  r.total_popularity = rec.i16(REST_TOTAL_POPULARITY);
  for (std::size_t i = 0; i < r.popularity.size(); ++i) {
    r.popularity[i] = rec.i8(REST_POPULARITY + i);
  }
  r.stars = rec.u8(REST_STARS);
  r.quality_rating = rec.u16(REST_QUALITY_RATING);
  for (int i = 0; i < NUM_DEMOGRAPHICS; ++i) {
    r.customer_counts[i] = rec.u16(REST_CUSTOMER_COUNTS + (2 * i));
    r.competitive_strength[i] = rec.u8(REST_COMPETITIVE_STRENGTH + i);
    r.furniture_appeal[i] = rec.u8(REST_FURNITURE_APPEAL + i);
    r.menu_factor[i] = rec.u8(REST_MENU_FACTOR + i);
  }
  for (int i = 0; i < NUM_REPUTATION_EVENTS; ++i) {
    r.event_reputation_penalties[i] = rec.i8(REST_REPUTATION_PENALTIES + i);
    r.event_reputation_recovery[i] = rec.i8(REST_REPUTATION_RECOVERY + i);
  }
  r.is_open = rec.u8(REST_IS_OPEN) != 0;
  r.number = rec.u8(REST_NUMBER);
  r.ai_days_banked = rec.i16(REST_AI_DAYS_BANKED);
  r.forced_closed_days = rec.u8(REST_FORCED_CLOSED_DAYS);
  r.sabotage_contamination = rec.i8(REST_SABOTAGE_CONTAMINATION);
  r.demand_ratio = rec.u8(REST_DEMAND_RATIO);
}

void read_restaurant_ai_fields(const RestaurantRecord& rec,
                               LegacyRestaurant& r) {
  r.ai_floor_pattern = rec.u8(REST_AI_FLOOR_PATTERN);
  r.ai_tier = rec.u8(REST_AI_TIER);
  r.ai_revenue_per_customer = rec.u16(REST_AI_REVENUE_PER_CUSTOMER);
  r.ai_layout_index = rec.u8(REST_AI_LAYOUT_INDEX);
  r.ai_furniture_count = rec.u8(REST_AI_FURNITURE_COUNT);
  r.ai_customers_per_day = rec.u16(REST_CUSTOMERS_PER_DAY);
}

void read_restaurant_accounts(const RestaurantRecord& rec,
                              LegacyRestaurant& r) {
  r.month = read_month_finance(rec.from(REST_MONTH_RECEIPTS),
                               rec.from(REST_MONTH_EXPENDITURE));
  r.previous_month =
      read_month_finance(rec.from(REST_PREVIOUS_MONTH_RECEIPTS),
                         rec.from(REST_PREVIOUS_MONTH_EXPENDITURE));
  for (std::size_t c = 0; c < r.week_ingredient_purchases.size(); ++c) {
    r.week_ingredient_purchases[c] =
        rec.u16(REST_WEEK_INGREDIENT_PURCHASES + (c * 2));
  }
}

void read_manager_settings(const RestaurantRecord& rec, LegacyRestaurant& r) {
  r.manager_shopping_if_needed = rec.u8(REST_MGR_SHOPPING) != 0;
  r.manager_change_prices = rec.u8(REST_MGR_CHANGE_PRICES) != 0;
  r.manager_overdraw_account = rec.u8(REST_MGR_OVERDRAW) != 0;
  r.manager_turnover_decrease = rec.u8(REST_MGR_TURNOVER_DOWN);
  r.manager_turnover_increase = rec.u8(REST_MGR_TURNOVER_UP);
  r.manager_supply_shortage = rec.u8(REST_MGR_SUPPLY_SHORTAGE);
  r.manager_staff_shortage = rec.u8(REST_MGR_STAFF_SHORTAGE);
  r.manager_behavior = rec.u8(REST_MGR_BEHAVIOR);
  for (std::size_t c = 0; c < r.preferred_suppliers.size(); ++c) {
    r.preferred_suppliers[c] = rec.u8(REST_PREFERRED_SUPPLIERS + c);
  }
}

void read_restaurant_menu(const RestaurantRecord& rec, LegacyRestaurant& r) {
  const int menu_count = rec.u8(REST_MENU_COUNT);
  std::size_t m = rec.at(REST_MENU_ENTRIES);
  for (int i = 0; i < menu_count; ++i) {
    if (m + REST_MENU_ENTRY_SIZE > rec.cf.size()) {
      break;
    }
    LegacyMenuItem item;
    item.price_cents = detail::u16le(rec.cf, m + REST_MENU_PRICE);
    item.recipe_uid = detail::u8(rec.cf, m + REST_MENU_UID);
    item.quality = detail::u8(rec.cf, m + REST_MENU_QUALITY);
    item.cost_cents = detail::u16le(rec.cf, m + REST_MENU_COST);
    item.week_sold = detail::u16le(rec.cf, m + REST_MENU_WEEK_SOLD);
    r.menu.push_back(item);
    m += REST_MENU_ENTRY_SIZE;
  }
}

void read_ingredient_stock(const RestaurantRecord& rec, LegacyRestaurant& r) {
  for (std::size_t i = 0; i < DEPOT_INGREDIENT_COUNT; ++i) {
    const std::size_t entry =
        REST_INGREDIENT_ARRAY + (i * REST_INGREDIENT_RECORD_SIZE);
    LegacyRestaurant::IngredientRecord& ing = r.ingredient_stock[i];
    ing.quality = rec.u8(entry + REST_INGREDIENT_QUALITY);
    ing.demand_kg = rec.u8(entry + REST_INGREDIENT_DEMAND);
    ing.stock_grams =
        rec.u16(entry + REST_INGREDIENT_STOCK) * GRAMS_PER_STOCK_UNIT;
    ing.price = rec.u16(entry + REST_INGREDIENT_PRICE);
  }
}

void read_daily_history(const RestaurantRecord& rec, LegacyRestaurant& r) {
  for (std::size_t i = 0; i < r.daily_history.size(); ++i) {
    LegacyDayStats& d = r.daily_history[i];
    d.orders = rec.u16(REST_HISTORY_ORDERS + (2 * i));
    d.sold = rec.u16(REST_HISTORY_SOLD + (2 * i));
    d.demand_dollars = rec.u16(REST_HISTORY_DEMAND + (2 * i));
    d.sales_dollars = rec.u16(REST_HISTORY_SALES + (2 * i));
    d.expenditure_dollars = rec.u32(REST_HISTORY_EXPENDITURE + (4 * i));
    d.cogs_dollars = rec.u16(REST_HISTORY_COGS + (2 * i));
    d.guests = rec.u16(REST_HISTORY_GUESTS + (2 * i));
  }
}

// The restaurant record at b.
LegacyRestaurant parse_restaurant(const std::vector<uint8_t>& cf, std::size_t b,
                                  int city, int owner, bool human) {
  const RestaurantRecord rec{cf, b};

  uint32_t coord = rec.u32(REST_COORD);
  LegacyRestaurant r;
  r.city = city;
  r.owner = owner;
  r.human = human;
  r.x = static_cast<int>((coord >> 8) & 0xFF);
  r.y = static_cast<int>(coord & 0xFF);
  r.tile = tile_index(r.x, r.y);
  r.range_raw = rec.u8(REST_RANGE_RAW);
  r.range_tiles = rec.u8(REST_RANGE_TILES);
  read_restaurant_timers(rec, r);
  read_restaurant_status(rec, r);
  if (!human) {
    read_restaurant_ai_fields(rec, r);
    return r;
  }

  r.average_stock_quality = rec.u8(REST_AVERAGE_STOCK_QUALITY);
  read_restaurant_accounts(rec, r);
  r.music_track = rec.u8(REST_MUSIC_TRACK);
  r.tv_channel = rec.u8(REST_TV_CHANNEL);
  read_manager_settings(rec, r);
  read_restaurant_menu(rec, r);
  read_ingredient_stock(rec, r);
  read_daily_history(rec, r);
  return r;
}

// The premise record a restaurant stands on.
std::optional<std::size_t> restaurant_premise(const std::vector<uint8_t>& cf,
                                              const CityWalk& walk,
                                              const LegacyRestaurant& r) {
  const std::size_t start = premises_start(walk);
  for (std::size_t i = 0; i < walk.premise_count; ++i) {
    const std::size_t rec = start + (i * CF_PREMISE_RECORD);
    if (cf[rec + PREMISE_KIND] == PREMISE_RESTAURANT &&
        cf[rec + PREMISE_X] == r.x && cf[rec + PREMISE_Y] == r.y) {
      return rec;
    }
  }
  return std::nullopt;
}

// A human restaurant's layout as a layout file, with its premise's size in the
// header. A zero furniture type ends the list early.
std::vector<uint8_t> restaurant_layout(const std::vector<uint8_t>& cf,
                                       std::size_t b, std::size_t premise) {
  using Layout = RestaurantLayoutFactory;
  const RestaurantRecord rec{cf, b};
  const int furniture = rec.u8(REST_FURNITURE_COUNT);
  const int ovens = rec.u8(REST_OVEN_COUNT);
  if (furniture == 0 && ovens == 0) {
    return {};
  }
  auto bytes = [&](std::size_t off, std::size_t len) {
    detail::require(cf, off, len);
    return detail::Bytes(cf).subspan(off, len);
  };

  std::vector<uint8_t> out(Layout::header_size, 0);
  std::ranges::copy(bytes(premise + PREMISE_WIDTH, PREMISE_LAYOUT_HEADER_SIZE),
                    out.begin());
  std::ranges::copy(bytes(rec.at(REST_FLOOR), REST_FLOOR_SIZE),
                    out.begin() + Layout::floor_offset);

  int placed = 0;
  std::size_t o = rec.at(REST_FURNITURE_LIST);
  while (placed < furniture && detail::u8(cf, o) != 0) {
    auto record = bytes(o, Layout::record_size);
    out.insert(out.end(), record.begin(), record.end());
    o += Layout::record_size;
    ++placed;
  }
  for (int i = 0; i < ovens; ++i) {
    auto record = bytes(rec.at(REST_OVEN_LIST) + (i * Layout::record_size),
                        Layout::record_size);
    out.insert(out.end(), record.begin(), record.end());
  }
  out[Layout::furniture_count_offset] = static_cast<uint8_t>(placed);
  out[Layout::oven_count_offset] = static_cast<uint8_t>(ovens);
  return out;
}

// Add the city's hired staff to s.staff and return where they start. Staff id
// i + 1 in the restaurant records is the ith of them.
std::size_t extract_staff(const std::vector<uint8_t>& cf, int city,
                          const CityWalk& walk, LegacySave& s) {
  std::size_t staff_base = s.staff.size();
  std::size_t base = walk.city_state + CF_CITY_STATE;
  for (std::size_t i = 0; i < walk.staff_count; ++i) {
    std::size_t e = base + (i * STAFF_RECORD_SIZE);
    LegacyStaff st;
    st.city = city;
    st.first_name = detail::cstr(cf, e, CF_STAFF_NAME_LEN);
    st.last_name = detail::cstr(cf, e + CF_STAFF_NAME_LEN, CF_STAFF_NAME_LEN);
    st.weekly_wage = detail::u16le(cf, e + CF_STAFF_WAGE);
    st.pizzas_per_day = detail::u16le(cf, e + CF_STAFF_PPD);
    st.character_id = detail::u8(cf, e + CF_STAFF_CHARACTER_ID);
    for (int k = 0; k < CHARACTER_STAT_COUNT; ++k) {
      st.stats[k] = detail::u8(cf, e + CF_STAFF_STATS + k);
    }
    // The course byte is a course while days are left on it, and otherwise the
    // day's staff event.
    const int days_away = detail::u16le(cf, e + CF_STAFF_TRAIN_DAYS);
    uint8_t code = detail::u8(cf, e + CF_STAFF_TRAIN_ID);
    if (days_away > 0 && code == STAFF_ON_SICK_LEAVE) {
      st.sick_days_left = days_away;
    }
    else if (days_away > 0 && code == STAFF_ON_MATERNITY_LEAVE) {
      st.maternity_days_left = days_away;
    }
    else if (days_away > 0) {
      st.training_course = code;
      st.training_days_left = days_away;
    }
    else if (code != 0 && code < STAFF_EVENT_CONSUMED_MIN) {
      st.daily_event_code = code;
    }
    s.staff.push_back(st);
  }
  return staff_base;
}

// Give the staff a restaurant lists their owner, job and restaurant.
void attribute_staff(const std::vector<uint8_t>& cf, std::size_t record,
                     const LegacyRestaurant& r, std::size_t staff_base,
                     std::size_t staff_count, LegacySave& s) {
  const RestaurantRecord rec{cf, record};
  auto assign = [&](int sid, LegacyStaffRole role) {
    if (sid < 1 || static_cast<std::size_t>(sid) > staff_count) {
      return;
    }
    LegacyStaff& st = s.staff[staff_base + static_cast<std::size_t>(sid) - 1];
    st.owner = r.owner;
    st.role = role;
    st.restaurant_tile = r.tile;
  };
  int chef_count = rec.u8(REST_CHEF_COUNT);
  for (int i = 0; i < chef_count && i < REST_STAFF_IDS_MAX; ++i) {
    assign(rec.u8(REST_CHEF_IDS + i), LegacyStaffRole::Chef);
  }
  int waiter_count = rec.u8(REST_WAITER_COUNT);
  for (int i = 0; i < waiter_count && i < REST_STAFF_IDS_MAX; ++i) {
    assign(rec.u8(REST_WAITER_IDS + i), LegacyStaffRole::Waiter);
  }
  assign(rec.u8(REST_MANAGER_ID), LegacyStaffRole::Manager);
}

// Every restaurant, depot and shop premise in the city. A shop becomes a
// restaurant premise once a restaurant opens there.
void extract_premises(const std::vector<uint8_t>& cf, int city,
                      const CityWalk& walk, LegacySave& s) {
  std::size_t start = premises_start(walk);
  for (std::size_t i = 0; i < walk.premise_count; ++i) {
    std::size_t rec = start + (i * CF_PREMISE_RECORD);
    uint8_t kind = cf[rec + PREMISE_KIND];
    if (kind != PREMISE_RESTAURANT && kind != PREMISE_DEPOT &&
        kind != PREMISE_SHOP) {
      continue;
    }
    LegacyPremise premise;
    premise.city = city;
    premise.tile = tile_index(cf[rec + PREMISE_X], cf[rec + PREMISE_Y]);
    premise.status = cf[rec + PREMISE_STATUS];
    premise.owner_or_tenant = cf[rec + PREMISE_OWNER_OR_TENANT];
    premise.realtor = cf[rec + PREMISE_REALTOR];
    premise.bought = cf[rec + PREMISE_BUYER] < PREMISE_OWNER_UNOWNED;
    premise.width = cf[rec + PREMISE_WIDTH];
    premise.height = cf[rec + PREMISE_HEIGHT];
    premise.kitchen_width = cf[rec + PREMISE_KWIDTH];
    premise.kitchen_height = cf[rec + PREMISE_KHEIGHT];
    premise.entrance_offset = cf[rec + PREMISE_DOOR];
    premise.kitchen_entry_offset = cf[rec + PREMISE_KDOOR];
    premise.price = detail::u32le(cf, rec + PREMISE_PRICE);
    if (kind == PREMISE_DEPOT) {
      for (std::size_t w = 0; w < premise.weapons.size(); ++w) {
        premise.weapons[w] = detail::u16le(cf, rec + PREMISE_WEAPONS + (w * 2));
      }
    }
    else {
      for (int d = 0; d < NUM_DEMOGRAPHICS; ++d) {
        premise.potential_customers[d] =
            detail::u16le(cf, rec + PREMISE_DEMAND + (2 * d));
      }
    }
    s.premises.push_back(premise);
  }
}

// The advertising campaigns still running. One with no days left has ended,
// though its effectiveness is still wearing off.
void extract_campaigns(const std::vector<uint8_t>& cf, int city,
                       const CityWalk& walk, LegacySave& s) {
  for (int player = 0; player < NUM_CHAR_SLOTS; ++player) {
    std::size_t base = walk.city_state + CS_ADVERTISING +
                       (static_cast<std::size_t>(player) * AD_PLAYER_SIZE);
    for (int slot = 0; slot < AD_SLOT_COUNT; ++slot) {
      std::size_t o = base + (static_cast<std::size_t>(slot) * AD_RECORD_SIZE);
      int days = cf[o + AD_DAYS_LEFT];
      if (days == 0) {
        continue;
      }
      LegacyCampaign c;
      c.city = city;
      c.player = player;
      c.slot = slot;
      c.days_left = days;
      c.variant = cf[o + AD_VARIANT];
      c.effectiveness = cf[o + AD_EFFECTIVENESS];
      c.price = detail::u16le(cf, o + AD_PRICE);
      // Only a newspaper ad has a slogan.
      if (slot == AD_NEWSPAPER_SLOT) {
        for (std::size_t f = 0; f < c.newspaper_fragments.size(); ++f) {
          c.newspaper_fragments[f] = cf[o + AD_SLOGAN + f];
        }
      }
      s.campaigns.push_back(c);
    }
  }
}

void extract_mafia_loans(const std::vector<uint8_t>& cf, int city,
                         const CityWalk& walk, LegacySave& s) {
  for (int clan = 0; clan < MAFIA_CLAN_COUNT; ++clan) {
    std::size_t block = walk.city_state + CS_MAFIA_LOANS +
                        (static_cast<std::size_t>(clan) * MAFIA_CLAN_SIZE);
    for (int p = 0; p < NUM_CHAR_SLOTS; ++p) {
      std::size_t po = static_cast<std::size_t>(p);
      uint32_t principal = detail::u32le(cf, block + MAFIA_LOAN_AMT + (po * 4));
      if (principal == 0) {
        continue;
      }
      s.mafia_loans.push_back(
          {.city = city,
           .player = p,
           .clan = clan,
           .principal = principal,
           .repayment = detail::u32le(cf, block + MAFIA_LOAN_DUE + (po * 4)),
           .countdown_days =
               detail::u16le(cf, block + MAFIA_LOAN_CD + (po * 2))});
    }
  }
}

// The current values and targets follow the premise count in the city file's
// header; the markers are in the city state block.
LegacyIngredientTrends read_ingredient_trends(const std::vector<uint8_t>& cf,
                                              int human_players,
                                              const CityWalk& walk) {
  std::size_t base =
      (human_players * CF_HUMAN_HDR) + CF_BEZ + CF_PREMISE_COUNT_SIZE;
  std::size_t markers = walk.city_state + CS_TREND_MARKERS;
  LegacyIngredientTrends t;
  for (int i = 0; i < DEPOT_INGREDIENT_COUNT; ++i) {
    t.current[i] = static_cast<int8_t>(cf[base + i]);
    t.target[i] = static_cast<int8_t>(cf[base + DEPOT_INGREDIENT_COUNT + i]);
    t.marker[i] = cf[markers + i];
  }
  return t;
}

// The trend behind the inflation graph.
LegacyEconomyTrend read_economy_trend(const std::vector<uint8_t>& cf,
                                      std::size_t base) {
  LegacyEconomyTrend et;
  et.current = detail::i8(cf, base + TREND_CURRENT);
  et.goal = detail::i8(cf, base + TREND_GOAL);
  et.days_remaining = detail::u8(cf, base + TREND_DAYS_REMAINING);
  et.history_count = detail::u8(cf, base + TREND_HISTORY_COUNT);
  for (std::size_t i = 0; i < et.history.size(); ++i) {
    et.history[i] = detail::i8(cf, base + TREND_HISTORY + i);
  }
  return et;
}

LegacyMayorOffice read_mayor_office(const std::vector<uint8_t>& cf,
                                    std::size_t base) {
  LegacyMayorOffice m;
  m.private_account = detail::u32le(cf, base + CS_MAYOR_PRIVATE_ACCOUNT);
  m.public_account = detail::u32le(cf, base + CS_MAYOR_PUBLIC_ACCOUNT);
  for (int p = 0; p < NUM_CHAR_SLOTS; ++p) {
    m.favor[p] = detail::u8(cf, base + CS_MAYOR_FAVOR + p);
    m.investment_activity[p] =
        detail::i32le(cf, base + CS_MAYOR_INVESTMENT + (4 * p));
  }
  m.fee_paid_bits = detail::u8(cf, base + CS_MAYOR_FEE_PAID);
  m.appointment_day = detail::u8(cf, base + CS_MAYOR_APPOINTMENT_DAY);
  m.award = detail::u8(cf, base + CS_MAYOR_AWARD);
  m.announcement_day = detail::u8(cf, base + CS_MAYOR_ANNOUNCEMENT_DAY);
  m.winner_day = detail::u8(cf, base + CS_MAYOR_WINNER_DAY);
  return m;
}

// The job market and the blacklist come right after the hired staff.
LegacyJobMarket read_job_market(const std::vector<uint8_t>& cf,
                                const CityWalk& walk) {
  const std::size_t base =
      walk.city_state + CF_CITY_STATE + (STAFF_RECORD_SIZE * walk.staff_count);
  LegacyJobMarket m;
  for (std::size_t i = 0; i < JOB_MARKET_SLOTS; ++i) {
    m.status[i] = detail::u8(cf, base + i);
    m.blacklist[i] = detail::u8(cf, base + JOB_MARKET_SLOTS + i);
  }
  return m;
}

LegacyCity read_city(const std::vector<uint8_t>& cf, int human_players,
                     const CityWalk& walk) {
  const std::size_t base = walk.city_state;
  LegacyCity c;
  c.spoilage_rate = detail::u8(cf, base + CS_SPOILAGE_RATE);
  c.spoilage_weeks = detail::u8(cf, base + CS_SPOILAGE_WEEKS);
  for (std::size_t cat = 0; cat < c.refused_calls.size(); ++cat) {
    for (std::size_t i = 0; i < c.refused_calls[cat].size(); ++i) {
      c.refused_calls[cat][i] = detail::u8(
          cf, base + CS_REFUSED_CALLS + (cat * CONTACTS_PER_CATEGORY) + i);
    }
  }
  for (std::size_t i = 0; i < c.poster_cost.size(); ++i) {
    c.poster_effectiveness[i] =
        detail::u8(cf, base + CS_POSTER_EFFECTIVENESS + i);
    c.poster_cost[i] = detail::u16le(cf, base + CS_POSTER_COST + (2 * i));
    c.tv_effectiveness[i] = detail::u8(cf, base + CS_TV_EFFECTIVENESS + i);
    c.tv_cost[i] = detail::u16le(cf, base + CS_TV_COST + (2 * i));
  }
  c.interest_rate = detail::u8(cf, base + CS_INTEREST_RATE);
  c.economy_trend = read_economy_trend(cf, base + CS_TREND);
  c.ingredient_trends = read_ingredient_trends(cf, human_players, walk);

  for (std::size_t rank = 0; rank < c.pizza_chart.size(); ++rank) {
    std::size_t o = base + CS_PIZZA_CHART + (rank * CHART_ENTRY_SIZE);
    c.pizza_chart[rank] = {cf[o + CHART_PREVIOUS_POSITION], cf[o + CHART_OWNER],
                           cf[o + CHART_RECIPE]};
  }

  c.mayor_office = read_mayor_office(cf, base);
  c.job_market = read_job_market(cf, walk);

  for (int p = 0; p < NUM_CHAR_SLOTS; ++p) {
    for (std::size_t ch = 0; ch < c.ad_effectiveness[p].size(); ++ch) {
      c.ad_effectiveness[p][ch] =
          cf[base + CS_ADVERTISING + (p * AD_PLAYER_SIZE) +
             (ch * AD_RECORD_SIZE) + AD_EFFECTIVENESS];
    }
  }
  return c;
}

void extract_suppliers(const std::vector<uint8_t>& cf, int city,
                       const CityWalk& walk, LegacySave& s) {
  for (std::size_t n = 0; n < walk.supplier_count; ++n) {
    const std::size_t b = walk.supplier_start + (n * CF_SUPPLIER_REC);
    auto at = [&](std::size_t mem) { return b + mem - UNSAVED_RECORD_BYTES; };
    LegacySupplier sup;
    sup.city = city;
    sup.id = detail::u8(cf, at(SUP_ID));
    for (int p = 0; p < NUM_CHAR_SLOTS; ++p) {
      sup.total_spent[p] = detail::u32le(cf, at(SUP_TOTAL_SPENT + (4 * p)));
      sup.outstanding_debt[p] = detail::u32le(cf, at(SUP_DEBT + (4 * p)));
      sup.last_contract_sum[p] = detail::u16le(cf, at(SUP_LAST_SUM + (2 * p)));
      sup.contract_count[p] = detail::u8(cf, at(SUP_CONTRACT_COUNT + p));
      sup.last_delivery_days[p] =
          detail::u8(cf, at(SUP_LAST_DELIVERY_DAYS + p));
      sup.relationship_score[p] =
          detail::u8(cf, at(SUP_RELATIONSHIP_SCORE + p));
      sup.delivery_issues_flag[p] = detail::u8(cf, at(SUP_DELIVERY_ISSUES + p));
    }
    sup.frustration = detail::u8(cf, at(SUP_FRUSTRATION));
    for (std::size_t i = 0; i < sup.price_level.size(); ++i) {
      sup.price_level[i] = detail::u8(cf, at(SUP_PRICE_LEVEL + i));
      sup.stock_kg[i] = detail::u16le(cf, at(SUP_STOCK + (2 * i)));
    }
    s.suppliers.push_back(sup);
  }
}

void extract_insurance(const std::vector<uint8_t>& cf, int city,
                       const CityWalk& walk, LegacySave& s) {
  const std::size_t base = walk.city_state + CS_INSURANCE;
  const std::size_t player_size = INSURANCE_SLOTS * INSURANCE_RECORD_SIZE;
  for (int p = 0; p < NUM_CHAR_SLOTS; ++p) {
    for (std::size_t slot = 0; slot < INSURANCE_SLOTS; ++slot) {
      const std::size_t off =
          base + (p * player_size) + (slot * INSURANCE_RECORD_SIZE);
      if (detail::u8(cf, off + INSURANCE_ACTIVE) == 0) {
        continue;
      }
      s.insurance_policies.push_back({
          .city = city,
          .player = p,
          .slot = static_cast<int>(slot),
          .company = detail::u8(cf, off + INSURANCE_COMPANY),
          .monthly_premium = detail::u16le(cf, off + INSURANCE_PREMIUM),
          .max_coverage =
              static_cast<int>(detail::u32le(cf, off + INSURANCE_COVERAGE)),
      });
    }
  }
}

// The supplier contract at b. On disk it starts at the supplier id.
LegacyContract parse_contract(const std::vector<uint8_t>& cf, std::size_t b,
                              int city) {
  LegacyContract c;
  c.city = city;
  c.supplier_id = detail::u8(cf, b + CONTRACT_SUPPLIER_ID);
  for (std::size_t i = 0; i < c.kg_per_day.size(); ++i) {
    c.kg_per_day[i] = detail::u16le(cf, b + CONTRACT_KG_PER_DAY + (2 * i));
  }
  c.daily_sum = static_cast<int>(detail::u32le(cf, b + CONTRACT_DAILY_SUM));
  c.discount_pct = detail::u8(cf, b + CONTRACT_DISCOUNT);
  c.remaining_term = detail::u8(cf, b + CONTRACT_REMAINING_TERM);
  c.charge = detail::u16le(cf, b + CONTRACT_CHARGE);
  c.penalty = static_cast<int>(detail::u32le(cf, b + CONTRACT_PENALTY));
  c.deliver_as_required = detail::u8(cf, b + CONTRACT_AS_REQUIRED) != 0;
  c.restaurant_number = detail::u8(cf, b + CONTRACT_RESTAURANT_NUMBER);
  c.original_term = detail::u8(cf, b + CONTRACT_ORIGINAL_TERM);
  c.player = detail::u8(cf, b + CONTRACT_PLAYER);
  return c;
}

void extract_city_files(LegacySave& s) {
  for (int city = 0; city < NUM_CITIES; ++city) {
    const auto& cf = s.city_files[city];
    if (cf.empty()) {
      continue;
    }
    auto walk = walk_city_file(cf, s.human_players);
    if (!walk) {
      Logger::warn(
          "Legacy save: city {} has an unrecognized layout, skipping it", city);
      continue;
    }
    // Staff first: the restaurant records' id arrays then give each one its
    // owner, role and restaurant.
    std::size_t staff_base = extract_staff(cf, city, *walk, s);

    std::size_t off = walk->restaurants_start;
    for (int p = 0; p < NUM_CHAR_SLOTS; ++p) {
      bool human = p < s.human_players;
      for (int k = 0; k < walk->restaurant_counts[p]; ++k) {
        LegacyRestaurant r = parse_restaurant(cf, off, city, p, human);
        if (human) {
          if (auto premise = restaurant_premise(cf, *walk, r)) {
            r.layout = restaurant_layout(cf, off, *premise);
          }
          attribute_staff(cf, off, r, staff_base, walk->staff_count, s);
        }
        s.restaurants.push_back(std::move(r));
        off += human ? CF_HUMAN_RESTAURANT : CF_AI_RESTAURANT;
      }
      // A human's supplier contracts follow their own restaurants.
      for (int k = 0; human && k < walk->contract_counts[p]; ++k) {
        s.contracts.push_back(parse_contract(cf, off, city));
        off += CF_CONTRACT;
      }
    }
    extract_premises(cf, city, *walk, s);
    s.cities[city] = read_city(cf, s.human_players, *walk);
    extract_insurance(cf, city, *walk, s);
    extract_suppliers(cf, city, *walk, s);
    extract_campaigns(cf, city, *walk, s);
    extract_mafia_loans(cf, city, *walk, s);
  }
}

void read_fixed_blocks(ByteReader& r, LegacySave& s) {
  auto scrambled_block = [&](const char* name, std::size_t size,
                             std::optional<uint32_t> sym) {
    auto [header, dec] = read_scrambled(r, size);
    s.header_checks.push_back({name, header, sym});
    return std::move(dec);
  };

  s.session = scrambled_block("session (heap)", SESSION_SIZE, std::nullopt);
  s.marketshare =
      scrambled_block("market share", MARKETSHARE_SIZE, SYM_MARKETSHARE);
  s.taste_table = read_plain(r, TASTE_TABLE_SIZE);

  auto players_flat =
      scrambled_block("player records", PLAYER_RECORD_SIZE * NUM_CHAR_SLOTS,
                      SYM_PLAYER_RECORDS);
  for (int i = 0; i < NUM_CHAR_SLOTS; ++i) {
    auto begin = players_flat.begin() + (i * PLAYER_RECORD_SIZE);
    s.players[i].assign(begin, begin + PLAYER_RECORD_SIZE);
  }

  s.player_characters = scrambled_block("player characters",
                                        PLAYER_CHARACTER_SIZE * NUM_CHAR_SLOTS,
                                        SYM_PLAYER_CHARACTERS);
  s.finance = scrambled_block("finance", FINANCE_SIZE, SYM_FINANCE);
  s.current_month_expenditure =
      scrambled_block("current month expenditure", MONTH_EXPENDITURE_SIZE,
                      SYM_CURRENT_EXPENDITURE);
  s.current_month_receipts = scrambled_block(
      "current month receipts", MONTH_RECEIPTS_SIZE, SYM_CURRENT_RECEIPTS);
  s.previous_month_expenditure =
      scrambled_block("previous month expenditure", MONTH_EXPENDITURE_SIZE,
                      SYM_PREVIOUS_EXPENDITURE);
  s.previous_month_receipts = scrambled_block(
      "previous month receipts", MONTH_RECEIPTS_SIZE, SYM_PREVIOUS_RECEIPTS);
  s.loan_admin = scrambled_block("bank loans", LOAN_ADMIN_SIZE, SYM_LOAN_ADMIN);
  s.bank_investments =
      scrambled_block("bank investments", INVESTMENTS_SIZE, SYM_INVESTMENTS);
  {
    auto weapon_prices = read_plain(r, BLOCK_15_SIZE);
    std::copy(weapon_prices.begin(), weapon_prices.end(),
              s.weapon_prices.begin());
  }

  for (auto& array : s.milestone_log) {
    array = read_plain(r, MILESTONE_ARRAY_SIZE);
  }
}

void read_human_player_blocks(ByteReader& r, std::size_t file_size,
                              LegacySave& s) {
  // For each human player: their recipes, each after its u32 length, then the
  // depot stock for each city they have depots in.
  s.recipes.resize(s.human_players);
  s.depot_stocks.resize(s.human_players);
  for (int p = 0; p < s.human_players; ++p) {
    const auto& c = s.players[p];

    int recipe_count = detail::u8(c, PLAYER_RECIPE_COUNT);
    for (int i = 0; i < recipe_count; ++i) {
      uint32_t len = r.u32le();
      if (len > file_size) {
        throw std::out_of_range("legacy save recipe node length out of range");
      }
      s.recipes[p].push_back(read_plain(r, len));
    }

    // One depot pointer per city, set where the player has depots. However
    // many depots that is, they share one stock block.
    for (int city = 0; city < NUM_CITIES; ++city) {
      if (detail::u32le(c, PLAYER_DEPOT_POINTERS + (4 * city)) != 0) {
        s.depot_stocks[p].push_back({city, read_plain(r, DEPOT_BLOCK_SIZE)});
      }
    }
  }
}

void read_city_blocks(ByteReader& r, std::size_t file_size, LegacySave& s) {
  for (int city = 0; city < NUM_CITIES; ++city) {
    if (!s.city_visited(city)) {
      continue;
    }
    uint32_t size = s.city_file_size(city);
    if (size > file_size) {
      throw std::out_of_range("legacy save city file size out of range");
    }
    s.city_files[city] = read_plain(r, size);
  }
}

LegacySave parse_container(std::span<const uint8_t> data) {
  ByteReader r{data};
  LegacySave s;

  s.game_mode = r.get();
  s.human_players = r.get();

  read_fixed_blocks(r, s);
  if (s.human_players > NUM_CHAR_SLOTS || s.current_city() >= NUM_CITIES ||
      s.current_player() >= NUM_CHAR_SLOTS) {
    throw std::out_of_range("legacy save player or city out of range");
  }
  read_human_player_blocks(r, data.size(), s);
  read_city_blocks(r, data.size(), s);

  extract_city_files(s);

  s.consumed = r.tell();
  return s;
}

} // namespace

std::optional<LegacySave>
LegacySaveReader::parse(std::span<const uint8_t> data) {
  if (data.size() < FIXED_HEADER_MIN) {
    return std::nullopt;
  }
  try {
    return parse_container(data);
  }
  catch (const std::out_of_range& e) {
    Logger::warn("Legacy save parse failed: {}", e.what());
    return std::nullopt;
  }
}

std::optional<uint32_t> LegacySaveReader::check_headers(const LegacySave& save,
                                                        std::string* mismatch) {
  std::optional<uint32_t> base;
  for (const auto& check : save.header_checks) {
    if (!check.expected_symbol) {
      continue; // a heap block, whose address changes from run to run
    }
    if (!base) {
      base = check.header - *check.expected_symbol;
    }
    else if (check.header != *check.expected_symbol + *base) {
      if (mismatch) {
        *mismatch = check.name;
      }
      return base;
    }
  }
  return base;
}

} // namespace save::legacy
