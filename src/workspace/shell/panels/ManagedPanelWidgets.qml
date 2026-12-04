// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Chengyu as Chengyu

Controls.ApplicationWindow {
    id: window

    required property var editor

    // The shared window material provides these context properties.
    // qmllint disable unqualified
    readonly property bool glass: typeof chengyuPlasmaTheme !== "undefined" && chengyuPlasmaTheme.length > 0
    readonly property color surface: glass
        ? (chengyuPlasmaTheme === "chengyu-light-glass" ? Chengyu.Material.lightDialogTint : Chengyu.Material.darkDialogTint)
        : (typeof chengyuWindowTint === "undefined" ? palette.window : chengyuWindowTint)
    readonly property color foreground: typeof chengyuWindowForeground === "undefined" ? systemPalette.windowText : chengyuWindowForeground
    readonly property color divider: typeof chengyuSectionDivider === "undefined" ? palette.mid : chengyuSectionDivider
    // qmllint enable unqualified

    function label(chinese: string, english: string): string {
        return editor.chinese ? chinese : english
    }

    title: label("管理小部件", "Manage Widgets")
    width: 780
    height: 530
    minimumWidth: 625
    minimumHeight: 400
    color: "transparent"

    palette.windowText: foreground
    palette.text: foreground
    palette.buttonText: foreground
    palette.placeholderText: Qt.alpha(foreground, 0.72)

    SystemPalette {
        id: systemPalette
    }

    background: Rectangle {
        color: window.surface
    }

    Shortcut {
        sequence: "Escape"
        onActivated: window.close()
    }

    onVisibleChanged: {
        if (visible) {
            search.clear()
            addedList.positionViewAtBeginning()
            search.forceActiveFocus()
        }
    }

    component PanelChoice: Controls.ItemDelegate {
        id: choice

        required property int panelIndex
        readonly property bool selected: window.editor.target === panelIndex

        Layout.fillWidth: true
        implicitHeight: 36
        Accessible.role: Accessible.RadioButton
        Accessible.checkable: true
        Accessible.checked: selected

        background: Chengyu.SidebarRowBackground {
            selected: choice.selected
            hovered: choice.hovered
            pressed: choice.down
            focused: choice.visualFocus
            textColor: window.foreground
            highlightColor: choice.palette.highlight
            highlightedTextColor: choice.palette.highlightedText
        }

        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing

            Kirigami.Icon {
                source: choice.icon.name
                color: choice.selected ? choice.palette.highlightedText : window.foreground
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
            }

            Controls.Label {
                Layout.fillWidth: true
                text: choice.text
                color: choice.selected ? choice.palette.highlightedText : window.foreground
                font.weight: choice.selected ? Font.DemiBold : Font.Normal
            }
        }

        onClicked: {
            window.editor.target = panelIndex
            addedList.positionViewAtBeginning()
        }
    }

    component WidgetRow: Controls.Control {
        id: row

        required property var widget
        required property string action
        property string actionIcon
        readonly property bool locked: widget.locked ?? false
        readonly property bool removed: widget.removed ?? false

        signal actionTriggered()

        implicitHeight: Math.max(34, contents.implicitHeight + 2)
        leftPadding: Kirigami.Units.smallSpacing
        rightPadding: Kirigami.Units.smallSpacing

        background: Chengyu.SidebarRowBackground {
            hovered: row.hovered
            textColor: window.foreground
        }

        contentItem: RowLayout {
            id: contents
            spacing: Kirigami.Units.smallSpacing

            Kirigami.Icon {
                source: row.widget.icon
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
            }

            Controls.Label {
                Layout.fillWidth: true
                text: row.widget.name
                color: window.foreground
                font.strikeout: row.removed
                elide: Text.ElideRight
                Controls.ToolTip.visible: row.hovered && truncated
                Controls.ToolTip.text: text
                Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
            }

            Kirigami.Icon {
                visible: row.locked
                source: "object-locked"
                color: window.foreground
                Layout.alignment: Qt.AlignRight
                Layout.rightMargin: Kirigami.Units.smallSpacing
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                Accessible.name: window.label("系统小部件", "System widget")
            }

            Controls.ToolButton {
                visible: row.action.length > 0
                icon.name: row.actionIcon
                icon.color: window.foreground
                text: row.action
                display: Controls.AbstractButton.IconOnly
                Accessible.name: row.action + " " + row.widget.name
                Controls.ToolTip.visible: hovered
                Controls.ToolTip.text: text
                Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
                onClicked: row.actionTriggered()
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: Kirigami.Units.largeSpacing
        spacing: Kirigami.Units.largeSpacing

        Item {
            Layout.preferredWidth: Math.max(214, Math.min(258, window.width * 0.33))
            Layout.fillHeight: true

            Chengyu.SidebarSurface {
                anchors.fill: parent
                surface: window.surface
                glass: window.glass
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Kirigami.Units.largeSpacing + Chengyu.Material.sidebarInset
                spacing: Kirigami.Units.smallSpacing

                PanelChoice {
                    panelIndex: 0
                    text: window.label("顶栏", "Top Bar")
                    icon.name: "arrow-up-double-symbolic"
                }
                PanelChoice {
                    panelIndex: 1
                    text: "Dock"
                    icon.name: "arrow-down-double-symbolic"
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.smallSpacing
                    Layout.bottomMargin: Kirigami.Units.smallSpacing
                    Layout.preferredHeight: 1
                    color: window.divider
                }

                Controls.Label {
                    Layout.leftMargin: Kirigami.Units.smallSpacing
                    text: window.label("已添加", "Added")
                    font.weight: Font.DemiBold
                    color: window.foreground
                }

                Controls.ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff

                    ListView {
                        id: addedList
                        clip: true
                        model: window.editor.widgets

                        delegate: WidgetRow {
                            required property var modelData
                            width: ListView.view.width - Kirigami.Units.largeSpacing
                            widget: modelData
                            action: locked ? "" : widget.pendingIndex >= 0 || removed
                                ? window.label("撤销", "Undo") : window.label("移除", "Remove")
                            actionIcon: widget.pendingIndex >= 0 || removed ? "edit-undo-symbolic" : "list-remove-symbolic"
                            onActionTriggered: {
                                const list = ListView.view
                                const scrollPosition = list.contentY
                                if (widget.pendingIndex >= 0) {
                                    window.editor.undoAdd(widget.pendingIndex)
                                } else if (removed) {
                                    window.editor.undoRemove(widget.id)
                                } else {
                                    window.editor.remove(widget.id)
                                }
                                Qt.callLater(() => {
                                    list.contentY = scrollPosition
                                    list.returnToBounds()
                                })
                            }
                        }
                    }
                }

                RowLayout {
                    Layout.leftMargin: Kirigami.Units.smallSpacing
                    spacing: Kirigami.Units.smallSpacing
                    Kirigami.Icon {
                        source: "object-locked"
                        color: window.foreground
                        Layout.preferredWidth: Kirigami.Units.iconSizes.small
                        Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    }
                    Controls.Label {
                        text: window.label("系统小部件", "System widget")
                        color: Qt.alpha(window.foreground, 0.76)
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: Kirigami.Units.smallSpacing
            Layout.bottomMargin: Kirigami.Units.smallSpacing
            spacing: Kirigami.Units.largeSpacing

            Kirigami.Heading {
                level: 2
                text: window.label("可添加的小部件", "Available widgets")
                color: window.foreground
            }

            Controls.TextField {
                id: search
                Layout.fillWidth: true
                placeholderText: window.label("搜索小部件", "Search widgets")
                Accessible.name: placeholderText
                selectByMouse: true
                onTextChanged: availableList.positionViewAtBeginning()
            }

            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff

                ListView {
                    id: availableList
                    clip: true

                    model: {
                        const query = search.text.trim().toLocaleLowerCase()
                        const entries = window.editor.catalog
                        return query.length === 0 ? entries : entries.filter(entry =>
                            (entry.name + " " + entry.description + " " + entry.plugin).toLocaleLowerCase().includes(query))
                    }

                    delegate: WidgetRow {
                        required property var modelData
                        width: ListView.view.width - Kirigami.Units.largeSpacing
                        widget: modelData
                        action: window.label("添加", "Add")
                        actionIcon: "list-add-symbolic"
                        onActionTriggered: window.editor.add(widget.plugin)
                    }

                    Controls.Label {
                        anchors.centerIn: parent
                        visible: availableList.count === 0
                        text: window.label("没有匹配的小部件", "No matching widgets")
                        color: window.foreground
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 1
                color: window.divider
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                Controls.Label {
                    Layout.fillWidth: true
                    text: window.editor.error.length ? window.editor.error : window.label("应用后保存顶栏和 Dock 的更改。", "Apply saves changes to the Top Bar and Dock.")
                    color: window.foreground
                    wrapMode: Text.WordWrap
                }

                Controls.Button {
                    text: window.label("取消", "Cancel")
                    onClicked: window.close()
                }

                Controls.Button {
                    text: window.label("应用", "Apply")
                    enabled: window.editor.dirty
                    highlighted: enabled
                    onClicked: window.editor.apply()
                }
            }
        }
    }
}
