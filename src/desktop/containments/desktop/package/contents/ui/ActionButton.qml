/*
    SPDX-FileCopyrightText: 2011 Marco Martin <mart@kde.org>
    SPDX-FileCopyrightText: 2013 Sebastian Kügler <sebas@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

import QtQuick

import org.kde.plasma.core as PlasmaCore
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC3

PC3.ToolButton {
    id: button

    property PlasmaCore.Action qAction
    readonly property int iconSize: Kirigami.Settings.hasTransientTouchInput
        ? Kirigami.Units.iconSizes.medium
        : Kirigami.Units.iconSizes.small

    property string toolTip: qAction?.text ?? ""
    Accessible.name: toolTip

    onClicked: {
        if (appletContainer.layout.desktopWidgetEditing) {
            appletContainer.layout.selectDesktopWidget(appletContainer)
        }
        if (qAction) {
            qAction.trigger()
        }
        if (!appletContainer.layout.editMode) {
            appletContainer.editMode = false;
        }
    }

    icon.width: iconSize
    icon.height: iconSize

    PC3.ToolTip.text: toolTip
    PC3.ToolTip.delay: Kirigami.Units.toolTipDelay
    PC3.ToolTip.visible: !pressed && (hovered || visualFocus) && toolTip.length > 0
}
