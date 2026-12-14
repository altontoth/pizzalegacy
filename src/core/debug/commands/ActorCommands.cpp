/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/debug/commands/ActorCommands.h"

#include "core/GameTypes.h"
#include "core/character/Actor.h"
#include "core/character/MafiaPlayerState.h"
#include "core/character/Player.h"
#include "core/character/SocialStatus.h"
#include "core/city/City.h"
#include "core/city/CityNames.h"
#include "core/conversations/BankConversation.h"
#include "core/conversations/BankLine.h"
#include "core/conversations/MafiaConversation.h"
#include "core/conversations/MafiaLine.h"
#include "core/conversations/PoliceConversation.h"
#include "core/debug/command/CommonArgs.h"
#include "core/item/Item.h"
#include "core/restaurant/Restaurant.h"
#include "core/state/GameState.h"
#include "core/state/UIState.h"
#include "core/util/Constants.h"
#include "engine/FormatCompat.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

using namespace debug::command;

namespace debug::commands {

static const char* mission_type_name(MafiaMissionType t) {
  switch (t) {
  case MafiaMissionType::Package:
    return "Package";
  case MafiaMissionType::Attack:
    return "Attack";
  case MafiaMissionType::Weapon:
    return "Weapon";
  case MafiaMissionType::Laundering:
    return "Laundering";
  case MafiaMissionType::Investment:
    return "Investment";
  }
  return "Unknown";
}

static std::string location_info(const MissionLocation& loc, const City* city) {
  std::string name = "(no city)";
  if (city && loc.tile_index >= 0) {
    name = city->building_name(loc.tile_index);
  }
  return compat::format("tile={} ({}) date={} {}:{:02}", loc.tile_index, name,
                        loc.date.to_string(), loc.hour, loc.minute);
}

static CommandDef make_mafia_shakedown() {
  return CommandDef{
      .name = "shakedown",
      .description = "Trigger a mafia protection racket visit",
      .help_text = R"(Usage: mafia shakedown [restaurant_id] [when]

Forces a mafia protection racket visit for the given restaurant.
Defaults to the active restaurant.

when is "now" to put the offer on screen, or "queue" to leave it waiting the
way the end of a turn does, for delivery on the player's next turn.

Examples:
  mafia shakedown              # Shakedown restaurant 0
  mafia shakedown 1            # Shakedown restaurant 1
  mafia shakedown 1 queue      # Leave it for the next turn
)",
      .args =
          {
              active_restaurant_arg(),
              ArgSpec{
                  .name = "when",
                  .type = ArgType::String,
                  .optional = true,
                  .description = "now or queue (default: now)",
                  .allowed_values = std::vector<std::string>{"now", "queue"},
              },
          },
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* city = ctx.state.active_city();
        if (!city) {
          return CommandResult::error("No active city");
        }
        auto mafia_actors = city->actors(ActorType::MAFIA);
        if (mafia_actors.empty()) {
          return CommandResult::error("No mafia actor in this city");
        }
        core::ActorId mafia_id = mafia_actors[0]->id();

        auto rid = ctx.restaurant_id(0);
        Restaurant* restaurant = ctx.state.restaurant(rid);
        if (!restaurant) {
          return CommandResult::error(
              compat::format("Restaurant {} not found", rid.value));
        }
        bool first = !restaurant->protection_contacted();
        restaurant->protection_timer(30);
        restaurant->protection_contacted(true);

        if (ctx.has_arg(1) && ctx.string_arg(1) == "queue") {
          auto* player = ctx.state.active_player();
          ctx.state.turn().restore_deferred_racket_offer(
              {.player_id = player->id(),
               .restaurant_id = rid,
               .first_contact = first});
          return CommandResult::success().add_message(compat::format(
              "Queued a mafia shakedown for restaurant {}", rid.value));
        }

        ctx.state.ui().push<MafiaState>(
            MafiaState{.id = mafia_id,
                       .mode = MafiaMode::ProtectionRacketOffer,
                       .restaurant_id = rid,
                       .first_contact = first});
        return CommandResult::success().add_message(compat::format(
            "Triggered mafia shakedown for restaurant {}", rid.value));
      },
  };
}

static CommandDef make_mafia_loan_due() {
  return CommandDef{
      .name = "loan-due",
      .description = "Trigger mafia loan repayment event",
      .help_text = R"(Usage: actor mafia loan-due

Forces the mafia to come collect on a loan.
The player must have an active mafia loan.

Example:
  actor mafia loan-due
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player || !player->mafia_state().loan.has_value()) {
          return CommandResult::error("Player has no active mafia loan");
        }
        auto* city = ctx.state.active_city();
        if (!city) {
          return CommandResult::error("No active city");
        }
        if (city->actors(ActorType::MAFIA).empty()) {
          return CommandResult::error("No mafia actor in this city");
        }

        ctx.state.push_mafia_call(player->mafia_state().loan->clan,
                                  MafiaMode::LoanRepaymentDue);
        return CommandResult::success().add_message(
            "Triggered mafia loan repayment");
      },
  };
}

static CommandDef make_mafia_mission_overdue() {
  return CommandDef{
      .name = "mission-overdue",
      .description = "Trigger mafia mission overdue event",
      .help_text = R"(Usage: actor mafia mission-overdue

Forces the mafia to punish the player for a failed mission.
The player must have an active mafia mission.

Example:
  actor mafia mission-overdue
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player || !player->mafia_state().active_mission.has_value()) {
          return CommandResult::error("Player has no active mafia mission");
        }
        auto* city = ctx.state.active_city();
        if (!city) {
          return CommandResult::error("No active city");
        }
        if (city->actors(ActorType::MAFIA).empty()) {
          return CommandResult::error("No mafia actor in this city");
        }

        ctx.state.push_mafia_call(player->mafia_state().active_mission->clan,
                                  MafiaMode::MissionOverdue);
        return CommandResult::success().add_message(
            "Triggered mafia mission overdue");
      },
  };
}

static CommandDef make_mafia_status() {
  return CommandDef{
      .name = "status",
      .description = "Show mafia-related player state",
      .help_text = R"(Usage: actor mafia status

Shows underworld score, active missions, loans, and restaurant
protection timers.

Example:
  actor mafia status
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player) {
          return CommandResult::error("No active player");
        }
        auto result = CommandResult::success();
        auto& ss = player->social_status();
        int rank =
            social_rank(ss.underworld_score(), ctx.state.difficulty_level());
        result.add_message(compat::format("Underworld: score={} rank={}",
                                          ss.underworld_score(), rank));
        result.add_message(
            compat::format("Social: score={}", ss.social_score()));

        auto& ms = player->mafia_state();
        if (ms.loan) {
          result.add_message(compat::format("Loan: {} due {}", ms.loan->amount,
                                            ms.loan->due_date.to_string()));
        }
        else {
          result.add_message("Loan: none");
        }

        if (ms.active_mission) {
          auto& m = *ms.active_mission;
          auto* city = ctx.state.active_city();
          result.add_message(compat::format(
              "Mission: type={} active={} risk={}% reward={} busted={}",
              mission_type_name(m.mission_type), m.active, m.risk_pct, m.reward,
              m.busted));
          const auto& judged = m.*m.judged_location();
          result.add_message(compat::format(
              "  judged by {} {}:{:02} completed={} pickup_done={}",
              judged.date.to_string(), judged.hour, judged.minute, m.completed,
              m.pickup_done));
          result.add_message(
              compat::format("  pickup: {}", location_info(m.pickup, city)));
          result.add_message(
              compat::format("  dropoff: {}", location_info(m.dropoff, city)));
        }
        else {
          result.add_message("Mission: none");
        }

        auto restaurants = ctx.state.restaurants_in_all_cities(player->id());
        for (auto* r : restaurants) {
          auto t = r->protection_timer();
          std::string timer_str =
              t.has_value() ? compat::format("{}", *t) : "expired";
          result.add_message(compat::format(
              "Restaurant {}: protection_timer={} (1=eligible) contacted={}",
              r->id().value, timer_str, r->protection_contacted()));
        }

        return result;
      },
  };
}

static CommandDef make_mafia_set_bust() {
  return CommandDef{
      .name = "set-bust",
      .description = "Toggle the busted flag on the active mission",
      .help_text = R"(Usage: actor mafia set-bust <true|false>

Sets the busted flag on the active mafia mission for testing.

Examples:
  actor mafia set-bust true   # Will trigger police on pickup/dropoff
  actor mafia set-bust false  # Normal mission flow
)",
      .args =
          {
              ArgSpec{
                  .name = "busted",
                  .type = ArgType::Bool,
                  .optional = false,
                  .default_provider = DefaultProvider::None,
                  .description = "true or false",
              },
          },
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player || !player->mafia_state().active_mission.has_value()) {
          return CommandResult::error("Player has no active mafia mission");
        }
        bool val = ctx.bool_arg(0);
        player->mafia_state().active_mission->busted = val;
        return CommandResult::success().add_message(
            compat::format("Set busted={}", val));
      },
  };
}

static CommandDef make_mafia_set_pickup() {
  return CommandDef{
      .name = "set-pickup",
      .description = "Override pickup tile and time",
      .help_text = R"(Usage: actor mafia set-pickup <tile_index> [hour] [minute]

Sets the pickup location to the given tile index and optionally
overrides the time window to today at the specified hour:minute.
If hour/minute are omitted, uses the current game time.

Examples:
  actor mafia set-pickup 1         # Tile 1, current time
  actor mafia set-pickup 3 14 30   # Tile 3 at 14:30 today
)",
      .args =
          {
              ArgSpec{
                  .name = "tile_index",
                  .type = ArgType::Int,
                  .optional = false,
                  .default_provider = DefaultProvider::None,
                  .description = "Tile index",
              },
              ArgSpec{
                  .name = "hour",
                  .type = ArgType::Int,
                  .optional = true,
                  .default_provider = DefaultProvider::None,
                  .description = "Hour (0-23), default: current hour",
              },
              ArgSpec{
                  .name = "minute",
                  .type = ArgType::Int,
                  .optional = true,
                  .default_provider = DefaultProvider::None,
                  .description = "Minute (0-59), default: current minute",
              },
          },
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player || !player->mafia_state().active_mission.has_value()) {
          return CommandResult::error("Player has no active mafia mission");
        }
        auto& pickup = player->mafia_state().active_mission->pickup;
        pickup.tile_index = static_cast<int>(ctx.int_arg(0));
        pickup.date = ctx.state.time().current_date();
        if (ctx.has_arg(1)) {
          pickup.hour = static_cast<int>(ctx.int_arg(1));
        }
        else {
          pickup.hour = ctx.state.time().current_hour();
        }
        if (ctx.has_arg(2)) {
          pickup.minute = static_cast<int>(ctx.int_arg(2));
        }
        else {
          pickup.minute = ctx.state.time().current_minute();
        }
        auto* city = ctx.state.active_city();
        return CommandResult::success().add_message(
            compat::format("Pickup: {}", location_info(pickup, city)));
      },
  };
}

static CommandDef make_mafia_set_dropoff() {
  return CommandDef{
      .name = "set-dropoff",
      .description = "Override dropoff tile and time",
      .help_text =
          R"(Usage: actor mafia set-dropoff <tile_index> [hour] [minute]

Sets the dropoff location to the given tile index and optionally
overrides the time window to today at the specified hour:minute.
If hour/minute are omitted, uses the current game time.

Examples:
  actor mafia set-dropoff 5         # Tile 5, current time
  actor mafia set-dropoff 7 16 0    # Tile 7 at 16:00 today
)",
      .args =
          {
              ArgSpec{
                  .name = "tile_index",
                  .type = ArgType::Int,
                  .optional = false,
                  .default_provider = DefaultProvider::None,
                  .description = "Tile index",
              },
              ArgSpec{
                  .name = "hour",
                  .type = ArgType::Int,
                  .optional = true,
                  .default_provider = DefaultProvider::None,
                  .description = "Hour (0-23), default: current hour",
              },
              ArgSpec{
                  .name = "minute",
                  .type = ArgType::Int,
                  .optional = true,
                  .default_provider = DefaultProvider::None,
                  .description = "Minute (0-59), default: current minute",
              },
          },
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player || !player->mafia_state().active_mission.has_value()) {
          return CommandResult::error("Player has no active mafia mission");
        }
        auto& dropoff = player->mafia_state().active_mission->dropoff;
        dropoff.tile_index = static_cast<int>(ctx.int_arg(0));
        dropoff.date = ctx.state.time().current_date();
        if (ctx.has_arg(1)) {
          dropoff.hour = static_cast<int>(ctx.int_arg(1));
        }
        else {
          dropoff.hour = ctx.state.time().current_hour();
        }
        if (ctx.has_arg(2)) {
          dropoff.minute = static_cast<int>(ctx.int_arg(2));
        }
        else {
          dropoff.minute = ctx.state.time().current_minute();
        }
        auto* city = ctx.state.active_city();
        return CommandResult::success().add_message(
            compat::format("Dropoff: {}", location_info(dropoff, city)));
      },
  };
}

static CommandDef make_mafia_set_deadline() {
  return CommandDef{
      .name = "set-deadline",
      .description = "Set the date and time the mission is judged by",
      .help_text =
          R"(Usage: actor mafia set-deadline <days> [hour] [minute]

Sets the time the active mission is judged by to N days from the current game
date: the pickup of a package not yet collected, the dropoff of a collected
package or a weapon job, the deadline of anything else. If hour/minute are
omitted, the time already there stays.

Examples:
  actor mafia set-deadline 1        # Due tomorrow
  actor mafia set-deadline 0 12 0   # Due today at 12:00
)",
      .args =
          {
              ArgSpec{
                  .name = "days",
                  .type = ArgType::Int,
                  .optional = false,
                  .default_provider = DefaultProvider::None,
                  .description = "Days from now",
              },
              ArgSpec{
                  .name = "hour",
                  .type = ArgType::Int,
                  .optional = true,
                  .default_provider = DefaultProvider::None,
                  .description = "Hour (0-23), default: unchanged",
                  .min_value = 0,
                  .max_value = 23,
              },
              ArgSpec{
                  .name = "minute",
                  .type = ArgType::Int,
                  .optional = true,
                  .default_provider = DefaultProvider::None,
                  .description = "Minute (0-59), default: unchanged",
                  .min_value = 0,
                  .max_value = 59,
              },
          },
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player || !player->mafia_state().active_mission.has_value()) {
          return CommandResult::error("Player has no active mafia mission");
        }
        int days = static_cast<int>(ctx.int_arg(0));
        auto& m = *player->mafia_state().active_mission;
        auto& judged = m.*m.judged_location();
        judged.date = ctx.state.time().current_date().add_days(days);
        if (ctx.has_arg(1)) {
          judged.hour = static_cast<int>(ctx.int_arg(1));
        }
        if (ctx.has_arg(2)) {
          judged.minute = static_cast<int>(ctx.int_arg(2));
        }
        return CommandResult::success().add_message(compat::format(
            "Deadline set to {} {}:{:02}", judged.date.to_string(), judged.hour,
            judged.minute));
      },
  };
}

static CommandDef make_mafia_dropoff() {
  return CommandDef{
      .name = "dropoff",
      .description = "Hand over at the active mission's dropoff",
      .help_text = R"(Usage: mafia dropoff

Completes a package or weapon mission wherever and whenever, skipping the
police bust, and puts the mafia's call on screen. A weapon mission fails unless
the player carries enough of the weapon.

Example:
  mafia dropoff
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player || !player->mafia_state().active_mission.has_value()) {
          return CommandResult::error("Player has no active mafia mission");
        }
        const auto& mission = *player->mafia_state().active_mission;
        if (mission.mission_type != MafiaMissionType::Package &&
            mission.mission_type != MafiaMissionType::Weapon) {
          return CommandResult::error("Mission has no dropoff");
        }
        if (mission.completed) {
          return CommandResult::error("Mission is already completed");
        }
        if (!player->complete_mafia_dropoff(ctx.state.time().current_date())) {
          return CommandResult::error("Player carries too few weapons");
        }
        ctx.state.push_mafia_call(mission.clan,
                                  MafiaMode::MissionDeadlineReached);
        return CommandResult::success().add_message("Mission completed");
      },
  };
}

static CommandDef make_mafia_pickup() {
  return CommandDef{
      .name = "pickup",
      .description = "Collect the active package mission's package",
      .help_text = R"(Usage: mafia pickup

Marks the package as collected, wherever and whenever.

Example:
  mafia pickup
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player || !player->mafia_state().active_mission.has_value()) {
          return CommandResult::error("Player has no active mafia mission");
        }
        if (player->mafia_state().active_mission->mission_type !=
            MafiaMissionType::Package) {
          return CommandResult::error("Mission has no pickup");
        }
        player->collect_mafia_package();
        return CommandResult::success().add_message("Package collected");
      },
  };
}

static CommandDef make_mafia_give_mission() {
  struct GivenType {
    const char* name;
    MafiaMissionType type;
  };
  static constexpr std::array<GivenType, 4> given_types{{
      {"package", MafiaMissionType::Package},
      {"weapon", MafiaMissionType::Weapon},
      {"laundering", MafiaMissionType::Laundering},
      {"investment", MafiaMissionType::Investment},
  }};
  std::vector<std::string> names;
  for (const auto& given : given_types) {
    names.emplace_back(given.name);
  }

  return CommandDef{
      .name = "give-mission",
      .description = "Give the player a bare mafia mission of the given type",
      .help_text = R"(Usage: mafia give-mission <type> [risk] [reward]

Replaces the player's mafia mission with an empty one of the given type, with
clan 0 of the active city as its source. A weapon job asks for one flame
thrower. An investment is already decided: it pays the reward, or loses the
stake if the reward is 0.

Example:
  mafia give-mission laundering
  mafia give-mission package 10 5000
)",
      .args =
          {
              ArgSpec{
                  .name = "type",
                  .type = ArgType::String,
                  .optional = false,
                  .description = "Mission type",
                  .allowed_values = std::move(names),
              },
              ArgSpec{
                  .name = "risk",
                  .type = ArgType::Int,
                  .optional = true,
                  .default_provider = DefaultProvider::None,
                  .description = "Risk in percent, default: 0",
                  .min_value = 0,
                  .max_value = 100,
              },
              ArgSpec{
                  .name = "reward",
                  .type = ArgType::Money,
                  .optional = true,
                  .default_provider = DefaultProvider::None,
                  .description = "Reward in dollars, default: 0",
              },
          },
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        auto* city = ctx.state.active_city();
        if (!player || !city) {
          return CommandResult::error("No active player or city");
        }
        const auto type_str = ctx.string_arg(0);
        const auto& given =
            *std::ranges::find_if(given_types, [&](const GivenType& g) {
              return type_str == g.name;
            });
        MafiaMission mission;
        mission.mission_type = given.type;
        mission.active = true;
        mission.city = city->id();
        if (ctx.has_arg(1)) {
          mission.risk_pct = static_cast<int>(ctx.int_arg(1));
        }
        if (ctx.has_arg(2)) {
          mission.reward = ctx.money_arg(2);
        }
        if (given.type == MafiaMissionType::Weapon) {
          mission.item_index = static_cast<int>(MafiaLine::FLAME_THROWERS);
          mission.quantity = 1;
        }
        if (given.type == MafiaMissionType::Investment) {
          mission.completed = true;
        }
        player->mafia_state().active_mission = mission;
        return CommandResult::success().add_message(
            compat::format("Gave a {} mission", given.name));
      },
  };
}

static CommandDef make_mafia_listen() {
  return CommandDef{
      .name = "listen",
      .description = "Hear out the mafia's call and hang up",
      .help_text = R"(Usage: mafia listen

Prints everything the mafia says in the call on screen, then closes it. The
call's effects on the player are applied as the call opens.

Example:
  mafia mission-overdue
  mafia listen
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* call = ctx.state.ui().top_as<MafiaState>();
        auto* city = ctx.state.active_city();
        if (!city || !call || !call->mode.has_value()) {
          return CommandResult::error("No mafia call on screen");
        }

        MafiaConversation conversation{ctx.state, city->actor_by_id(call->id),
                                       *call->mode, call->restaurant_id,
                                       call->first_contact};
        auto result = CommandResult::success();
        while (true) {
          const auto lines = conversation.lines();
          if (lines.empty()) {
            break;
          }
          result.add_message(lines.front().text);
          if (lines.front().is_terminal || !conversation.advance()) {
            break;
          }
        }

        const auto listener = ctx.state.active_player()->id();
        ctx.state.ui().pop();
        if (conversation.on_end_) {
          conversation.on_end_();
        }
        while (auto* fullscreen =
                   ctx.state.ui().top_as<FullscreenStatusState>()) {
          result.add_message(
              compat::format("Fullscreen status {}",
                             static_cast<int>(fullscreen->message_id)));
          auto on_dismiss = std::move(fullscreen->on_dismiss);
          ctx.state.ui().pop();
          if (on_dismiss) {
            on_dismiss();
          }
        }
        if (!ctx.state.player(listener)->is_in_game()) {
          result.add_message("Game over");
        }
        return result;
      },
  };
}

CommandDef make_mafia_commands() {
  return CommandDef{
      .name = "mafia",
      .description = "Mafia interaction commands",
      .help_text = "Trigger mafia events and inspect mafia state",
  }
      .add_subcommand(make_mafia_shakedown())
      .add_subcommand(make_mafia_loan_due())
      .add_subcommand(make_mafia_mission_overdue())
      .add_subcommand(make_mafia_status())
      .add_subcommand(make_mafia_set_bust())
      .add_subcommand(make_mafia_set_pickup())
      .add_subcommand(make_mafia_set_dropoff())
      .add_subcommand(make_mafia_pickup())
      .add_subcommand(make_mafia_dropoff())
      .add_subcommand(make_mafia_set_deadline())
      .add_subcommand(make_mafia_give_mission())
      .add_subcommand(make_mafia_listen());
}

constexpr int lowest_crime_code = static_cast<int>(ArrestReason::Receiving);
constexpr int highest_crime_code =
    static_cast<int>(ArrestReason::WarehouseWeapons);

static CommandDef make_police_arrest() {
  return CommandDef{
      .name = "arrest",
      .description = "Trigger a police arrest with a given crime code",
      .help_text = compat::format(
          R"(Usage: police arrest <crime_code>

Triggers a police arrest for the given crime code ({}-{}):
  {}=Receiving, {}=Burglary, {}=WeaponsDealing, {}=LaunderingMoney,
  {}=ShadyDealings, {}=SuspectedHomicide, {}=PossessingWeapons,
  {}=WarehouseWeapons

Example:
  police arrest {}
)",
          lowest_crime_code, highest_crime_code,
          static_cast<int>(ArrestReason::Receiving),
          static_cast<int>(ArrestReason::Burglary),
          static_cast<int>(ArrestReason::WeaponsDealing),
          static_cast<int>(ArrestReason::LaunderingMoney),
          static_cast<int>(ArrestReason::ShadyDealings),
          static_cast<int>(ArrestReason::SuspectedHomicide),
          static_cast<int>(ArrestReason::PosessingWeapons),
          static_cast<int>(ArrestReason::WarehouseWeapons),
          static_cast<int>(ArrestReason::WeaponsDealing)),
      .args =
          {
              ArgSpec{
                  .name = "crime_code",
                  .type = ArgType::Int,
                  .optional = false,
                  .default_provider = DefaultProvider::None,
                  .description =
                      compat::format("Crime code ({}-{})", lowest_crime_code,
                                     highest_crime_code),
                  .min_value = lowest_crime_code,
                  .max_value = highest_crime_code,
              },
          },
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto reason = static_cast<ArrestReason>(ctx.int_arg(0));
        ctx.state.initiate_arrest(reason);
        return CommandResult::success().add_message(compat::format(
            "Triggered police arrest for crime code {}", ctx.int_arg(0)));
      },
  };
}

static CommandDef make_police_seize() {
  return CommandDef{
      .name = "seize",
      .description = "Seize the weapons a player is carrying",
      .help_text = R"(Usage: police seize

Seizes the weapons the player is carrying and writes their value off,
without the sentence or the conversation an arrest would run.

Example:
  police seize
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player) {
          return CommandResult::error("No active player");
        }
        PoliceConversation::seize_carried_weapons(ctx.state, *player);
        return CommandResult::success().add_message(
            "Seized the active player's carried weapons");
      },
  };
}

static CommandDef make_police_visit() {
  return CommandDef{
      .name = "visit",
      .description = "Trigger a voluntary police station visit",
      .help_text = R"(Usage: police visit

Opens the police conversation as a voluntary visit.

Example:
  police visit
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* city = ctx.state.active_city();
        if (!city) {
          return CommandResult::error("No active city");
        }
        auto police_actors = city->actors(ActorType::POLICE);
        if (police_actors.empty()) {
          return CommandResult::error("No police actor in this city");
        }
        ctx.state.ui().push<PoliceState>(
            PoliceState{.id = police_actors[0]->id(), .reason = std::nullopt});
        return CommandResult::success().add_message(
            "Triggered voluntary police visit");
      },
  };
}

static CommandDef make_police_tip() {
  return CommandDef{
      .name = "tip",
      .description = "Show what the mayor-visit tip would say",
      .help_text = R"(Usage: police tip

Reports the restaurant the mayor tip would name and the countdown it would
quote, or that no visit is near enough to be available.

Example:
  police tip
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player) {
          return CommandResult::error("No active player");
        }
        auto tip = PoliceConversation::mayor_tip(ctx.state, player->id());
        if (!tip) {
          return CommandResult::success().add_message(
              "Mayor tip: nothing available");
        }
        return CommandResult::success().add_message(
            compat::format("Mayor tip: {} in exactly {} days", tip->restaurant,
                           tip->countdown_days));
      },
  };
}

static CommandDef make_police_warehouse() {
  return CommandDef{
      .name = "warehouse",
      .description = "Show what the warehouse inspection tip would say",
      .help_text = R"(Usage: police warehouse

Reports whether the warehouse tip is on offer and what it would say. An
offer that can't name a district is the original's bug: the money is taken
and the officer hangs up.

Example:
  police warehouse
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player) {
          return CommandResult::error("No active player");
        }
        auto result = CommandResult::success();
        auto drawn = ctx.state.district_under_investigation();
        result.add_message(
            compat::format("District under investigation: {}",
                           drawn ? std::to_string(*drawn) : "none drawn"));
        if (!PoliceConversation::warehouse_tip_available(ctx.state,
                                                         player->id())) {
          result.add_message("Warehouse tip: nothing on offer");
          return result;
        }
        auto district = PoliceConversation::investigated_district(ctx.state);
        result.add_message(
            district
                ? compat::format("Warehouse tip: warehouses in {}", *district)
                : "Warehouse tip: on offer, but the officer hangs up");
        return result;
      },
  };
}

static CommandDef make_police_raids() {
  return CommandDef{
      .name = "raids",
      .description = "List depot raids waiting to be told to their owners",
      .help_text = R"(Usage: police raids

Lists depot raids waiting to be told to their owners.

Example:
  police raids
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto result = CommandResult::success();
        bool any = false;
        for (const auto& queued : ctx.state.turn().deferred_calls()) {
          if (queued.kind != TurnOrchestrator::DeferredCall::Kind::DepotRaid) {
            continue;
          }
          any = true;
          result.add_message(
              compat::format("player {} to be told", queued.player_id.value));
        }
        if (!any) {
          return CommandResult::success().add_message("No raids to report");
        }
        return result;
      },
  };
}

static CommandDef make_police_status() {
  return CommandDef{
      .name = "status",
      .description = "Show player's criminal record and jail status",
      .help_text = R"(Usage: police status

Shows criminal record, jail days left, and social score/rank.

Example:
  police status
)",
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* player = ctx.state.active_player();
        if (!player) {
          return CommandResult::error("No active player");
        }
        auto result = CommandResult::success();
        result.add_message(
            compat::format("Criminal record: {}", player->criminal_record()));
        if (player->is_in_jail()) {
          result.add_message(
              compat::format("Jail days left: {}", player->away_days_left()));
        }
        else {
          result.add_message("Jail: free");
        }
        auto& ss = player->social_status();
        int s_rank =
            social_rank(ss.social_score(), ctx.state.difficulty_level());
        int u_rank =
            social_rank(ss.underworld_score(), ctx.state.difficulty_level());
        result.add_message(compat::format("Social: score={} rank={}",
                                          ss.social_score(), s_rank));
        result.add_message(compat::format("Underworld: score={} rank={}",
                                          ss.underworld_score(), u_rank));
        return result;
      },
  };
}

static CommandDef make_bank_loan() {
  return CommandDef{
      .name = "loan",
      .description = "Ask a bank in the active city for a loan",
      .help_text = R"(Usage: bank loan [bank] [accept]

Asks the given bank of the active city for a loan, as the active player
choosing "I need a loan", and prints what the bank says. With accept=true an
offer is accepted.

Examples:
  bank loan
  bank loan 1 true
)",
      .args =
          {
              ArgSpec{
                  .name = "bank",
                  .type = ArgType::Int,
                  .optional = true,
                  .default_provider = DefaultProvider::None,
                  .description = "Bank number in the active city",
                  .min_value = 0,
              },
              ArgSpec{
                  .name = "accept",
                  .type = ArgType::Bool,
                  .optional = true,
                  .default_provider = DefaultProvider::None,
                  .description = "Accept the offer",
              },
          },
      .handler = [](const CommandContext& ctx) -> CommandResult {
        auto* city = ctx.state.active_city();
        if (!city || !ctx.state.active_player()) {
          return CommandResult::error("No active city or player");
        }
        const auto banks = city->actors(ActorType::BANK);
        const auto index =
            static_cast<std::size_t>(ctx.has_arg(0) ? ctx.int_arg(0) : 0);
        if (index >= banks.size()) {
          return CommandResult::error(
              compat::format("The active city has {} bank(s)", banks.size()));
        }
        const Actor* bank = banks[index];
        BankConversation conversation{ctx.state, bank,
                                      city->bank_settings(bank->id())};
        conversation.advance_line_choice(BankLine::I_NEED_LOAN);

        CommandResult result = CommandResult::success();
        const auto lines = conversation.lines();
        for (const auto& line : lines) {
          result.add_message(line.text);
        }
        const bool accept = ctx.has_arg(1) && ctx.bool_arg(1);
        if (accept && !lines.empty() &&
            lines.front().line_id == BankLine::LOAN_ARRANGEMENT) {
          conversation.advance_proposal(true);
          result.add_message("Offer accepted");
        }
        return result;
      },
  };
}

CommandDef make_bank_commands() {
  return CommandDef{
      .name = "bank",
      .description = "Bank interaction commands",
      .help_text = "Talk to a bank of the active city",
  }
      .add_subcommand(make_bank_loan());
}

CommandDef make_police_commands() {
  return CommandDef{
      .name = "police",
      .description = "Police interaction commands",
      .help_text =
          "Trigger police events (arrest, visit, tip, warehouse, raids, "
          "status)",
  }
      .add_subcommand(make_police_arrest())
      .add_subcommand(make_police_seize())
      .add_subcommand(make_police_visit())
      .add_subcommand(make_police_tip())
      .add_subcommand(make_police_warehouse())
      .add_subcommand(make_police_raids())
      .add_subcommand(make_police_status());
}

CommandDef make_armsdealer_commands() {
  return CommandDef{
      .name = "armsdealer",
      .description = "Arms dealer commands",
      .help_text = "Inspect weapon market prices across all cities",
  }
      .add_subcommand(CommandDef{
          .name = "market",
          .description = "Print weapon buy/sell prices for every city",
          .help_text = R"(Usage: armsdealer market

Prints the purchase and sell price of every weapon for all 10 cities.

Example:
  armsdealer market
)",
          .handler = [](const CommandContext& ctx) -> CommandResult {
            auto result = CommandResult::success();
            auto& market = ctx.state.weapon_market();
            for (int i = 0; i < NUMBER_OF_CITIES; ++i) {
              core::CityId city_id{i};
              result.add_message(compat::format("--- {} (city {}) ---",
                                                core::city_name(city_id), i));
              for (core::item::Item item : core::item::weapon_list) {
                // Only print weapons
                if (static_cast<int>(item) <
                    static_cast<int>(core::item::Item::FlameThrower)) {
                  continue;
                }
                result.add_message(compat::format(
                    "  {:16} buy={:w}  sell={:w}", core::item::to_string(item),
                    market.purchase_price(city_id, item),
                    market.sell_price(city_id, item)));
              }
            }
            return result;
          },
      });
}

} // namespace debug::commands
