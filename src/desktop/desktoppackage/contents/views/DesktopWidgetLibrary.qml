// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts

import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC
import org.kde.plasma.extras as PlasmaExtras
import org.kde.plasma.private.shell

FocusScope {
    id: library

    required property var widgetLayout
    required property var desktopContainment
    required property string dragMimeType
    property bool placementRejected: false

    function focusSearch() {
        search.forceActiveFocus(Qt.TabFocusReason)
    }

    function addWidget(pluginId, position, placedByDrop) {
        const added = widgetLayout?.addDesktopWidget(pluginId, position, placedByDrop) ?? false
        placementRejected = !added
        return added
    }

    function addCurrent() {
        if (cards.currentItem?.supported) {
            addWidget(cards.currentItem.widgetPlugin, Qt.point(0, 0), false)
        }
    }

    WidgetExplorer {
        id: explorer
        containment: library.desktopContainment
        showSpecialFilters: false
    }

    PlasmaExtras.ModelContextMenu {
        id: getWidgetsMenu
        visualParent: getWidgets
        model: explorer.widgetsMenuActions
        onClicked: action => action.trigger()
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Kirigami.Units.smallSpacing

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            PlasmaExtras.SearchField {
                id: search
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: i18ndc("plasma_shell_org.kde.plasma.desktop", "@label:textbox accessible", "Search through widgets")
                KeyNavigation.tab: categories
                Keys.onDownPressed: cards.forceActiveFocus(Qt.TabFocusReason)
                onTextChanged: {
                    explorer.widgetsModel.searchTerm = text
                    cards.positionViewAtBeginning()
                    cards.currentIndex = 0
                    library.placementRejected = false
                }
            }

            PC.ToolButton {
                id: getWidgets
                icon.name: "overflow-menu"
                text: i18ndc("plasma_shell_org.kde.plasma.desktop", "@action:button", "Get New Widgets…")
                display: PC.AbstractButton.IconOnly
                onClicked: getWidgetsMenu.openRelative()
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.text: text
            }
        }

        QQC2.ComboBox {
            id: categories
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitWidth: Kirigami.Units.gridUnit * 9
            Accessible.name: i18ndc("plasma_shell_org.kde.plasma.desktop", "@action:button tooltip only", "Categories")
            model: explorer.filterModel
            textRole: "display"
            currentIndex: count > 0 ? 0 : -1
            displayText: currentText || i18ndc("plasma_shell_org.kde.plasma.desktop", "@action:button like listbox, switches category to all widgets", "All Widgets")
            onActivated: index => {
                const filter = explorer.filterModel.get(index)
                explorer.widgetsModel.filterType = filter.filterType ?? ""
                explorer.widgetsModel.filterQuery = filter.filterData ?? ""
                cards.positionViewAtBeginning()
                cards.currentIndex = 0
                library.placementRejected = false
            }
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: library.placementRejected
            type: Kirigami.MessageType.Warning
            text: i18ndc("plasma_shell_org.kde.plasma.desktop", "@info", "There is no room to add this widget here.")
        }

        GridView {
            id: cards
            Layout.fillWidth: true
            Layout.fillHeight: true
            activeFocusOnTab: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: explorer.widgetsModel
            cellWidth: Math.floor(width / (width >= Kirigami.Units.gridUnit * 20 ? 2 : 1))
            cellHeight: Math.max(Kirigami.Units.gridUnit * 4, Kirigami.Units.iconSizes.medium + Kirigami.Units.largeSpacing * 2)
            keyNavigationWraps: false
            layoutDirection: Application.layoutDirection
            QQC2.ScrollBar.vertical: QQC2.ScrollBar {}

            Keys.onReturnPressed: library.addCurrent()
            Keys.onEnterPressed: library.addCurrent()
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Plus) {
                    library.addCurrent()
                    event.accepted = true
                }
            }

            PC.Label {
                parent: cards
                anchors.centerIn: parent
                width: parent.width
                wrapMode: Text.Wrap
                horizontalAlignment: Text.AlignHCenter
                visible: cards.count === 0
                text: search.text.length > 0
                    ? i18ndc("plasma_shell_org.kde.plasma.desktop", "@info placeholdermessage", "No widgets matched the search terms")
                    : i18ndc("plasma_shell_org.kde.plasma.desktop", "@info placeholdermessage", "No widgets available")
            }

            delegate: QQC2.ItemDelegate {
                id: card

                required property int index
                required property var model
                readonly property string widgetPlugin: model.pluginName
                readonly property bool supported: model.isSupported

                width: cards.cellWidth - Kirigami.Units.smallSpacing
                height: cards.cellHeight - Kirigami.Units.smallSpacing
                padding: Kirigami.Units.smallSpacing * 2
                text: model.name
                highlighted: cards.currentIndex === index && (cards.activeFocus || activeFocus)
                enabled: supported
                Accessible.description: model.description
                onClicked: {
                    cards.currentIndex = index
                    cards.forceActiveFocus(Qt.MouseFocusReason)
                }
                onDoubleClicked: library.addWidget(widgetPlugin, Qt.point(0, 0), false)

                background: Rectangle {
                    radius: Kirigami.Units.cornerRadius
                    color: card.highlighted ? Qt.alpha(Kirigami.Theme.highlightColor, 0.20)
                        : Qt.alpha(Kirigami.Theme.textColor, card.hovered ? 0.08 : 0.035)
                    border.width: 1
                    border.color: card.highlighted ? Qt.alpha(Kirigami.Theme.highlightColor, 0.55) : Qt.alpha(Kirigami.Theme.textColor, 0.12)
                }

                contentItem: RowLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Item {
                        Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                        Layout.preferredHeight: Layout.preferredWidth

                        Image {
                            id: thumbnail
                            anchors.fill: parent
                            source: card.model.screenshot ?? ""
                            asynchronous: true
                            fillMode: Image.PreserveAspectFit
                        }
                        Kirigami.Icon {
                            anchors.fill: parent
                            source: card.model.decoration
                            visible: thumbnail.status !== Image.Ready
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: Kirigami.Units.smallSpacing / 2

                        PC.Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            font.weight: Font.DemiBold
                            text: card.text
                        }
                        PC.Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            elide: Text.ElideRight
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            textFormat: Text.PlainText
                            opacity: 0.8
                            text: card.model.description
                        }
                    }

                    PC.ToolButton {
                        id: addButton
                        icon.name: "list-add-symbolic"
                        text: i18ndc("plasma_shell_org.kde.plasma.desktop", "@action:button", "Add %1 to Desktop", card.text)
                        display: PC.AbstractButton.IconOnly
                        onClicked: library.addWidget(card.widgetPlugin, Qt.point(0, 0), false)
                        QQC2.ToolTip.visible: hovered
                        QQC2.ToolTip.text: text
                    }
                }

                Item {
                    id: dragSource
                    readonly property var libraryOwner: library
                    readonly property string widgetPlugin: card.widgetPlugin
                    Drag.keys: [library.dragMimeType]
                    Drag.mimeData: ({ [library.dragMimeType]: widgetPlugin })
                    Drag.supportedActions: Qt.CopyAction
                    Drag.proposedAction: Qt.CopyAction
                }

                DragHandler {
                    id: dragHandler
                    target: null
                    enabled: library.visible && (library.widgetLayout?.desktopWidgetEditing ?? false)
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    cursorShape: Qt.ClosedHandCursor
                    onCentroidChanged: {
                        if (active && dragSource.Drag.active) {
                            dragSource.x = centroid.position.x
                            dragSource.y = centroid.position.y
                        }
                    }
                    onGrabChanged: transition => {
                        if (transition === PointerDevice.GrabExclusive) {
                            cards.currentIndex = card.index
                            dragSource.x = centroid.position.x
                            dragSource.y = centroid.position.y
                            dragSource.Drag.active = true
                        } else if (dragSource.Drag.active && transition === PointerDevice.UngrabExclusive) {
                            if (enabled) {
                                dragSource.Drag.drop()
                            } else {
                                dragSource.Drag.cancel()
                            }
                        } else if (dragSource.Drag.active && transition === PointerDevice.CancelGrabExclusive) {
                            dragSource.Drag.cancel()
                        }
                    }
                }
            }
        }
    }
}
