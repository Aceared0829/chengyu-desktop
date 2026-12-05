/*
    SPDX-FileCopyrightText: 2019 Marco Martin <mart@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

import QtQuick

import org.kde.kirigami as Kirigami

import org.kde.plasma.private.containmentlayoutmanager as ContainmentLayoutManager

ContainmentLayoutManager.ConfigOverlay {
    id: overlay

    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true

    opacity: open
    Behavior on opacity {
        OpacityAnimator {
            duration: Kirigami.Units.longDuration
            easing.type: Easing.InOutQuad
        }
    }

    MultiPointTouchArea {
        id: touchHandle
        anchors.fill: parent
        property real previousMinX
        property real previousMinY
        property real previousMaxX
        property real previousMaxY
        property bool pinching: false
        property bool desktopTouchSequence: false
        mouseEnabled: false
        maximumTouchPoints: 2
        touchPoints: [
            TouchPoint { id: point1 },
            TouchPoint { id: point2 }
        ]

        function pointInLayout(touchPoint) {
            const layout = overlay.itemContainer.layout;
            return layout.desktopWidgetEditing ? layout.mapFromItem(null, touchPoint.sceneX, touchPoint.sceneY) : Qt.point(touchPoint.sceneX, touchPoint.sceneY);
        }

        onPressed: {
            const layout = overlay.itemContainer.layout;
            if (layout.desktopWidgetEditing) {
                if (desktopTouchSequence) {
                    return;
                }
                desktopTouchSequence = true;
                if (!layout.beginDesktopWidgetGeometryChange(overlay.itemContainer, touchHandle)) {
                    return;
                }
                layout.selectDesktopWidget(overlay.itemContainer);
            }
            layout.releaseSpace(overlay.itemContainer);
            const position = pointInLayout(point1);
            previousMinX = position.x;
            previousMinY = position.y;
        }

        onUpdated: {
            if (desktopTouchSequence && !overlay.itemContainer.layout.desktopWidgetGestureActive(overlay.itemContainer, touchHandle)) {
                return;
            }
            let minX;
            let minY;
            let maxX;
            let maxY;

            const first = pointInLayout(point1);
            const second = pointInLayout(point2);
            if (point1.pressed && point2.pressed) {
                minX = Math.min(first.x, second.x);
                minY = Math.min(first.y, second.y);

                maxX = Math.max(first.x, second.x);
                maxY = Math.max(first.y, second.y);
            } else {
                const position = point1.pressed ? first : second;
                minX = position.x;
                minY = position.y;
                maxX = -1;
                maxY = -1;
            }

            if (pinching === (point1.pressed && point2.pressed)) {
                overlay.itemContainer.x += minX - previousMinX;
                overlay.itemContainer.y += minY - previousMinY;

                if (pinching) {
                    overlay.itemContainer.width += maxX - previousMaxX + previousMinX - minX;
                    overlay.itemContainer.height += maxY - previousMaxY + previousMinY - minY;
                }
                overlay.itemContainer.layout.showPlaceHolderForItem(overlay.itemContainer);
            }

            pinching = point1.pressed && point2.pressed
            previousMinX = minX;
            previousMinY = minY;
            previousMaxX = maxX;
            previousMaxY = maxY;
        }
        function finishTouchSequence() {
            const item = overlay.itemContainer;
            const layout = item?.layout;
            if (layout && (!desktopTouchSequence || layout.desktopWidgetGestureActive(item, touchHandle))) {
                layout.positionItem(item);
                layout.hidePlaceHolder();
                layout.endDesktopWidgetGeometryChange(item, touchHandle);
            }
            pinching = false;
            desktopTouchSequence = false;
        }
        onReleased: {
            if (!point1.pressed && !point2.pressed) {
                finishTouchSequence();
            }
        }
        onCanceled: finishTouchSequence()
    }

    BasicResizeHandle {
        resizeCorner: ContainmentLayoutManager.ResizeHandle.TopLeft
        anchors {
            horizontalCenter: parent.left
            verticalCenter: parent.top
        }
    }
    BasicResizeHandle {
        resizeCorner: ContainmentLayoutManager.ResizeHandle.Left
        anchors {
            horizontalCenter: parent.left
            verticalCenter: parent.verticalCenter
        }
    }
    BasicResizeHandle {
        resizeCorner: ContainmentLayoutManager.ResizeHandle.BottomLeft
        anchors {
            horizontalCenter: parent.left
            verticalCenter: parent.bottom
        }
    }
    BasicResizeHandle {
        resizeCorner: ContainmentLayoutManager.ResizeHandle.Bottom
        anchors {
            horizontalCenter: parent.horizontalCenter
            verticalCenter: parent.bottom
        }
    }
    BasicResizeHandle {
        resizeCorner: ContainmentLayoutManager.ResizeHandle.BottomRight
        anchors {
            horizontalCenter: parent.right
            verticalCenter: parent.bottom
        }
    }
    BasicResizeHandle {
        resizeCorner: ContainmentLayoutManager.ResizeHandle.Right
        anchors {
            horizontalCenter: parent.right
            verticalCenter: parent.verticalCenter
        }
    }
    BasicResizeHandle {
        resizeCorner: ContainmentLayoutManager.ResizeHandle.TopRight
        anchors {
            horizontalCenter: parent.right
            verticalCenter: parent.top
        }
    }
    BasicResizeHandle {
        resizeCorner: ContainmentLayoutManager.ResizeHandle.Top
        anchors {
            horizontalCenter: parent.horizontalCenter
            verticalCenter: parent.top
        }
    }
}
