cmake_minimum_required(VERSION 3.16)
project(stellar-settings VERSION 0.2.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Qt
find_package(Qt6 REQUIRED COMPONENTS Widgets Gui Core DBus Xml Concurrent)

# XCB (usado por stellar-settings-core para detectar WM / X11)
find_library(XCB_LIBRARY xcb REQUIRED)
set(STELLARBOX_XCB_LIBS ${XCB_LIBRARY})

find_library(XCB_SCREENSAVER_LIBRARY xcb-screensaver)
if(XCB_SCREENSAVER_LIBRARY)
    list(APPEND STELLARBOX_XCB_LIBS ${XCB_SCREENSAVER_LIBRARY})
    add_compile_definitions(STELLARBOX_HAVE_XCB_SCREENSAVER=1)
endif()

find_library(XCB_KEYSYMS_LIBRARY xcb-keysyms)
if(XCB_KEYSYMS_LIBRARY)
    list(APPEND STELLARBOX_XCB_LIBS ${XCB_KEYSYMS_LIBRARY})
    add_compile_definitions(STELLARBOX_HAVE_XCB_KEYSYMS=1)
endif()

set(STELLAR_SETTINGS_SOURCES
    stellar-settings-main.cpp
    stellar-settings-core.cpp
    stellar-settings.cpp
)

add_executable(stellar-settings ${STELLAR_SETTINGS_SOURCES})

set_target_properties(stellar-settings PROPERTIES
    AUTOMOC ON
    AUTOUIC ON
    AUTORCC ON
)

target_include_directories(stellar-settings PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}
)

target_link_libraries(stellar-settings PRIVATE
    Qt6::Widgets
    Qt6::Gui
    Qt6::Core
    Qt6::DBus
    Qt6::Xml
    Qt6::Concurrent
    ${STELLARBOX_XCB_LIBS}
)

# Copiar recursos al directorio de build para poder ejecutar sin instalar
add_custom_command(TARGET stellar-settings POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/icons ${CMAKE_BINARY_DIR}/icons
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_SOURCE_DIR}/packaging/stellarbox.qss ${CMAKE_BINARY_DIR}/stellarbox.qss
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_SOURCE_DIR}/stellarbox.qss ${CMAKE_BINARY_DIR}/stellarbox.qss
    COMMENT "Copiando iconos y QSS al build"
)

install(TARGETS stellar-settings RUNTIME DESTINATION bin)
install(DIRECTORY icons/ DESTINATION share/stellar-settings/icons)
install(FILES packaging/stellarbox.qss DESTINATION share/stellar-settings)
