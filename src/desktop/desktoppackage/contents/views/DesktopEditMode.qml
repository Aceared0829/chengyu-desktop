/*
    SPDX-FileCopyrightText: 2024 Marco Martin <mart@kde.org>
    SPDX-FileCopyrightText: 2014 David Edmundson <davidedmundson@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

import QtQuick
import QtQuick.Effects
import QtQuick.Layouts

import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.components as PC
import org.kde.kirigami as Kirigami
import org.kde.ksvg as KSvg

import org.kde.kcmutils as KCM

Item {
    id: editModeItem
    property real centerX: Math.round(editModeUi.x + editModeUi.width/2)
    property real centerY: Math.round(editModeUi.y + editModeUi.height/2)
    property real roundedRootWidth: Math.round(root.width)
    property real roundedRootHeight: Math.round(root.height)
    readonly property bool chengyuTheme: KSvg.ImageSet.imageSetName.startsWith("chengyu-")
    readonly property bool glass: chengyuTheme && KSvg.ImageSet.imageSetName.endsWith("-glass")

    readonly property bool open: root.desktopEditMode
    readonly property bool widgetEditor: desktop.editingDesktopWidgets
    readonly property bool joinedInspector: widgetEditor && !root.widgetInspectorBelow && root.widgetInspectorRect.width > 0
    readonly property bool stackedInspector: widgetEditor && root.widgetInspectorBelow && root.widgetInspectorRect.height > 0
    readonly property bool inspectorOnLeft: Application.layoutDirection === Qt.RightToLeft
    readonly property int frameRadius: widgetEditor ? Math.max(Kirigami.Units.cornerRadius, Kirigami.Units.largeSpacing) : Kirigami.Units.cornerRadius
    readonly property int toolbarInset: widgetEditor ? Kirigami.Units.largeSpacing * (stackedInspector ? 1 : 2) : Kirigami.Units.smallSpacing
    readonly property int headerPadding: widgetEditor && !stackedInspector ? Kirigami.Units.smallSpacing * 2 : Kirigami.Units.smallSpacing
    readonly property real headerExtent: toolBar.height + (widgetEditor ? headerPadding * 2 : Kirigami.Units.largeSpacing)
    readonly property bool darkPalette: Kirigami.Theme.backgroundColor.hslLightness < 0.5
    readonly property color editorSurface: Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(Kirigami.Theme.highlightColor, darkPalette ? 0.045 : 0.025))
    readonly property color dividerColor: Qt.alpha(Kirigami.Theme.textColor, darkPalette ? 0.18 : 0.12)
    readonly property color primaryColor: Kirigami.Theme.highlightColor

    // Those 2 elements have the same parameters as the overview effect
    MultiEffect {
        source: containment
        anchors.fill: parent
        blurEnabled: true
        blurMax: 64
        blur: 1.0
    }
    Rectangle {
        anchors.fill: parent
        visible: editModeItem.widgetEditor || !editModeItem.glass
        color: editModeItem.widgetEditor ? Qt.tint(Kirigami.Theme.backgroundColor, Qt.rgba(0.03, 0.05, 0.08, editModeItem.darkPalette ? 0.36 : 0.23))
            : Kirigami.Theme.backgroundColor
        opacity: editModeItem.widgetEditor ? (editModeItem.darkPalette ? 0.82 : 0.91) : 0.7
    }
    KSvg.FrameSvgItem {
        anchors.fill: parent
        visible: editModeItem.glass && !editModeItem.widgetEditor
        imagePath: "widgets/background"
        enabledBorders: KSvg.FrameSvg.NoBorder
    }

    Item {
        id: editModeUi
        visible: editModeItem.open || xAnim.running
        x: Math.round(editModeItem.open ? root.editModeRect.x + (root.editModeRect.width - zoomedWidth) / 2 : 0)
        y: Math.round(editModeItem.open
            ? root.editModeRect.y + (root.editModeRect.height - zoomedHeight + (editModeItem.stackedInspector ? editModeItem.headerExtent : toolBar.height)) / 2
            : 0)
        width: editModeItem.open ? zoomedWidth : editModeItem.roundedRootWidth
        height: editModeItem.open ? zoomedHeight : editModeItem.roundedRootHeight
        property real zoomedWidth: Math.round(root.width * containmentParent.scaleFactor)
        property real zoomedHeight: Math.round(root.height * containmentParent.scaleFactor)

        Kirigami.ShadowedRectangle {
            id: editorFrame
            readonly property real leftEdge: {
                if (editModeItem.stackedInspector) {
                    return root.widgetInspectorRect.x
                }
                return editModeItem.joinedInspector ? Math.min(editModeUi.x, root.widgetInspectorRect.x) : editModeUi.x
            }
            readonly property real rightEdge: {
                const canvasRight = editModeUi.x + editModeUi.width
                const inspectorRight = root.widgetInspectorRect.x + root.widgetInspectorRect.width
                if (editModeItem.stackedInspector) {
                    return inspectorRight
                }
                return editModeItem.joinedInspector ? Math.max(canvasRight, inspectorRight) : canvasRight
            }
            readonly property real bottomEdge: editModeItem.stackedInspector ? root.widgetInspectorRect.y + root.widgetInspectorRect.height : editModeUi.y + editModeUi.height
            color: editModeItem.widgetEditor ? Qt.alpha(editModeItem.editorSurface, editModeItem.glass ? 0.96 : 1)
                : editModeItem.chengyuTheme ? "transparent" : Kirigami.Theme.backgroundColor
            border.width: editModeItem.widgetEditor ? 1 : 0
            border.color: editModeItem.dividerColor
            x: leftEdge - editModeUi.x
            width: Math.round(rightEdge - leftEdge)
            height: Math.round(bottomEdge - editModeUi.y + editModeItem.headerExtent)
            y: -editModeItem.headerExtent

            KSvg.FrameSvgItem {
                anchors.fill: parent
                visible: editModeItem.chengyuTheme && !editModeItem.widgetEditor
                imagePath: "widgets/background"
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 1
                anchors.rightMargin: 1
                y: editModeItem.headerExtent
                height: Math.max(0, root.widgetInspectorRect.y - editModeUi.y)
                color: Qt.tint(editModeItem.editorSurface, Qt.alpha("black", editModeItem.darkPalette ? 0.25 : 0.16))
                visible: editModeItem.stackedInspector
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                y: editModeItem.headerExtent - height
                height: 1
                color: editModeItem.dividerColor
                visible: editModeItem.widgetEditor
            }

            // Needed especially for toolbar since containmentParent MouseArea is not covering it. 
            // Do not fill the parent or it will prevent widget interaction
            MouseArea {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.right: parent.right
                height: editModeItem.widgetEditor ? editModeItem.headerExtent : toolBar.height
                onClicked: {
                    // Transparent MouseArea to consume clicks and taps on the toolbar area
                    // preventing edit mode exit when clicking on the toolbar
                }
            }

            radius: editModeItem.open ? editModeItem.frameRadius : 0
            Behavior on radius {
                NumberAnimation {
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.InOutQuad
                }
            }

            shadow {
                size: Kirigami.Units.gridUnit * (editModeItem.widgetEditor ? 3 : 2)
                color: Qt.rgba(0, 0, 0, editModeItem.widgetEditor ? 0.40 : 0.30)
                yOffset: editModeItem.widgetEditor ? Kirigami.Units.largeSpacing : 3
            }
            RowLayout {
                id: toolBar
                LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
                LayoutMirroring.childrenInherit: true
                spacing: editModeItem.widgetEditor && !editModeItem.stackedInspector ? Kirigami.Units.largeSpacing : Kirigami.Units.smallSpacing
                anchors {
                    left: parent.left
                    top: parent.top
                    right: parent.right
                    leftMargin: editModeItem.toolbarInset
                    rightMargin: editModeItem.toolbarInset
                    topMargin: editModeItem.headerPadding
                }
                Flow {
                    Layout.fillWidth: true
                    Layout.minimumHeight: implicitHeight
                    spacing: Kirigami.Units.smallSpacing
                    visible: !desktop.editingDesktopWidgets
                    PC.ToolButton {
                        id: addWidgetButton
                        property QtObject qAction: containment?.plasmoid.internalAction("add widgets") || null
                        text: qAction?.text
                        icon.name: "view-group-symbolic"
                        onClicked: qAction.trigger()
                    }

                    PC.ToolButton {
                        id: addPanelButton
                        height: addWidgetButton.height
                        property QtObject qAction: containment?.plasmoid.corona.action("add panel") || null
                        visible: qAction?.visible ?? false
                        text: qAction?.text
                        icon.name: "list-add"
                        Accessible.role: Accessible.ButtonMenu
                        onClicked: containment.plasmoid.corona.showAddPanelContextMenu(mapToGlobal(0, height))
                    }

                    PC.ToolButton {
                        id: manageContainmentsButton
                        property QtObject qAction: containment?.plasmoid.corona.action("manage-containments") || null
                        text: qAction?.text
                        visible: qAction?.visible || false
                        icon.name: "configure-symbolic"
                        onClicked: qAction.trigger()
                    }
                }

                Kirigami.Heading {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    level: editModeItem.stackedInspector ? 4 : 3
                    elide: Text.ElideRight
                    visible: editModeItem.widgetEditor
                    text: i18ndc("plasma_shell_org.kde.plasma.desktop", "@title", "Edit Desktop Widgets")
                }

                PC.ToolButton {
                    Layout.alignment: Qt.AlignTop

                    visible: !desktop.editingDesktopWidgets && (Kirigami.Settings.hasTransientTouchInput || Kirigami.Settings.tabletMode)

                    icon.name: "overflow-menu"
                    text: i18ndc("plasma_shell_org.kde.plasma.desktop", "@action:button", "More")

                    onClicked: {
                        containment.openContextMenu(mapToGlobal(0, height));
                    }
                }
                PC.ToolButton {
                    Layout.alignment: Qt.AlignTop
                    visible: !desktop.editingDesktopWidgets
                    icon.name: "dialog-ok-symbolic"
                    text: i18ndc("plasma_shell_org.kde.plasma.desktop", "@action:button", "Exit Edit Mode")
                    onClicked: containment.plasmoid.corona.editMode = false
                }
                PC.Button {
                    Layout.alignment: Qt.AlignVCenter
                    Layout.minimumHeight: editModeItem.stackedInspector ? 0 : Kirigami.Units.gridUnit * 2
                    visible: editModeItem.widgetEditor
                    flat: true
                    text: i18ndc("plasma_shell_org.kde.plasma.desktop", "@action:button", "Cancel")
                    onClicked: desktop.cancelDesktopWidgetEditing()
                }
                PC.Button {
                    id: applyButton
                    Layout.alignment: Qt.AlignVCenter
                    Layout.minimumHeight: editModeItem.stackedInspector ? 0 : Kirigami.Units.gridUnit * 2
                    visible: editModeItem.widgetEditor
                    enabled: root.activeWidgetLayout?.desktopWidgetEditing ?? false
                    leftPadding: editModeItem.stackedInspector ? Kirigami.Units.largeSpacing : Kirigami.Units.largeSpacing * 2
                    rightPadding: leftPadding
                    topPadding: Kirigami.Units.smallSpacing
                    bottomPadding: topPadding
                    leftInset: 0
                    rightInset: 0
                    topInset: 0
                    bottomInset: 0
                    text: i18ndc("plasma_shell_org.kde.plasma.desktop", "@action:button", "Apply")
                    onClicked: root.activeWidgetLayout.applyDesktopWidgetChanges()

                    contentItem: PC.Label {
                        text: applyButton.text
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        font.weight: Font.DemiBold
                        color: applyButton.enabled ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.disabledTextColor
                    }

                    background: Rectangle {
                        radius: Kirigami.Units.cornerRadius
                        color: !applyButton.enabled ? Qt.alpha(Kirigami.Theme.textColor, 0.10)
                            : Qt.tint(editModeItem.primaryColor, Qt.rgba(0, 0, 0, applyButton.down ? 0.17 : applyButton.hovered ? 0.07 : 0))
                        border.width: applyButton.visualFocus ? 2 : 1
                        border.color: applyButton.visualFocus ? Kirigami.Theme.highlightedTextColor : Qt.alpha(Kirigami.Theme.textColor, 0.18)
                    }
                }
            }
        }

        Behavior on x {
            NumberAnimation {
                id: xAnim
                duration: Kirigami.Units.longDuration
                easing.type: Easing.InOutQuad
            }
        }
        Behavior on y {
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.InOutQuad
            }
        }
        Behavior on width {
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.InOutQuad
            }
        }
        Behavior on height {
            NumberAnimation {
                duration: Kirigami.Units.longDuration
                easing.type: Easing.InOutQuad
            }
        }

        MultiEffect {
            anchors.fill: parent
            source: containment
            layer.enabled: true
            layer.smooth: true
            layer.effect: Kirigami.ShadowedTexture {
                width: editModeItem.roundedRootWidth
                height: editModeItem.roundedRootHeight
                color: "transparent"

                radius: editModeItem.open ? editModeItem.frameRadius : 0
                Behavior on radius {
                    NumberAnimation {
                        duration: Kirigami.Units.longDuration
                        easing.type: Easing.InOutQuad
                    }
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            visible: editModeItem.widgetEditor
            color: "transparent"
            radius: editModeItem.frameRadius
            border.width: 1
            border.color: Qt.alpha("white", 0.22)
        }
    }

    DesktopWidgetInspector {
        x: attachedToCanvas ? (inspectorOnLeft ? editorFrame.leftEdge : editModeUi.x + editModeUi.width) : root.widgetInspectorRect.x
        y: attachedToCanvas ? editModeUi.y : root.widgetInspectorRect.y
        width: attachedToCanvas ? (inspectorOnLeft ? editModeUi.x - x : editorFrame.rightEdge - x) : root.widgetInspectorRect.width
        height: attachedToCanvas ? editModeUi.height : root.widgetInspectorRect.height
        visible: desktop.editingDesktopWidgets && width > 0 && height > 0
        widgetLayout: root.activeWidgetLayout
        glass: editModeItem.glass
        surfaceColor: editModeItem.editorSurface
        dividerColor: editModeItem.dividerColor
        attachedToCanvas: editModeItem.joinedInspector
        stackedInFrame: editModeItem.stackedInspector
        inspectorOnLeft: editModeItem.inspectorOnLeft
    }
}
