/*
 * SPDX-FileCopyrightText: 2026 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/tutorial/steps/Chapters.h"

#include <string>
#include <vector>

#include "core/character/Character.h"
#include "core/restaurant/Restaurant.h"
#include "core/state/GameState.h"
#include "core/state/StaffScreen.h"
#include "core/state/UIState.h"
#include "core/tutorial/TutorialStep.h"
#include "core/tutorial/steps/StepHelpers.h"

namespace core::tutorial::steps {

namespace {

using core::character::JobRole;

const std::vector<std::string> applicant_items = {
    "TURN PAGE", "staffview_catchall", "RECRUIT"};

const StaffShown* staff_screen(const GameState& gs) {
  const auto* staff = gs.ui().top_as<StaffViewState>();
  return staff ? staff->shown.get() : nullptr;
}

bool showing_applicant(const GameState& gs, JobRole job) {
  const auto* shown = staff_screen(gs);
  return shown && shown->job == job &&
         shown->screen == StaffScreen::APPLICANT_CARD;
}

bool has_chef(const GameState& gs) {
  const auto* restaurant = the_restaurant(gs);
  return restaurant && restaurant->count_cooks() > 0;
}

bool has_waiter(const GameState& gs) {
  const auto* restaurant = the_restaurant(gs);
  return restaurant && restaurant->count_waiters() > 0;
}

} // namespace

std::vector<Step> staff_steps() {
  return {
      Step{
          .name = "open_staff",
          .text = "Somebody has to bake the pizza and bring it to the table. "
                  "Click Staff.",
          .screen = on_screen<RestaurantViewState>,
          .target = "Staff",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<StaffViewState>();
              },
      },
      Step{
          .name = "staff_overview",
          .text = "These are the people who work here: nobody yet. A "
                  "restaurant needs at least one chef and one waiter before "
                  "it can open. The chefs come first, so click RECRUIT to "
                  "see who is looking for work.",
          .screen = on_screen<StaffViewState>,
          .target = "RECRUIT",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return showing_applicant(gs, JobRole::CHEF);
              },
      },
      Step{
          .name = "next_applicant",
          .text = "This is the first applicant. The TURN PAGE arrows, or "
                  "the scroll wheel, flip through the others. Have a look at "
                  "the next one.",
          .screen = on_screen<StaffViewState>,
          .target = "TURN PAGE",
          .click_filter = ClickFilter::allow(applicant_items),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                const auto* shown = staff_screen(gs);
                return shown && shown->applicant_index != 0;
              },
      },
      Step{
          .name = "chef_stats",
          .text = "For a chef, COOKING is the stat to look at first, and "
                  "PIZZAS/DAY says how many pizzas they can make in a day. "
                  "Check the others as well: each of them has an impact on "
                  "what kind of employee this is. PAYMENT is the wage they "
                  "get (per week).",
          .screen = on_screen<StaffViewState>,
          .click_filter = ClickFilter::target_only(),
          .panel = PanelPlace::Bottom,
      },
      Step{
          .name = "hire_chef",
          .text = "Flip through the applicants, and click HIRE on the one "
                  "you want as your chef.",
          .screen = on_screen<StaffViewState>,
          .target = "HIRE",
          .click_filter = ClickFilter::allow(applicant_items),
          .completion = Completion::Condition,
          .condition = has_chef,
      },
      Step{
          .name = "waiters",
          .text = "Your chef is on the list. Now click WAITERS.",
          .screen = on_screen<StaffViewState>,
          .target = "WAITERS",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                const auto* shown = staff_screen(gs);
                return shown && shown->job == JobRole::WAITER;
              },
      },
      Step{
          .name = "recruit_waiter",
          .text = "Click RECRUIT again.",
          .screen = on_screen<StaffViewState>,
          .target = "RECRUIT",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return showing_applicant(gs, JobRole::WAITER);
              },
      },
      Step{
          .name = "hire_waiter",
          .text = "For a waiter look at the SERVING stat, and the "
                  "other stats just like with the chef. Pick one "
                  "and click HIRE.",
          .screen = on_screen<StaffViewState>,
          .target = "HIRE",
          .click_filter = ClickFilter::allow(applicant_items),
          .completion = Completion::Condition,
          .condition = has_waiter,
      },
      Step{
          .name = "staff_hints",
          .text = "That is enough staff to open. People might work harder "
                  "if you pay them more, which WAGES is for, and you can "
                  "always hire more of them if the work gets too much.",
          .screen = on_screen<StaffViewState>,
          .click_filter = ClickFilter::target_only(),
      },
      Step{
          .name = "leave_staff",
          .text = "Click BACK to return to the restaurant.",
          .screen = on_screen<StaffViewState>,
          .target = "BACK",
          .click_filter = ClickFilter::target_only(),
          .completion = Completion::Condition,
          .condition =
              [](const GameState& gs) {
                return gs.ui().is_top<RestaurantViewState>();
              },
      },
  };
}

} // namespace core::tutorial::steps
