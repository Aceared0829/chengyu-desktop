cmake_minimum_required(VERSION 3.16)
project(chengyu-appearance LANGUAGES CXX)

include(GNUInstallDirs)
find_package(Qt6 REQUIRED COMPONENTS DBus Widgets QuickWidgets)
find_package(KF6WindowSystem CONFIG REQUIRED)
find_package(KF6Config CONFIG REQUIRED)
find_package(KF6ColorScheme CONFIG REQUIRED)

set(CMAKE_AUTOMOC ON)
add_library(chengyuappearance MODULE plugin.cpp style.cpp)
target_compile_features(chengyuappearance PRIVATE cxx_std_17)
target_link_libraries(chengyuappearance PRIVATE Qt6::DBus Qt6::Widgets Qt6::QuickWidgets KF6::ColorScheme KF6::ConfigCore KF6::WindowSystem)
install(TARGETS chengyuappearance LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/plugins/styles")

include(controls.cmake)
install(FILES ${chengyu_controls} DESTINATION "${CMAKE_INSTALL_LIBDIR}/qml/Chengyu")
