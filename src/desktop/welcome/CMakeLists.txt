# SPDX-License-Identifier: BSD-3-Clause
add_executable(chengyu-welcome main.cpp)
target_link_libraries(chengyu-welcome PRIVATE Qt::Quick KF6::ConfigCore KF6::WindowSystem)
qt_add_resources(chengyu-welcome "welcome" PREFIX "/welcome" FILES Welcome.qml)
install(TARGETS chengyu-welcome DESTINATION ${KDE_INSTALL_BINDIR})
