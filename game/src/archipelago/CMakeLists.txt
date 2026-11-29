add_files(
    ap_console.cpp
    ap_console.h
    ap_dump.cpp
    ap_dump.h
    ap_gui.cpp
    ap_gui.h
    ap_items.cpp
    ap_items.h
    ap_missions.cpp
    ap_missions.h
    ap_session.cpp
    ap_session.h
    ap_slot_data.cpp
    ap_slot_data.h
    ap_state.cpp
    ap_state.h
    ap_stars.cpp
    ap_stars.h
    ap_state_sl.cpp
    ap_world.cpp
    ap_world.h
)

if(NOT OPTION_TOOLS_ONLY)
    add_subdirectory(net)
endif()
