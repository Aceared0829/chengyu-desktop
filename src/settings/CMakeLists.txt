
# SPDX-License-Identifier: GPL-2.0-or-later

cmake_minimum_required(VERSION 3.20)
project(chengyu-systemsettings VERSION 6.8.3 LANGUAGES CXX)

find_package(ECM 6.30 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH "${ECM_MODULE_PATH}")
include(GNUInstallDirs)
include(ECMQmlModule)
include(ECMQtDeclareLoggingCategory)

find_package(Qt6 6.11 REQUIRED COMPONENTS DBus Widgets Quick Qml QuickWidgets QuickControls2)
find_package(KF6 6.30 REQUIRED COMPONENTS
    Auth ColorScheme Config CoreAddons Crash DBusAddons GuiAddons I18n IconThemes ItemModels
    ItemViews KCMUtils KIO Service WidgetsAddons WindowSystem XmlGui)
find_package(PlasmaActivities 6.8 REQUIRED)

set(CMAKE_AUTOMOC ON)

add_library(systemsettings_debug STATIC)
target_link_libraries(systemsettings_debug Qt::Core)
ecm_qt_declare_logging_category(systemsettings_debug
    HEADER systemsettings_app_debug.h
    IDENTIFIER SYSTEMSETTINGS_APP_LOG
    CATEGORY_NAME org.kde.systemsettings.app
    DESCRIPTION "systemsettings"
)

add_executable(systemsettings)
set_target_properties(systemsettings PROPERTIES OUTPUT_NAME chengyu-systemsettings)
target_compile_features(systemsettings PRIVATE cxx_std_20)
target_include_directories(systemsettings PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
ecm_add_qml_module(systemsettings URI org.kde.systemsettings GENERATE_PLUGIN_SOURCE)

ki18n_wrap_ui(systemsettings externalModule.ui)

target_sources(systemsettings PRIVATE
    AboutSystemModule.cpp
    AboutSystemModule.h
    main.cpp
    SettingsBase.cpp
    SettingsBase.h
    SidebarMode.cpp
    SidebarMode.h
    ExternalAppModule.cpp
    ExternalAppModule.h
    kcmmetadatahelpers.h
    MenuItem.cpp
    MenuItem.h
    MenuModel.cpp
    MenuModel.h
    MenuProxyModel.cpp
    MenuProxyModel.h
    ModuleView.cpp
    ModuleView.h
    ../common/appearance/sidebar.cpp
    ../common/appearance/style.cpp
    ../common/settings/themepreviewwatcher.h
)

ecm_target_qml_sources(systemsettings SOURCES
    qml/CategoriesPage.qml
    qml/CategoryItem.qml
    qml/HamburgerMenuButton.qml
    qml/IntroPage.qml
    qml/Main.qml
    qml/SideBarItem.qml
    qml/SubCategoryPage.qml
)

qt_add_resources(systemsettings "chengyu_settings_support"
    PREFIX "/chengyu/settings"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/images"
    FILES images/chengyu-support-wechat.png
)

set(chengyu_about_logo "${CMAKE_CURRENT_SOURCE_DIR}/../../defaults/icons/chengyu-launcher.png")
set_source_files_properties("${chengyu_about_logo}" PROPERTIES QT_RESOURCE_ALIAS "chengyu-launcher.png")
qt_add_resources(systemsettings "chengyu_about_system"
    PREFIX "/chengyu/about-system"
    FILES qml/AboutSystem.qml "${chengyu_about_logo}"
)

get_filename_component(chengyu_version_file "${CMAKE_CURRENT_SOURCE_DIR}/../../VERSION" ABSOLUTE)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${chengyu_version_file}")
file(STRINGS "${chengyu_version_file}" chengyu_desktop_version LIMIT_COUNT 1)
target_compile_definitions(systemsettings PRIVATE CHENGYU_DESKTOP_VERSION="${chengyu_desktop_version}")

target_link_libraries(systemsettings PRIVATE
    systemsettings_debug
    KF6::Crash
    KF6::ItemViews
    KF6::ItemModels
    KF6::KCMUtils
    KF6::KCMUtilsQuick
    KF6::CoreAddons
    KF6::I18n
    KF6::IconThemes
    KF6::KIOWidgets
    KF6::Service
    KF6::WindowSystem
    KF6::XmlGui
    KF6::DBusAddons
    KF6::ConfigGui
    KF6::GuiAddons # UrlHanlder handles help:/ urls
    KF6::AuthCore
    KF6::I18nQml
    KF6::ColorScheme
    Plasma::Activities
    Qt::DBus
    Qt::QuickWidgets
    Qt::QuickControls2
    Qt::Qml
    Qt::Quick
)

kconfig_target_kcfg_file(systemsettings FILE systemsettings-config.kcfg CLASS_NAME Settings MUTATORS)

include("${CMAKE_CURRENT_SOURCE_DIR}/../common/appearance/controls.cmake")
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/Material.qml" PROPERTIES QT_RESOURCE_ALIAS Material.qml)
qt_add_resources(systemsettings "chengyu_settings_controls"
    PREFIX "/qt/qml/Chengyu"
    BASE "${chengyu_controls_dir}"
    FILES ${chengyu_controls}
)

install(TARGETS systemsettings RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
ki18n_install(po)
