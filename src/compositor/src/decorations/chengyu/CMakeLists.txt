add_library(chengyudecoration MODULE decoration.cpp)
set_target_properties(chengyudecoration PROPERTIES
    PREFIX ""
    OUTPUT_NAME "org.chengyu.decoration"
)
target_link_libraries(chengyudecoration PRIVATE
    KDecoration3::KDecoration
    KF6::ConfigCore
    KF6::CoreAddons
    Qt::Gui
)
install(TARGETS chengyudecoration DESTINATION ${KDE_INSTALL_PLUGINDIR}/org.kde.kdecoration3)
