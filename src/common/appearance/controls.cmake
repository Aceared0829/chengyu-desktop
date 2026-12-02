# SPDX-License-Identifier: GPL-2.0-or-later

set(chengyu_controls_dir "${CMAKE_CURRENT_LIST_DIR}/qml/Chengyu")
set(chengyu_controls
    "${chengyu_controls_dir}/qmldir"
    "${chengyu_controls_dir}/ComboBox.qml"
    "${chengyu_controls_dir}/Menu.qml"
    "${chengyu_controls_dir}/GlassBackdrop.qml"
    "${chengyu_controls_dir}/SidebarSurface.qml"
    "${chengyu_controls_dir}/SidebarRowBackground.qml"
    "${CMAKE_CURRENT_BINARY_DIR}/Material.qml"
)

set(glass_material "${CMAKE_CURRENT_LIST_DIR}/../../../defaults/appearance/glass.ini")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${glass_material}")
file(STRINGS "${glass_material}" material_entries REGEX "^(Tint|LightTint|DialogOpacity|PopupOpacity|EdgeOnDark|EdgeOnLight|EdgeOpacity|Sidebar[A-Za-z]+)=")
foreach(entry IN LISTS material_entries)
    string(REGEX MATCH "^([^=]+)=(.*)$" match "${entry}")
    set("${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}")
endforeach()
foreach(tint IN ITEMS Tint LightTint)
    string(REPLACE "," "/255, " "${tint}" "${${tint}}")
    string(APPEND "${tint}" "/255")
endforeach()
configure_file("${chengyu_controls_dir}/Material.qml.in" Material.qml @ONLY)
