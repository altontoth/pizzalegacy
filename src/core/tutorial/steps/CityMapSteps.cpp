/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tutorial/steps/Chapters.h"

#include <string>
#include <variant>
#include <vector>

#include "core/character/Player.h"
#include "core/city/CityViewCommon.h"
#include "core/city/Property.h"
#include "core/common/Ids.h"
#include "core/state/GameOptions.h"
#include "core/state/GameRules.h"
#include "core/state/GameState.h"
#include "core/state/UIState.h"
#include "core/tutorial/Tutorial.h"
#include "core/tutorial/TutorialStep.h"
#include "core/tutorial/TutorialSteps.h"
#include "core/tutorial/steps/StepHelpers.h"

namespace core::tutorial::steps {

namespace {

constexpr core::DistrictIndex retiro{2};
constexpr int retiro_steady_ticks = 45;
constexpr MapTile bank_gringo{.x = 118, .y = 91};

const std::vector<std::string> allowed_map_items = {
    "citymap_viewport", "scroll_edge_", "rmb_drag_scroller"};

bool on_a_call(const UIState& top) {
  return std::holds_alternative<ActorTerminalState>(top) ||
         std::holds_alternative<TerminalState>(top);
}

bool clicked(const GameState& gs, MapTile tile) {
  return gs.last_clicked_property_index() == tile.index();
}

bool premise_rented(const GameState& gs) {
  const auto* property = the_premise(gs);
  const auto* player = gs.active_player();
  return property && player && property->is_rented() &&
         property->owner_or_tenant() == player->id();
}

} // namespace

std::vector<Step> city_map_steps() {
  return {
      Step{
          .name = "welcome",
          .text = "Welcome to Pizza Legacy! This tutorial walks you through "
                  "opening your first restaurant, here in Madrid. Your "
                  "character and your rivals have been picked for you. You "
                  "can leave at any time with SKIP TUTORIAL in the top right.",
          .target = std::string{skip_item},
          .click_filter = ClickFilter::target_only(),
      },
      Step{
          .name = "rules",
          .text = "This game judges your pizzas the relaxed way and shows "
                  "you the cook book in the game. Your rules for new games "
                  "are set differently, so a new game will not play quite "
                  "like this one. You can change them under Options.",
          .skip_if =
              [](const GameState& gs) {
                return gs.rules() == gs.options().rules;
              },
      },
      Step{
          .name = "districts_tab",
          .text = "The city is divided into districts. Click the DISTRICTS "
                  "tab to see them.",
          .screen = on_screen<CityViewState>,
          .target = "citytab_DISTRICTS",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                const auto* city = gs.ui().top_as<CityViewState>();
                return city && city->shown.tab == CityViewTabType::DISTRICTS;
              },
      },
      Step{
          .name = "find_retiro",
          .text = "Move the mouse over the map. The blinking box in the "
                  "status panel names the district under it. Find Retiro, "
                  "dark blue on the DISTRICTS tab, and rest the mouse on it.",
          .screen = on_screen<CityViewState>,
          .target = "status_district",
          .click_filter =
              ClickFilter::allow(with(allowed_map_items, {"citytab_"})),
          .panel = PanelPlace::Top,
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.tutorial().hovered_item() == "citymap_viewport" &&
                       gs.active_district_index() == retiro;
              },
          .steady_ticks = retiro_steady_ticks,
          .on_enter = [](GameState& gs) { gs.clear_active_district(); },
      },
      Step{
          .name = "retiro_found",
          .text = "That's Retiro. It is a good place to start.",
          .screen = on_screen<CityViewState>,
          .click_filter = ClickFilter::target_only(),
          .panel = PanelPlace::Top,
      },
      Step{
          .name = "map_tab",
          .text = "Click the MAP tab to see its streets again. The status "
                  "display still shows the district you are hovering.",
          .screen = on_screen<CityViewState>,
          .target = "citytab_MAP",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                const auto* city = gs.ui().top_as<CityViewState>();
                return city && city->shown.tab == CityViewTabType::MAP;
              },
      },
      Step{
          .name = "open_locations",
          .text = "The LOCATIONS list highlights every building of the "
                  "selected type on the map. Click it to open it.",
          .screen = on_screen<CityViewState>,
          .target = "LOCATIONS",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "choose_bank",
          .text = "Choose BANK. The banks will light up on the map.",
          .screen = on_screen<CityViewState>,
          .target = "dd_row_LOCATIONS_1",
          .click_filter = ClickFilter::allow({"LOCATIONS"}),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "zoom_in",
          .text =
              "Now zoom in on the bank in Retiro. Click anywhere on the map to "
              "get a zoom box (the zoom box has to fit on the map so don't "
              "click too close to the edge), move it over the bank and "
              "click again. From that zoom level again click left to get a "
              "zoom box and click over the bank again. You can zoom out by "
              "right clicking.",
          .screen = on_screen<CityViewState>,
          .click_filter = ClickFilter::allow(allowed_map_items),
          .panel = PanelPlace::Top,
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                const auto* city = gs.ui().top_as<CityViewState>();
                return city && city->shown.zoom == ZoomLevel::CLOSE;
              },
      },
      Step{
          .name = "find_bank",
          .text = "When you click a building the panel at the top right will "
                  "give you information about it. Find Bank Gringo by clicking "
                  "the tile that says BANK on it. You can scroll around with "
                  "the right mouse button or by clicking the wooden borders, "
                  "or right-click to zoom out if you get lost.",
          .screen = on_screen<CityViewState>,
          .click_filter = ClickFilter::allow(allowed_map_items),
          .panel = PanelPlace::Top,
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) { return clicked(gs, bank_gringo); },
      },
      Step{
          .name = "find_premise",
          .text = "Right next to the bank is a business premise. Click it to "
                  "show its information in the status panel in the top right.",
          .screen = on_screen<CityViewState>,
          .target = tutorial_premise,
          .click_filter = ClickFilter::allow(allowed_map_items),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) { return clicked(gs, tutorial_premise); },
      },
      Step{
          .name = "realtor_name",
          .text = "The status panel shows the premise: its size, its "
                  "price, the monthly rent and the realtor who handles it, "
                  "Quixote Dream Estate. At this point you can't afford to buy "
                  "it, but you can rent it.",
          .screen = on_screen<CityViewState>,
          .target = "status_panel",
          .click_filter = ClickFilter::target_only(),
          .panel = PanelPlace::Bottom,
      },
      Step{
          .name = "selected_property",
          .text = "When you call a realtor the conversation is always about "
                  "the last property that you clicked in the city map. "
                  "Currently that's the premise we want to rent so we can give "
                  "the realtor a call.",
          .screen = on_screen<CityViewState>,
          .click_filter = ClickFilter::target_only(),
          .panel = PanelPlace::Bottom,
      },
      Step{
          .name = "open_terminal",
          .text = "Time to call the realtor. Click the Terminal button in the "
                  "input panel.",
          .screen = on_screen<CityViewState>,
          .target = "Terminal",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "realtors",
          .text = "In the terminal you can find lots of people to call, split "
                  "across these categories. You can explore this later, for "
                  "now click on Realtors/Estate Agents.",
          .screen = on_screen<TerminalState>,
          .target = "REALTORS",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "call_realtor",
          .text = "Click Quixote Dream Estate to call them.",
          .screen = on_screen<TerminalState>,
          .target = tutorial_realtor,
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "wait_for_answer",
          .text = "The number is being dialed, wait for someone to pick "
                  "up.",
          .screen = on_screen<TerminalState>,
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<ActorTerminalState>();
              },
      },
      Step{
          .name = "greeting",
          .text = "The realtor answers. Click the thumbs up to continue.",
          .screen = on_screen<ActorTerminalState>,
          .target = "Agree",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "ask_to_rent",
          .text = "In these conversations you can pick what you want to say by "
                  "clicking the right line below the person you're talking to. "
                  "You can respond to questions with the thumbs up and down "
                  "icons in the input panel. Tell the realtor that you want to "
                  "rent this shop.",
          .screen = on_screen<ActorTerminalState>,
          .target = "REALTOR.line.I_WANT_TO_RENT_THIS_SHOP",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::TargetClicked,
      },
      Step{
          .name = "agree_rent",
          .text = "The realtor tells you how much it costs. Sometimes "
                  "you can haggle when someone proposes a price so it might be "
                  "worth declining an offer, "
                  "but in this case just click the thumbs up to agree.",
          .screen = on_screen<ActorTerminalState>,
          .target = "Agree",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition = premise_rented,
      },
      Step{
          .name = "hang_up",
          .text = "The restaurant is now yours! Click Back to hang up, and "
                  "again until you are back on the city map.",
          .screen = on_a_call,
          .target = "Back",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<CityViewState>();
              },
      },
      Step{
          .name = "enter_restaurant",
          .text = "The awnings in your player color are up! Click your "
                  "restaurant to go inside. If your shop is not the last "
                  "clicked property you'll have to click it twice to enter.",
          .screen = on_screen<CityViewState>,
          .target = tutorial_premise,
          .click_filter = ClickFilter::allow(allowed_map_items),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<RestaurantViewState>();
              },
      },
  };
}

} // namespace core::tutorial::steps
