cmake_minimum_required(VERSION 3.16)
project(chengyu-terminal-style LANGUAGES CXX)

include(GNUInstallDirs)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(KF6WindowSystem CONFIG REQUIRED)

set(CMAKE_AUTOMOC ON)
add_library(chengyuterminalstyle MODULE terminalstyle.cpp)
target_compile_features(chengyuterminalstyle PRIVATE cxx_std_17)
target_link_libraries(chengyuterminalstyle PRIVATE Qt6::Widgets KF6::WindowSystem)
install(TARGETS chengyuterminalstyle LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/plugins/styles")
