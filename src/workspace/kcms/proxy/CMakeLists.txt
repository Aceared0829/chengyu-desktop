# SPDX-License-Identifier: GPL-2.0-or-later

kcoreaddons_add_plugin(kcm_proxy SOURCES proxy.cpp INSTALL_NAMESPACE "plasma/kcms/systemsettings_qwidgets")
kcmutils_generate_desktop_file(kcm_proxy)

target_link_libraries(kcm_proxy PRIVATE
    Qt6::Network
    Qt6::Widgets
    KF6::ConfigCore
    KF6::I18n
    KF6::KCMUtils
    KF6::KIOCore
)
