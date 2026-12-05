/*
    SPDX-FileCopyrightText: 2019 Marco Martin <mart@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#pragma once

#include <QPointer>
#include <QQmlParserStatus>
#include <QQuickItem>
#include <QQuickWindow>
#include <optional>

class QAction;
class QTimer;

namespace Plasma
{
class Applet;
class Containment;
}

namespace PlasmaQuick
{
class AppletQuickItem;
}

class AbstractLayoutManager;
class AppletContainer;
class ItemContainer;

class AppletsLayout : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)

    Q_PROPERTY(QString configKey READ configKey WRITE setConfigKey NOTIFY configKeyChanged)

    // A config key that can be used as fallback when loading and configKey is not found
    // Is always a backup of the last used configKey. Useful when the configkey depends
    // from the screen size and plasma starts on an "unexpected" size
    Q_PROPERTY(QString fallbackConfigKey READ fallbackConfigKey WRITE setFallbackConfigKey NOTIFY fallbackConfigKeyChanged)

    Q_PROPERTY(bool relayoutLock READ relayoutLock WRITE setRelayoutLock NOTIFY relayoutLockChanged)

    Q_PROPERTY(Plasma::Containment *containment READ containment WRITE setContainment NOTIFY containmentChanged)

    Q_PROPERTY(PlasmaQuick::AppletQuickItem *containmentItem READ containmentItem WRITE setContainmentItem NOTIFY containmentItemChanged)

    Q_PROPERTY(QJSValue acceptsAppletCallback READ acceptsAppletCallback WRITE setAcceptsAppletCallback NOTIFY acceptsAppletCallbackChanged)

    Q_PROPERTY(qreal minimumItemWidth READ minimumItemWidth WRITE setMinimumItemWidth NOTIFY minimumItemWidthChanged)

    Q_PROPERTY(qreal minimumItemHeight READ minimumItemHeight WRITE setMinimumItemHeight NOTIFY minimumItemHeightChanged)

    Q_PROPERTY(qreal defaultItemWidth READ defaultItemWidth WRITE setDefaultItemWidth NOTIFY defaultItemWidthChanged)

    Q_PROPERTY(qreal defaultItemHeight READ defaultItemHeight WRITE setDefaultItemHeight NOTIFY defaultItemHeightChanged)

    Q_PROPERTY(qreal cellWidth READ cellWidth WRITE setCellWidth NOTIFY cellWidthChanged)

    Q_PROPERTY(qreal cellHeight READ cellHeight WRITE setCellHeight NOTIFY cellHeightChanged)

    Q_PROPERTY(QQmlComponent *appletContainerComponent READ appletContainerComponent WRITE setAppletContainerComponent NOTIFY appletContainerComponentChanged)

    Q_PROPERTY(ItemContainer *placeHolder READ placeHolder WRITE setPlaceHolder NOTIFY placeHolderChanged)

    /**
     * if the applets layout contains some kind of main MouseArea,
     * MouseEventListener or Flickable, we want to filter its events to make the
     * long mouse press work
     */
    Q_PROPERTY(QQuickItem *eventManagerToFilter READ eventManagerToFilter WRITE setEventManagerToFilter NOTIFY eventManagerToFilterChanged)

    Q_PROPERTY(AppletsLayout::EditModeCondition editModeCondition READ editModeCondition WRITE setEditModeCondition NOTIFY editModeConditionChanged)
    Q_PROPERTY(bool editMode READ editMode WRITE setEditMode NOTIFY editModeChanged)
    Q_PROPERTY(bool desktopWidgetEditing READ desktopWidgetEditing WRITE setDesktopWidgetEditing NOTIFY desktopWidgetEditingChanged)
    Q_PROPERTY(bool desktopWidgetDirty READ desktopWidgetDirty NOTIFY desktopWidgetDraftChanged)
    Q_PROPERTY(bool canUndoDesktopWidgetChange READ canUndoDesktopWidgetChange NOTIFY desktopWidgetDraftChanged)
    Q_PROPERTY(bool desktopWidgetPlacementActive READ desktopWidgetPlacementActive NOTIFY desktopWidgetDraftChanged)
    Q_PROPERTY(bool configureDesktopWidgetsOnClick READ configureDesktopWidgetsOnClick WRITE setConfigureDesktopWidgetsOnClick NOTIFY
                   configureDesktopWidgetsOnClickChanged)
    Q_PROPERTY(ItemContainer *selectedDesktopWidget READ selectedDesktopWidget NOTIFY selectedDesktopWidgetChanged)

public:
    enum PreferredLayoutDirection {
        Closest = 0,
        LeftToRight,
        RightToLeft,
        TopToBottom,
        BottomToTop,
    };
    Q_ENUM(PreferredLayoutDirection)

    enum EditModeCondition {
        Locked = 0,
        Manual,
        AfterPressAndHold,
    };
    Q_ENUM(EditModeCondition)

    enum LayoutChange {
        NoChange = 0,
        SizeChange = 1,
        ConfigKeyChange = 2,
    };
    Q_DECLARE_FLAGS(LayoutChanges, LayoutChange)

    AppletsLayout(QQuickItem *parent = nullptr);
    ~AppletsLayout();

    // QML setters and getters
    QString configKey() const;
    void setConfigKey(const QString &key);

    QString fallbackConfigKey() const;
    void setFallbackConfigKey(const QString &key);

    bool relayoutLock() const;
    void setRelayoutLock(bool lock);

    Plasma::Containment *containment() const;
    void setContainment(Plasma::Containment *containment);

    PlasmaQuick::AppletQuickItem *containmentItem() const;
    void setContainmentItem(PlasmaQuick::AppletQuickItem *containment);

    QJSValue acceptsAppletCallback() const;
    void setAcceptsAppletCallback(const QJSValue &callback);

    qreal minimumItemWidth() const;
    void setMinimumItemWidth(qreal width);

    qreal minimumItemHeight() const;
    void setMinimumItemHeight(qreal height);

    qreal defaultItemWidth() const;
    void setDefaultItemWidth(qreal width);

    qreal defaultItemHeight() const;
    void setDefaultItemHeight(qreal height);

    qreal cellWidth() const;
    void setCellWidth(qreal width);

    qreal cellHeight() const;
    void setCellHeight(qreal height);

    QQmlComponent *appletContainerComponent() const;
    void setAppletContainerComponent(QQmlComponent *component);

    ItemContainer *placeHolder() const;
    void setPlaceHolder(ItemContainer *placeHolder);

    QQuickItem *eventManagerToFilter() const;
    void setEventManagerToFilter(QQuickItem *item);

    EditModeCondition editModeCondition() const;
    void setEditModeCondition(EditModeCondition condition);

    bool editMode() const;
    void setEditMode(bool edit);

    bool desktopWidgetEditing() const;
    void setDesktopWidgetEditing(bool editing);
    bool desktopWidgetDirty() const;
    bool canUndoDesktopWidgetChange() const;
    bool desktopWidgetPlacementActive() const;
    Q_INVOKABLE bool desktopWidgetGestureActive(ItemContainer *item = nullptr, QObject *owner = nullptr) const;
    Q_INVOKABLE bool cancelDesktopWidgetGeometryChange();
    Q_INVOKABLE bool undoDesktopWidgetChange();
    Q_INVOKABLE bool beginDesktopWidgetGeometryChange(ItemContainer *item, QObject *owner, bool showPlacementGuide = true);
    Q_INVOKABLE void endDesktopWidgetGeometryChange(ItemContainer *item, QObject *owner);
    bool configureDesktopWidgetsOnClick() const;
    void setConfigureDesktopWidgetsOnClick(bool enabled);
    Q_INVOKABLE void applyDesktopWidgetChanges();
    ItemContainer *selectedDesktopWidget() const;
    Q_INVOKABLE void selectDesktopWidget(ItemContainer *item);
    Q_INVOKABLE void focusDesktopWidgetInspectorById(uint appletId);
    Q_INVOKABLE void clearDesktopWidgetSelection();
    Q_INVOKABLE void focusDesktopWidgetInspector(ItemContainer *item);
    Q_INVOKABLE QRectF desktopWidgetDropRect(const QPointF &position) const;
    Q_INVOKABLE bool addDesktopWidget(const QString &pluginId, const QPointF &position, bool placedByDrop);

    Q_INVOKABLE void save();
    Q_INVOKABLE void showPlaceHolderAt(const QRectF &geom);
    Q_INVOKABLE void showPlaceHolderForItem(ItemContainer *item);
    Q_INVOKABLE void hidePlaceHolder();

    Q_INVOKABLE bool isRectAvailable(qreal x, qreal y, qreal width, qreal height);
    Q_INVOKABLE bool itemIsManaged(ItemContainer *item);
    Q_INVOKABLE void positionItem(ItemContainer *item);
    Q_INVOKABLE void restoreItem(ItemContainer *item);
    Q_INVOKABLE void releaseSpace(ItemContainer *item);

Q_SIGNALS:
    /**
     * An applet has been refused by the layout: acceptsAppletCallback
     * returned false and will need to be managed in a different way
     */
    void appletRefused(QObject *applet, int x, int y);

    void configKeyChanged();
    void fallbackConfigKeyChanged();
    void relayoutLockChanged();
    void containmentChanged();
    void minimumItemWidthChanged();
    void minimumItemHeightChanged();
    void defaultItemWidthChanged();
    void defaultItemHeightChanged();
    void cellWidthChanged();
    void cellHeightChanged();
    void acceptsAppletCallbackChanged();
    void appletContainerComponentChanged();
    void placeHolderChanged();
    void eventManagerToFilterChanged();
    void editModeConditionChanged();
    void editModeChanged();
    void editModeRequested();
    void containmentItemChanged();
    void desktopWidgetEditingChanged();
    void desktopWidgetDraftChanged();
    void configureDesktopWidgetsOnClickChanged();
    void selectedDesktopWidgetChanged();
    void desktopWidgetInspectorRequested();
    void desktopWidgetSelected();
    void desktopWidgetPlacementRejected();

protected:
    bool childMouseEventFilter(QQuickItem *item, QEvent *event) override;
    void updatePolish() override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

    // void classBegin() override;
    void componentComplete() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

    void touchEvent(QTouchEvent *event) override;
    void touchUngrabEvent() override;

private Q_SLOTS:
    void appletAdded(Plasma::Applet *applet);
    void appletRemoved(Plasma::Applet *applet);

private:
    struct DesktopWidgetState {
        QPointer<Plasma::Applet> applet;
        QRectF geometry;
        QSizeF minimumSize;
        QSizeF preferredSize;
        qreal rotation = 0;
        bool visible = false;
        bool managed = false;
        bool removed = false;
        bool added = false;
        bool geometryChanged = false;
        bool mutableAtStart = false;
        QPointer<QAction> originalRemoveAction;
        QPointer<QAction> previewRemoveAction;
    };

    struct DesktopWidgetChange {
        QPointer<ItemContainer> item;
        QRectF geometry;
        qreal rotation;
        bool managed;
        bool removed;
        QPointer<QObject> owner;
        bool showPlacementGuide = false;
    };

    AppletContainer *createContainerForApplet(PlasmaQuick::AppletQuickItem *appletItem);

    void handleMoveEvent(const QPointF &scenePosition);
    void handleReleaseEvent();
    void saveLayout();
    void trackDesktopWidget(Plasma::Applet *applet, AppletContainer *item, bool added);
    void captureDesktopWidgetGeometry(DesktopWidgetState &state, AppletContainer *item) const;
    void updateDesktopWidgetGeometryDirty(ItemContainer *item);
    QRectF desktopWidgetPlacement(const QSizeF &size, const QPointF &position, bool placedByDrop) const;
    bool reserveDesktopWidgetFit(AppletContainer *item);
    bool validateDesktopWidgetAdditions();
    void previewDesktopWidgetRemoval(Plasma::Applet *applet);
    bool restoreDesktopWidgetGeometry(const DesktopWidgetChange &before);
    void saveDesktopWidgetLayout();
    void discardDesktopWidgetChanges();
    void restoreDesktopWidgetRemoveAction(const DesktopWidgetState &state);

    QString m_configKey;
    QString m_fallbackConfigKey;
    QTimer *m_saveLayoutTimer;
    QTimer *m_layoutChangeTimer;
    LayoutChanges m_layoutChanges = NoChange;

    Plasma::Containment *m_containment = nullptr;
    QQmlComponent *m_appletContainerComponent = nullptr;
    QPointer<PlasmaQuick::AppletQuickItem> m_containmentItem;

    AbstractLayoutManager *m_layoutManager = nullptr;

    QPointer<ItemContainer> m_placeHolder;
    QPointer<QQuickItem> m_eventManagerToFilter;

    QTimer *m_pressAndHoldTimer;

    QJSValue m_acceptsAppletCallback;

    AppletsLayout::EditModeCondition m_editModeCondition = AppletsLayout::Manual;

    QHash<Plasma::Applet *, AppletContainer *> m_containerForApplet;
    QHash<Plasma::Applet *, DesktopWidgetState> m_desktopWidgetSnapshot;
    QList<DesktopWidgetChange> m_desktopWidgetHistory;
    std::optional<DesktopWidgetChange> m_desktopWidgetGeometryChange;
    QPointer<Plasma::Applet> m_desktopWidgetBeingAdded;
    QRectF m_desktopWidgetAdditionPlacement;
    QPointer<ItemContainer> m_selectedDesktopWidget;

    QSizeF m_minimumItemSize;
    QSizeF m_defaultItemSize;
    QSizeF m_savedSize;
    QRectF m_geometryBeforeResolutionChange;

    QPointF m_touchDownPosition = QPoint(-1, -1);
    bool m_touchDownWasEditMode = false;
    bool m_editMode = false;
    bool m_relayoutLock = false;
    bool m_desktopWidgetEditing = false;
    bool m_configureDesktopWidgetsOnClick = false;
    bool m_addingDesktopWidget = false;
    bool m_applyingDesktopWidgetEditing = false;
    bool m_finishingDesktopWidgetEditing = false;
    bool m_saveAfterDesktopWidgetEditing = false;
};

Q_DECLARE_OPERATORS_FOR_FLAGS(AppletsLayout::LayoutChanges)
