# SPDX-License-Identifier: GPL-2.0-or-later

pkg_check_modules(ProxyYaml REQUIRED IMPORTED_TARGET yaml-0.1)

add_library(chengyu_mihomo_config STATIC mihomoconfig.cpp)
set_target_properties(chengyu_mihomo_config PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(chengyu_mihomo_config PUBLIC Qt6::Core Qt6::Network PRIVATE PkgConfig::ProxyYaml)

add_executable(chengyu-proxy-service mihomoservice.cpp)
target_link_libraries(chengyu-proxy-service PRIVATE chengyu_mihomo_config Qt6::DBus Qt6::Network KF6::ConfigCore KF6::KIOCore)
target_compile_definitions(chengyu-proxy-service PRIVATE
    CHENGYU_MIHOMO_PATH="${KDE_INSTALL_FULL_LIBEXECDIR}/chengyu-mihomo")
install(TARGETS chengyu-proxy-service DESTINATION ${KDE_INSTALL_LIBEXECDIR})
configure_file(org.chengyu.Proxy.service.in org.chengyu.Proxy.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.chengyu.Proxy.service DESTINATION ${KDE_INSTALL_DBUSSERVICEDIR})
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PolkitQt6-1 REQUIRED)
    add_executable(chengyu-tun-helper tunhelper.cpp)
    target_link_libraries(chengyu-tun-helper PRIVATE Qt6::DBus PolkitQt6-1::Core)
    install(TARGETS chengyu-tun-helper DESTINATION ${KDE_INSTALL_LIBEXECDIR})
    configure_file(chengyu-proxy.service.in chengyu-proxy.service @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/chengyu-proxy.service DESTINATION ${KDE_INSTALL_SYSTEMDUSERUNITDIR})
    configure_file(chengyu-proxy-autostart.desktop.in chengyu-proxy-autostart.desktop @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/chengyu-proxy-autostart.desktop DESTINATION ${KDE_INSTALL_AUTOSTARTDIR})
    configure_file(chengyu-tun.service.in chengyu-tun.service @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/chengyu-tun.service DESTINATION ${KDE_INSTALL_SYSTEMDUNITDIR}/system)
    configure_file(org.chengyu.ProxyTun.service.in org.chengyu.ProxyTun.service @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.chengyu.ProxyTun.service DESTINATION ${KDE_INSTALL_DBUSSYSTEMSERVICEDIR})
    install(FILES org.chengyu.ProxyTun.conf DESTINATION ${KDE_INSTALL_DATADIR}/dbus-1/system.d)
    install(FILES org.chengyu.proxy.tun.policy DESTINATION ${KDE_INSTALL_DATADIR}/polkit-1/actions)
endif()

kcoreaddons_add_plugin(kcm_proxy SOURCES proxy.cpp mihomopage.cpp INSTALL_NAMESPACE "plasma/kcms/systemsettings_qwidgets")
kcmutils_generate_desktop_file(kcm_proxy)

target_link_libraries(kcm_proxy PRIVATE
    Qt6::Network
    Qt6::DBus
    Qt6::Widgets
    chengyu_mihomo_config
    KF6::ConfigCore
    KF6::I18n
    KF6::KCMUtils
    KF6::KIOCore
    KF6::WindowSystem
)
