# =====================================================================
#  Zekit Wayland support (Linux only)
# =====================================================================
#  Why this module exists
#  ----------------------
#  ZeWindow.cpp selects Wayland at run time behind `ZEKIT_HAS_WAYLAND`,
#  but nothing in the build ever defined that macro, generated the five
#  wayland-scanner protocol headers the .cpp includes, or linked the
#  client libraries. The Wayland window therefore never compiled -- it
#  was dead code: the glob picked up ZeWindowwayland.cpp, the very first
#  include (`ZeWindowWayland.h`, wrong case) failed, and the whole file
#  was otherwise compiled away by the guard.
#
#  Usage
#  -----
#  Configured automatically on Linux when the dev packages are present:
#    cmake --preset linux-release -DZEKIT_HAS_WAYLAND=ON
#  Dev packages (Debian/Ubuntu):
#    libwayland-dev libwayland-egl-backend-dev libxkbcommon-dev
#    wayland-protocols
# =====================================================================

function(zekit_setup_wayland)
    set(options "")
    set(oneValueArgs "")
    set(multiValueArgs "")
    cmake_parse_arguments(ZW "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    find_program(WAYLAND_SCANNER NAMES wayland-scanner REQUIRED)
    pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
    pkg_check_modules(WAYLAND_EGL    REQUIRED IMPORTED_TARGET wayland-egl)
    pkg_check_modules(WAYLAND_CURSOR REQUIRED IMPORTED_TARGET wayland-cursor)
    pkg_check_modules(XKBCOMMON      REQUIRED IMPORTED_TARGET xkbcommon)
    pkg_check_modules(WAYLAND_PROTOCOLS REQUIRED wayland-protocols)

    set(_proto_root "${WAYLAND_PROTOCOLS_PREFIX}/share/wayland-protocols")
    # Distros that ship the XML under a different prefix (e.g. /usr/share)
    if(NOT EXISTS "${_proto_root}")
        set(_proto_root "/usr/share/wayland-protocols")
    endif()

    # (xml path, generated stem) -- the stems match the #includes in
    # ZeWindowwayland.cpp exactly.
    # Use '|' as the field separator: CMake list() treats ';' as an element
    # boundary, which would collapse each "xml;stem" pair into two entries.
    set(_protos
        "stable/xdg-shell/xdg-shell.xml|xdg-shell"
        "unstable/xdg-decoration/xdg-decoration-unstable-v1.xml|xdg-decoration"
        "unstable/text-input/text-input-unstable-v3.xml|text-input"
        "unstable/primary-selection/primary-selection-unstable-v1.xml|primary-selection"
        "staging/fractional-scale/fractional-scale-v1.xml|fractional-scale"
    )

    set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/wayland")
    file(MAKE_DIRECTORY "${_gen_dir}")
    set(_headers "")
    set(_sources "")

    foreach(_entry IN LISTS _protos)
        string(REPLACE "|" ";" _fields "${_entry}")
        list(GET _fields 0 _rel)
        list(GET _fields 1 _stem)
        set(_xml "${_proto_root}/${_rel}")
        if(NOT EXISTS "${_xml}")
            message(FATAL_ERROR "Zekit Wayland: protocol XML not found: ${_xml}")
        endif()

        set(_h "${_gen_dir}/${_stem}-client-protocol.h")
        set(_c "${_gen_dir}/${_stem}-client-protocol.c")
        add_custom_command(
            OUTPUT "${_h}" "${_c}"
            COMMAND ${WAYLAND_SCANNER} client-header "${_xml}" "${_h}"
            COMMAND ${WAYLAND_SCANNER} private-code  "${_xml}" "${_c}"
            DEPENDS "${_xml}" ${WAYLAND_SCANNER}
            COMMENT "wayland-scanner: ${_stem}"
            VERBATIM)
        list(APPEND _headers "${_h}")
        list(APPEND _sources "${_c}")
    endforeach()

    target_sources(zekit PRIVATE ${_sources})
    target_include_directories(zekit PRIVATE "${_gen_dir}")

    target_compile_definitions(zekit PRIVATE ZEKIT_HAS_WAYLAND=1)
    # vkCreateWaylandSurfaceKHR is only declared with this macro; keep it
    # local to this target instead of leaking X11 macros everywhere.
    target_compile_definitions(zekit PRIVATE VK_USE_PLATFORM_WAYLAND_KHR=1)

    target_link_libraries(zekit PUBLIC
        PkgConfig::WAYLAND_CLIENT
        PkgConfig::WAYLAND_EGL
        PkgConfig::WAYLAND_CURSOR
        PkgConfig::XKBCOMMON)

    message(STATUS "Zekit Wayland: enabled (scanner ${WAYLAND_SCANNER}, protocols ${_proto_root})")
endfunction()
