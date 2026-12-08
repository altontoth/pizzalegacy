if(NOT DEFINED CHECK_ROOT)
  message(FATAL_ERROR "CHECK_ROOT is not set")
endif()

set(allowed_views/screens/EuroMap.cpp 1)
set(allowed_views/screens/purchasing/FloorListView.cpp 1)
set(allowed_views/screens/purchasing/FurnitureListView.cpp 1)
set(allowed_views/screens/restaurant/AttackScene.cpp 1)
set(allowed_views/screens/restaurant/FurniturePlacementController.cpp 2)
set(allowed_views/ui/finance/TurnInvoicePopups.cpp 3)

set(violations "")
set(stale "")
file(GLOB_RECURSE files "${CHECK_ROOT}/views/*.h" "${CHECK_ROOT}/views/*.cpp"
     "${CHECK_ROOT}/views/*.inl")
foreach(file IN LISTS files)
  file(STRINGS "${file}" hits
       REGEX "deduct_staff_wages_for_restaurant\\(|core::finance::apply_[a-z_]+\\(|spend_cash\\(|(\\.|->)transfer\\(|financials\\(\\)\\.post\\(")
  list(LENGTH hits count)
  file(RELATIVE_PATH rel "${CHECK_ROOT}" "${file}")
  set(limit 0)
  if(DEFINED allowed_${rel})
    set(limit ${allowed_${rel}})
  endif()
  if(count GREATER limit)
    string(APPEND violations "  ${rel}: ${count} calls, ${limit} allowed\n")
  elseif(count LESS limit)
    string(APPEND stale "  ${rel}: ${count} calls, ${limit} allowed\n")
  endif()
endforeach()

if(violations)
  message(FATAL_ERROR
    "A view moves money. Put the call in core and have the view ask for it:\n"
    "${violations}\n")
endif()

if(stale)
  message(FATAL_ERROR "Lower the limits in check_view_money.cmake:\n${stale}\n")
endif()

message(STATUS "OK")
