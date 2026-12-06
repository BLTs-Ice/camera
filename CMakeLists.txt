cmake_minimum_required(VERSION 3.21)
project(omacam LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)
# The video file is written with FFmpeg's libraries, and the microphone is
# heard through PipeWire.
find_package(PkgConfig REQUIRED)
pkg_check_modules(media REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libpipewire-0.3)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB omacam_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM omacam_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(omacam_core STATIC ${omacam_sources})
target_include_directories(omacam_core PUBLIC src)
target_link_libraries(omacam_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus PkgConfig::media)
target_compile_options(omacam_core PUBLIC -Wall -Wextra)

add_executable(omacam src/main.cpp src/resources.qrc)
target_link_libraries(omacam PRIVATE omacam_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(omacam_tests tests/omacam_tests.cpp src/resources.qrc)
target_link_libraries(omacam_tests PRIVATE omacam_core Qt6::Test)
add_test(NAME omacam_tests COMMAND omacam_tests)
set_tests_properties(omacam_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS omacam RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/omacam.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/omacam.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/omacam)
