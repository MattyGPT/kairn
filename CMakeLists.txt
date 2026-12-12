cmake_minimum_required(VERSION 3.21)
project(kairn VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 Svg DBus Test)

# 1. kairn_engine: Core-only headless engine (strictly NO Qt6::Gui/Qml/Quick).
file(GLOB kairn_engine_sources CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h)
add_library(kairn_engine STATIC ${kairn_engine_sources})
target_include_directories(kairn_engine PUBLIC src src/core)
target_link_libraries(kairn_engine PUBLIC Qt6::Core Qt6::Network Qt6::DBus)
target_compile_options(kairn_engine PUBLIC -Wall -Wextra)

# 2. kairn-helper: Privileged/user JSON-RPC broker linking ONLY kairn_engine (zero GUI libs).
file(GLOB kairn_helper_sources CONFIGURE_DEPENDS src/helper/*.cpp src/helper/*.h)
add_executable(kairn-helper ${kairn_helper_sources})
target_link_libraries(kairn-helper PRIVATE kairn_engine)
target_compile_options(kairn-helper PRIVATE -Wall -Wextra)

# 3. kairn_ui: GUI library linking kairn_engine + Qt Quick/Gui/Svg modules.
file(GLOB kairn_ui_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM kairn_ui_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(kairn_ui STATIC ${kairn_ui_sources})
target_include_directories(kairn_ui PUBLIC src src/core)
target_link_libraries(kairn_ui PUBLIC
  kairn_engine
  Qt6::Gui
  Qt6::Qml
  Qt6::Quick
  Qt6::QuickControls2
  Qt6::Svg
)
target_compile_options(kairn_ui PUBLIC -Wall -Wextra)

# 4. kairn: Main GUI + CLI application executable.
add_executable(kairn src/main.cpp src/resources.qrc)
target_link_libraries(kairn PRIVATE kairn_ui)

# Offscreen test suite (3 registered CTest targets).
enable_testing()

add_executable(kairn_unit_tests tests/unit_tests.cpp src/resources.qrc)
target_link_libraries(kairn_unit_tests PRIVATE kairn_ui Qt6::Test)
add_test(NAME kairn_unit_tests COMMAND kairn_unit_tests)
set_tests_properties(kairn_unit_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

add_executable(kairn_integration_tests
  tests/integration_tests.cpp
  tests/hermetic_repo.cpp
  tests/hermetic_repo.h
)
target_link_libraries(kairn_integration_tests PRIVATE kairn_ui Qt6::Test)
target_compile_definitions(kairn_integration_tests PRIVATE
  KAIRN_HELPER_BUILD_PATH="$<TARGET_FILE:kairn-helper>"
)
add_dependencies(kairn_integration_tests kairn-helper)
add_test(NAME kairn_integration_tests COMMAND kairn_integration_tests)
set_tests_properties(kairn_integration_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

add_executable(kairn_ui_tests tests/ui_tests.cpp src/resources.qrc)
target_link_libraries(kairn_ui_tests PRIVATE kairn_ui Qt6::Test)
add_test(NAME kairn_ui_tests COMMAND kairn_ui_tests)
set_tests_properties(kairn_ui_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# Install rules (`cmake --install build --prefix ~/.local` or `/usr` in packaging).
# kairn-helper is installed to lib/kairn/kairn-helper so system installs match
# /usr/lib/kairn/kairn-helper in share/org.kairn.helper.policy.
include(GNUInstallDirs)
install(TARGETS kairn RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS kairn-helper RUNTIME DESTINATION lib/kairn)
install(FILES share/kairn.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/kairn.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES share/org.kairn.helper.policy DESTINATION ${CMAKE_INSTALL_DATADIR}/polkit-1/actions)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/kairn)
