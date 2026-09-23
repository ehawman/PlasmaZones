# SPDX-FileCopyrightText: 2026 fuddlesworth
# SPDX-License-Identifier: GPL-3.0-or-later
#
# PlasmaZones - Window snapping, tiling and scrolling for KDE Plasma

cmake_minimum_required(VERSION 3.16)

project(PlasmaZones VERSION 3.5.5 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Build Performance Optimizations
# ═══════════════════════════════════════════════════════════════════════════════

# Unity builds - combine multiple source files into larger translation units
# This significantly reduces compilation time by reducing header parsing overhead
option(CMAKE_UNITY_BUILD "Enable unity builds for faster compilation" ON)
set(CMAKE_UNITY_BUILD_BATCH_SIZE 16 CACHE STRING "Number of sources per unity batch")

# Precompiled headers - reuse expensive header compilation
option(ENABLE_PCH "Enable precompiled headers" ON)

# ccache support - cache compilation results for faster rebuilds
find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
    message(STATUS "Found ccache: ${CCACHE_PROGRAM} - enabling compiler cache")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
endif()

# Parallel AUTOMOC for faster meta-object compilation
set(CMAKE_AUTOMOC_PARALLEL_ENABLED ON)

# ═══════════════════════════════════════════════════════════════════════════════
# Release Build Optimizations (LTO and aggressive optimization)
# ═══════════════════════════════════════════════════════════════════════════════

# Link-Time Optimization (LTO) for Release builds
# Benefits: 5-15% runtime performance improvement, smaller binary size
# Trade-off: Significantly increased link times (2-5x longer) and memory usage
# Recommendation: Keep enabled for release builds, disable for development
# To disable: cmake -DENABLE_LTO=OFF ..
option(ENABLE_LTO "Enable Link-Time Optimization for Release builds" ON)
if(ENABLE_LTO AND CMAKE_BUILD_TYPE STREQUAL "Release")
    include(CheckIPOSupported)
    check_ipo_supported(RESULT IPO_SUPPORTED OUTPUT IPO_OUTPUT)
    if(IPO_SUPPORTED)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
        message(STATUS "Link-Time Optimization (LTO) enabled for Release builds")
        message(STATUS "  Note: LTO increases link times significantly. Use -DENABLE_LTO=OFF for faster dev builds.")
    else()
        message(WARNING "LTO not supported by compiler: ${IPO_OUTPUT}")
    endif()
endif()

# QML compilation to C++ (qmlcachegen) for faster QML execution
# Qt6 enables this by default when using qt_add_qml_module
set(QT_QML_GENERATE_QMLLS_INI ON CACHE BOOL "Generate QML language server config")

# AUTOMOC's `<target>_autogen/include` path is cleaned by `--clean-first`
# and then recreated mid-build by the autogen step, so `-Wmissing-include-dirs`
# intermittently fires against these directories. Instead of racing the
# clean/autogen ordering from here at configure time (which `--clean-first`
# would wipe again), the suppression is applied per target rather than
# globally here. plasmazones/src/shared/CMakeLists.txt carries the full
# rationale. Dozens of CMakeLists across the tiers apply it, so do not read
# this as "one file opts out". For the current set, grep for the full
# `set_property(DIRECTORY APPEND PROPERTY COMPILE_OPTIONS "-Wno-missing-include-dirs")`
# line rather than the bare flag, which also matches this comment; and
# rather than a count written here, which drifts whenever a directory that
# builds a QML module is added.

# KDE/Qt requirements (Plasma 6.7 target: KF 6.26, Qt 6.10, KWin 6.7)
# Plasma 6.8 is supported by the same source: the KWin effect adapts to either
# version's paint API at compile time (plasmazones/kwin-effect/kwincompat.h), so these floors
# stay at the oldest supported Plasma rather than the newest.
set(QT_MIN_VERSION "6.10.0")
set(KF_MIN_VERSION "6.26.0")

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
# Prepend our own cmake/ so project modules (PhosphorTestIsolation) resolve
# alongside ECM's.
set(CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake ${ECM_MODULE_PATH})

# The pinned third-party archives (Luau, valijson, the test-time glslang) and
# the CPM.cmake that downloads them. Included here, at the top scope, and not
# from the libraries that use it: its pins and CPM's state are ordinary
# variables, and a module first included in one library's directory would
# leave them out of every sibling directory. Pass -DPHOSPHOR_DEPS_ARCHIVES=<dir>
# for an offline build; the module's header explains both paths.
include(PhosphorDependencies)

# Test/tool toggles MUST be set before KDECMakeSettings, which calls
# include(CTest) and locks BUILD_TESTING into the cache as ON. Declaring
# them after KDECMakeSettings runs makes the option() call a no-op.
option(BUILD_TESTING "Build the test suite" OFF)
option(BUILD_TOOLS "Build developer tools (shader-render, etc.)" OFF)

include(KDEInstallDirs)
set(KDE_SKIP_UNINSTALL_TARGET ON)  # We provide our own uninstall target
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(FeatureSummary)

# Find Qt6
find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS
    Concurrent
    Core
    Qml
    Quick
    QuickControls2
    Gui
    DBus
    Network
    Widgets
    ShaderTools
    Svg
)
# Silence Qt 6.6+ deprecation warnings on qt_add_qml_module: opt into
# the new default for resource-prefix derivation (QTP0001) and the new
# default for QML module dependency resolution (QTP0004). These are
# the NEW behaviours we already rely on across phosphor-* and src/
# qt_add_qml_module calls.
# NOTE: CMake's if(POLICY) only understands CMP* CMake policies — for QTP*
# Qt policies it is ALWAYS false. Qt's documented existence test is the
# QT_KNOWN_POLICY_<policy> variable (set by the Qt CMake machinery from 6.5).
if(QT_KNOWN_POLICY_QTP0001)
    qt_policy(SET QTP0001 NEW)
endif()
if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()
# GuiPrivate (QRhi) and ShaderToolsPrivate (QShaderBaker) required for daemon zone overlay.
# Some distros (Fedora) create these targets inside Qt6GuiConfig.cmake rather than providing
# standalone config files, so only call find_package if the target doesn't already exist.
if(NOT TARGET Qt6::GuiPrivate)
    find_package(Qt6GuiPrivate CONFIG REQUIRED)
endif()
if(NOT TARGET Qt6::ShaderToolsPrivate)
    find_package(Qt6ShaderToolsPrivate CONFIG REQUIRED)
endif()
# QuickPrivate is required by phosphor-animation's QML module - must be
# discovered at top-level so the IMPORTED target is global and visible to
# every consumer of `PhosphorAnimation::PhosphorAnimation`. Without this,
# Qt's static-QML-plugin dependency walker emits "QuickPrivate target is
# mentioned as a dependency ... but not declared" when collecting
# transitive deps from the `src/shared` static-plugin consumer.
if(NOT TARGET Qt6::QuickPrivate)
    find_package(Qt6QuickPrivate CONFIG REQUIRED)
endif()

# Optional: Qt6::ShaderTools for shader effects support
# RenderNode shaders use raw GLSL - no Qt6::ShaderTools compilation needed
# Shaders are always enabled with the RenderNode implementation
message(STATUS "RenderNode shaders ENABLED (raw GLSL, no qsb compilation)")
set(PLASMAZONES_SHADERS_ENABLED ON)
add_compile_definitions(PLASMAZONES_SHADERS_ENABLED)

# Make the Qt6 string-literal rule real. Without this, `const char*` converts
# implicitly to QString, so the CLAUDE.md rule ("QLatin1String for JSON keys
# and comparisons, QStringLiteral for constants, never a raw literal") was
# enforced only by reviewer attention and a raw literal compiled happily.
# With it, the conversion is gone and a violation is a compile error naming
# the exact line, which no pattern-matching linter can do as precisely.
#
# Verified clean before enabling: every TU in the compile database (with
# BUILD_PHOSPHOR_SHELL=ON and BUILD_TOOLS=ON) was recompiled with the define
# and none reported a conversion error, so this fixed no existing code and can
# only catch new violations.
add_compile_definitions(QT_NO_CAST_FROM_ASCII)

# KDE Frameworks integration.
# ON (default): full KDE integration - KWin effect, KCM, KGlobalAccel shortcuts,
#               and dynamic per-monitor workspaces (KConfig reads kwinrc and
#               makes the consented PerOutputVirtualDesktops write).
# OFF: portable build without the KWin effect, the KCM, KGlobalAccel or
#      dynamic workspaces, which compile out under the USE_KDE_FRAMEWORKS
#      define below. It is not free of KDE dependencies: ECM is required
#      in both modes (find_package(ECM) above), the settings app is built in
#      both and requires KF6 Kirigami (plasmazones/src/settings/CMakeLists.txt),
#      and the editor's and settings app's QML import org.kde.kirigami at run
#      time. Shortcuts use XDG Portal or D-Bus trigger fallback.
# Activity support is not part of this switch: PhosphorWorkspaces looks for
# PlasmaActivities itself (phosphor-libs/libs/phosphor-workspaces/CMakeLists.txt)
# and links it in either mode when it is installed.
option(USE_KDE_FRAMEWORKS "Build with KDE Frameworks integration" ON)

# Opt-in build for the in-progress phosphor-shell desktop shell and its
# supporting libraries (phosphor-shell-libs/libs/phosphor-shell plus the
# gated phosphor-service-* group; phosphor-shell-libs/CMakeLists.txt holds
# the authoritative list, since this file now only enters the two tier
# directories). Also builds phosphorctl; the shell binary and its bundled
# QML tree are being rebuilt on those libraries. Default OFF so
# packaging / downstream installs of PlasmaZones don't pick up shell
# artefacts before the shell ships. Enable explicitly for shell
# development:
#   cmake -DBUILD_PHOSPHOR_SHELL=ON
option(BUILD_PHOSPHOR_SHELL "Build the phosphor-shell desktop shell (work in progress)" OFF)

# The shell tier is exempt from the portable Qt-only invariant: the bar and
# power modules hard-require KF6 Kirigami (icon resolution through
# Kirigami.Icon), so a Qt-only shell build has nothing to draw icons with.
# Fail here with the reason rather than letting the nested
# find_package(KF6Kirigami REQUIRED) raise a bare not-found later.
if(BUILD_PHOSPHOR_SHELL AND NOT USE_KDE_FRAMEWORKS)
    message(FATAL_ERROR
        "BUILD_PHOSPHOR_SHELL requires USE_KDE_FRAMEWORKS=ON: the shell tier "
        "(phosphor-shell-libs/libs/phosphor-shell-bar, phosphor-shell-libs/libs/phosphor-shell-power, phosphor-shell-libs/libs/phosphor-shell-control-center, phosphor-shell-libs/libs/phosphor-shell-launcher, phosphor-shell-libs/libs/phosphor-shell-lock) depends on KF6 "
        "Kirigami for icon rendering and has no Qt-only fallback.")
endif()

# App-tier compile-time gate for the shell. The Phosphor shell's own surfaces
# (the `shell.phosphor.*` decoration subtree: bar, popouts, OSD bands, toasts,
# picker, lock) only exist when the shell is built, so the seeds in
# ConfigDefaults, the settings cards and their breadcrumb labels compile out
# with it. Defined at directory scope here, before any add_subdirectory, so
# every TU that includes the inline ConfigDefaults headers sees the same
# value (a per-target definition would split the ODR across core / daemon /
# settings / tests).
if(BUILD_PHOSPHOR_SHELL)
    add_compile_definitions(PLASMAZONES_HAVE_PHOSPHOR_SHELL)
endif()

if(USE_KDE_FRAMEWORKS)
    add_compile_definitions(USE_KDE_FRAMEWORKS)

    find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS
        KCMUtils
        GlobalAccel   # KGlobalAccel shortcut backend + KCM
        Config        # KConfig for the kwinrc read and the consented kwinrc write (QSettings would rewrite the whole file)
    )
else()
    message(STATUS "Building WITHOUT KDE Frameworks (portable Qt-only mode)")
endif()

# Wayland layer-shell support (direct zwlr_layer_shell_v1 protocol, no KDE
# dependency). PlasmaZones is Wayland-only, Plasma 6 dropped X11 as a
# session target, and the layer-shell overlays we use have no X equivalent.
find_package(Wayland 1.21 REQUIRED COMPONENTS Client)
find_package(Qt6 6.10 REQUIRED COMPONENTS WaylandClient)
if(NOT TARGET Qt6::WaylandClientPrivate)
    find_package(Qt6WaylandClientPrivate REQUIRED)
endif()
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)

# Systemd user unit directory (fallback if not provided by ECM). Defer to
# GNUInstallDirs' libdir so multilib distros land on the right path
# (e.g. lib64/systemd/user on Fedora, lib/x86_64-linux-gnu/systemd/user
# on Debian multiarch).
if(NOT DEFINED KDE_INSTALL_SYSTEMDUSERUNITDIR)
    include(GNUInstallDirs)
    set(KDE_INSTALL_SYSTEMDUSERUNITDIR "${CMAKE_INSTALL_LIBDIR}/systemd/user")
endif()

# ---------------------------------------------------------------------------
# Code formatting (clang-format for C++, qmlformat for QML)
#   make clang-format  (or ninja clang-format)
#   make format-qml   (or ninja format-qml)
# ---------------------------------------------------------------------------
include(KDEClangFormat)
# `**` is not a CMake glob primitive; it expands to the same regex as
# `*` (anything except `/`). GLOB_RECURSE with a plain `*.cpp` pattern
# already recurses into subdirectories, so the recursive form is what
# we want; using `**/*.cpp` would require an intermediate path segment
# and silently drop files directly under each root (e.g. plasmazones/src/phosphor_qml_i18n.cpp,
# any top-level kwin-effect/.cpp).
file(GLOB_RECURSE ALL_CLANG_FORMAT_SOURCE_FILES
    ${CMAKE_SOURCE_DIR}/plasmazones/src/*.cpp
    ${CMAKE_SOURCE_DIR}/plasmazones/src/*.h
    ${CMAKE_SOURCE_DIR}/plasmazones/src/*.hpp
    ${CMAKE_SOURCE_DIR}/phosphor-shell/cli/*.cpp
    ${CMAKE_SOURCE_DIR}/phosphor-shell/cli/*.h
    ${CMAKE_SOURCE_DIR}/phosphor-shell/cli/*.hpp
    ${CMAKE_SOURCE_DIR}/plasmazones/kcm/*.cpp
    ${CMAKE_SOURCE_DIR}/plasmazones/kcm/*.h
    ${CMAKE_SOURCE_DIR}/plasmazones/kcm/*.hpp
    ${CMAKE_SOURCE_DIR}/plasmazones/kwin-effect/*.cpp
    ${CMAKE_SOURCE_DIR}/plasmazones/kwin-effect/*.h
    ${CMAKE_SOURCE_DIR}/plasmazones/kwin-effect/*.hpp
    ${CMAKE_SOURCE_DIR}/plasmazones/tests/*.cpp
    ${CMAKE_SOURCE_DIR}/plasmazones/tests/*.h
    ${CMAKE_SOURCE_DIR}/phosphor-libs/libs/*.cpp
    ${CMAKE_SOURCE_DIR}/phosphor-shell-libs/libs/*.cpp
    ${CMAKE_SOURCE_DIR}/phosphor-libs/libs/*.h
    ${CMAKE_SOURCE_DIR}/phosphor-shell-libs/libs/*.h
    ${CMAKE_SOURCE_DIR}/phosphor-libs/libs/*.hpp
    ${CMAKE_SOURCE_DIR}/phosphor-shell-libs/libs/*.hpp
    ${CMAKE_SOURCE_DIR}/phosphor-shell-libs/examples/*.cpp
    ${CMAKE_SOURCE_DIR}/phosphor-shell/*.cpp
    ${CMAKE_SOURCE_DIR}/phosphor-shell-libs/examples/*.h
    ${CMAKE_SOURCE_DIR}/phosphor-shell/*.h
    ${CMAKE_SOURCE_DIR}/phosphor-shell-libs/examples/*.hpp
    ${CMAKE_SOURCE_DIR}/phosphor-shell/*.hpp
    # Built only with -DBUILD_TOOLS=ON, but this glob is filesystem-based
    # rather than target-based, so the entry is unconditional. Without it
    # the clang-format target skipped shader-render and
    # settings-schema-dump entirely; only lefthook reached them.
    ${CMAKE_SOURCE_DIR}/plasmazones/tools/*.cpp
    ${CMAKE_SOURCE_DIR}/plasmazones/tools/*.h
    ${CMAKE_SOURCE_DIR}/plasmazones/tools/*.hpp
)
kde_clang_format(${ALL_CLANG_FORMAT_SOURCE_FILES})

# QML: qmlformat (from qt6-tools, optional)
# Same `**`-vs-recursion rationale as the clang-format glob above.
find_program(QMLFORMAT qmlformat)
file(GLOB_RECURSE ALL_QML_FILES
    ${CMAKE_SOURCE_DIR}/plasmazones/src/*.qml
    ${CMAKE_SOURCE_DIR}/phosphor-shell/cli/*.qml
    ${CMAKE_SOURCE_DIR}/plasmazones/kcm/*.qml
    ${CMAKE_SOURCE_DIR}/phosphor-libs/libs/*.qml
    ${CMAKE_SOURCE_DIR}/phosphor-shell-libs/libs/*.qml
    ${CMAKE_SOURCE_DIR}/phosphor-shell-libs/examples/*.qml
    ${CMAKE_SOURCE_DIR}/phosphor-shell/*.qml
)
if(QMLFORMAT AND ALL_QML_FILES)
    # Run qmlformat via helper script; per-file failures are ignored (one bad QML won't fail target)
    add_custom_target(format-qml
        COMMAND ${CMAKE_COMMAND}
            -DQMLFORMAT=${QMLFORMAT}
            -DFILES="${ALL_QML_FILES}"
            -P ${CMAKE_SOURCE_DIR}/cmake/format-qml.cmake
        COMMENT "Formatting QML files with qmlformat"
    )
else()
    add_custom_target(format-qml
        COMMAND ${CMAKE_COMMAND} -E echo "qmlformat not found or no QML files; install qt6-tools for QML formatting"
    )
endif()

# ---------------------------------------------------------------------------
# Translations (Qt Linguist). Extracted to cmake/PhosphorTranslations.cmake
# and included in this scope. Other self-contained blocks can be extracted the
# same way. See that file for the update-ts / lrelease detail.
# ---------------------------------------------------------------------------
# Must stay ABOVE add_subdirectory(plasmazones): that tier's CMakeLists reads
# the plasmazones_translations and update-ts targets and the
# Qt6LinguistTools_FOUND and TRANSLATION_TS_FILES variables this module leaves
# behind, to attach the .qm catalogs to plasmazones-tier. Moved below it, none
# of them exists there yet, and plasmazones/CMakeLists.txt stops the configure
# on the missing `update-ts`, which this module declares in every branch.
include(cmake/PhosphorTranslations.cmake)

# Generate version header with compile-time version info
configure_file(
    "${CMAKE_SOURCE_DIR}/plasmazones/src/core/version.h.in"
    "${CMAKE_BINARY_DIR}/generated/version.h"
    @ONLY
)
include_directories("${CMAKE_BINARY_DIR}/generated")

# ═══════════════════════════════════════════════════════════════════════════════
# Tiers
# ═══════════════════════════════════════════════════════════════════════════════
# The tree is split into four product tiers, each a directory with its own
# CMakeLists.txt and, in the moon workspace, its own project:
#
#   phosphor-libs/       core LGPL libraries (engines, rendering, layer-shell,
#                        animation, config, ...) that need no shell
#   phosphor-shell-libs/ the Phosphor desktop shell libraries and services,
#                        gated behind BUILD_PHOSPHOR_SHELL
#   phosphor-shell/      the phosphorctl IPC CLI, gated behind
#                        BUILD_PHOSPHOR_SHELL
#   plasmazones/         the PlasmaZones daemon, editor, settings, KCM, KWin
#                        effect, bundled data and tests
#
# Every tier CMakeLists is entered from here, so the shared Qt/KF6 setup
# above applies to all of them. Order follows the dependency chain:
# phosphor-libs, then the shell libraries and the shell, then plasmazones.
# Target-based linking resolves at generate time, so the order is
# documentation, not a constraint.
add_subdirectory(phosphor-libs)

# Canonical list of engine library target names. Consumed by the
# engine QML firewall below. Kept in sync with the engine
# add_subdirectory calls by hand; the firewall FATAL_ERRORs naming any
# entry that matches no target, so a single renamed engine cannot quietly
# stop being guarded.
set(PHOSPHOR_ENGINE_TARGETS
    PhosphorZones
    PhosphorSnapEngine
    PhosphorTileEngine
    PhosphorScrollEngine
    PhosphorEngine
    PhosphorWorkspaces
    PhosphorPlacement
)

# ─── Engine QML firewall ─────────────────────────────────────────────────────
#
# Engine libraries hold authoritative placement/snap/zone state and must
# stay free of the QML/JS engine. The moment one of them links Qt6::Qml or
# Qt6::Quick, the cost model changes: every QObject in the engine gets a
# JS scope, bindings cross language boundaries, and ownership becomes
# implicit through QQmlEngine. That's the trajectory Noctalia couldn't
# escape, their engines and config were both QML, so multi-day uptime
# leaks (FD exhaustion, GC pauses, JSValue retention across reloads) had
# nowhere to be fixed without a full rewrite.
#
# Refuse to configure if any engine target reaches Qml/Quick anywhere in its
# link closure: its own direct links (PUBLIC and PRIVATE), then the
# INTERFACE_LINK_LIBRARIES of every target those name, recursively, through
# in-tree libraries and imported Qt targets alike. A check over the direct
# lists alone let PhosphorRegistry's PUBLIC Qt6::Qml reach every engine
# through PhosphorEngine -> PhosphorLayoutApi -> PhosphorRegistry, so the
# engines compiled with QT_QML_LIB while this guard reported them clean. The
# failure names the whole chain, so the offending edge is visible.
#
# Every entry must also match a real target, so the firewall can't
# silently degrade if PHOSPHOR_ENGINE_TARGETS goes stale (e.g. an engine
# lib gets renamed but the list doesn't follow). An unmatched entry would
# let a future Qml link into that engine through unnoticed, which is
# exactly the failure mode the rationale above is designed to prevent.

# Strip the link-list wrappers that carry a target name through to the link
# step, and answer the bare item. Directory-scope markers (`::@...`, recorded
# when target_link_libraries runs in a directory other than the target's) and
# install-only entries answer empty, since neither names a build-tree target.
function(_phosphor_engine_link_item _raw _out)
    set(_item "${_raw}")
    if(_item MATCHES "^::@" OR _item MATCHES "^\\$<INSTALL_INTERFACE:")
        set(${_out} "" PARENT_SCOPE)
        return()
    endif()
    while(_item MATCHES "^\\$<(LINK_ONLY|BUILD_INTERFACE|BUILD_LOCAL_INTERFACE):(.*)>$")
        set(_item "${CMAKE_MATCH_2}")
    endwhile()
    if(TARGET "${_item}")
        get_target_property(_aliased "${_item}" ALIASED_TARGET)
        if(_aliased)
            set(_item "${_aliased}")
        endif()
    endif()
    set(${_out} "${_item}" PARENT_SCOPE)
endfunction()

# Breadth-first walk of <engine>'s link closure. Sets <out> to the chain
# "engine -> ... -> Qt6::Qml" for the first Qml/Quick target reached, or to
# empty when the closure is clean. Each target is visited once, so a diamond in
# the graph costs nothing extra and a cycle cannot loop.
function(_phosphor_engine_qml_chain _engine _out)
    set(_queue "")
    set(_seen "${_engine}")
    get_target_property(_direct ${_engine} LINK_LIBRARIES)
    if(NOT _direct)
        set(_direct "")
    endif()
    get_target_property(_iface ${_engine} INTERFACE_LINK_LIBRARIES)
    if(_iface)
        list(APPEND _direct ${_iface})
    endif()
    foreach(_raw IN LISTS _direct)
        _phosphor_engine_link_item("${_raw}" _item)
        if(_item STREQUAL "" OR _item IN_LIST _seen)
            continue()
        endif()
        list(APPEND _seen "${_item}")
        list(APPEND _queue "${_item}")
        string(MAKE_C_IDENTIFIER "${_item}" _key)
        set(_p_via_${_key} "${_engine}")
    endforeach()
    while(_queue)
        list(POP_FRONT _queue _node)
        if(_node MATCHES "^Qt6?::(Qml|Quick)(Private)?$")
            set(_chain "${_node}")
            set(_cursor "${_node}")
            while(NOT _cursor STREQUAL _engine)
                string(MAKE_C_IDENTIFIER "${_cursor}" _key)
                set(_cursor "${_p_via_${_key}}")
                set(_chain "${_cursor} -> ${_chain}")
            endwhile()
            set(${_out} "${_chain}" PARENT_SCOPE)
            return()
        endif()
        if(NOT TARGET "${_node}")
            continue()
        endif()
        get_target_property(_next "${_node}" INTERFACE_LINK_LIBRARIES)
        if(NOT _next)
            continue()
        endif()
        foreach(_raw IN LISTS _next)
            _phosphor_engine_link_item("${_raw}" _item)
            if(_item STREQUAL "" OR _item IN_LIST _seen)
                continue()
            endif()
            list(APPEND _seen "${_item}")
            list(APPEND _queue "${_item}")
            string(MAKE_C_IDENTIFIER "${_item}" _key)
            set(_p_via_${_key} "${_node}")
        endforeach()
    endwhile()
    set(${_out} "" PARENT_SCOPE)
endfunction()

set(_p_engine_unmatched "")
foreach(_p_engine_lib IN LISTS PHOSPHOR_ENGINE_TARGETS)
    if(NOT TARGET ${_p_engine_lib})
        list(APPEND _p_engine_unmatched ${_p_engine_lib})
        continue()
    endif()
    _phosphor_engine_qml_chain(${_p_engine_lib} _p_engine_chain)
    if(_p_engine_chain)
        message(FATAL_ERROR
            "Engine library '${_p_engine_lib}' reaches the QML engine through "
            "its link closure: ${_p_engine_chain}. Engine libs must stay "
            "QML-free, see the comment above this check in CMakeLists.txt "
            "for the rationale. Drop the Qml/Quick edge from the library that "
            "carries it, or move the engine's dependency off that library.")
    endif()
endforeach()
if(_p_engine_unmatched)
    # PER-ENTRY, not "did anything match". Every name in the list is an
    # unconditional target by this point in the file, so a name that matches
    # nothing means that ONE engine silently stopped being guarded while the
    # others still are — the realistic staleness mode, and one a
    # matched-anything check sails straight past.
    message(FATAL_ERROR
        "Engine QML firewall matched no target for: ${_p_engine_unmatched}. "
        "Those entries of PHOSPHOR_ENGINE_TARGETS guard nothing, so a Qml "
        "link into them would go unnoticed. Either the library was renamed "
        "without updating the list, the add_subdirectory order changed so it "
        "has not been declared yet at this point, or it got gated behind an "
        "option that is currently OFF. Update PHOSPHOR_ENGINE_TARGETS to "
        "match the real engine target names, or move this firewall block "
        "below the add_subdirectory calls that declare the engines.")
endif()
add_subdirectory(libs/phosphor-compositor)  # compositor-plugin SDK
add_subdirectory(libs/phosphor-control) # reusable Qt6/QML/Kirigami settings-app framework (page controllers, registry, chrome)
if(BUILD_PHOSPHOR_SHELL)
    # Order: icontheme is consumed by sni (SNI publisher uses the
    # image provider + theme resolver), so configure it first. The
    # other Phase 2.0 siblings are independent. Phase 2.0 is complete:
    # the phosphor-services umbrella has been dissolved into these
    # per-domain libraries.
    add_subdirectory(libs/phosphor-service-icontheme) # XDG icon-theme resolver + Qt image provider
    add_subdirectory(libs/phosphor-service-sni)       # StatusNotifierItem host + watcher + dbusmenu
    add_subdirectory(libs/phosphor-service-upower)    # UPower battery / power-supply readouts
    add_subdirectory(libs/phosphor-service-mpris)     # MPRIS2 media-player discovery + control
    add_subdirectory(libs/phosphor-service-pipewire)  # PipeWire mixer (Phase 2.1, shipped)
    add_subdirectory(libs/phosphor-service-network)   # NetworkManager devices / connectivity (Phase 2.2)
    add_subdirectory(libs/phosphor-service-bluetooth) # BlueZ adapters / devices / pairing (Phase 2.3)
    add_subdirectory(libs/phosphor-service-brightness) # display / keyboard backlight brightness (Phase 2.4)
    add_subdirectory(libs/phosphor-service-notifications) # org.freedesktop.Notifications server (Phase 2.5)
    add_subdirectory(libs/phosphor-service-polkit)        # PolicyKit authentication agent (Phase 2.6)
    add_subdirectory(libs/phosphor-service-clipboard)     # Wayland clipboard history (data-control) (Phase 2.8)
    add_subdirectory(libs/phosphor-service-lock)          # PAM auth + ext-session-lock-v1 coordination (Phase 2.9)
    add_subdirectory(libs/phosphor-service-session)       # logind session/power actions + inhibitors (Phase 2.10)
endif()

# Source directories
add_subdirectory(src)

# Developer tools - opt-in via -DBUILD_TOOLS=ON.  Currently builds
# plasmazones-shader-render (offscreen shader preview generator
# used by the docs site).  Skipped by default so packagers don't
# pick up CLI tools they didn't ask for.
if(BUILD_TOOLS)
    add_subdirectory(tools)
endif()

option(BUILD_KWIN_EFFECT "Build KWin C++ effect plugin (needs KWin 6.7+)" ON)
if(USE_KDE_FRAMEWORKS)
    if(BUILD_KWIN_EFFECT)
        add_subdirectory(kwin-effect)  # KWin C++ Effect (KDE-only)
    endif()
    add_subdirectory(kcm)          # KDE System Settings modules (KDE-only)
endif()

# Tests - enable with -DBUILD_TESTING=ON. Option is declared at the top
# of the file (before KDECMakeSettings) so the OFF default actually wins;
# this block just gates the test subdirectory.
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()

# Install D-Bus interface XMLs (one per interface). Keep in sync with
# dbus/*.xml on disk, third-party clients (and qdbus-qt6 introspection)
# resolve interfaces against these files post-install.
install(FILES
    dbus/org.plasmazones.Autotile.xml
    dbus/org.plasmazones.CompositorBridge.xml
    dbus/org.plasmazones.Control.xml
    dbus/org.plasmazones.EditorApp.xml
    dbus/org.plasmazones.LayoutRegistry.xml
    dbus/org.plasmazones.Overlay.xml
    dbus/org.plasmazones.Rules.xml
    dbus/org.plasmazones.Screen.xml
    dbus/org.plasmazones.Scrolling.xml
    dbus/org.plasmazones.Settings.xml
    dbus/org.plasmazones.SettingsApp.xml
    dbus/org.plasmazones.Shader.xml
    dbus/org.plasmazones.Snap.xml
    dbus/org.plasmazones.Tiling.xml
    dbus/org.plasmazones.WindowDrag.xml
    dbus/org.plasmazones.WindowTracking.xml
    dbus/org.plasmazones.ZoneDetection.xml
    DESTINATION ${KDE_INSTALL_DBUSINTERFACEDIR}
)

# Install default layouts
install(DIRECTORY data/layouts/
    DESTINATION ${KDE_INSTALL_DATADIR}/plasmazones/layouts
    FILES_MATCHING PATTERN "*.json"
)

# Install bundled scrolling templates
install(DIRECTORY data/scrolling-templates/
    DESTINATION ${KDE_INSTALL_DATADIR}/plasmazones/scrolling-templates
    FILES_MATCHING PATTERN "*.json"
)

# Settings embeds whatsnew.json as a Qt resource at build time, so nothing in
# this repo reads the installed copy. It ships anyway as a packaging
# convenience: the release notes a distro or a downstream tool wants to quote
# are here in one file, rather than inside the settings binary's resource
# bundle.
install(FILES data/whatsnew.json
    DESTINATION ${KDE_INSTALL_DATADIR}/plasmazones
)

# Install shared named curves. Profile JSONs reference these by name
# (e.g. `"curve": "widget-out"`) so a single edit to a curve file
# retunes every profile that uses it, and users can drop their own
# JSON under ~/.local/share/plasmazones/curves/ to override a shipped
# curve system-wide. The daemon's CurveLoader scans this path before
# ProfileLoader runs.
install(DIRECTORY data/curves/
    DESTINATION ${KDE_INSTALL_DATADIR}/plasmazones/curves
    FILES_MATCHING PATTERN "*.json"
)

# Defensive cleanup: an upgrade from a build that shipped per-leaf JSONs
# (every commit before the family-seed migration) leaves stale files in
# the install dir that `cmake --install` does NOT remove on its own -
# install only adds/updates, never deletes orphans. Those stale leaves
# silently shadow the user's parent-node Settings edits via the
# deeper-leaf-wins overlay walk in PhosphorProfileRegistry::resolveWithInheritance,
# making "All Popups → 2000 ms" appear to do nothing. Wipe the install
# dir BEFORE the install(DIRECTORY) below copies new content so the
# post-install state always matches the source tree.
#
# SCRIPT runs at install time (`cmake --install`), not configure time,
# and runs in the install prefix the user actually invoked install with
# (DESTDIR-aware via $ENV{DESTDIR}). The wipe is bounded to our own
# `plasmazones/profiles` subdirectory - never to a directory we don't
# own - so an accidental wide install prefix can't cascade.
# Use KDE_INSTALL_FULL_DATADIR (already prefix-resolved by ECM) so we
# don't manually concatenate CMAKE_INSTALL_PREFIX with KDE_INSTALL_DATADIR:
# that join produces `/usr//absolute/...` when ECM hands us an absolute
# KDE_INSTALL_DATADIR (some distros override it that way).
install(CODE "
    set(_p_profiles_install_dir \"\$ENV{DESTDIR}${KDE_INSTALL_FULL_DATADIR}/plasmazones/profiles\")
    if(EXISTS \"\${_p_profiles_install_dir}\")
        file(GLOB _p_stale_profile_jsons \"\${_p_profiles_install_dir}/*.json\")
        if(_p_stale_profile_jsons)
            message(STATUS \"Removing stale animation profile JSONs from \${_p_profiles_install_dir}\")
            file(REMOVE \${_p_stale_profile_jsons})
        endif()
    endif()
")

# The data/profiles/ directory no longer ships per-leaf JSONs - animation
# timings/curves are driven entirely from the Settings UI via
# PhosphorProfileRegistry, with parent-chain inheritance filling in
# unset leaves. The install(DIRECTORY) rule and the build-time
# check-animation-profiles target were removed because there are no
# profile JSONs to install or validate. The install(CODE) stale-cleanup
# block above is intentionally kept for upgrades from older builds.

# Install bundled RenderNode shaders (raw GLSL, no compilation needed).
# Ship the whole pack tree so every asset a pack's metadata references
# travels with it, and exclude only hidden editor/OS/dev files (.DS_Store,
# .luaurc-style linter configs, VCS dotfiles). An extension allowlist here
# silently dropped any new asset type, or any JSON not named metadata.json.
install(DIRECTORY data/overlays/
    DESTINATION ${KDE_INSTALL_DATADIR}/plasmazones/overlays
    PATTERN ".*" EXCLUDE
)

# The bundled overlay packs no longer ship preview.png card screenshots
# (the browser previews live shaders), but install(DIRECTORY) never removes
# files dropped from the tree, and the registry still adopts a lingering
# preview.png into a pack's previewPath on a manually-upgraded prefix.
# Same DESTDIR-aware, own-subdirectory-bounded cleanup pattern as the
# animation-profiles wipe above; one level deep, bundled pack dirs only.
install(CODE "
    set(_p_overlays_install_dir \"\$ENV{DESTDIR}${KDE_INSTALL_FULL_DATADIR}/plasmazones/overlays\")
    if(EXISTS \"\${_p_overlays_install_dir}\")
        file(GLOB _p_stale_overlay_previews \"\${_p_overlays_install_dir}/*/preview.png\")
        if(_p_stale_overlay_previews)
            message(STATUS \"Removing stale overlay preview.png files from \${_p_overlays_install_dir}\")
            file(REMOVE \${_p_stale_overlay_previews})
        endif()
    endif()
")

# Install bundled animation transition shader packs. The daemon's
# AnimationShaderRegistry scans ${XDG_DATA_DIRS}/plasmazones/animations
# at startup; user overrides at ~/.local/share/plasmazones/animations win.
# Ship the whole pack tree (metadata, shaders, the shared/ GLSL includes,
# and any texture a pack references) and exclude only hidden dev/OS files.
install(DIRECTORY data/animations/
    DESTINATION ${KDE_INSTALL_DATADIR}/plasmazones/animations
    PATTERN ".*" EXCLUDE
)

# Install bundled surface shader packs (window border / rounded corners today;
# the third shader-pack category alongside shaders + animations). The kwin-effect
# discovers ${XDG_DATA_DIRS}/plasmazones/surface via the SurfaceShaderRegistry;
# user overrides at ~/.local/share/plasmazones/surface win.
# Ship the whole pack tree (metadata, shaders, the shared/ GLSL includes,
# and any texture a pack references) and exclude only hidden dev/OS files.
install(DIRECTORY data/surface/
    DESTINATION ${KDE_INSTALL_DATADIR}/plasmazones/surface
    PATTERN ".*" EXCLUDE
)

# Install bundled scripted tiling algorithms
install(DIRECTORY data/algorithms/
    DESTINATION ${KDE_INSTALL_DATADIR}/plasmazones/algorithms
    FILES_MATCHING
    PATTERN "*.luau"
)

# Install support report script
install(PROGRAMS scripts/plasmazones-report.sh
    DESTINATION ${KDE_INSTALL_BINDIR}
    RENAME plasmazones-report
)

# Install icons (hicolor for dark themes, hicolor-light for light themes).
# Phosphor's own mark is installed from the same assets used by its QML module.
set(_plasmazones_dark_icons
    icons/hicolor/scalable/apps/plasmazones.svg
    icons/hicolor/scalable/apps/plasmazones-editor.svg
    icons/hicolor/scalable/apps/plasmazones-settings.svg
)
set(_plasmazones_light_icons
    icons/hicolor-light/scalable/apps/plasmazones.svg
    icons/hicolor-light/scalable/apps/plasmazones-editor.svg
    icons/hicolor-light/scalable/apps/plasmazones-settings.svg
)
install(FILES ${_plasmazones_dark_icons}
    DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps
)
install(FILES ${_plasmazones_light_icons}
    DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor-light/scalable/apps
)
if(BUILD_PHOSPHOR_SHELL)
    foreach(_icon_theme hicolor hicolor-light)
        install(FILES libs/phosphor-shell-widgets/assets/phosphor-mark.svg
            DESTINATION ${KDE_INSTALL_ICONDIR}/${_icon_theme}/scalable/apps
            RENAME phosphor-shell.svg
        )
        install(FILES libs/phosphor-shell-widgets/assets/phosphor-mark-symbolic.svg
            DESTINATION ${KDE_INSTALL_ICONDIR}/${_icon_theme}/scalable/apps
            RENAME phosphor-shell-symbolic.svg
        )
    endforeach()
    install(FILES libs/phosphor-shell-widgets/assets/phosphor-mark-512.png
        DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/512x512/apps
        RENAME phosphor-shell.png
    )
endif()

# Example demos and CLI acceptance harnesses are not part of the installed
# product. The Nix flake builds from a source tree with examples/ stripped
# (flake.nix removes ./examples from the fileset), so only descend into the
# example subdirectories when the directory is actually present. A normal git
# checkout always has it, so this guard is a no-op there; it nests over the
# inner BUILD_PHOSPHOR_SHELL gates below.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/examples")

# Phosphor SDK groundwork demos. These link the gated Phase-1 libraries
# (phosphor-theme / popout / ipc), so they are gated to match: with
# BUILD_PHOSPHOR_SHELL OFF those targets do not exist and an unconditional
# add_subdirectory would fail the CMake generate step.
#   phosphor-theme-demo  — swatch-sheet viewer, hot-reloads the PaletteStore.
#   phosphor-theme-cli   — headless wallpaper → matugen → palette → template.
#   phosphor-popout-demo — popout arbitration harness (popout + theme).
#   phosphor-registry-demo — in-process IBarWidgetFactory registration
#                            (registry + theme).
#   phosphor-ipc-demo    — three IpcTargets driven via phosphorctl.
#   phosphor-widgets-kitchen-sink — every Phosphor.Widgets atom in its
#                            enabled/disabled states (widgets + theme).
#   phosphor-osd-demo — OSDHost overlay; the four built-in OSDs via
#                            Registry<IOSDFactory>, driven by phosphorctl.
#   phosphor-toast-demo — ToastHost overlay fed by a real NotificationServer
#                            (notify-send) + buttons; DND exercises the rules seam.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-theme-demo)
    add_subdirectory(examples/phosphor-theme-cli)
    add_subdirectory(examples/phosphor-popout-demo)
    add_subdirectory(examples/phosphor-registry-demo)
    add_subdirectory(examples/phosphor-ipc-demo)
    add_subdirectory(examples/phosphor-widgets-kitchen-sink)
    add_subdirectory(examples/phosphor-osd-demo)
    add_subdirectory(examples/phosphor-toast-demo)
    add_subdirectory(examples/phosphor-control-center-demo)
    add_subdirectory(examples/phosphor-launcher-demo)
    add_subdirectory(examples/phosphor-authentication-preview)
endif()

# phosphor-perscreen-demo. Acceptance harness for the Phosphor.Shell
# PerScreen helper (Phase 1.5). Opens a small window per monitor;
# hot-plug a display → window appears. Unlike the foundation-lib demos
# above, this one links the gated PhosphorShell::PhosphorShellQml target
# (PerScreen lives in libs/phosphor-shell), so it must be gated too: when
# BUILD_PHOSPHOR_SHELL is OFF that target does not exist and an
# unconditional add_subdirectory fails the CMake generate step.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-perscreen-demo)
endif()

# phosphor-service-pipewire-cli. Acceptance harness for the
# phosphor-service-pipewire library (Phase 2.1). Headless driver
# exercising the read paths (list sinks/sources/streams, default),
# write paths (set-volume, mute/unmute), and metadata writes
# (set-default-sink/source) against a live PipeWire + WirePlumber
# daemon. Gated to match libs/phosphor-service-pipewire itself: when
# BUILD_PHOSPHOR_SHELL is OFF the lib target does not exist, so the
# CLI can't link.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-service-pipewire-cli)
endif()

# phosphor-service-network-cli. Acceptance harness for the
# phosphor-service-network library (Phase 2.2). Headless driver
# exercising the read paths (status, list-devices, list-connections,
# list-aps) and write paths (scan, connect) against a live
# org.freedesktop.NetworkManager. Gated like the lib: when
# BUILD_PHOSPHOR_SHELL is OFF the lib target does not exist, so the CLI
# can't link.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-service-network-cli)
endif()

# phosphor-service-bluetooth-cli. Acceptance harness for the
# phosphor-service-bluetooth library (Phase 2.3). Headless driver exercising
# the read paths (status, list-adapters, list-devices) and write paths
# (power, scan, pair, connect, trust, remove) against a live org.bluez, with
# an interactive pairing agent. Gated like the lib: when BUILD_PHOSPHOR_SHELL
# is OFF the lib target does not exist, so the CLI can't link.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-service-bluetooth-cli)
endif()

# phosphor-service-brightness-cli. Acceptance harness for the
# phosphor-service-brightness library (Phase 2.4). Headless driver exercising
# the read path (list, get) and write path (set) against real sysfs backlights
# and logind. Gated like the lib: when BUILD_PHOSPHOR_SHELL is OFF the lib
# target does not exist, so the CLI can't link.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-service-brightness-cli)
endif()

# phosphor-service-notifications-cli. Acceptance harness for the
# phosphor-service-notifications library (Phase 2.5). Both a server (watch: own
# org.freedesktop.Notifications and log incoming Notify + close events) and a
# client (send / close / info via D-Bus). Gated like the lib: when
# BUILD_PHOSPHOR_SHELL is OFF the lib target does not exist, so the CLI can't link.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-service-notifications-cli)
endif()

# phosphor-service-polkit-cli. Acceptance harness for the phosphor-service-polkit
# library (Phase 2.6). Runs as the session's PolicyKit authentication agent and
# answers PAM prompts (trigger with `pkexec true`). Gated like the lib: when
# BUILD_PHOSPHOR_SHELL is OFF the lib target does not exist, so the CLI can't link.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-service-polkit-cli)
endif()

# phosphor-service-idle-cli. Acceptance harness for the phosphor-service-idle
# library (Phase 2.7). Reports idle support, logs each idle stage as it fires
# with a wall-clock timestamp, and can hold an inhibition for a fixed duration
# (--inhibit-for). Gated like the lib: when BUILD_PHOSPHOR_SHELL is OFF the lib
# target does not exist, so the CLI can't link.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-service-idle-cli)
endif()

# phosphor-service-clipboard-cli. Acceptance harness for the
# phosphor-service-clipboard library (Phase 2.8). Watches the clipboard, lists
# the history, and copies an entry back. Gated like the lib: when
# BUILD_PHOSPHOR_SHELL is OFF the lib target does not exist, so the CLI can't link.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-service-clipboard-cli)
endif()

# phosphor-service-lock-cli. Acceptance harness for the phosphor-service-lock
# library (Phase 2.9). Authenticates the user (PAM) and drives the session lock.
# Gated like the lib: when BUILD_PHOSPHOR_SHELL is OFF the lib target does not
# exist, so the CLI can't link.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-service-lock-cli)
endif()

# phosphor-service-session-cli. Acceptance harness for the
# phosphor-service-session library (Phase 2.10). Drives the logind session
# capabilities + actions (status / lock / logout / suspend / ... / power-off).
# Gated like the lib: when BUILD_PHOSPHOR_SHELL is OFF the lib target does not
# exist, so the CLI can't link.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-service-session-cli)
endif()

# phosphor-registry-plugin-demo. Sibling of phosphor-registry-demo
# that exercises the PluginLoader + hot-reload path. The third
# (CPU-meter) widget builds as a separate .so + manifest.json and
# is loaded via PluginLoader from a per-build plugin root. Links
# PhosphorTheme, so it is gated with the other SDK groundwork demos.
if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(examples/phosphor-registry-plugin-demo)
endif()

if(BUILD_PHOSPHOR_SHELL)
    add_subdirectory(phosphor-shell-libs)
    add_subdirectory(phosphor-shell)
endif()

add_subdirectory(plasmazones)

# One precompiled header shared by every test target, attached after all tiers
# are declared because it walks the tree for them (cmake/PhosphorTestPch.cmake).
if(BUILD_TESTING AND ENABLE_PCH)
    include(PhosphorTestPch)
    phosphor_share_test_pch()
endif()

# Custom uninstall target that cleans up directories properly.
# QT6_INSTALL_PLUGINS repeats phosphor-wayland's QPA install-path derivation
# (a subdirectory-scope variable there, so re-derived here for the configure
# below). The fallback there spells the libdir relative and here absolute,
# which resolves to the same place: install() roots a relative DESTINATION at
# the prefix, and the absolute branch below prepends the prefix itself.
if(NOT DEFINED QT6_INSTALL_PLUGINS)
    get_target_property(QT6_INSTALL_PLUGINS Qt6::Core QT_INSTALL_PLUGINS)
    if(NOT QT6_INSTALL_PLUGINS)
        set(QT6_INSTALL_PLUGINS "${KDE_INSTALL_FULL_LIBDIR}/qt6/plugins")
    endif()
endif()
# The Qt property can be prefix-relative; the uninstall script needs an
# absolute path (matching how install() resolves relative DESTINATIONs).
if(IS_ABSOLUTE "${QT6_INSTALL_PLUGINS}")
    set(PZ_UNINSTALL_QT_PLUGINS "${QT6_INSTALL_PLUGINS}")
else()
    set(PZ_UNINSTALL_QT_PLUGINS "${CMAKE_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}")
endif()
configure_file(
    "${CMAKE_SOURCE_DIR}/cmake/uninstall.cmake.in"
    "${CMAKE_BINARY_DIR}/cmake_uninstall.cmake"
    @ONLY
)

add_custom_target(uninstall
    COMMAND ${CMAKE_COMMAND} -P ${CMAKE_BINARY_DIR}/cmake_uninstall.cmake
    COMMENT "Uninstalling PlasmaZones..."
)

# Build/install only installs files. Enabling the daemon, refreshing sycoca/KWin,
# and user-facing messages are handled by packaging (Arch .install, Debian postinst, RPM %post).

# Qt's WrapVulkanHeaders backs the QVulkanInstance Vulkan-backend support, which
# is guarded throughout with #if QT_CONFIG(vulkan); it stays OPTIONAL here so that
# backend degrades gracefully when absent.
# NOTE: this does NOT make the whole build Vulkan-optional. The dma-buf thumbnail
# daemon path hard-requires the Vulkan SDK via find_package(Vulkan REQUIRED) in
# plasmazones/src/CMakeLists.txt (dmabuftextureprovider.cpp includes <vulkan/vulkan.h>
# unconditionally), so a daemon build without the Vulkan SDK fails at configure time.
# Packaging specs (PKGBUILD, debian/control, rpm .spec, nix) already list Vulkan as a
# hard BuildRequires, so distribution packages are unaffected.
set_package_properties(WrapVulkanHeaders PROPERTIES TYPE OPTIONAL)

# Feature summary (REQUIRED + OPTIONAL only; RUNTIME hidden to reduce noise)
feature_summary(WHAT REQUIRED_PACKAGES_FOUND REQUIRED_PACKAGES_NOT_FOUND
                     OPTIONAL_PACKAGES_FOUND OPTIONAL_PACKAGES_NOT_FOUND
                FATAL_ON_MISSING_REQUIRED_PACKAGES)

include(cmake/PhosphorCPack.cmake)
