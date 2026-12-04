/*
    SPDX-FileCopyrightText: 2013 Marco Martin <mart@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick
import org.kde.kquickcontrols
import org.kde.kirigami as Kirigami
import org.kde.plasma.plasmoid
import org.kde.kcmutils as KCM

KCM.SimpleKCM {
    id: root

    title: i18nc("@title:window for configuration page", "Shortcuts")

    property bool unsavedChanges: false
    property var desktopWidgetContainer: null
    readonly property alias pendingShortcut: button.keySequence

    function saveConfig() {
        if (desktopWidgetContainer && !desktopWidgetContainer.desktopWidgetShortcutAvailable(button.keySequence)) {
            return false
        }
        Plasmoid.globalShortcut = button.keySequence
        unsavedChanges = false
    }

    Kirigami.FormLayout {

        KeySequenceItem {
            id: button
            Kirigami.FormData.label: i18ndc("plasma_shell_org.kde.plasma.desktop", "@action:button set keyboard shortcut for", "Activate widget as if clicked:")
            keySequence: Plasmoid.globalShortcut
            patterns: ShortcutPattern.Modifier | ShortcutPattern.ModifierAndKey
            Binding on checkForConflictsAgainst {
                when: !!root.desktopWidgetContainer
                value: ShortcutType.None
            }
            onKeySequenceModified: root.unsavedChanges = keySequence !== Plasmoid.globalShortcut
        }
    }
}
