/*
    SPDX-FileCopyrightText: 2013 Marco Martin <mart@kde.org>
    SPDX-FileCopyrightText: 2020 Carl Schwan <carlschwan@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as QQC2
import QtQuick.Window

import org.kde.kirigami as Kirigami
import org.kde.ksvg as KSvg

QQC2.ItemDelegate {
    id: delegate

    signal activated()

//BEGIN properties
    Layout.fillWidth: true
    hoverEnabled: true

    Accessible.role: Accessible.PageTab
    Accessible.name: model.name
    Accessible.description: i18ndc("plasma_shell_org.kde.plasma.desktop", "@info:whatsthis Accessible description for sidebar entries opening configuration page", "Open configuration page")
    Accessible.onPressAction: delegate.clicked()

    focus: highlighted // need to actually focus highlighted items for the screen reader to see them

    property var item
    readonly property bool chengyuTheme: typeof chengyuPlasmaTheme !== "undefined"
        && (chengyuPlasmaTheme.startsWith("chengyu-") || KSvg.ImageSet.imageSetName.startsWith("chengyu-"))
//END properties

//BEGIN connections
    onClicked: {
        if (highlighted) {
            return;
        }

        activated()
    }
//END connections

//BEGIN UI components
    Binding on background {
        when: delegate.chengyuTheme
        value: chengyuSurface
    }

    Rectangle {
        id: chengyuSurface

        parent: null
        visible: delegate.highlighted || delegate.hovered || delegate.activeFocus
        radius: Kirigami.Units.cornerRadius
        color: delegate.highlighted ? Qt.alpha(Kirigami.Theme.highlightColor, delegate.pressed ? 0.42 : 0.28)
            : Qt.alpha(Kirigami.Theme.textColor, delegate.hovered ? 0.10 : 0.05)
        border.width: 1 / delegate.Screen.devicePixelRatio
        border.pixelAligned: false
        border.color: delegate.activeFocus ? Qt.alpha(Kirigami.Theme.focusColor, 0.8) : Qt.alpha(Kirigami.Theme.textColor, 0.22)
    }

    contentItem: ColumnLayout {
        id: delegateContents
        spacing: Kirigami.Units.smallSpacing

        Kirigami.Icon {
            Layout.alignment: Qt.AlignHCenter
            implicitWidth: Kirigami.Units.iconSizes.medium
            implicitHeight: Kirigami.Units.iconSizes.medium
            source: model.icon
            selected: !delegate.chengyuTheme && Window.active && (delegate.highlighted || delegate.pressed)
        }

        QQC2.Label {
            id: nameLabel
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            text: model.name
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            color: !delegate.chengyuTheme && Window.active && (delegate.highlighted || delegate.pressed) ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
            font.bold: delegate.highlighted && delegate.parent.activeFocus
            Accessible.ignored: true
        }
    }
//END UI components
}
