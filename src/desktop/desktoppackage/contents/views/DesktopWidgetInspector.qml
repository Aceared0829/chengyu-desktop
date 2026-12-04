// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC
import org.kde.plasma.core as PlasmaCore

FocusScope {
    id: inspector

    required property var widgetLayout
    required property bool glass
    required property color surfaceColor
    required property color dividerColor
    required property bool attachedToCanvas
    required property bool stackedInFrame
    required property bool inspectorOnLeft
    readonly property var widget: widgetLayout?.selectedDesktopWidget ?? null
    readonly property var plasmoid: widget?.applet?.plasmoid ?? null
    readonly property int horizontalInset: attachedToCanvas ? Kirigami.Units.largeSpacing * 2 : Kirigami.Units.largeSpacing
    property var attachedWidget: null
    property Item configurationItem: null

    function mountConfiguration() {
        if (configurationItem && attachedWidget === widget) {
            return
        }
        attachedWidget?.detachDesktopWidgetConfiguration()
        attachedWidget = widget
        configurationItem = widget?.attachDesktopWidgetConfiguration(configurationHost) ?? null
        if (configurationItem) {
            configurationItem.surfaceColor = Qt.binding(() => inspector.surfaceColor)
        }
    }

    function focusSettings() {
        mountConfiguration()
        if (configurationItem) {
            configurationItem.focusSettings()
        } else if (backgroundOption.visible) {
            backgroundOption.forceActiveFocus(Qt.TabFocusReason)
        }
    }

    Component.onCompleted: Qt.callLater(mountConfiguration)
    onWidgetChanged: Qt.callLater(mountConfiguration)

    Connections {
        target: inspector.widgetLayout
        function onDesktopWidgetInspectorRequested() {
            Qt.callLater(inspector.focusSettings)
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: !inspector.attachedToCanvas && !inspector.stackedInFrame
        radius: Math.max(Kirigami.Units.cornerRadius, Kirigami.Units.largeSpacing)
        color: Qt.alpha(inspector.surfaceColor, inspector.glass ? 0.96 : 1)
        border.width: 1
        border.color: inspector.dividerColor
    }

    Rectangle {
        x: inspector.inspectorOnLeft ? inspector.width - width : 0
        width: 1
        height: inspector.height
        visible: inspector.attachedToCanvas
        color: inspector.dividerColor
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        height: 1
        visible: inspector.stackedInFrame
        color: inspector.dividerColor
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        anchors.leftMargin: inspector.horizontalInset
        anchors.rightMargin: inspector.horizontalInset
        spacing: inspector.attachedToCanvas ? Kirigami.Units.largeSpacing : Kirigami.Units.smallSpacing

        RowLayout {
            Layout.fillWidth: true
            Layout.minimumHeight: inspector.attachedToCanvas ? Kirigami.Units.gridUnit * 2 : 0
            spacing: Kirigami.Units.largeSpacing

            Rectangle {
                Layout.preferredWidth: inspector.attachedToCanvas ? Kirigami.Units.gridUnit * 2 : Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
                visible: !!inspector.plasmoid?.icon
                radius: Kirigami.Units.cornerRadius
                color: Qt.alpha(Kirigami.Theme.highlightColor, 0.13)

                Kirigami.Icon {
                    anchors.centerIn: parent
                    width: Kirigami.Units.iconSizes.smallMedium
                    height: width
                    source: inspector.plasmoid?.icon ?? ""
                }
            }

            Kirigami.Heading {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                level: inspector.attachedToCanvas ? 3 : 4
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: inspector.plasmoid?.title ?? i18ndc("plasma_shell_org.kde.plasma.desktop", "@title", "Widget Properties")
            }

            PC.Switch {
                id: backgroundOption
                visible: !!(inspector.plasmoid?.backgroundHints & PlasmaCore.Types.ConfigurableBackground)
                text: i18ndc("plasma_shell_org.kde.plasma.desktop", "@option:check", "Show background")
                checked: !!(inspector.widget?.displayBackgroundHints & (PlasmaCore.Types.StandardBackground | PlasmaCore.Types.TranslucentBackground))
                onClicked: inspector.widget?.setBackgroundVisible(checked)
            }
        }

        PC.Label {
            Layout.fillWidth: true
            visible: !inspector.widget || !inspector.configurationItem
            opacity: 0.8
            wrapMode: Text.Wrap
            text: inspector.widget
                ? i18ndc("plasma_shell_org.kde.plasma.desktop", "@info", "This widget's settings could not be loaded.")
                : i18ndc("plasma_shell_org.kde.plasma.desktop", "@info", "Select a widget on the desktop to edit its properties.")
        }

        Item {
            id: configurationHost
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
