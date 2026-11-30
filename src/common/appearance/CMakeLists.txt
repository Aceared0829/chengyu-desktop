cmake_minimum_required(VERSION 3.16)
project(chengyu-appearance LANGUAGES CXX)

include(GNUInstallDirs)
find_package(Qt6 REQUIRED COMPONENTS Widgets QuickWidgets)
find_package(Qt6ShaderToolsTools REQUIRED)
find_package(KF6WindowSystem CONFIG REQUIRED)
find_package(KF6Config CONFIG REQUIRED)
find_package(KF6ColorScheme CONFIG REQUIRED)

set(CMAKE_AUTOMOC ON)
add_library(chengyuappearance MODULE style.cpp)
target_compile_features(chengyuappearance PRIVATE cxx_std_17)
target_link_libraries(chengyuappearance PRIVATE Qt6::Widgets Qt6::QuickWidgets KF6::ColorScheme KF6::ConfigCore KF6::WindowSystem)
install(TARGETS chengyuappearance LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/plugins/styles")

set(glass_material "${CMAKE_CURRENT_SOURCE_DIR}/../../../defaults/appearance/glass.ini")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${glass_material}")
file(STRINGS "${glass_material}" material_entries REGEX "^(Tint|LightTint|Opacity)=")
foreach(entry IN LISTS material_entries)
    string(REGEX MATCH "^([^=]+)=(.*)$" match "${entry}")
    set("${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}")
endforeach()
foreach(tint IN ITEMS Tint LightTint)
    string(REPLACE "," "/255, " "${tint}" "${${tint}}")
    string(APPEND "${tint}" "/255")
endforeach()
configure_file(qml/Chengyu/Material.qml.in Material.qml @ONLY)

set(glass_shader "${CMAKE_CURRENT_BINARY_DIR}/glass.frag.qsb")
add_custom_command(OUTPUT "${glass_shader}"
    COMMAND Qt6::qsb --glsl "100 es,120,150" -o "${glass_shader}" "${CMAKE_CURRENT_SOURCE_DIR}/qml/Chengyu/glass.frag"
    DEPENDS qml/Chengyu/glass.frag
    VERBATIM)
add_custom_target(chengyuglassshader ALL DEPENDS "${glass_shader}")
install(FILES "${glass_shader}" "${CMAKE_CURRENT_BINARY_DIR}/Material.qml" qml/Chengyu/qmldir qml/Chengyu/ComboBox.qml
    qml/Chengyu/Menu.qml qml/Chengyu/GlassBackdrop.qml DESTINATION "${CMAKE_INSTALL_LIBDIR}/qml/Chengyu")
