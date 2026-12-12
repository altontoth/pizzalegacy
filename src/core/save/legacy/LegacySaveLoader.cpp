/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/save/legacy/LegacySaveLoader.h"

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/Demographics.h"
#include "core/character/Actor.h"
#include "core/character/AiMenuSlot.h"
#include "core/character/Awards.h"
#include "core/character/Character.h"
#include "core/character/InsurancePlayerState.h"
#include "core/character/MafiaPlayerState.h"
#include "core/character/Player.h"
#include "core/character/Staff.h"
#include "core/character/Training.h"
#include "core/city/CentralDepot.h"
#include "core/city/City.h"
#include "core/city/CityTypes.h"
#include "core/city/EconomyTrend.h"
#include "core/city/IngredientTrendSystem.h"
#include "core/city/JobMarket.h"
#include "core/city/MayorOffice.h"
#include "core/city/PizzaCharts.h"
#include "core/city/Property.h"
#include "core/common/Ids.h"
#include "core/conversations/MafiaLine.h"
#include "core/economy/WeaponMarket.h"
#include "core/events/CareerLog.h"
#include "core/events/MilestoneId.h"
#include "core/factories/CharacterFactory.h"
#include "core/factories/PizzaFactory.h"
#include "core/factories/RestaurantLayoutFactory.h"
#include "core/factories/TrainingFactory.h"
#include "core/finance/Investment.h"
#include "core/finance/Ledger.h"
#include "core/finance/Loan.h"
#include "core/finance/Money.h"
#include "core/food/CustomerTasteProfiles.h"
#include "core/food/IngredientArray.h"
#include "core/food/IngredientCategory.h"
#include "core/food/IngredientCategoryType.h"
#include "core/food/IngredientType.h"
#include "core/food/Recipe.h"
#include "core/food/StandardPizza.h"
#include "core/food/Topping.h"
#include "core/food/ToppingSize.h"
#include "core/inventory/Inventory.h"
#include "core/item/Item.h"
#include "core/marketing/AdvertisingCampaign.h"
#include "core/marketing/NewspaperAdFormat.h"
#include "core/marketing/NewspaperAdGame.h"
#include "core/newspaper/NewspaperEventSystem.h"
#include "core/restaurant/Restaurant.h"
#include "core/restaurant/RestaurantEconomy.h"
#include "core/restaurant/RestaurantLayout.h"
#include "core/restaurant/RestaurantStats.h"
#include "core/restaurant/StaffEventData.h"
#include "core/save/SaveGameRestaurant.h"
#include "core/state/CompetitionCoordinator.h"
#include "core/state/GameState.h"
#include "core/state/RealEstate.h"
#include "core/state/TurnOrchestrator.h"
#include "core/state/UIState.h"
#include "core/supply/ActiveContract.h"
#include "core/supply/FoodSupplier.h"
#include "core/time/GameDate.h"
#include "core/time/GameTime.h"
#include "core/time/TimeOfDay.h"
#include "core/util/Constants.h"
#include "core/util/GameContext.h"
#include "engine/FormatCompat.h"
#include "engine/Logger.h"
#include "engine/Size.h"
#include "resources/BobManager.h"
#include "resources/BobSizeFn.h"

namespace save::legacy {

namespace {

// A save's player slot is our player id, and its demographics are ours in the
// same order.
static_assert(NUM_CHAR_SLOTS == NUMBER_OF_PLAYERS);
static_assert(NUM_DEMOGRAPHICS == static_cast<int>(ConsumerType::Count));
// Its city index is our CityId, and its map and weapons are laid out as ours.
static_assert(NUM_CITIES == NUMBER_OF_CITIES);
static_assert(TILES_PER_ROW == MAP_TILES_PER_ROW);
static_assert(std::tuple_size_v<decltype(LegacyPremise::weapons)> ==
              core::item::weapon_list.size());
static_assert(DEPOT_CATEGORY_COUNT == ingredient_category_count);
static_assert(NUM_POSTERS == NUMBER_OF_POSTERS);
static_assert(NUM_TV_ADS == NUMBER_OF_TV_ADS);
static_assert(ECONOMY_HISTORY_DAYS == max_history);
static_assert(DEPOT_INGREDIENT_COUNT == max_ingredient_count);
static_assert(
    std::tuple_size_v<std::remove_cvref_t<
        decltype(std::declval<Restaurant&>().event_reputation_penalties())>> ==
    NUM_REPUTATION_EVENTS);

// Each player's recipes, from the UID the save gives them to their RecipeId.
using RecipeUidMap =
    std::array<std::unordered_map<int, core::RecipeId>, NUMBER_OF_PLAYERS>;

// Restaurants by city, owner and the owner's restaurant number.
using RestaurantNumberMap =
    std::map<std::tuple<int, int, int>, core::RestaurantId>;

// Load the city if it isn't yet. Nullptr if it can't be built.
City* ensure_city(GameState& state, int city) {
  core::CityId city_id{city};
  state.ensure_city_loaded(city_id);
  return state.city(city_id);
}

template <typename Fn>
void for_each_city(const LegacySave& save, GameState& state, Fn&& fn) {
  for (int c = 0; c < NUM_CITIES; ++c) {
    if (!save.cities[c]) {
      continue;
    }
    if (City* city = ensure_city(state, c)) {
      fn(*save.cities[c], *city);
    }
  }
}

GameDate to_game_date(const LegacyDate& d) {
  return GameDate{d.year, d.month, d.day};
}

// Where each stat is in a saved stat block. We don't know what 15 and 16 are.
enum CharacterStatIndex {
  STAT_AGE = 0,
  STAT_POPULARITY = 1,
  STAT_HEALTH = 2,
  STAT_ENERGY = 3,
  STAT_INTELLIGENCE = 4,
  STAT_CHARISMA = 5,
  STAT_DEXTERITY = 6,
  STAT_PERSONALITY = 7,
  STAT_COURAGE = 8,
  STAT_EXPERIENCE = 9,
  STAT_TRUSTWORTHINESS = 10,
  STAT_HONESTY = 11,
  STAT_COOKING = 12,
  STAT_SERVING = 13,
  STAT_MANAGEMENT = 14,
  STAT_MOTIVATION = 17,
};

void apply_stats(const std::array<uint8_t, CHARACTER_STAT_COUNT>& stats,
                 core::character::Character& character) {
  character.age(stats[STAT_AGE]);
  character.popularity(stats[STAT_POPULARITY]);
  character.health(stats[STAT_HEALTH]);
  character.energy(stats[STAT_ENERGY]);
  character.intelligence(stats[STAT_INTELLIGENCE]);
  character.charisma(stats[STAT_CHARISMA]);
  character.dexterity(stats[STAT_DEXTERITY]);
  character.personality(stats[STAT_PERSONALITY]);
  character.courage(stats[STAT_COURAGE]);
  character.experience(stats[STAT_EXPERIENCE]);
  character.trustworthiness(stats[STAT_TRUSTWORTHINESS]);
  character.honesty(stats[STAT_HONESTY]);
  character.cooking(stats[STAT_COOKING]);
  character.serving(stats[STAT_SERVING]);
  character.management(stats[STAT_MANAGEMENT]);
  character.motivation(stats[STAT_MOTIVATION]);
}

core::character::JobRole to_job_role(LegacyStaffRole role) {
  using core::character::JobRole;
  switch (role) {
  case LegacyStaffRole::Chef:
    return JobRole::CHEF;
  case LegacyStaffRole::Waiter:
    return JobRole::WAITER;
  case LegacyStaffRole::Manager:
    return JobRole::MANAGER;
  case LegacyStaffRole::Unassigned:
    return JobRole::NONE;
  }
  return JobRole::NONE;
}

std::optional<core::restaurant::StaffEventData::Type>
legacy_staff_event_type(int code) {
  using Type = core::restaurant::StaffEventData::Type;
  switch (code) {
  case 101:
    return Type::Late;
  case 102:
    return Type::Sick;
  case 103:
    return Type::Maternity;
  case 104:
    return Type::Quit;
  case 105:
    return Type::Raise;
  case 106:
    return Type::Theft;
  case 110:
    return Type::DestroyCheeseStock;
  case 111:
    return Type::BlowUpOven;
  case 112:
    return Type::SpillWine;
  case 113:
    return Type::MessedUpOrders;
  case 114:
    return Type::ForgotToOpen;
  default:
    return std::nullopt;
  }
}

// The slot the next hire for this job goes into.
int next_staff_slot(const Restaurant& restaurant,
                    core::character::JobRole role) {
  using core::character::JobRole;
  if (role == JobRole::MANAGER) {
    return 0;
  }
  const auto& slots =
      role == JobRole::CHEF ? restaurant.cooks() : restaurant.waiters();
  int filled = 0;
  for (const auto& slot : slots) {
    if (slot) {
      ++filled;
    }
  }
  return filled;
}

// Hire the staff member again, with the stats they have now. The job market
// marks them hired so the same person isn't also up for hire.
void restore_staff(const LegacyStaff& st, Restaurant& restaurant,
                   GameState& state, City& city) {
  core::character::JobRole role = to_job_role(st.role);
  auto* data = CharacterFactory::create_character(st.character_id, role);
  core::character::Character character(data);

  // The character id should give the person the save names.
  std::string saved_name = st.first_name + " " + st.last_name;
  if (character.name() != saved_name) {
    Logger::warn("Legacy staff character id {} is '{}' but the save names '{}'",
                 st.character_id, character.name(), saved_name);
  }

  apply_stats(st.stats, character);

  Staff staff(role, character);
  staff.payment(Money::from_dollars(st.weekly_wage));
  staff.pizzas_per_day(st.pizzas_per_day);

  // send_on_training starts the course from the beginning, so days_away puts
  // back the days the save has left.
  const auto courses = TrainingFactory::trainings_for(role);
  if (st.training_course >= 0 &&
      st.training_course < static_cast<int>(courses.size())) {
    staff.send_on_training(courses[st.training_course]);
    staff.days_away(st.training_days_left);
  }

  if (st.sick_days_left > 0) {
    staff.sick(true);
    staff.days_away(st.sick_days_left);
  }
  else if (st.maternity_days_left > 0) {
    staff.pregnant(true);
    staff.days_away(st.maternity_days_left);
  }

  int slot = next_staff_slot(restaurant, role);
  if (restaurant.add_staff(staff) != HiringResult::Success) {
    Logger::warn("Legacy staff '{}' could not be added to its restaurant",
                 saved_name);
    return;
  }
  if (st.character_id < city.job_market().total_slots()) {
    city.job_market().set_status(st.character_id,
                                 core::character::hired_status(st.owner));
  }

  // A staff event that hasn't fired yet comes up at 10 AM with the others.
  if (auto type = legacy_staff_event_type(st.daily_event_code)) {
    core::restaurant::StaffEventData event{
        .job_role = role, .slot_index = slot, .type = *type};
    state.turn().restore_deferred_staff_event(event, restaurant.id());
  }
}

// A mission's dates take the save's year; no mission runs into the next one.
std::optional<MafiaMission> build_mafia_mission(const LegacyMafiaMission& lm,
                                                int year) {
  MafiaMission m;
  m.mission_type = static_cast<MafiaMissionType>(lm.mission_type - 1);
  m.active = true;
  m.risk_pct = lm.risk_pct;
  m.busted = lm.busted;
  m.quantity = lm.quantity;
  // Both number the clans in the order the city's contacts list them.
  m.clan = lm.clan_index;

  // The save gives a package or investment as an index into its list and a
  // weapon as its Item; we keep the line the offer names it with.
  constexpr int first_weapon_item = 4;
  switch (m.mission_type) {
  case MafiaMissionType::Package:
    m.item_index =
        static_cast<int>(MafiaLine::A_BUCKET_OF_WATER) + lm.item_index;
    break;
  case MafiaMissionType::Weapon:
    m.item_index = static_cast<int>(MafiaLine::FLAME_THROWERS) +
                   (lm.item_index - first_weapon_item);
    if (!m.has_valid_weapon_order()) {
      Logger::warn("Legacy save has a weapon mission with an invalid order, "
                   "dropping it");
      return std::nullopt;
    }
    break;
  case MafiaMissionType::Investment:
    m.item_index =
        static_cast<int>(MafiaLine::A_COLUMN_COFFEE_PLANTATION) + lm.item_index;
    break;
  default:
    break;
  }

  m.reward = Money::from_dollars(lm.reward);
  m.cash_amount = Money::from_dollars(lm.cash_amount);

  auto location = [year](int tile, int month, int day, int block) {
    const core::time::TimeOfDay time = core::time::TimeOfDay::from_block(block);
    return MissionLocation{.tile_index = tile,
                           .date = GameDate{year, month, day},
                           .hour = time.hour,
                           .minute = time.minute};
  };
  const MissionLocation first =
      location(lm.pickup_tile, lm.pickup_month, lm.pickup_day, lm.pickup_block);

  // The save has a current and a next location. Only a package uses both, for
  // the pickup and the dropoff; other missions have just the one deadline.
  MissionLocation deadline = first;
  if (m.mission_type == MafiaMissionType::Package) {
    m.pickup = first;
    m.dropoff = location(lm.dropoff_tile, lm.dropoff_month, lm.dropoff_day,
                         lm.dropoff_block);
    m.pickup_done = lm.active_flag == 1;
    deadline = m.dropoff;
  }
  else if (m.mission_type == MafiaMissionType::Weapon) {
    m.dropoff = first;
  }
  m.deadline = deadline.date;
  m.deadline_hour = deadline.hour;
  m.deadline_minute = deadline.minute;

  m.city = core::CityId{lm.city};
  m.bank_accounts = lm.bank_accounts;
  m.launder_done = lm.launder_done;

  if (m.mission_type == MafiaMissionType::Investment) {
    // An investment pays out by itself, and the reward is already decided.
    m.profit = m.reward;
    m.reward = lm.busted ? Money{0} : m.profit;
    m.completed = true;
  }
  else if (m.mission_type == MafiaMissionType::Laundering) {
    m.completed = lm.launder_done[0] && lm.launder_done[1] &&
                  lm.launder_done[2] && lm.launder_done[3];
  }
  return m;
}

void restore_mafia_mission(Player& player, const LegacySave& save, int slot) {
  auto mission = save.mafia_mission(slot);
  if (!mission) {
    return;
  }
  player.mafia_state().active_mission =
      build_mafia_mission(*mission, save.date().year);
}

void apply_restaurant_timers(const LegacyRestaurant& r,
                             Restaurant& restaurant) {
  restaurant.inspection_days_remaining(r.inspection_days);
  restaurant.force_close(r.forced_closed_days);
  restaurant.first_inspection_pending(r.first_inspection);
  restaurant.protection_contacted(r.protection_contacted);
  restaurant.protection_timer(std::max(r.protection_timer, 1));
}

// A human's restaurant is furnished from its saved layout and an AI's from the
// prebuilt one it names. With nothing placed it's empty at the premise's size.
void apply_restaurant_layout(const LegacyRestaurant& r, Restaurant& restaurant,
                             const Property& property) {
  restaurant.kitchen_size(property.kitchen_size());

  if (!r.human) {
    restaurant.ai_tier(r.ai_tier);
    restaurant.ai_revenue_per_customer(r.ai_revenue_per_customer);
    restaurant.ai_days_banked(r.ai_days_banked);
    restaurant.ai_customers_per_day(r.ai_customers_per_day);
    if (restaurant.ai_layout(r.ai_layout_index, r.ai_furniture_count)) {
      // The prebuilt layout's kitchen size wins over the premise's.
      restaurant.kitchen_size(restaurant.layout()->kitchen_size());
      return;
    }
  }

  if (!r.layout.empty()) {
    restaurant.layout(RestaurantLayoutFactory::create_layout(r.layout));
  }
  else {
    restaurant.layout(std::make_unique<RestaurantLayout>(
        property.size(), property.kitchen_size(), property.entrance_offset(),
        property.kitchen_entry_offset()));
  }
}

// A menu line whose recipe couldn't be loaded is left out.
void apply_restaurant_menu(
    const LegacyRestaurant& r, Restaurant& restaurant,
    const std::unordered_map<int, core::RecipeId>& uids) {
  for (const LegacyMenuItem& item : r.menu) {
    auto it = uids.find(item.recipe_uid);
    if (it != uids.end()) {
      restaurant.menu().add_or_set(it->second, Money{item.price_cents});
    }
  }
}

// The first day's demand reads each pizza's quality before the end of the day
// works it out again, so the saved one stands until then.
void apply_menu_quality(const LegacyRestaurant& r, Restaurant& restaurant,
                        const std::unordered_map<int, core::RecipeId>& uids) {
  for (const LegacyMenuItem& item : r.menu) {
    auto it = uids.find(item.recipe_uid);
    if (it == uids.end()) {
      continue;
    }
    for (auto& entry : restaurant.menu().entries()) {
      if (entry.recipe_id == it->second) {
        entry.quality_base = item.quality;
      }
    }
  }
}

core::restaurant::DailyStats to_daily_stats(const LegacyDayStats& d) {
  core::restaurant::DailyStats out;
  out.guests = d.guests;
  out.orders_generated = d.orders;
  out.orders_fulfilled = d.sold;
  out.orders_lost = std::max(0, d.orders - d.sold);
  out.revenue = Money::from_dollars(d.sales_dollars);
  out.ingredient_costs = Money::from_dollars(d.cogs_dollars);
  out.gross_profit = out.revenue - out.ingredient_costs;
  out.total_order_value = Money::from_dollars(d.demand_dollars);
  out.order_value_count = d.orders;
  // The day's expenditure is what it spent on ingredients.
  out.ingredient_purchases = Money::from_dollars(d.expenditure_dollars);
  return out;
}

bool day_is_empty(const LegacyDayStats& d) {
  return d.guests == 0 && d.orders == 0 && d.sold == 0 &&
         d.demand_dollars == 0 && d.sales_dollars == 0 && d.cogs_dollars == 0 &&
         d.expenditure_dollars == 0;
}

// The save only counts each pizza's sales for the week. Spread them over this
// week's days by how much each day sold, so the week still adds up.
void distribute_weekly_pizza_sales(
    const LegacyRestaurant& r,
    const std::unordered_map<int, core::RecipeId>& uids,
    std::vector<core::restaurant::DailyStats>& history, int days_into_week) {
  std::size_t week_start =
      (days_into_week > 0 &&
       history.size() > static_cast<std::size_t>(days_into_week))
          ? history.size() - days_into_week
          : 0;
  int total_sold = 0;
  std::size_t busiest_day = week_start;
  for (std::size_t i = week_start; i < history.size(); ++i) {
    total_sold += history[i].orders_fulfilled;
    if (history[i].orders_fulfilled > history[busiest_day].orders_fulfilled) {
      busiest_day = i;
    }
  }
  for (const LegacyMenuItem& item : r.menu) {
    if (item.week_sold <= 0) {
      continue;
    }
    auto it = uids.find(item.recipe_uid);
    if (it == uids.end()) {
      continue;
    }
    std::vector<int> counts(history.size(), 0);
    if (total_sold > 0) {
      int allocated = 0;
      for (std::size_t i = week_start; i < history.size(); ++i) {
        counts[i] = item.week_sold * history[i].orders_fulfilled / total_sold;
        allocated += counts[i];
      }
      counts[busiest_day] += item.week_sold - allocated;
    }
    else {
      counts.back() = item.week_sold;
    }
    for (std::size_t i = 0; i < history.size(); ++i) {
      if (counts[i] <= 0) {
        continue;
      }
      auto& sales = history[i].pizza_sales[it->second];
      sales.pizza_id = it->second;
      sales.count_ordered = counts[i];
      sales.count_sold = counts[i];
      sales.revenue = Money{static_cast<int64_t>(counts[i]) * item.price_cents};
      sales.ingredient_cost =
          Money{static_cast<int64_t>(counts[i]) * item.cost_cents};
      sales.profit = sales.revenue - sales.ingredient_cost;
    }
  }
}

// A human restaurant's last seven days, less any empty ones from before it
// opened. The save has no all-time totals, so they start from this week.
void apply_restaurant_history(
    const LegacyRestaurant& r, Restaurant& restaurant,
    const std::unordered_map<int, core::RecipeId>& uids, int days_into_week) {
  auto& stats = restaurant.stats();

  // The save only has the week's total, which the week's screen adds up anyway.
  for (std::size_t c = 0; c < r.week_ingredient_purchases.size(); ++c) {
    stats.today.ingredient_purchases_by_category[c] =
        Money::from_dollars(r.week_ingredient_purchases[c]);
  }

  bool seen = false;
  for (const LegacyDayStats& d : r.daily_history) {
    if (day_is_empty(d) && !seen) {
      continue;
    }
    seen = true;
    stats.history.push_back(to_daily_stats(d));
  }
  if (stats.history.empty()) {
    return;
  }

  distribute_weekly_pizza_sales(r, uids, stats.history, days_into_week);

  stats.yesterday = stats.history.back();
  if (stats.history.size() >= 2) {
    stats.day_before_yesterday = stats.history[stats.history.size() - 2];
  }

  for (const auto& h : stats.history) {
    stats.total_pizzas_sold += h.orders_fulfilled;
    stats.total_revenue = stats.total_revenue + h.revenue;
    stats.total_profit = stats.total_profit + h.gross_profit;
  }

  const auto& y = stats.yesterday;
  if (y.orders_generated > 0) {
    restaurant.fulfillment_rate((y.orders_fulfilled * 100) /
                                y.orders_generated);
  }
  else {
    restaurant.fulfillment_rate(100);
  }
}

// The daily update calculates furniture_appeal, menu_factor,
// competitive_strength and quality_rating again, but not before the rest of
// today has used them.
void apply_restaurant_economy(const LegacyRestaurant& r, Restaurant& restaurant,
                              const CustomerCounts& saved_pool) {
  auto& economy = restaurant.economy();
  economy.range_raw(r.range_raw);
  economy.range_tiles(r.range_tiles);
  economy.total_popularity(r.total_popularity);
  restaurant.popularity({.waiting_time = r.popularity[0],
                         .pizza_prices = r.popularity[1],
                         .recipes_on_menu = r.popularity[2],
                         .advertising = r.popularity[3],
                         .star_rating = r.popularity[4],
                         .furnishing = r.popularity[5],
                         .demand_fulfillment = r.popularity[6],
                         .unexpected_events = r.popularity[7]});
  economy.demand_ratio(r.demand_ratio);
  economy.quality_rating(r.quality_rating);
  for (int i = 0; i < NUM_DEMOGRAPHICS; ++i) {
    economy.furniture_appeal().data()[i] = r.furniture_appeal[i];
    economy.menu_factor().data()[i] = r.menu_factor[i];
    economy.competitive_strength().data()[i] = r.competitive_strength[i];
    economy.customer_counts().data()[i] = r.customer_counts[i];
  }
  restaurant.star_rating(r.stars);
  restaurant.set_sabotage_contamination(r.sabotage_contamination);
  for (int i = 0; i < NUM_REPUTATION_EVENTS; ++i) {
    restaurant.event_reputation_penalties()[i] =
        r.event_reputation_penalties[i];
    restaurant.event_reputation_recovery()[i] = r.event_reputation_recovery[i];
  }
  // The pool is only calculated when a restaurant opens and once a week, so
  // the saved one stands.
  if (std::ranges::all_of(saved_pool.data(), [](int v) { return v == 0; })) {
    restaurant.property().calculate_demographics(&restaurant);
  }
  else {
    restaurant.property().potential_customers() = saved_pool;
  }
}

void load_restaurant_staff(const LegacySave& save, const LegacyRestaurant& r,
                           Restaurant& restaurant, GameState& state,
                           City& city) {
  for (const LegacyStaff& st : save.staff) {
    if (st.owner == r.owner && st.city == r.city &&
        st.restaurant_tile == r.tile &&
        st.role != LegacyStaffRole::Unassigned && st.character_id >= 0) {
      restore_staff(st, restaurant, state, city);
    }
  }
}

// How many weeks of liquidity the save has for this year. The last one holds
// every week after it too.
int liquidity_weeks(const LegacySave& save) {
  const int next = save.liquidity_week();
  if (next < PlayerFinancials::liquidity_weeks_max - 1) {
    return next;
  }
  const GameDate today = to_game_date(save.date());
  int weeks_ended = 0;
  for (GameDate date = today.start_of_year(); date < today;
       date = date.add_days(1)) {
    if (date.is_end_of_week()) {
      ++weeks_ended;
    }
  }
  return weeks_ended >= next ? PlayerFinancials::liquidity_weeks_max : next;
}

// The save lists the categories in receipt_categories and
// expenditure_categories order.
MonthlyFigures::Figures month_figures(const LegacyMonthFinance& m) {
  MonthlyFigures::Figures figures{};
  for (std::size_t c = 0; c < receipt_categories.size(); ++c) {
    figures.at(static_cast<std::size_t>(receipt_categories[c])) =
        -Money::from_dollars(m.receipts[c]);
  }
  for (std::size_t c = 0; c < expenditure_categories.size(); ++c) {
    figures.at(static_cast<std::size_t>(expenditure_categories[c])) =
        Money::from_dollars(m.expenditure[c]);
  }
  return figures;
}

// The save numbers the reactions and behaviors the way we do.
void apply_manager_settings(const LegacyRestaurant& r, Restaurant& restaurant) {
  auto reaction = [](uint8_t raw) {
    return (raw <= static_cast<uint8_t>(ManagerReaction::ActYourself))
               ? static_cast<ManagerReaction>(raw)
               : ManagerReaction::DoNothing;
  };

  auto& settings = restaurant.manager_settings();
  settings.shopping_if_needed = r.manager_shopping_if_needed;
  settings.change_prices = r.manager_change_prices;
  settings.overdraw_account = r.manager_overdraw_account;
  settings.turnover_decrease = reaction(r.manager_turnover_decrease);
  settings.turnover_increase = reaction(r.manager_turnover_increase);
  settings.supply_shortage = reaction(r.manager_supply_shortage);
  settings.staff_shortage = reaction(r.manager_staff_shortage);
  if (r.manager_behavior <= static_cast<uint8_t>(ManagerBehavior::Warmly)) {
    settings.behavior_towards_staff =
        static_cast<ManagerBehavior>(r.manager_behavior);
  }

  for (std::size_t c = 0; c < r.preferred_suppliers.size(); ++c) {
    if (r.preferred_suppliers[c] != 0) {
      restaurant.preferred_suppliers()[static_cast<IngredientCategory>(c)] =
          r.preferred_suppliers[c];
    }
  }
}

// A restaurant's tile is its property's index.
RestaurantNumberMap load_restaurants(const LegacySave& save, GameState& state,
                                     const RecipeUidMap& recipe_ids) {
  RestaurantNumberMap numbers;
  const GameDate current_date = to_game_date(save.date());
  const int days_into_week = current_date.week_day_index();
  for (const LegacyRestaurant& r : save.restaurants) {
    Player* owner = state.player(core::PlayerId{r.owner});
    City* city = ensure_city(state, r.city);
    if (!owner || !city) {
      continue;
    }
    Property* property = city->property_by_index(r.tile);
    if (!property || property->has_restaurant()) {
      continue;
    }

    // Creating the restaurant recomputes the premise's customer pool.
    const CustomerCounts saved_pool = property->potential_customers();
    Restaurant* restaurant =
        state.real_estate().create_restaurant(*owner, *property);
    numbers[{r.city, r.owner, r.number}] = restaurant->id();
    save::RestaurantLoader::set_wants_open(*restaurant, r.is_open);
    if (r.is_open) {
      restaurant->set_ever_opened();
    }

    apply_restaurant_economy(r, *restaurant, saved_pool);
    apply_restaurant_timers(r, *restaurant);
    apply_restaurant_layout(r, *restaurant, *property);
    apply_restaurant_menu(r, *restaurant, recipe_ids[r.owner]);
    if (r.human) {
      apply_restaurant_history(r, *restaurant, recipe_ids[r.owner],
                               days_into_week);
      // A restaurant's month is only cleared on the 1st while its city is
      // loaded, so elsewhere the figures are from an older month.
      if (r.city == save.current_city()) {
        MonthlyFigures figures;
        figures.set(MonthlyFigures::month_number(current_date),
                    month_figures(r.month), month_figures(r.previous_month));
        owner->financials().ledger().set_restaurant_month(restaurant->id(),
                                                          figures);
      }

      core::food::IngredientDemand demand{};
      for (std::size_t i = 0; i < r.ingredient_stock.size(); ++i) {
        const auto& ing = r.ingredient_stock[i];
        int id = static_cast<int>(i);
        demand[id] = ing.demand_kg * 1000;
        if (ing.stock_grams > 0) {
          restaurant->inventory().add_ingredient(
              static_cast<core::food::IngredientType>(id), ing.stock_grams,
              ing.quality, Money{ing.price});
        }
      }
      restaurant->daily_ingredient_demand_cache(demand);

      restaurant->jukebox_music(r.music_track);
      restaurant->tv_channel(r.tv_channel);

      apply_manager_settings(r, *restaurant);
    }
    load_restaurant_staff(save, r, *restaurant, state, *city);

    if (r.human) {
      // The saved average wins over the one calculated while adding the stock.
      restaurant->inventory().set_average_stock_quality(
          r.average_stock_quality);

      // Calculated now the chefs are in, since the status panel only reads it.
      restaurant->calculate_pizza_quality_rating(owner->recipes());
      apply_menu_quality(r, *restaurant, recipe_ids[r.owner]);
    }
  }
  return numbers;
}

// The original starts the day again for the current player's restaurants when
// a save is loaded: stock spoils once more and the manager makes the calls the
// save doesn't keep.
void rederive_day_start(GameState& state) {
  auto* player = state.active_player();
  auto* city = state.active_city();
  if (!player || !city) {
    return;
  }
  if (!state.turn().begin_restaurant_day(city->id(), player->id())) {
    return;
  }
  for (Restaurant* restaurant :
       state.restaurants_in_city(player->id(), city->id())) {
    restaurant->start_of_day(state);
  }
}

// The save's campaign slots are in AdvertisingChannel order.
void load_campaigns(const LegacySave& save, GameState& state) {
  for (const LegacyCampaign& lc : save.campaigns) {
    Player* owner = state.player(core::PlayerId{lc.player});
    if (!owner) {
      continue;
    }
    auto channel = static_cast<AdvertisingChannel>(lc.slot);
    AdvertisingCampaign c;
    c.channel = channel;
    c.city_id = core::CityId{lc.city};
    c.days_remaining = lc.days_left;
    c.rate.effectiveness = lc.effectiveness;
    c.rate.cost = Money::from_dollars(lc.price);
    switch (channel) {
    case AdvertisingChannel::FLYERS:
      // In hundreds of flyers.
      c.flyer_count = lc.variant * 100;
      break;
    case AdvertisingChannel::POSTERS:
      c.poster_id = lc.variant;
      break;
    case AdvertisingChannel::TV_ADS:
      c.tv_ad_id = lc.variant;
      break;
    case AdvertisingChannel::NEWSPAPER_ADS:
      c.newspaper_ad_format = static_cast<NewspaperAdFormat>(lc.variant);
      c.newspaper_lines =
          NewspaperAdGame::slogan(lc.newspaper_fragments, owner->name());
      break;
    }
    owner->add_campaign(c);
  }

  // For every player, since effectiveness goes on wearing off after a campaign.
  for (int c = 0; c < NUM_CITIES; ++c) {
    for (Player* player : state.players()) {
      if (!player) {
        continue;
      }
      std::array<uint8_t, AD_SLOT_COUNT> effectiveness{};
      if (save.cities[c]) {
        effectiveness = save.cities[c]->ad_effectiveness[player->id().value];
      }
      player->ad_effectiveness(core::CityId{c}, effectiveness);
    }
  }
}

// Ids past max_milestone_id have no MilestoneId and are left out.
std::vector<core::events::CareerLog::CvEntry>
to_cv_entries(const std::vector<LegacyMilestone>& milestones) {
  using core::events::max_milestone_id;
  using core::events::MilestoneId;
  std::vector<core::events::CareerLog::CvEntry> entries;
  for (const LegacyMilestone& m : milestones) {
    if (m.id < 1 || m.id > max_milestone_id || m.month < 1 || m.month > 12 ||
        m.day < 1 || m.day > 31) {
      continue;
    }
    entries.push_back({GameDate{m.year, m.month, m.day},
                       static_cast<MilestoneId>(m.id), true});
  }
  return entries;
}

// Milestones already reached show on the CV and don't come up again.
void load_milestones(const LegacySave& save, GameState& state) {
  for (int slot = 0; slot < NUMBER_OF_PLAYERS; ++slot) {
    core::PlayerId pid{slot};
    state.career_log().clear_player_messages(pid);
    state.career_log().restore_scheduled(pid,
                                         to_cv_entries(save.milestones(slot)));
  }
}

void load_mission_target(const LegacySave& save, GameState& state) {
  std::vector<core::events::CareerLog::CvEntry> entries =
      to_cv_entries(save.mission_target());
  if (entries.empty()) {
    Logger::warn("Legacy save is a mission game but has no target career");
    return;
  }
  state.mission_target(
      {.milestones = std::move(entries), .source_name = "imported"});
}

// Our city factory rolls a premise's size, realtor, price and customer pool at
// random, so the saved ones replace them.
void load_premises(const LegacySave& save, GameState& state) {
  for (const LegacyPremise& p : save.premises) {
    City* city = ensure_city(state, p.city);
    if (!city) {
      continue;
    }
    Property* property = city->property_by_index(p.tile);
    if (!property) {
      continue;
    }
    property->size(Size{p.width, p.height});
    property->kitchen_size(Size{p.kitchen_width, p.kitchen_height});
    property->entrance_offset(p.entrance_offset);
    property->kitchen_entry_offset(p.kitchen_entry_offset);
    property->realtor_id(core::ActorId{p.realtor});
    property->purchase_price(
        Money::from_dollars(static_cast<int64_t>(p.price)));
    for (int d = 0; d < NUM_DEMOGRAPHICS; ++d) {
      property->potential_customers().data()[d] = p.potential_customers[d];
    }
    if (p.owner_or_tenant == PREMISE_OWNER_UNOWNED) {
      property->status(premise_status_from_original(p.status));
      continue;
    }
    Player* holder = state.player(core::PlayerId{p.owner_or_tenant});
    if (!holder) {
      continue;
    }
    if (p.bought) {
      property->buy(holder->id());
    }
    else {
      property->rent(holder->id());
    }
    holder->mark_city_visited(city->id());

    // Slot order matches item::weapon_list.
    if (auto* weapons = property->weapons()) {
      for (std::size_t w = 0; w < core::item::weapon_list.size(); ++w) {
        (*weapons)[core::item::weapon_list[w]] = p.weapons[w];
      }
    }
  }
}

void load_customer_tastes(const LegacySave& save, GameState& state) {
  auto tastes = save.customer_tastes();
  auto& profiles = state.customer_taste_profiles();
  for (int d = 0; d < NUM_DEMOGRAPHICS; ++d) {
    core::food::TasteProfile& p = profiles[static_cast<ConsumerType>(d)];
    p.fat = tastes[d].fat;
    p.sweet = tastes[d].sweet;
    p.salty = tastes[d].salty;
    p.hot = tastes[d].hot;
    p.spicy = tastes[d].spicy;
  }
  state.recalculate_all_pizza_demographics();
}

constexpr uint8_t packed_value_mask = 0x7F;
constexpr uint8_t packed_flag_bit = 0x80;

// A trend goes on along the same curve it was on when the game was saved.
void load_ingredient_trends(const LegacySave& save, GameState& state) {
  for_each_city(save, state, [&](const LegacyCity& lc, City& city) {
    const LegacyIngredientTrends& t = lc.ingredient_trends;
    IngredientTrendSystem& trends = city.ingredient_trend_system();
    trends.clear();
    for (int i = 0; i < max_ingredient_count; ++i) {
      auto duration =
          static_cast<TrendDuration>(t.marker[i] & packed_value_mask);
      if (duration == TrendDuration::None) {
        continue;
      }
      auto type = static_cast<core::food::IngredientType>(i);
      trends.apply_effect(type, {.initial_value = t.current[i],
                                 .control = t.target[i],
                                 .duration = duration});
      if ((t.marker[i] & packed_flag_bit) == 0) {
        trends.reset_approaching(type);
      }
    }
  });
}

// The save has weapon prices for every city, visited or not.
void load_weapon_prices(const LegacySave& save, GameState& state) {
  WeaponMarket& market = state.weapon_market();
  for (int city = 0; city < NUM_CITIES; ++city) {
    for (int column = 0; column < WEAPON_PRICE_COLUMNS; ++column) {
      uint8_t packed = save.weapon_prices[(static_cast<std::size_t>(city) *
                                           WEAPON_PRICE_COLUMNS) +
                                          static_cast<std::size_t>(column)];
      market.set_slot(core::CityId{city}, column, packed & packed_value_mask,
                      (packed & packed_flag_bit) != 0);
    }
  }
}

void load_economy_trend(const LegacySave& save, GameState& state) {
  for_each_city(save, state, [](const LegacyCity& lc, City& city) {
    const LegacyEconomyTrend& et = lc.economy_trend;
    EconomyTrend& trend = city.economy_trend();
    trend.current(et.current);
    trend.target(et.goal);
    trend.counter(et.days_remaining);
    int count = std::clamp(et.history_count, 0, max_history);
    trend.history_count(count);
    std::array<int, max_history> history{};
    for (int i = 0; i < count; ++i) {
      history[i] = et.history[i];
    }
    trend.history(history);
  });
}

void load_interest_rates(const LegacySave& save, GameState& state) {
  for_each_city(save, state, [](const LegacyCity& lc, City& city) {
    city.interest_rate(lc.interest_rate);
  });
}

// Only the current city's chart, since a city's chart is ranked again each day
// it's played.
void load_pizza_charts(const LegacySave& save, GameState& state,
                       const RecipeUidMap& recipe_ids) {
  const auto& lc = save.cities[save.current_city()];
  City* city = ensure_city(state, save.current_city());
  if (!lc || !city) {
    return;
  }
  std::vector<PizzaChartEntry> entries;
  // The save's chart has no scores, so each is calculated again from its
  // owner's pizzas. An AI selling one pizza from two slots gets the better one
  // first.
  std::array<std::array<bool, ai_menu_slot_count>, NUMBER_OF_PLAYERS>
      slot_taken{};
  for (const LegacyChartEntry& e : lc->pizza_chart) {
    const Player* owner = state.player(core::PlayerId{e.owner});
    if (!owner) {
      continue;
    }
    const bool human = e.owner < save.human_players;
    PizzaChartEntry entry;
    entry.previous_position = e.previous_position;
    entry.player_id = core::PlayerId{e.owner};
    // The next ranking compares against this chart by recipe id.
    if (human) {
      auto it = recipe_ids[e.owner].find(e.recipe_ref);
      entry.pizza_ref = it != recipe_ids[e.owner].end()
                            ? PizzaChartRef::of(it->second)
                            : PizzaChartRef{};
      if (const auto* recipe =
              owner->recipes().find(core::RecipeId{entry.pizza_ref.value})) {
        entry.score = recipe->chart_score();
      }
    }
    else {
      entry.pizza_ref = PizzaChartRef::of(core::AiPizzaId{e.recipe_ref});
      const auto& slots = owner->ai_menu_slots();
      int best = -1;
      for (int i = 0; i < ai_menu_slot_count; ++i) {
        if (PizzaChartRef::of(slots[i].pizza_id) != entry.pizza_ref ||
            slot_taken[e.owner][i]) {
          continue;
        }
        if (best < 0 || slots[i].chart_score() > slots[best].chart_score()) {
          best = i;
        }
      }
      if (best >= 0) {
        slot_taken[e.owner][best] = true;
        entry.score = slots[best].chart_score();
      }
    }
    entries.push_back(entry);
  }
  city->pizza_charts().set_entries(std::move(entries));
}

// The save has no control map, so each city's is built from its restaurants.
void build_control_maps(const LegacySave& save, GameState& state) {
  std::array<bool, NUM_CITIES> seen{};
  for (const LegacyRestaurant& r : save.restaurants) {
    if (r.city < 0 || r.city >= NUM_CITIES || seen[r.city]) {
      continue;
    }
    seen[r.city] = true;
    if (City* city = ensure_city(state, r.city)) {
      city->control_map().build(state, *city);
    }
  }
}

// The competitors' "turnover in $" chart reads this, AI players included.
void load_turnover(const LegacySave& save, GameState& state) {
  for (Player* player : state.players()) {
    if (!player) {
      continue;
    }
    const int p = player->id().value;
    for (int c = 0; c < NUM_CITIES; ++c) {
      int64_t dollars = save.turnover(p, c);
      if (dollars != 0) {
        player->set_turnover_in_city(core::CityId{c},
                                     Money::from_dollars(dollars));
      }
    }
  }
}

void restore_away_state(Player& player, int state) {
  constexpr int jail_base = 100;
  constexpr int out_of_game = 200;
  if (state >= out_of_game) {
    player.eliminate();
  }
  else if (state > jail_base) {
    player.jail(state - jail_base);
  }
  else if (state > 0) {
    player.holiday(state);
  }
}

void load_contracts(const LegacySave& save, GameState& state,
                    const RestaurantNumberMap& restaurants) {
  for (const LegacyContract& c : save.contracts) {
    Player* player = state.player(core::PlayerId{c.player});
    City* city = ensure_city(state, c.city);
    auto restaurant = restaurants.find({c.city, c.player, c.restaurant_number});
    if (!player || !city || restaurant == restaurants.end()) {
      continue;
    }
    auto supplier = std::ranges::find_if(city->suppliers(), [&](const auto& s) {
      return s->id() == c.supplier_id;
    });
    if (supplier == city->suppliers().end()) {
      Logger::warn("Legacy save: contract names unknown supplier {} in city {}",
                   c.supplier_id, c.city);
      continue;
    }

    ActiveContract contract;
    contract.supplier_id = static_cast<uint8_t>(c.supplier_id);
    contract.category = (*supplier)->category();
    contract.city_id = city->id();
    contract.restaurant_id = restaurant->second;
    const int first_id =
        core::food::CategoryRegistry::start_id(contract.category);
    const int count = core::food::CategoryRegistry::count(contract.category);
    for (int i = 0; i < count; ++i) {
      if (c.kg_per_day[i] > 0) {
        contract.items.push_back(
            {.type = static_cast<core::food::IngredientType>(first_id + i),
             .kg_per_day = c.kg_per_day[i]});
      }
    }
    contract.discount_pct = static_cast<uint8_t>(c.discount_pct);
    contract.remaining_term = static_cast<uint8_t>(c.remaining_term);
    contract.original_term = static_cast<uint8_t>(c.original_term);
    contract.daily_sum = Money::from_dollars(c.daily_sum);
    contract.charge = Money::from_dollars(c.charge);
    contract.cancellation_penalty = Money::from_dollars(c.penalty);
    contract.deliver_as_required = c.deliver_as_required;
    player->add_contract(std::move(contract));
  }
}

// A player here has one policy of each kind across all cities, so the current
// city's comes first.
void load_insurance(const LegacySave& save, GameState& state) {
  auto policies = save.insurance_policies;
  std::ranges::stable_partition(policies, [&](const LegacyInsurancePolicy& p) {
    return p.city == save.current_city();
  });
  for (const auto& p : policies) {
    Player* player = state.player(core::PlayerId{p.player});
    City* city = ensure_city(state, p.city);
    if (!player || !city) {
      continue;
    }
    auto& policy = player->insurance_state().policies.at(p.slot);
    auto insurers = city->actors(ActorType::INSURANCE);
    if (policy.is_active() || p.company >= static_cast<int>(insurers.size())) {
      continue;
    }
    policy.actor_id = insurers[p.company]->id();
    policy.company_name = insurers[p.company]->name();
    policy.monthly_premium = Money::from_dollars(p.monthly_premium);
    policy.max_coverage = Money::from_dollars(p.max_coverage);
  }

  for (Player* player : state.players()) {
    if (!player) {
      continue;
    }
    const int claim = save.pending_insurance_claim(player->id().value);
    if (claim > 0 && claim <= static_cast<int>(InsuranceType::LIFE) + 1) {
      player->make_insurance_claim(static_cast<InsuranceType>(claim - 1));
    }
  }
}

void load_suppliers(const LegacySave& save, GameState& state) {
  for (const LegacySupplier& ls : save.suppliers) {
    City* city = ensure_city(state, ls.city);
    if (!city) {
      continue;
    }
    auto found = std::ranges::find_if(
        city->suppliers(), [&](const auto& s) { return s->id() == ls.id; });
    if (found == city->suppliers().end()) {
      continue;
    }
    FoodSupplier& supplier = **found;
    const int first_id =
        core::food::CategoryRegistry::start_id(supplier.category());
    for (int i = 0; i < supplier.number_of_products(); ++i) {
      supplier.price_level(i, static_cast<uint8_t>(ls.price_level[i]));
      supplier.set_stock(static_cast<core::food::IngredientType>(first_id + i),
                         ls.stock_kg[i]);
    }
    for (int p = 0; p < NUMBER_OF_PLAYERS; ++p) {
      auto& rel = supplier.relationship(core::PlayerId{p});
      rel.total_spent = Money::from_dollars(ls.total_spent[p]);
      rel.outstanding_debt = Money::from_dollars(ls.outstanding_debt[p]);
      rel.last_contract_sum = Money::from_dollars(ls.last_contract_sum[p]);
      rel.contract_count = ls.contract_count[p];
      if (ls.contract_count[p] > 0) {
        rel.last_delivery_days = static_cast<uint8_t>(ls.last_delivery_days[p]);
      }
      rel.relationship_score = static_cast<uint8_t>(ls.relationship_score[p]);
      rel.delivery_issues_flag =
          static_cast<uint8_t>(ls.delivery_issues_flag[p]);
      // The save has one frustration for all players.
      rel.frustration = static_cast<uint8_t>(ls.frustration);
    }
  }
}

// The city's contacts in the order refused_calls lists them.
std::array<std::vector<core::ActorId>, CONTACT_CATEGORIES>
contacts_by_category(const City& city) {
  std::array<std::vector<core::ActorId>, CONTACT_CATEGORIES> out;
  const std::array<std::vector<ActorType>, CONTACT_CATEGORIES> categories = {{
      {ActorType::REALTOR},
      {ActorType::BANK},
      {ActorType::INSURANCE},
      {ActorType::MAYOR, ActorType::POLICE},
      {ActorType::MAFIA, ActorType::ARMS_DEALER},
  }};
  for (std::size_t cat = 0; cat < categories.size(); ++cat) {
    for (ActorType type : categories[cat]) {
      for (const Actor* actor : city.actors(type)) {
        out[cat].push_back(actor->id());
      }
    }
    std::ranges::sort(out[cat], {}, [](core::ActorId id) { return id.value; });
  }
  return out;
}

void load_job_markets(const LegacySave& save, GameState& state) {
  using core::character::MarketStatus;
  constexpr int last_status =
      static_cast<int>(MarketStatus::PLAYER_BASE) + NUMBER_OF_PLAYERS - 1;
  for_each_city(save, state, [](const LegacyCity& lc, City& city) {
    const LegacyJobMarket& m = lc.job_market;
    auto& market = city.job_market();
    for (int id = 0; id < market.total_slots(); ++id) {
      const int status = m.status[id];
      const bool unused =
          status > static_cast<int>(MarketStatus::RESERVE_MANAGER) &&
          status < static_cast<int>(MarketStatus::HIRED_BASE);
      if (!unused && status <= last_status) {
        market.set_status(id, static_cast<MarketStatus>(status));
      }
      for (int p = 0; p < NUMBER_OF_PLAYERS; ++p) {
        if (((m.blacklist[id] >> p) & 1) != 0) {
          city.blacklist_staff(static_cast<uint8_t>(id), core::PlayerId{p});
        }
      }
    }
  });
}

// The calls still to come today for the player whose turn it is.
void load_queued_calls(const LegacySave& save, GameState& state) {
  constexpr int mayor = 0;
  constexpr int police = 1;
  constexpr int inspection = 1;
  constexpr int first_inspection = 2;
  constexpr int depot_raid = 8;
  constexpr int award_announcement = 20;

  const core::PlayerId player{save.current_player()};
  City* city = ensure_city(state, save.current_city());
  if (!city) {
    return;
  }
  for (const LegacyQueuedCall& call : save.queued_calls(player.value)) {
    if (call.time_block == 0) {
      continue;
    }
    if (call.handler == mayor &&
        (call.selector == inspection || call.selector == first_inspection)) {
      const Property* property = city->property_by_index(call.tile);
      if (property && property->restaurant_id()) {
        state.turn().queue_mayor_inspection(player, *property->restaurant_id(),
                                            call.selector == first_inspection,
                                            call.time_block);
      }
    }
    else if (call.handler == mayor && call.selector == award_announcement) {
      const auto award = city->mayor_office().current_quarterly_award();
      if (award != MayorAwardType::None) {
        state.turn().queue_mayor_award(
            MayorAwardEvent{.type = award, .winner_player_id = std::nullopt},
            player);
      }
    }
    else if (call.handler == police && call.selector == depot_raid) {
      state.turn().queue_depot_raid_call(player);
    }
  }
}

void load_city_states(const LegacySave& save, GameState& state) {
  for_each_city(save, state, [](const LegacyCity& c, City& city) {
    // The rate is 0 in a city that has never had a heat wave.
    if (c.spoilage_weeks > 0) {
      city.spoilage_rate(c.spoilage_rate);
      city.spoilage_duration_counter(c.spoilage_weeks);
    }

    const auto contacts = contacts_by_category(city);
    for (std::size_t cat = 0; cat < contacts.size(); ++cat) {
      for (std::size_t i = 0;
           i < contacts[cat].size() && i < CONTACTS_PER_CATEGORY; ++i) {
        if (c.refused_calls[cat][i] > 0) {
          city.refuse_calls_from(contacts[cat][i]);
        }
      }
    }

    std::array<AdvertisingRate, NUMBER_OF_POSTERS> posters{};
    std::array<AdvertisingRate, NUMBER_OF_TV_ADS> tv_ads{};
    for (std::size_t i = 0; i < posters.size(); ++i) {
      posters[i] = {.effectiveness = c.poster_effectiveness[i],
                    .cost = Money::from_dollars(c.poster_cost[i])};
      tv_ads[i] = {.effectiveness = c.tv_effectiveness[i],
                   .cost = Money::from_dollars(c.tv_cost[i])};
    }
    city.poster_rates(posters);
    city.tv_ad_rates(tv_ads);
  });
}

MayorAwardType quarterly_award(int code) {
  switch (code) {
  case 0:
    return MayorAwardType::MostBeautifulRestaurant;
  case 2:
    return MayorAwardType::BestInvestorInTown;
  case 4:
    return MayorAwardType::GoldenBowTie;
  case 5:
    return MayorAwardType::TransAtlanticTrade;
  default:
    return MayorAwardType::None;
  }
}

void load_mayor_offices(const LegacySave& save, GameState& state) {
  for_each_city(save, state, [](const LegacyCity& lc, City& city) {
    const LegacyMayorOffice& m = lc.mayor_office;
    auto& office = city.mayor_office();
    office.private_bank_account(static_cast<int>(m.private_account));
    office.public_bank_account(static_cast<int>(m.public_account));
    for (int p = 0; p < NUMBER_OF_PLAYERS; ++p) {
      office.favor(p, m.favor[p]);
      office.investment_activity(p, m.investment_activity[p]);
      office.fee_paid(p, ((m.fee_paid_bits >> p) & 1) != 0);
    }
    office.appointment_day(m.appointment_day);
    // The award counts only while its announcement or winner is pending.
    if (m.announcement_day > 0 || m.winner_day > 0) {
      office.current_quarterly_award(quarterly_award(m.award));
    }
    office.award_announcement_day(m.announcement_day);
    office.award_winner_day(m.winner_day);
  });
}

void load_competition_wins(const LegacySave& save, GameState& state) {
  for (int c = 0; c < NUM_CITIES; ++c) {
    for (int p = 0; p < NUMBER_OF_PLAYERS; ++p) {
      const int wins = save.competition_wins(p, c);
      if (wins == 0) {
        continue;
      }
      if (City* city = ensure_city(state, c)) {
        city->mayor_office().pizza_competition_wins(p, wins);
      }
    }
  }
}

void load_weekly_profits(const LegacySave& save, GameState& state) {
  for (Player* player : state.players()) {
    if (!player) {
      continue;
    }
    const int slot = player->id().value;
    player->financials().set_weekly_city_profits(save.weekly_city_profits(slot),
                                                 save.days_present(slot));
  }
}

void load_books(const LegacySave& save, GameState& state) {
  const GameDate current_date = state.time().current_date();
  for (Player* player : state.players()) {
    if (!player) {
      continue;
    }
    const int slot = player->id().value;
    auto sheet = save.balance_sheet(slot);
    auto& ledger = player->financials().ledger();

    ledger.set_balance(Account::Property, Money::from_dollars(sheet.property));
    ledger.set_balance(Account::Machines, Money::from_dollars(sheet.machines));
    ledger.set_balance(Account::Furniture,
                       Money::from_dollars(sheet.furniture));
    ledger.set_balance(Account::Weapons, Money::from_dollars(sheet.weapons));
    ledger.set_balance(Account::Stock, Money::from_dollars(sheet.supplies));
    ledger.set_balance(Account::Cash, Money::from_dollars(sheet.cash));
    // Liabilities are credits, so they're negative in the ledger.
    ledger.set_balance(Account::Loan, -Money::from_dollars(sheet.loans));
    ledger.set_balance(Account::DeliveryDebts,
                       -Money::from_dollars(sheet.delivery_debts));
    ledger.set_balance(Account::Debts, -Money::from_dollars(sheet.debts));
    ledger.set_balance(Account::ProfitAndLoss,
                       -Money::from_dollars(sheet.profit));

    // Capital is what balances the books, which is the saved capital.
    Money others;
    for (std::size_t a = 0; a < account_count; ++a) {
      if (static_cast<Account>(a) != Account::Capital) {
        others += ledger.balance(static_cast<Account>(a));
      }
    }
    ledger.set_balance(Account::Capital, -others);

    MonthlyFigures month;
    month.set(MonthlyFigures::month_number(current_date),
              month_figures(save.current_month_finance(slot)),
              month_figures(save.previous_month_finance(slot)));
    ledger.set_month(month);
  }
}

// A player's depots in a city share one stock, as our CentralDepot does.
void load_depots(const LegacySave& save, GameState& state) {
  for (int p = 0; p < static_cast<int>(save.depot_stocks.size()); ++p) {
    Player* owner = state.player(core::PlayerId{p});
    if (!owner) {
      continue;
    }
    for (const LegacyDepotStock& block : save.depot_stocks[p]) {
      City* city = ensure_city(state, block.city);
      if (!city) {
        continue;
      }
      auto& depot = city->central_depot(core::PlayerId{p});

      int delta = static_cast<int>(block.capacity_kg()) - depot.capacity();
      if (delta > 0) {
        depot.add_capacity(delta);
      }
      else if (delta < 0) {
        depot.remove_capacity(-delta);
      }

      depot.all_stocks().fill({});
      for (const LegacyDepotIngredient& ing : block.ingredients()) {
        auto type = static_cast<core::food::IngredientType>(ing.id);
        depot.add_ingredient(type, ing.stock_grams, ing.quality,
                             Money{ing.cost_cents});
        depot.get_stock(type).last_price = Money{ing.last_cents};
      }

      // The stock is already gone, so this is only the news of it.
      int stolen = block.stolen_category();
      if (stolen >= 0) {
        depot.stock_stolen(static_cast<IngredientCategory>(stolen));
      }
      owner->mark_city_visited(city->id());
    }
  }
}

void load_mafia_loans(const LegacySave& save, GameState& state) {
  const GameDate save_date = to_game_date(save.date());
  for (const LegacyMafiaLoan& loan : save.mafia_loans) {
    Player* player = state.player(core::PlayerId{loan.player});
    if (!player) {
      continue;
    }
    player->mafia_state().loan =
        MafiaLoan{.amount = Money::from_dollars(loan.repayment),
                  .due_date = save_date.add_days(loan.countdown_days),
                  .clan = loan.clan};
  }
}

void load_recipes(const LegacySave& save, int slot, Player& player,
                  const BobSizeFn& get_size,
                  const core::food::CustomerTasteProfiles& taste,
                  RecipeUidMap& recipe_ids) {
  auto& recipes = player.recipes();
  for (const auto& node : save.recipes[slot]) {
    auto pizza =
        PizzaFactory::create_pizza_from_gam_node(node, get_size, taste);
    if (!pizza) {
      continue;
    }
    int uid = PizzaFactory::gam_node_recipe_uid(node);
    core::RecipeId id{0};
    if (uid < core::food::STANDARD_PIZZA_COUNT) {
      id = recipes.create_standard(static_cast<core::food::StandardPizza>(uid),
                                   std::move(*pizza));
    }
    else {
      std::string recipe_name = pizza->name();
      id = recipes.create_user(std::move(recipe_name), std::move(*pizza));
    }
    if (auto* created = recipes.find_mut(id)) {
      created->daily_sales(PizzaFactory::gam_node_daily_sales(node));
    }
    recipe_ids[slot][uid] = id;
  }
}

// A visited city is an initialized one.
void load_initialized_cities(const LegacySave& save, GameState& state) {
  GameState::CityInitFlags initialized{};
  for (std::size_t c = 0; c < initialized.size(); ++c) {
    initialized[c] = save.city_visited(static_cast<int>(c));
  }
  state.city_initialised_flags(initialized);
}

int days_since_game_start(const LegacySave& save) {
  return std::max(0, to_game_date(save.date()).days_since(game_start_date));
}

// Game time: the save stores a calendar date plus a 10-minute block index.
GameTime saved_game_time(const LegacySave& save) {
  GameTime time;
  time.time_blocks((days_since_game_start(save) * GameTime::BLOCKS_PER_DAY) +
                   save.date().block);
  return time;
}

void load_game_rules(const LegacySave& save, GameState& state) {
  constexpr int MIN_DIFFICULTY = 1;
  constexpr int MAX_DIFFICULTY = 5;
  const bool mission = save.game_mode == 1;
  state.game_mode(mission ? GameMode::MISSION_MODE : GameMode::FREEMODE);
  if (mission) {
    load_mission_target(save, state);
  }
  state.difficulty_level(
      std::clamp(save.difficulty(), MIN_DIFFICULTY, MAX_DIFFICULTY));
}

std::unique_ptr<Player> create_player(const LegacySave& save, int slot,
                                      bool human) {
  auto* char_data = CharacterFactory::create_character(save.character_id(slot));
  core::character::Character character(char_data);
  // Players name their own character, and its stats change as they play.
  LegacyPlayerCharacter pc = save.player_character(slot);
  character.name(pc.first_name, pc.last_name);
  apply_stats(pc.stats, character);

  auto player =
      std::make_unique<Player>(core::PlayerId{slot}, character, human);

  player->name(save.chain_name(slot));
  return player;
}

void apply_player_finances(const LegacySave& save, int slot, Player& player) {
  // The books are set from the save once everything else is loaded.
  player.financials().ledger() = Ledger{};

  const auto daily_profits = save.daily_profit_history(slot);
  player.financials().set_daily_profit_history(
      daily_profits, std::min(days_since_game_start(save),
                              static_cast<int>(daily_profits.size())));
  player.financials().set_liquidity(save.liquidity(slot),
                                    liquidity_weeks(save));
}

void apply_player_status(const LegacySave& save, int slot, Player& player) {
  player.social_status().social_score(save.social_score(slot));
  player.social_status().underworld_score(save.underworld_score(slot));
  player.ai_expansion_cooldown(save.ai_expansion_cooldown(slot));
  player.criminal_record(save.criminal_record(slot));
  player.trade_activity(save.trade_activity(slot));
  player.set_competition_willingness(
      static_cast<uint8_t>(save.competition_willingness(slot)));
  if (save.day_start_block(slot) > 0) {
    player.start_of_day_hour(
        core::time::TimeOfDay::from_block(save.day_start_block(slot)).hour);
  }
  if (save.day_end_block(slot) > 0) {
    player.end_of_day_block(save.day_end_block(slot));
  }
  restore_away_state(player, save.away_state(slot));
}

void mark_visited_cities(const LegacySave& save, Player& player) {
  for (int c = 0; c < NUM_CITIES; ++c) {
    if (save.city_visited(c)) {
      player.mark_city_visited(core::CityId{c});
    }
  }
}

void apply_player_awards(const LegacySave& save, int slot, Player& player) {
  player.add_score(static_cast<int>(save.score(slot)));
  uint32_t award_bits = save.award_bits(slot);
  for (int a = 0; a < static_cast<int>(AwardCategory::Count); ++a) {
    player.award(static_cast<AwardCategory>(a),
                 static_cast<AwardLevel>((award_bits >> (2 * a)) & 3));
  }
}

// The weapons the player has on them, in weapon_list order.
void apply_player_weapons(const LegacySave& save, int slot, Player& player) {
  auto weapons = save.player_weapons(slot);
  auto unit_costs = save.player_weapon_unit_costs(slot);
  for (std::size_t w = 0; w < core::item::weapon_list.size(); ++w) {
    player.inventory()[core::item::weapon_list[w]] = weapons[w];
    player.weapon_unit_cost(core::item::weapon_list[w],
                            Money::from_dollars(unit_costs[w]));
  }
}

void apply_ai_menu(const LegacySave& save, int slot, Player& player) {
  auto legacy_menu = save.ai_menu(slot);
  auto& slots = player.ai_menu_slots();
  for (std::size_t i = 0; i < slots.size() && i < legacy_menu.size(); ++i) {
    slots[i].pizza_id = core::AiPizzaId{legacy_menu[i].recipe_id};
    slots[i].production_counter = legacy_menu[i].production_counter;
    slots[i].max_production = legacy_menu[i].max_production;
    slots[i].history = legacy_menu[i].history;
  }
}

using Players = std::array<std::unique_ptr<Player>, NUMBER_OF_PLAYERS>;

void load_loans(const LegacySave& save, Players& players) {
  for (const LegacyLoan& l : save.loans()) {
    if (!players[l.player]) {
      continue;
    }
    players[l.player]
        ->loans_in_city(core::CityId{l.city})
        .push_back(Loan::from_save(
            core::BankId{l.bank}, Money::from_dollars(l.principal),
            l.interest_rate, l.term_months, l.term_months,
            Money::from_dollars(l.monthly_principal),
            Money::from_dollars(l.monthly_interest)));
  }
}

void load_investments(const LegacySave& save, Players& players) {
  for (const LegacyInvestment& inv : save.investments()) {
    if (!players[inv.player]) {
      continue;
    }
    Money amount = Money::from_dollars(inv.amount);
    Money monthly = Investment::monthly_return_for(amount, inv.rate);
    players[inv.player]->add_investment(Investment::from_save(
        core::BankId{inv.bank}, core::CityId{inv.city}, amount, inv.rate,
        investment_months, inv.months_remaining, monthly));
  }
}

RecipeUidMap load_players(const LegacySave& save, GameState& state,
                          GameContext& context) {
  // Recipe geometry needs the ingredient sizes.
  BobSizeFn get_size = core::food::topping_size_fn(*context.bob);
  const auto& taste = state.customer_taste_profiles();

  Players players;
  RecipeUidMap recipe_ids;
  for (int slot = 0; slot < NUMBER_OF_PLAYERS; ++slot) {
    // The humans are the first players.
    bool human = slot < save.human_players;
    auto player = create_player(save, slot, human);

    apply_player_finances(save, slot, *player);
    apply_player_status(save, slot, *player);

    // The save has one list of visited cities for everyone, and each player's
    // weekly invoice reads it.
    if (human) {
      mark_visited_cities(save, *player);
    }

    apply_player_awards(save, slot, *player);
    apply_player_weapons(save, slot, *player);
    restore_mafia_mission(*player, save, slot);

    if (human) {
      load_recipes(save, slot, *player, get_size, taste, recipe_ids);
    }
    else {
      apply_ai_menu(save, slot, *player);
    }

    player->mark_city_visited(core::CityId{save.current_city()});
    players[slot] = std::move(player);
  }

  load_loans(save, players);
  load_investments(save, players);

  state.players(std::move(players));
  return recipe_ids;
}

void load_world(const LegacySave& save, GameState& state,
                const RecipeUidMap& recipe_ids) {
  // Restaurants calculate their popularity from the campaigns.
  load_campaigns(save, state);
  load_premises(save, state);
  const RestaurantNumberMap restaurant_numbers =
      load_restaurants(save, state, recipe_ids);
  load_contracts(save, state, restaurant_numbers);
  load_weekly_profits(save, state);
  load_depots(save, state);
  load_mafia_loans(save, state);
  load_milestones(save, state);
  load_ingredient_trends(save, state);
  load_economy_trend(save, state);
  load_interest_rates(save, state);
  load_weapon_prices(save, state);
  load_customer_tastes(save, state);
  load_pizza_charts(save, state, recipe_ids);

  build_control_maps(save, state);
  load_turnover(save, state);
  load_competition_wins(save, state);
  load_mayor_offices(save, state);
  load_suppliers(save, state);
  load_city_states(save, state);
  load_job_markets(save, state);
  load_queued_calls(save, state);
  load_insurance(save, state);
  state.competitions().competition_count(save.competition_count());
  state.turn().floor_editing_bonus_shown(save.floor_editing_bonus_shown());

  // After everything that posts to the ledger, and before the day starts.
  load_books(save, state);
}

core::CityId resume_turn(const LegacySave& save, GameState& state) {
  core::CityId city{save.current_city()};
  const core::PlayerId player{save.current_player()};
  state.ensure_city_loaded(city);
  state.active_city(city);
  state.active_player(player);

  rederive_day_start(state);

  // The save doesn't keep the newspaper's article, so pick one.
  core::newspaper::NewspaperEventSystem::seed_flavor_article(
      state.active_city()->newspaper_state());
  return city;
}

} // namespace

void LegacySaveLoader::load(const LegacySave& save, GameState& state,
                            GameContext& context) {
  state.reset();

  load_initialized_cities(save, state);
  const GameTime time = saved_game_time(save);
  state.set_time(time);
  load_game_rules(save, state);

  const RecipeUidMap recipe_ids = load_players(save, state, context);
  load_world(save, state, recipe_ids);

  const core::CityId city = resume_turn(save, state);

  state.ui().replace_top<CityViewState>(city);

  state.finalize_initialization(context);

  Logger::info("Loaded legacy save: {} humans, {} restaurants, city {}, {}",
               save.human_players, save.restaurants.size(), city.value,
               time.to_date_string());
}

} // namespace save::legacy
