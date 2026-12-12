# =====================================================================
#  Zekit Wayland support (Linux only)
# =====================================================================
#  Enables ZEKIT_HAS_WAYLAND, generates the wayland-scanner protocol
#  headers/sources into build/generated/wayland, compiles them into the zekit
#  target, and links wayland-client / wayland-egl / wayland-cursor / xkbcommon.
#
#  Protocol availability is per distro, so the tables below are split:
#    required -- missing means FATAL_ERROR (no xdg-shell = no window)
#    optional -- missing only disables that feature; the matching
#               ZEKIT_HAS_* macro stays undefined and the .cpp compiles its
#               degraded branch (wayland-protocols 1.25 has no
#               fractional-scale, 1.30+ does)
#
#  Dev packages (Debian/Ubuntu):
#    libwayland-dev libwayland-egl-backend-dev libxkbcommon-dev
#    wayland-protocols libwayland-bin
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

    # (xml path, generated stem, feature macro) -- the stems match the
    # #includes in ZeWindowwayland.cpp exactly.
    # Use '|' as the field separator: CMake list() treats ';' as an element
    # boundary, which would collapse each "xml;stem" pair into two entries.
    #
    # Two tables, and the difference is a build contract, not a preference:
    #   _protos_required -- the window cannot do its job without them. Missing
    #     one is a hard error: silently dropping xdg-shell would produce a
    #     library that cannot open a single window.
    #   _protos_optional -- protocol-level improvements. Their absence must not
    #     stop the build, because wayland-protocols is versioned per distro:
    #     fractional-scale only exists since 1.30 while Ubuntu 22.04 ships 1.25.
    #     When one is missing its feature macro stays undefined and the .cpp
    #     compiles the degraded branch instead (see #if ZEKIT_HAS_* there).
    # An empty feature macro means "required, no switch".
    set(_protos_required
        "stable/xdg-shell/xdg-shell.xml|xdg-shell|"
        "unstable/text-input/text-input-unstable-v3.xml|text-input|"
        "unstable/primary-selection/primary-selection-unstable-v1.xml|primary-selection|"
    )
    set(_protos_optional
        "unstable/xdg-decoration/xdg-decoration-unstable-v1.xml|xdg-decoration|ZEKIT_HAS_XDG_DECORATION"
        "staging/fractional-scale/fractional-scale-v1.xml|fractional-scale|ZEKIT_HAS_FRACTIONAL_SCALE"
        "staging/xdg-activation/xdg-activation-v1.xml|xdg-activation|ZEKIT_HAS_XDG_ACTIVATION"
    )

    set(_gen_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/wayland")
    file(MAKE_DIRECTORY "${_gen_dir}")
    set(_headers "")
    set(_sources "")
    set(_feature_defs "")

    foreach(_entry IN LISTS _protos_required _protos_optional)
        string(REPLACE "|" ";" _fields "${_entry}")
        list(GET _fields 0 _rel)
        list(GET _fields 1 _stem)
        list(GET _fields 2 _feature)
        set(_xml "${_proto_root}/${_rel}")

        if(NOT EXISTS "${_xml}")
            if(_feature STREQUAL "")
                message(FATAL_ERROR
                    "Zekit Wayland: required protocol XML not found: ${_xml}")
            endif()
            message(STATUS "Zekit Wayland: optional ${_stem} unavailable, feature disabled")
            continue()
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
        if(NOT _feature STREQUAL "")
            list(APPEND _feature_defs "${_feature}=1")
        endif()
    endforeach()

    target_sources(zekit PRIVATE ${_sources})
    target_include_directories(zekit PRIVATE "${_gen_dir}")

    target_compile_definitions(zekit PRIVATE ZEKIT_HAS_WAYLAND=1)
    # Feature macros: one per optional protocol that this distro actually ships.
    # Absent macro = the .cpp compiles the degraded branch for that feature.
    if(_feature_defs)
        target_compile_definitions(zekit PRIVATE ${_feature_defs})
    endif()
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
