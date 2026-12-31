cmake_minimum_required(VERSION 3.21)

project(Gravity
    VERSION 0.1.0
    DESCRIPTION "A glassmorphism / Windows XP remastered desktop shell for Wayland"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

include(CTest)
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Network DBus Svg Concurrent Xml)
if(BUILD_TESTING)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
endif()
qt_standard_project_setup(REQUIRES 6.5)

# ---------------------------------------------------------------------------
# Optional wlr-layer-shell integration (LayerShellQt, used by KWin/Sway/etc.)
# ---------------------------------------------------------------------------
find_package(LayerShellQt QUIET)

# ---------------------------------------------------------------------------
# Wayland client + foreign-toplevel-management protocol
# ---------------------------------------------------------------------------
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(WAYLAND_CLIENT QUIET IMPORTED_TARGET wayland-client)
endif()

find_program(WAYLAND_SCANNER_EXECUTABLE wayland-scanner)
find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session)
find_package(Python3 COMPONENTS Interpreter QUIET)

set(STELLAR_HAVE_FOREIGN_TOPLEVEL 0)
set(STELLAR_FT_HEADER "")
set(STELLAR_FT_SOURCE "")

if(WAYLAND_CLIENT_FOUND AND WAYLAND_SCANNER_EXECUTABLE)
    set(FT_XML "${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-foreign-toplevel-management-unstable-v1.xml")
    set(FT_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
    set(STELLAR_FT_HEADER "${FT_GEN_DIR}/wlr-foreign-toplevel-management-unstable-v1-client-protocol.h")
    set(STELLAR_FT_SOURCE "${FT_GEN_DIR}/wlr-foreign-toplevel-management-unstable-v1-protocol.c")
    file(MAKE_DIRECTORY "${FT_GEN_DIR}")

    add_custom_command(
        OUTPUT "${STELLAR_FT_HEADER}"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" client-header "${FT_XML}" "${STELLAR_FT_HEADER}"
        DEPENDS "${FT_XML}"
        COMMENT "Generating Wayland client header (foreign-toplevel-management)"
        VERBATIM)

    add_custom_command(
        OUTPUT "${STELLAR_FT_SOURCE}"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" private-code "${FT_XML}" "${STELLAR_FT_SOURCE}"
        DEPENDS "${FT_XML}"
        COMMENT "Generating Wayland protocol code (foreign-toplevel-management)"
        VERBATIM)

    set(STELLAR_HAVE_FOREIGN_TOPLEVEL 1)
    message(STATUS "Gravity: foreign-toplevel-management enabled")
else()
    message(WARNING
        "Gravity: libwayland-client or wayland-scanner not found. "
        "The taskbar will compile as an empty model.")
endif()

# ---------------------------------------------------------------------------
# ext-workspace-v1: escritorios reales del compositor (sin simulación)
# ---------------------------------------------------------------------------
set(STELLAR_HAVE_EXT_WORKSPACE 0)
set(STELLAR_EW_HEADER "")
set(STELLAR_EW_SOURCE "")
set(EW_XML "/usr/share/wayland-protocols/staging/ext-workspace/ext-workspace-v1.xml")

if(WAYLAND_CLIENT_FOUND AND WAYLAND_SCANNER_EXECUTABLE AND EXISTS "${EW_XML}")
    set(EW_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
    set(STELLAR_EW_HEADER "${EW_GEN_DIR}/ext-workspace-v1-client-protocol.h")
    set(STELLAR_EW_SOURCE "${EW_GEN_DIR}/ext-workspace-v1-protocol.c")
    file(MAKE_DIRECTORY "${EW_GEN_DIR}")

    add_custom_command(
        OUTPUT "${STELLAR_EW_HEADER}"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" client-header "${EW_XML}" "${STELLAR_EW_HEADER}"
        DEPENDS "${EW_XML}"
        COMMENT "Generating Wayland client header (ext-workspace-v1)"
        VERBATIM)
    add_custom_command(
        OUTPUT "${STELLAR_EW_SOURCE}"
        COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" private-code "${EW_XML}" "${STELLAR_EW_SOURCE}"
        DEPENDS "${EW_XML}"
        COMMENT "Generating Wayland protocol code (ext-workspace-v1)"
        VERBATIM)

    set(STELLAR_HAVE_EXT_WORKSPACE 1)
    message(STATUS "Gravity Classic: ext-workspace-v1 enabled")
else()
    message(WARNING
        "Gravity Classic: ext-workspace-v1 no disponible; el selector de escritorios se deshabilitará.")
endif()

# ---------------------------------------------------------------------------
# Shared C++ backend
# ---------------------------------------------------------------------------
set(STELLAR_COMMON_SOURCES
    src/common/classicconfig.h
    src/common/performancemonitor.cpp
    src/common/performancemonitor.h
    src/common/workspacemodel.cpp
    src/common/workspacemodel.h
    src/common/xdgautostartmodel.cpp
    src/common/xdgautostartmodel.h
    src/common/shellsurface.cpp
    src/common/shellsurface.h
    src/common/desktopentrymodel.cpp
    src/common/desktopentrymodel.h
    src/common/desktopiconmodel.cpp
    src/common/desktopiconmodel.h
    src/common/desktopfileactions.cpp
    src/common/desktopfileactions.h
    src/common/applauncher.cpp
    src/common/pinnedapps.cpp
    src/common/applauncher.h
    src/common/filemanager.cpp
    src/common/filemanager.h
    src/common/launchenvironment.cpp
    src/common/launchenvironment.h
    src/common/systemactions.cpp
    src/common/systemactions.h
    src/common/devicescontroller.cpp
    src/common/devicescontroller.h
    src/common/defaultappscontroller.cpp
    src/common/defaultappscontroller.h
    src/common/notificationclient.cpp
    src/common/notificationclient.h
    src/common/notificationserver.cpp
    src/common/notificationserver.h
    src/common/systemstatus.cpp
    src/common/systemstatus.h
    src/common/clock.cpp
    src/common/clock.h
    src/common/storagemonitor.cpp
    src/common/storagemonitor.h
    src/common/weatherservice.cpp
    src/common/weatherservice.h
    src/common/systemhealth.cpp
    src/common/systemhealth.h
    src/common/systemmanager.cpp
    src/common/systemmanager.h
    src/common/wallpapersource.cpp
    src/common/wallpapersource.h
    src/common/sessioninfo.cpp
    src/common/sessionlocker.cpp
    src/gravitymenu/src/waylandsupport.cpp
    src/common/sessioninfo.h
    src/common/settingscontroller.cpp
    src/common/settingscontroller.h
    src/common/menuipc.cpp
    src/common/menuipc.h
    src/common/stellaripcclient.cpp
    src/common/stellaripcclient.h
    src/common/stellarwimconfigwidget.cpp
    src/common/stellarwimconfigwidget.h
    src/common/toplevelmodel.cpp
    src/common/toplevelmodel.h
    src/ui/stellarui.cpp
    src/ui/stellarui.h
    src/ui/glassdialog.cpp
    src/ui/glassdialog.h
)

if(STELLAR_HAVE_FOREIGN_TOPLEVEL)
    list(APPEND STELLAR_COMMON_SOURCES "${STELLAR_FT_SOURCE}" "${STELLAR_FT_HEADER}")
endif()

if(STELLAR_HAVE_EXT_WORKSPACE)
    list(APPEND STELLAR_COMMON_SOURCES "${STELLAR_EW_SOURCE}" "${STELLAR_EW_HEADER}")
endif()

add_library(stellar_common STATIC ${STELLAR_COMMON_SOURCES})

# Recursos propios del fork, compartidos por todos los ejecutables mediante
# stellar_common. Se usan rutas QRC con alias estables para no depender del
# directorio de instalación.
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/Apariencia/classicpapel/Classic.png"
    PROPERTY QT_RESOURCE_ALIAS "wallpaper-classic.png")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/Gravity-Classic.png"
    PROPERTY QT_RESOURCE_ALIAS "feather.png")
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/resources/photo-frame.svg"
    PROPERTY QT_RESOURCE_ALIAS "photo-frame.svg")
set(classic_menu_icons
    status/network-wireless status/network-wireless-offline status/audio-volume-high
    status/audio-volume-medium status/audio-volume-low status/audio-volume-muted
    status/notifications status/do-not-disturb status/bluetooth status/night-light
    devices/display devices/cpu devices/ram devices/disk
    categories/favorites categories/applications-all categories/applications-accessories
    places/folder-videos apps/web-browser categories/applications-office
    categories/applications-system categories/preferences-system actions/system-shutdown
    actions/search actions/system-lock-screen actions/system-log-out places/folder apps/utilities-terminal
    apps/accessories-text-editor apps/image-viewer apps/software-center apps/firefox)
foreach(level RANGE 0 100 10)
    list(APPEND classic_menu_icons status/battery-level-${level} status/battery-level-${level}-charging)
endforeach()
set_property(SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/src/resources/classic-lake.png" PROPERTY QT_RESOURCE_ALIAS "classic-lake.png")
foreach(icon IN LISTS classic_menu_icons)
    get_filename_component(alias "${icon}" NAME)
    set(file "${CMAKE_CURRENT_SOURCE_DIR}/Apariencia/Gravity-Classic/36x36/${icon}.png")
    set_property(SOURCE "${file}" PROPERTY QT_RESOURCE_ALIAS "${alias}")
    list(APPEND classic_menu_files "${file}")
endforeach()
qt_add_resources(stellar_common gravity_classic_assets
    PREFIX "/gravity-classic"
    FILES ${classic_menu_files} "${CMAKE_CURRENT_SOURCE_DIR}/src/resources/classic-lake.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/Apariencia/classicpapel/Classic.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/Gravity-Classic.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/resources/photo-frame.svg"
)

target_include_directories(stellar_common PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/common"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui"
)

if(STELLAR_HAVE_FOREIGN_TOPLEVEL OR STELLAR_HAVE_EXT_WORKSPACE)
    target_include_directories(stellar_common PUBLIC
        "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_link_libraries(stellar_common PUBLIC PkgConfig::WAYLAND_CLIENT)
endif()

target_compile_definitions(stellar_common PUBLIC
    STELLAR_HAVE_FOREIGN_TOPLEVEL=${STELLAR_HAVE_FOREIGN_TOPLEVEL}
    STELLAR_HAVE_EXT_WORKSPACE=${STELLAR_HAVE_EXT_WORKSPACE}
)

target_link_libraries(stellar_common PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::DBus
    Qt6::Concurrent
)

if(LayerShellQt_FOUND)
    target_link_libraries(stellar_common PUBLIC LayerShellQt::Interface)
    target_compile_definitions(stellar_common PUBLIC STELLAR_HAVE_LAYERSHELLQT=1)
    message(STATUS "Gravity: LayerShellQt ${LayerShellQt_VERSION} enabled")
else()
    target_compile_definitions(stellar_common PUBLIC STELLAR_HAVE_LAYERSHELLQT=0)
    message(WARNING
        "Gravity: LayerShellQt not found. The shell will fall back to "
        "regular floating windows. Install layer-shell-qt + liblayershellqtinterface-dev.")
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(stellar_common PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# StellarBackground
# ---------------------------------------------------------------------------
qt_add_executable(StellarBackground
    src/background/main.cpp
    src/background/desktopwindow.cpp
    src/background/desktopwindow.h
)
set_target_properties(StellarBackground PROPERTIES OUTPUT_NAME gravity-classic-background)
target_link_libraries(StellarBackground PRIVATE stellar_common Qt6::Widgets)

# ---------------------------------------------------------------------------
# Gravity — panel
#
# El menú Inicio es GravityMenu, un ejecutable independiente que se comunica
# con el panel por el socket gravitymenu-<uid>.
# ---------------------------------------------------------------------------
qt_add_executable(Gravity
    src/shell/main.cpp
    src/shell/modes.h
    src/panel/panelmode.cpp
    src/panel/panelwindow.cpp
    src/panel/panelwindow.h
)
set_target_properties(Gravity PROPERTIES OUTPUT_NAME gravity-classic-panel)
target_link_libraries(Gravity PRIVATE stellar_common Qt6::Widgets)

# El fork no instala alias sin prefijo: así no puede arrancar por accidente un
# binario del escritorio original desde los scripts de esta rama.
add_custom_command(TARGET Gravity POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E rm -f
        "$<TARGET_FILE_DIR:Gravity>/stellar-panel"
        "$<TARGET_FILE_DIR:Gravity>/stellar-gravity"
        "$<TARGET_FILE_DIR:Gravity>/stellar-menu"
        "$<TARGET_FILE_DIR:Gravity>/gravity"
    VERBATIM
)

# ---------------------------------------------------------------------------
# GravityMenu — menú Inicio (proceso independiente)
# ---------------------------------------------------------------------------
qt_add_executable(GravityMenu
    src/gravitymenu/src/main.cpp
    src/gravitymenu/src/menuwindow.cpp
    src/gravitymenu/src/menuwindow.h
    src/gravitymenu/src/appcontroller.cpp
    src/gravitymenu/src/appcontroller.h
    src/gravitymenu/src/appmodel.cpp
    src/gravitymenu/src/appmodel.h
    src/gravitymenu/src/desktopentry.cpp
    src/gravitymenu/src/desktopentry.h
    src/gravitymenu/src/filesearchmodel.cpp
    src/gravitymenu/src/filesearchmodel.h
    src/gravitymenu/src/mimeapps.cpp
    src/gravitymenu/src/mimeapps.h
    src/gravitymenu/src/powermanager.cpp
    src/gravitymenu/src/powermanager.h
    src/gravitymenu/src/systemintegration.cpp
    src/gravitymenu/src/systemintegration.h
    src/gravitymenu/src/waylandsupport.h
)
set_target_properties(GravityMenu PROPERTIES OUTPUT_NAME gravity-classic-menu)
target_include_directories(GravityMenu PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/gravitymenu/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/common")
target_link_libraries(GravityMenu PRIVATE
    stellar_common
    Qt6::Widgets
    Qt6::Svg
    Qt6::Concurrent
    Qt6::DBus
)

if(WAYLAND_CLIENT_FOUND)
    target_link_libraries(stellar_common PRIVATE PkgConfig::WAYLAND_CLIENT)
    target_compile_definitions(stellar_common PRIVATE HAVE_WAYLAND_CLIENT=1)
    target_link_libraries(GravityMenu PRIVATE PkgConfig::WAYLAND_CLIENT)
    target_compile_definitions(GravityMenu PRIVATE HAVE_WAYLAND_CLIENT=1)
endif()

if(LayerShellQt_FOUND)
    target_link_libraries(GravityMenu PRIVATE LayerShellQt::Interface)
    target_compile_definitions(GravityMenu PRIVATE HAVE_LAYERSHELLQT=1)
endif()

qt_add_resources(GravityMenu "gravitymenu_assets"
    PREFIX "/"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/src/gravitymenu"
    FILES
        src/gravitymenu/resources/icons/internet.svg
        src/gravitymenu/resources/icons/mail.svg
        src/gravitymenu/resources/icons/gallery.svg
        src/gravitymenu/resources/icons/music.svg
        src/gravitymenu/resources/icons/settings.svg
        src/gravitymenu/resources/icons/help.svg
        src/gravitymenu/resources/icons/documents.svg
        src/gravitymenu/resources/icons/computer.svg
        src/gravitymenu/resources/icons/controlpanel.svg
        src/gravitymenu/resources/icons/network.svg
        src/gravitymenu/resources/icons/printer.svg
        src/gravitymenu/resources/icons/search.svg
        src/gravitymenu/resources/icons/run.svg
        src/gravitymenu/resources/icons/shutdown.svg
        src/gravitymenu/resources/icons/restart.svg
        src/gravitymenu/resources/icons/suspend.svg
        src/gravitymenu/resources/icons/logout.svg
        src/gravitymenu/resources/icons/arrow-right.svg
        src/gravitymenu/resources/icons/arrow-left.svg
        src/gravitymenu/resources/icons/arrow-up.svg
        src/gravitymenu/resources/icons/arrow-down.svg
        src/gravitymenu/resources/icons/folder.svg
        src/gravitymenu/resources/icons/app.svg
        src/gravitymenu/resources/icons/avatar.svg
        src/gravitymenu/resources/icons/gravitymenu.svg
)

# ---------------------------------------------------------------------------
# StellarSettings
# ---------------------------------------------------------------------------
qt_add_executable(StellarSettings
    src/Stellar-Settings/stellar-settings-main.cpp
    src/Stellar-Settings/stellar-settings-core.cpp
    src/Stellar-Settings/stellar-settings-core.h
    src/Stellar-Settings/stellar-settings.cpp
    src/Stellar-Settings/stellar-settings.h
)
set_target_properties(StellarSettings PROPERTIES OUTPUT_NAME gravity-classic-settings)
find_library(STELLAR_SETTINGS_XCB_LIBRARY xcb REQUIRED)
target_link_libraries(StellarSettings PRIVATE stellar_common Qt6::Widgets Qt6::Xml Qt6::Concurrent ${STELLAR_SETTINGS_XCB_LIBRARY})
add_custom_command(TARGET StellarSettings POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Stellar-Settings/icons" "$<TARGET_FILE_DIR:StellarSettings>/icons"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Stellar-Settings/stellarbox.qss" "$<TARGET_FILE_DIR:StellarSettings>/stellarbox.qss")

# ---------------------------------------------------------------------------
# Stellar WiM Settings — aplicación gráfica independiente del compositor
# ---------------------------------------------------------------------------
qt_add_executable(StellarWimSettings
    src/stellar-wim-settings/main.cpp
)
set_target_properties(StellarWimSettings PROPERTIES OUTPUT_NAME gravity-classic-wim-settings)
target_link_libraries(StellarWimSettings PRIVATE stellar_common Qt6::Widgets)

# ---------------------------------------------------------------------------
# StellarWidgets
# ---------------------------------------------------------------------------
qt_add_executable(StellarWidgets
    src/widgets/main.cpp
    src/widgets/widgetswindow.cpp
    src/widgets/widgetswindow.h
)
set_target_properties(StellarWidgets PROPERTIES OUTPUT_NAME gravity-classic-widgets)
target_link_libraries(StellarWidgets PRIVATE stellar_common Qt6::Widgets Qt6::Svg)

# ---------------------------------------------------------------------------
# StellarLock
# ---------------------------------------------------------------------------
qt_add_executable(StellarLock
    src/lock/main.cpp
)
set_target_properties(StellarLock PROPERTIES OUTPUT_NAME gravity-classic-lock)
target_link_libraries(StellarLock PRIVATE stellar_common Qt6::Core)

# ---------------------------------------------------------------------------
# StellarNotifications (demonio D-Bus)
# ---------------------------------------------------------------------------
qt_add_executable(StellarNotifications
    src/notifications/main.cpp
)
set_target_properties(StellarNotifications PROPERTIES OUTPUT_NAME gravity-classic-notifications)
target_link_libraries(StellarNotifications PRIVATE stellar_common Qt6::Core Qt6::DBus)

# ---------------------------------------------------------------------------
# Install
# ---------------------------------------------------------------------------
install(TARGETS StellarBackground Gravity GravityMenu StellarWidgets StellarSettings StellarWimSettings StellarLock StellarNotifications
    RUNTIME DESTINATION bin)
install(DIRECTORY src/Stellar-Settings/icons/ DESTINATION share/gravity-classic/icons)
install(FILES src/Stellar-Settings/stellarbox.qss DESTINATION share/gravity-classic)

# No se eliminan ni sobrescriben binarios del escritorio original.
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/src/gravitymenu/data/gravitymenu.desktop"
    DESTINATION share/applications RENAME gravity-classic-menu.desktop)
install(FILES src/widgets/gravity-classic-widgets.desktop
              src/Stellar-Settings/gravity-classic-settings.desktop
    DESTINATION share/applications)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/src/stellar-wim-settings/stellar-wim-settings.desktop"
    DESTINATION share/applications RENAME gravity-classic-wim-settings.desktop)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/src/gravitymenu/resources/icons/gravitymenu.svg"
    DESTINATION share/icons/hicolor/scalable/apps RENAME gravity-classic.svg)

install(PROGRAMS scripts/run-stellar.sh DESTINATION bin RENAME gravity-classic-run)
install(PROGRAMS scripts/stellar-ui DESTINATION bin RENAME gravity-classic-ui)
install(PROGRAMS scripts/stellar-session-labwc DESTINATION bin RENAME gravity-classic-session-labwc)
install(PROGRAMS scripts/stellar-session-wim DESTINATION bin RENAME gravity-classic-session-wim)

# Tema de iconos propio. No se instalan DamaDamas ni "gravity papel": no están
# presentes en este fork y el fondo se sirve como recurso QRC.
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Apariencia/Gravity-Classic"
    DESTINATION share/icons USE_SOURCE_PERMISSIONS)

install(PROGRAMS autostart-labwc.sh DESTINATION bin RENAME gravity-classic-autostart)

# Pruebas (CTest) -----------------------------------------------------------
if(BUILD_TESTING)
function(gravity_classic_test name source)
    qt_add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE stellar_common Qt6::Test Qt6::Core Qt6::Widgets)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()
gravity_classic_test(test_performancemonitor tests/test_performancemonitor.cpp)
gravity_classic_test(test_xdgautostartmodel tests/test_xdgautostartmodel.cpp)
gravity_classic_test(test_settingsisolation tests/test_settingsisolation.cpp)
gravity_classic_test(test_desktopfileactions tests/test_desktopfileactions.cpp)
gravity_classic_test(test_ipcprefixes tests/test_ipcprefixes.cpp)
gravity_classic_test(test_clockformat tests/test_clockformat.cpp)
gravity_classic_test(test_pinnedapps tests/test_pinnedapps.cpp)
target_sources(test_pinnedapps PRIVATE src/gravitymenu/src/desktopentry.cpp)
if(Python3_Interpreter_FOUND)
    add_test(NAME test_menu_ipc
             COMMAND ${Python3_EXECUTABLE}
                     "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test-menu-ipc.py"
                     --menu $<TARGET_FILE:GravityMenu>)
    set_tests_properties(test_menu_ipc PROPERTIES
                         ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()
# Pruebas de humo de las sesiones: no necesitan servidor gráfico y verifican
# que el autostart escribe solo en el perfil aislado del fork.
add_test(NAME test_session_labwc
         COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test-labwc.sh")
add_test(NAME test_session_wim
         COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test-stellar-wim.sh")
if(Python3_Interpreter_FOUND AND DBUS_RUN_SESSION_EXECUTABLE)
    add_test(NAME test_dbus_integration
             COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} --
                     ${Python3_EXECUTABLE}
                     "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test-dbus-integration.py"
                     --panel $<TARGET_FILE:Gravity>
                     --notifications $<TARGET_FILE:StellarNotifications>)
    set_tests_properties(test_dbus_integration PROPERTIES
                         SKIP_RETURN_CODE 77 TIMEOUT 45)
endif()
endif()

# ---------------------------------------------------------------------------
# Summary
# ---------------------------------------------------------------------------
message(STATUS "Gravity configuration:")
message(STATUS "  Qt version ............ ${Qt6_VERSION}")
message(STATUS "  LayerShellQt .......... ${LayerShellQt_FOUND}")
message(STATUS "  foreign-toplevel ...... ${STELLAR_HAVE_FOREIGN_TOPLEVEL}")
message(STATUS "  Build type ............ ${CMAKE_BUILD_TYPE}")
