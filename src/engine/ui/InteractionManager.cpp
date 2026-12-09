/*
 * SPDX-FileCopyrightText: 2025 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "engine/ui/InteractionManager.h"

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "engine/DisplayConstants.h"
#include "engine/SDL_include.h"

namespace views::ui {

InteractionManager::HitResult InteractionManager::hit_test(ViewPoint p) const {
  HitResult result;
  std::optional<Rank> top;

  for (const auto& item : items_) {
    if (item.layer_type == InteractionLayer::Background ||
        !item.rect.contains(p) || !hit_testable(item)) {
      continue;
    }
    const Rank rank = rank_of(item);
    if (!top || rank.outranks(*top)) {
      top = rank;
      result.normal = item.id;
    }
    if (item.layer_type == InteractionLayer::Exclusive &&
        (!result.blocker || rank.outranks(*result.blocker))) {
      result.blocker = rank;
    }
  }

  std::vector<std::pair<Rank, ItemID>> background;
  for (const auto& item : items_) {
    if (item.layer_type != InteractionLayer::Background ||
        !item.rect.contains(p) || !hit_testable(item)) {
      continue;
    }
    const Rank rank = rank_of(item);
    if (result.blocker && !rank.outranks(*result.blocker)) {
      continue;
    }
    background.emplace_back(rank, item.id);
  }
  std::sort(
      background.begin(), background.end(),
      [](const auto& a, const auto& b) { return a.first.outranks(b.first); });

  result.background.reserve(background.size());
  for (const auto& [rank, id] : background) {
    result.background.push_back(id);
  }
  return result;
}

void InteractionManager::process(const SDL_Event& e) {
  switch (e.type) {
  case SDL_EVENT_MOUSE_BUTTON_DOWN: {
    ScreenPoint sp{static_cast<int>(e.button.x), static_cast<int>(e.button.y)};
    ViewPoint p = screen_to_view_point(sp);
    MouseButton btn = to_button(e);

    const auto hit = hit_test(p);
    const ItemID normal_id = hit.normal;
    const auto& background_ids = hit.background;

    if (normal_id != 0) {
      auto* item = lookup_item(normal_id);
      if (item) {
        if (btn == MouseButton::Left) {
          pressed_left_id_ = item->id;
          item->active_left = true;
        }
        else {
          pressed_right_id_ = item->id;
          item->active_right = true;
        }
        dispatch(*item, InteractionEvent::Type::ButtonDown, btn, p);
      }
    }

    for (ItemID id : background_ids) {
      auto* item = lookup_item(id);
      if (item) {
        if (btn == MouseButton::Left) {
          item->active_left = true;
        }
        else {
          item->active_right = true;
        }
        dispatch(*item, InteractionEvent::Type::ButtonDown, btn, p);
      }
    }

    // Arm a drag if the item registered itself as draggable with this mouse
    // button. The drag starts once the pointer moves past DRAG_THRESHOLD, until
    // then a release is a normal click.
    if (drag_source_ == 0) {
      ItemID drag_id = 0;
      if (normal_id != 0) {
        if (auto* it = lookup_item(normal_id); it && it->drag_button == btn) {
          drag_id = normal_id;
        }
      }
      if (drag_id == 0) {
        for (ItemID id : background_ids) {
          if (auto* it = lookup_item(id); it && it->drag_button == btn) {
            drag_id = id;
            break;
          }
        }
      }
      if (drag_id != 0) {
        drag_source_ = drag_id;
        drag_button_ = btn;
        drag_start_pos_ = p;
        drag_active_ = false;
      }
    }
    break;
  }

  case SDL_EVENT_MOUSE_BUTTON_UP: {
    ScreenPoint sp{static_cast<int>(e.button.x), static_cast<int>(e.button.y)};
    ViewPoint p = screen_to_view_point(sp);
    MouseButton btn = to_button(e);
    const uint8_t clicks = e.button.clicks;

    // If a drag was in progress on this button, finish it and suppress the
    // click flow (a completed drag is not a click).
    if (drag_active_ && btn == drag_button_) {
      finish_drag(p);
      break;
    }
    // A press that never crossed the threshold: disarm it; the click flow below
    // delivers the normal Click.
    if (drag_source_ != 0 && btn == drag_button_) {
      drag_source_ = 0;
    }

    const ItemID normal_pressed_id =
        (btn == MouseButton::Left) ? pressed_left_id_ : pressed_right_id_;

    std::vector<ItemID> background_active_ids;
    for (const auto& item : items_) {
      if (item.layer_type != InteractionLayer::Background) {
        continue;
      }
      const bool is_active =
          (btn == MouseButton::Left) ? item.active_left : item.active_right;
      if (is_active) {
        background_active_ids.push_back(item.id);
      }
    }

    if (normal_pressed_id != 0) {
      auto* item = lookup_item(normal_pressed_id);
      if (item) {
        const bool inside = item->rect.contains(p);

        if (btn == MouseButton::Left) {
          item->active_left = false;
          pressed_left_id_ = 0;
        }
        else {
          item->active_right = false;
          pressed_right_id_ = 0;
        }

        release_button(normal_pressed_id, btn, p, inside, clicks);
      }
      else {
        if (btn == MouseButton::Left) {
          pressed_left_id_ = 0;
        }
        else {
          pressed_right_id_ = 0;
        }
      }
    }

    for (ItemID id : background_active_ids) {
      auto* item = lookup_item(id);
      if (item) {
        const bool inside = item->rect.contains(p);

        if (btn == MouseButton::Left) {
          item->active_left = false;
        }
        else {
          item->active_right = false;
        }

        release_button(id, btn, p, inside, clicks);
      }
    }
    break;
  }

  case SDL_EVENT_MOUSE_WHEEL: {
    const int scroll_delta = e.wheel.integer_y;
    const int scroll_delta_x = e.wheel.integer_x;
    if (scroll_delta == 0 && scroll_delta_x == 0) {
      break;
    }

    ViewPoint p = last_logical_mouse_pos_;
    const auto hit = hit_test(p);
    const ItemID normal_id = hit.normal;
    const auto& background_ids = hit.background;

    if (normal_id != 0) {
      auto* item = lookup_item(normal_id);
      if (item) {
        InteractionEvent ie;
        ie.type = InteractionEvent::Type::Scroll;
        ie.button = MouseButton::Left;
        ie.pos = p;
        ie.local = ViewPoint{p.x - item->rect.x, p.y - item->rect.y};
        ie.scroll_delta = scroll_delta;
        ie.scroll_delta_x = scroll_delta_x;
        item->callback(ie);
      }
    }

    for (ItemID id : background_ids) {
      auto* item = lookup_item(id);
      if (item) {
        InteractionEvent ie;
        ie.type = InteractionEvent::Type::Scroll;
        ie.button = MouseButton::Left;
        ie.pos = p;
        ie.local = ViewPoint{p.x - item->rect.x, p.y - item->rect.y};
        ie.scroll_delta = scroll_delta;
        ie.scroll_delta_x = scroll_delta_x;
        item->callback(ie);
      }
    }
    break;
  }

  default:
    break;
  }
}

std::optional<ViewRect>
InteractionManager::find_item_rect(std::string_view name) const {
  for (const auto& item : items_) {
    if (item.name == name) {
      return item.rect;
    }
  }
  return std::nullopt;
}

bool InteractionManager::hit_testable(const InteractionItem& item) const {
  return !hit_filter_ || hit_filter_(item.name);
}

void InteractionManager::dispatch_click(const DispatchTarget& target,
                                        MouseButton btn, ViewPoint p) {
  dispatch(target, InteractionEvent::Type::Click, btn, p);
  if (on_click_) {
    on_click_(target.name, btn);
  }
}

void InteractionManager::handle_tooltip(const TooltipCb& tooltip_cb,
                                        const InteractionEvent& ev) {
  if (!tooltip_cb) {
    return;
  }

  switch (ev.type) {
  case InteractionEvent::Type::Enter:
  // A click asks again once the item's handler has run.
  case InteractionEvent::Type::Click:
    if (auto req = tooltip_cb(ev)) {
      tt_mgr_.show(std::move(*req));
    }
    else {
      tt_mgr_.clear();
    }
    break;

  case InteractionEvent::Type::Hover:
    tt_mgr_.update_mouse_pos(ev.pos);
    break;

  case InteractionEvent::Type::ButtonDown:
  case InteractionEvent::Type::Leave:
    tt_mgr_.clear();
    break;

  default:
    break;
  }
}

void InteractionManager::update_mouse(ScreenPoint sp) {
  ViewPoint p = screen_to_view_point(sp);
  last_logical_mouse_pos_ = p;

  const auto hit = hit_test(p);

  // If the drag source vanished, abandon the drag
  if (drag_source_ != 0 && lookup_item(drag_source_) == nullptr) {
    drag_active_ = false;
    drag_source_ = 0;
  }

  // Drag session: a press on a draggable item armed drag_source_.
  // This becomes an active drag once the pointer moves past the threshold.
  if (drag_source_ != 0 && !drag_active_) {
    const int moved =
        std::abs(p.x - drag_start_pos_.x) + std::abs(p.y - drag_start_pos_.y);
    if (moved > DRAG_THRESHOLD) {
      drag_active_ = true;
      drag_last_pos_ = p;
      if (auto* src = lookup_item(drag_source_)) {
        dispatch(*src, InteractionEvent::Type::DragStart, drag_button_, p);
      }
    }
  }

  if (drag_active_) {
    if (p.x != drag_last_pos_.x || p.y != drag_last_pos_.y) {
      if (auto* src = lookup_item(drag_source_)) {
        const ViewPoint delta{p.x - drag_last_pos_.x, p.y - drag_last_pos_.y};
        dispatch(*src, InteractionEvent::Type::DragMove, drag_button_, p,
                 delta);
      }
      drag_last_pos_ = p;
    }
  }

  const bool hover_suppressed = drag_active_;
  const ItemID found_normal = hover_suppressed ? 0 : hit.normal;
  const auto blocker = hover_suppressed ? std::nullopt : hit.blocker;

  if (found_normal != current_hover_) {
    if (current_hover_ != 0) {
      if (auto* old = lookup_item(current_hover_)) {
        dispatch(*old, InteractionEvent::Type::Leave, MouseButton::Left, p);
      }
      else {
        // Nothing owns the tooltip once its item is gone.
        tt_mgr_.clear();
      }
    }

    if (found_normal != 0) {
      if (auto* new_hot = lookup_item(found_normal)) {
        dispatch(*new_hot, InteractionEvent::Type::Enter, MouseButton::Left, p);
        hot_item_name_ = new_hot->name;
      }
    }

    current_hover_ = found_normal;
    if (on_hot_changed_) {
      on_hot_changed_();
    }
  }

  if (found_normal != 0) {
    if (auto* hot = lookup_item(found_normal)) {
      dispatch(*hot, InteractionEvent::Type::Hover, MouseButton::Left, p);
    }
  }

  {
    struct BgItemState {
      ItemID id;
      bool was_hovered;
      bool now_inside;
    };
    std::vector<BgItemState> bg_states;

    for (const auto& item : items_) {
      if (item.layer_type != InteractionLayer::Background) {
        continue;
      }
      // A blocked item counts as outside, so it gets a Leave rather than
      // holding its hover state until the blocker goes away.
      const bool blocked = blocker && !rank_of(item).outranks(*blocker);
      bg_states.push_back({.id = item.id,
                           .was_hovered = item.hovered,
                           .now_inside = !blocked && hit_testable(item) &&
                                         item.rect.contains(p)});
    }

    for (const auto& state : bg_states) {
      auto* item = lookup_item(state.id);
      if (!item) {
        continue;
      }

      if (state.now_inside != state.was_hovered) {
        if (state.now_inside) {
          dispatch(*item, InteractionEvent::Type::Enter, MouseButton::Left, p);
        }
        else {
          dispatch(*item, InteractionEvent::Type::Leave, MouseButton::Left, p);
        }
        if (auto* registered = lookup_item(state.id)) {
          registered->hovered = state.now_inside;
        }
      }

      if (state.now_inside) {
        dispatch_if_registered(state.id, InteractionEvent::Type::Hover,
                               MouseButton::Left, p);
      }
    }
  }
}

void InteractionManager::dump_layers(std::ostream& os) const {
  os << "Interaction Layers (topmost first)\n";

  std::vector<const InteractionItem*> ranked;
  ranked.reserve(items_.size());
  for (const auto& it : items_) {
    ranked.push_back(&it);
  }
  std::sort(ranked.begin(), ranked.end(),
            [](const InteractionItem* a, const InteractionItem* b) {
              return rank_of(*a).outranks(rank_of(*b));
            });

  for (const auto* item : ranked) {
    const auto& it = *item;
    os << "ID: " << it.id << "  Layer: " << it.layer
       << "  Priority: " << it.priority << "  Name: \"" << it.name << "\""
       << "  ViewRect: {x=" << it.rect.x << ", y=" << it.rect.y
       << ", w=" << it.rect.w << ", h=" << it.rect.h << "}\n";
  }
}

MouseButton InteractionManager::to_button(const SDL_Event& e) noexcept {
  return (e.button.button == SDL_BUTTON_LEFT) ? MouseButton::Left
                                              : MouseButton::Right;
}

void InteractionManager::dispatch_if_registered(ItemID id,
                                                InteractionEvent::Type type,
                                                MouseButton btn, ViewPoint p) {
  if (const auto* item = lookup_item(id)) {
    dispatch(*item, type, btn, p);
  }
}

void InteractionManager::release_button(ItemID id, MouseButton btn, ViewPoint p,
                                        bool inside, int clicks) {
  dispatch_if_registered(id, InteractionEvent::Type::ButtonUp, btn, p);
  if (!inside) {
    dispatch_if_registered(id, InteractionEvent::Type::Cancelled, btn, p);
    return;
  }
  if (clicks >= 2) {
    dispatch_if_registered(id, InteractionEvent::Type::DoubleClick, btn, p);
  }
  if (const auto* item = lookup_item(id)) {
    dispatch_click(*item, btn, p);
  }
}

void InteractionManager::dispatch(const DispatchTarget& target,
                                  InteractionEvent::Type type, MouseButton btn,
                                  ViewPoint p, ViewPoint delta) {
  const auto local_pos = p - target.rect.point();
  const InteractionEvent ev{.type = type,
                            .button = btn,
                            .pos = p,
                            .local = ViewPoint{local_pos.dx, local_pos.dy},
                            .delta = delta};

  target.callback(ev);

  handle_tooltip(target.tooltip_cb, ev);
}

void InteractionManager::finish_drag(ViewPoint p) {
  if (auto* src = lookup_item(drag_source_)) {
    dispatch(*src, InteractionEvent::Type::DragEnd, drag_button_, p);
  }
  // Clear press/active state for the drag button so nothing stays stuck
  // highlighted or pressed. We have to loop through them all because a single
  // press can activate several items (background items as well).
  for (auto& item : items_) {
    (drag_button_ == MouseButton::Left ? item.active_left : item.active_right) =
        false;
  }
  (drag_button_ == MouseButton::Left ? pressed_left_id_ : pressed_right_id_) =
      0;
  drag_active_ = false;
  drag_source_ = 0;
}

ViewPoint InteractionManager::screen_to_view_point(ScreenPoint sp) const {
  // Scale Y from screen space (e.g. 640x480) to view space (640x400)
  if (display_height_ == DisplayConstants::LOGICAL_HEIGHT) {
    return ViewPoint{sp.x, sp.y};
  }
  return ViewPoint{sp.x,
                   (sp.y * DisplayConstants::LOGICAL_HEIGHT) / display_height_};
}

} // namespace views::ui
