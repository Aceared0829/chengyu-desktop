/*
    SPDX-FileCopyrightText: 2016 David Edmundson <davidedmundson@kde.org>
    SPDX-FileCopyrightText: 2022 Aleix Pol Gonzalez <aleixpol@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

import QtQuick

import org.kde.plasma.components as PlasmaComponents
import org.kde.kirigami as Kirigami

PlasmaComponents.ToolButton {
    id: root

    property string requiredSessionFile
    property int selectedIndex: -1
    property int requiredSessionIndex: -1
    readonly property int currentIndex: requiredSessionFile
        ? requiredSessionIndex
        : selectedIndex >= 0 ? selectedIndex : sessionModel.lastIndex

    text: i18ndc("plasma-desktop-sddm-theme", "@action:button opens sessions menu %1 is current", "Desktop Session: %1", instantiator.objectAt(currentIndex)?.text ?? "")
    visible: !requiredSessionFile && menu.count > 1

    function updateRequiredSession() {
        requiredSessionIndex = -1
        if (requiredSessionFile) {
            for (let i = 0; i < instantiator.count; ++i) {
                if (instantiator.objectAt(i)?.sessionFile === requiredSessionFile) {
                    requiredSessionIndex = i
                    break
                }
            }
        }
    }

    onRequiredSessionFileChanged: Qt.callLater(updateRequiredSession)
    checkable: true
    checked: menu.opened
    onToggled: {
        if (checked) {
            menu.popup(root, 0, 0)
        } else {
            menu.dismiss()
        }
    }

    signal sessionChanged()

    PlasmaComponents.Menu {
        Kirigami.Theme.colorSet: Kirigami.Theme.Window
        Kirigami.Theme.inherit: false

        id: menu
        Instantiator {
            id: instantiator
            model: sessionModel
            onObjectAdded: (index, object) => {
                if (!root.requiredSessionFile) {
                    menu.insertItem(index, object)
                }
                Qt.callLater(root.updateRequiredSession)
            }
            onObjectRemoved: (index, object) => {
                if (!root.requiredSessionFile) {
                    menu.removeItem(object)
                }
                Qt.callLater(root.updateRequiredSession)
            }
            delegate: PlasmaComponents.MenuItem {
                readonly property string sessionFile: model.file.split("/").pop()
                text: model.name
                onTriggered: {
                    root.selectedIndex = model.index
                    sessionChanged()
                }
            }
        }
    }
}
