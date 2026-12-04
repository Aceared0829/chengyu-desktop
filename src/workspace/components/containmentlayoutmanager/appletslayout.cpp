/*
    SPDX-FileCopyrightText: 2019 Marco Martin <mart@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "appletslayout.h"
#include "appletcontainer.h"
#include "containmentlayoutmanager_debug.h"
#include "gridlayoutmanager.h"

#include <QAction>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QScopedValueRollback>
#include <QSet>
#include <QStyleHints>
#include <QTimer>

// Plasma
#include <Plasma/Containment>
#include <Plasma/Corona>
#include <PlasmaQuick/AppletQuickItem>
#include <algorithm>
#include <chrono>
#include <utility>

using namespace std::chrono_literals;

namespace
{
QSizeF layoutSizeHint(const ItemContainer *item, const char *widthProperty, const char *heightProperty)
{
    const auto *layout = item->layoutAttached();
    return layout ? QSizeF(layout->property(widthProperty).toReal(), layout->property(heightProperty).toReal()) : QSizeF();
}
}

AppletsLayout::AppletsLayout(QQuickItem *parent)
    : QQuickItem(parent)
{
    m_layoutManager = new GridLayoutManager(this);

    setFlags(QQuickItem::ItemIsFocusScope);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptTouchEvents(true);

    m_saveLayoutTimer = new QTimer(this);
    m_saveLayoutTimer->setSingleShot(true);
    m_saveLayoutTimer->setInterval(100ms);
    connect(m_layoutManager, &AbstractLayoutManager::layoutNeedsSaving, this, &AppletsLayout::save);
    connect(m_saveLayoutTimer, &QTimer::timeout, this, &AppletsLayout::saveLayout);

    m_layoutChangeTimer = new QTimer(this);
    m_layoutChangeTimer->setSingleShot(true);
    m_layoutChangeTimer->setInterval(100ms);
    connect(m_layoutChangeTimer, &QTimer::timeout, this, [this]() {
        // We can't assume m_containment to be valid: if we load in a plasmoid that can run also
        // in "applet" mode, m_containment will never be valid
        if (!m_containment || width() <= 0 || height() <= 0 || m_relayoutLock || m_desktopWidgetEditing) {
            return;
        }

        const QString &serializedConfig = m_containment->config().readEntry(m_configKey, "");
        if ((m_layoutChanges & ConfigKeyChange)) {
            if (!m_configKey.isEmpty() && m_containment) {
                m_layoutManager->parseLayout(serializedConfig);
                if (width() > 0 && height() > 0) {
                    if (m_geometryBeforeResolutionChange.isEmpty()) {
                        m_layoutManager->resetLayoutFromConfig(QRectF(), QRectF());
                    } else {
                        m_layoutManager->resetLayoutFromConfig(QRectF(x(), y(), width(), height()), m_geometryBeforeResolutionChange);
                    }
                    m_savedSize = size();
                }
            }
        } else if (m_layoutChanges & SizeChange) {
            const QRect newGeom(x(), y(), width(), height());
            // The size has been restored from the last one it has been saved: restore that exact same layout
            if (newGeom.size() == m_savedSize) {
                m_layoutManager->resetLayoutFromConfig(QRectF(), QRectF());

                // If the resize is consequence of a screen resolution change, queue a relayout maintaining the distance between screen edges
            } else if (!m_geometryBeforeResolutionChange.isEmpty()) {
                m_layoutManager->layoutGeometryChanged(newGeom, m_geometryBeforeResolutionChange);
                m_geometryBeforeResolutionChange = QRectF();

                // If the user doesn't move a widget after this is done, the widget positions won't be saved and they will be in the wrong
                // places on next login, so save them now.

                save();
            }
        }
        m_layoutChanges = NoChange;
    });
    m_pressAndHoldTimer = new QTimer(this);
    m_pressAndHoldTimer->setSingleShot(true);
    connect(m_pressAndHoldTimer, &QTimer::timeout, this, [this]() {
        if (!editMode() && m_editModeCondition != Locked) {
            setEditMode(true);
            Q_EMIT editModeRequested();
        }
    });
}

AppletsLayout::~AppletsLayout()
{
    m_finishingDesktopWidgetEditing = true;
    const auto snapshot = std::exchange(m_desktopWidgetSnapshot, {});
    QList<QPointer<AppletContainer>> items;
    for (auto *item : std::as_const(m_containerForApplet)) {
        items.append(item);
    }
    for (const auto &state : snapshot) {
        restoreDesktopWidgetRemoveAction(state);
    }
    for (const auto &item : items) {
        if (item) {
            item->finishDesktopWidgetConfiguration(false);
        }
    }
}

Plasma::Containment *AppletsLayout::containment() const
{
    return m_containment;
}

void AppletsLayout::setContainment(Plasma::Containment *containment)
{
    // Forbid changing containment at runtime
    if (m_containment || !containment->isContainment()) {
        qCWarning(CONTAINMENTLAYOUTMANAGER_DEBUG) << "Error: cannot change the containment to AppletsLayout";
        return;
    }

    m_containment = containment;

    connect(m_containment, &Plasma::Containment::appletAdded, this, &AppletsLayout::appletAdded);
    connect(m_containment, &Plasma::Containment::appletRemoved, this, &AppletsLayout::appletRemoved);

    Q_EMIT containmentChanged();
}

PlasmaQuick::AppletQuickItem *AppletsLayout::containmentItem() const
{
    return m_containmentItem;
}

void AppletsLayout::setContainmentItem(PlasmaQuick::AppletQuickItem *containmentItem)
{
    if (containmentItem == m_containmentItem) {
        return;
    }

    m_containmentItem = containmentItem;

    Q_EMIT containmentItemChanged();
}

QString AppletsLayout::configKey() const
{
    return m_configKey;
}

void AppletsLayout::setConfigKey(const QString &key)
{
    if (m_configKey == key) {
        return;
    }

    setDesktopWidgetEditing(false);
    m_configKey = key;

    // Reloading everything from the new config is expansive, event compress it
    m_layoutChanges |= ConfigKeyChange;
    m_layoutChangeTimer->start();

    Q_EMIT configKeyChanged();
}

QString AppletsLayout::fallbackConfigKey() const
{
    return m_fallbackConfigKey;
}

void AppletsLayout::setFallbackConfigKey(const QString &key)
{
    if (m_fallbackConfigKey == key) {
        return;
    }

    m_fallbackConfigKey = key;

    Q_EMIT fallbackConfigKeyChanged();
}

bool AppletsLayout::relayoutLock() const
{
    return m_relayoutLock;
}

void AppletsLayout::setRelayoutLock(bool lock)
{
    if (lock == m_relayoutLock) {
        return;
    }

    m_relayoutLock = lock;

    if (!lock && m_layoutChanges != NoChange) {
        m_layoutChangeTimer->start();
    }

    Q_EMIT relayoutLockChanged();
}

QJSValue AppletsLayout::acceptsAppletCallback() const
{
    return m_acceptsAppletCallback;
}

qreal AppletsLayout::minimumItemWidth() const
{
    return m_minimumItemSize.width();
}

void AppletsLayout::setMinimumItemWidth(qreal width)
{
    if (qFuzzyCompare(width, m_minimumItemSize.width())) {
        return;
    }

    m_minimumItemSize.setWidth(width);

    Q_EMIT minimumItemWidthChanged();
}

qreal AppletsLayout::minimumItemHeight() const
{
    return m_minimumItemSize.height();
}

void AppletsLayout::setMinimumItemHeight(qreal height)
{
    if (qFuzzyCompare(height, m_minimumItemSize.height())) {
        return;
    }

    m_minimumItemSize.setHeight(height);

    Q_EMIT minimumItemHeightChanged();
}

qreal AppletsLayout::defaultItemWidth() const
{
    return m_defaultItemSize.width();
}

void AppletsLayout::setDefaultItemWidth(qreal width)
{
    if (qFuzzyCompare(width, m_defaultItemSize.width())) {
        return;
    }

    m_defaultItemSize.setWidth(width);

    Q_EMIT defaultItemWidthChanged();
}

qreal AppletsLayout::defaultItemHeight() const
{
    return m_defaultItemSize.height();
}

void AppletsLayout::setDefaultItemHeight(qreal height)
{
    if (qFuzzyCompare(height, m_defaultItemSize.height())) {
        return;
    }

    m_defaultItemSize.setHeight(height);

    Q_EMIT defaultItemHeightChanged();
}

qreal AppletsLayout::cellWidth() const
{
    return m_layoutManager->cellSize().width();
}

void AppletsLayout::setCellWidth(qreal width)
{
    if (qFuzzyCompare(width, m_layoutManager->cellSize().width())) {
        return;
    }

    m_layoutManager->setCellSize(QSizeF(width, m_layoutManager->cellSize().height()));

    Q_EMIT cellWidthChanged();
}

qreal AppletsLayout::cellHeight() const
{
    return m_layoutManager->cellSize().height();
}

void AppletsLayout::setCellHeight(qreal height)
{
    if (qFuzzyCompare(height, m_layoutManager->cellSize().height())) {
        return;
    }

    m_layoutManager->setCellSize(QSizeF(m_layoutManager->cellSize().width(), height));

    Q_EMIT cellHeightChanged();
}

void AppletsLayout::setAcceptsAppletCallback(const QJSValue &callback)
{
    if (m_acceptsAppletCallback.strictlyEquals(callback)) {
        return;
    }

    if (!callback.isNull() && !callback.isCallable()) {
        return;
    }

    m_acceptsAppletCallback = callback;

    Q_EMIT acceptsAppletCallbackChanged();
}

QQmlComponent *AppletsLayout::appletContainerComponent() const
{
    return m_appletContainerComponent;
}

void AppletsLayout::setAppletContainerComponent(QQmlComponent *component)
{
    if (m_appletContainerComponent == component) {
        return;
    }

    m_appletContainerComponent = component;

    Q_EMIT appletContainerComponentChanged();
}

AppletsLayout::EditModeCondition AppletsLayout::editModeCondition() const
{
    return m_editModeCondition;
}

void AppletsLayout::setEditModeCondition(AppletsLayout::EditModeCondition condition)
{
    if (m_editModeCondition == condition) {
        return;
    }

    if (m_editModeCondition == Locked) {
        setEditMode(false);
    }
    if (condition == Locked) {
        setDesktopWidgetEditing(false);
    }

    m_editModeCondition = condition;

    Q_EMIT editModeConditionChanged();
}

bool AppletsLayout::editMode() const
{
    return m_editMode || m_desktopWidgetEditing;
}

void AppletsLayout::setEditMode(bool editMode)
{
    const bool wasEditing = this->editMode();
    m_editMode = editMode;
    if (wasEditing != this->editMode()) {
        Q_EMIT editModeChanged();
    }
}

bool AppletsLayout::desktopWidgetEditing() const
{
    return m_desktopWidgetEditing;
}

void AppletsLayout::setDesktopWidgetEditing(bool editing)
{
    if (m_finishingDesktopWidgetEditing || m_desktopWidgetEditing == editing) {
        return;
    }
    if (!editing) {
        finishDesktopWidgetEditing(false);
        return;
    }
    if (m_editMode || m_configKey.isEmpty() || !m_containment || !m_containment->isUiReady() || m_containment->immutability() != Plasma::Types::Mutable) {
        return;
    }

    // Ordinary applet edit overlays may still be open when the desktop editor
    // is entered. Dismiss them so locked applets cannot reuse an old handle.
    for (auto *item : std::as_const(m_containerForApplet)) {
        if (item->editMode()) {
            item->cancelEdit();
        }
    }

    const bool savePending = m_saveLayoutTimer->isActive();
    m_saveLayoutTimer->stop();
    m_desktopWidgetEditing = true;
    // Update the QML position behaviors before capturing geometry. An earlier
    // snap must finish at its target before the draft can move the same item.
    Q_EMIT desktopWidgetEditingChanged();
    if (savePending) {
        saveLayout();
    }
    for (auto it = m_containerForApplet.cbegin(); it != m_containerForApplet.cend(); ++it) {
        auto *applet = it.key();
        auto *item = it.value();
        auto &state = m_desktopWidgetSnapshot[applet];
        state.applet = applet;
        state.geometry = QRectF(item->position(), item->size());
        state.minimumSize = layoutSizeHint(item, "minimumWidth", "minimumHeight");
        state.preferredSize = layoutSizeHint(item, "preferredWidth", "preferredHeight");
        state.rotation = item->rotation();
        state.visible = item->isVisible();
        state.managed = m_layoutManager->itemIsManaged(item);
        state.mutableAtStart = item->isDesktopWidgetMutable();

        if (auto *removeAction = applet->internalAction(QStringLiteral("remove"))) {
            auto *previewAction = new QAction(removeAction->icon(), removeAction->text(), this);
            previewAction->setEnabled(removeAction->isEnabled());
            previewAction->setVisible(removeAction->isVisible());
            state.originalRemoveAction = removeAction;
            state.previewRemoveAction = previewAction;
            connect(previewAction, &QAction::triggered, this, [this, applet]() {
                previewDesktopWidgetRemoval(applet);
            });
            disconnect(removeAction, &QObject::destroyed, applet, nullptr);
            applet->setInternalAction(QStringLiteral("remove"), previewAction);
        }
    }
    Q_EMIT editModeChanged();
}

void AppletsLayout::previewDesktopWidgetRemoval(Plasma::Applet *applet)
{
    const auto found = m_desktopWidgetSnapshot.find(applet);
    auto *item = m_containerForApplet.value(applet);
    if (!m_desktopWidgetEditing || found == m_desktopWidgetSnapshot.end() || found->removed || !item || applet->immutability() != Plasma::Types::Mutable) {
        return;
    }

    found->removed = true;
    if (m_selectedDesktopWidget == item) {
        m_selectedDesktopWidget.clear();
        Q_EMIT selectedDesktopWidgetChanged();
    }
    item->cancelEdit();
    hidePlaceHolder();
    item->setVisible(false);
    m_layoutManager->releaseSpace(item);
}

ItemContainer *AppletsLayout::selectedDesktopWidget() const
{
    return m_selectedDesktopWidget;
}

void AppletsLayout::selectDesktopWidget(ItemContainer *item)
{
    if (!m_desktopWidgetEditing || !item || item->layout() != this || !item->isVisible() || item->editModeCondition() == ItemContainer::Locked) {
        return;
    }
    if (m_selectedDesktopWidget != item) {
        for (auto *other : std::as_const(m_containerForApplet)) {
            if (other != item && other->editMode()) {
                other->setEditMode(false);
            }
        }
        m_selectedDesktopWidget = item;
        Q_EMIT selectedDesktopWidgetChanged();
    }
    item->setEditMode(true);
}

void AppletsLayout::focusDesktopWidgetInspectorById(uint appletId)
{
    if (!m_desktopWidgetEditing) {
        return;
    }
    for (auto it = m_desktopWidgetSnapshot.cbegin(); it != m_desktopWidgetSnapshot.cend(); ++it) {
        if (const auto &applet = it->applet; applet && !it->removed && applet->id() == appletId) {
            focusDesktopWidgetInspector(m_containerForApplet.value(applet.data()));
            return;
        }
    }
}

void AppletsLayout::clearDesktopWidgetSelection()
{
    if (!m_desktopWidgetEditing) {
        return;
    }
    if (m_selectedDesktopWidget) {
        m_selectedDesktopWidget.clear();
        Q_EMIT selectedDesktopWidgetChanged();
    }
    for (auto *item : std::as_const(m_containerForApplet)) {
        if (item->editMode()) {
            item->setEditMode(false);
        }
    }
}

void AppletsLayout::focusDesktopWidgetInspector(ItemContainer *item)
{
    selectDesktopWidget(item);
    if (m_desktopWidgetEditing && item && m_selectedDesktopWidget == item) {
        Q_EMIT desktopWidgetInspectorRequested();
    }
}

void AppletsLayout::restoreDesktopWidgetRemoveAction(const DesktopWidgetState &state)
{
    if (!state.previewRemoveAction) {
        return;
    }
    // Plasma tracks destruction of registered actions by name. Disconnect the
    // proxy before restoring the original action under that name.
    if (auto *applet = state.applet.data()) {
        disconnect(state.previewRemoveAction, &QObject::destroyed, applet, nullptr);
        if (applet->internalAction(QStringLiteral("remove")) == state.previewRemoveAction) {
            if (state.originalRemoveAction) {
                applet->setInternalAction(QStringLiteral("remove"), state.originalRemoveAction);
            } else {
                applet->removeInternalAction(QStringLiteral("remove"));
                return;
            }
        }
    }
    if (state.previewRemoveAction) {
        state.previewRemoveAction->deleteLater();
    }
}

void AppletsLayout::applyDesktopWidgetChanges()
{
    if (!m_desktopWidgetEditing || m_finishingDesktopWidgetEditing || m_applyingDesktopWidgetEditing) {
        return;
    }
    const QScopedValueRollback applying(m_applyingDesktopWidgetEditing, true);
    const bool canSave = !m_configKey.isEmpty() && m_containment && m_containment->isUiReady() && m_containment->immutability() == Plasma::Types::Mutable;
    const auto lockStateUnchanged = [this]() {
        return std::ranges::all_of(m_desktopWidgetSnapshot, [](const DesktopWidgetState &state) {
            return state.applet && state.mutableAtStart == (state.applet->immutability() == Plasma::Types::Mutable);
        });
    };
    if (!canSave || !lockStateUnchanged()) {
        finishDesktopWidgetEditing(false);
        return;
    }

    QList<QPointer<AppletContainer>> editedWidgets;
    for (auto it = m_desktopWidgetSnapshot.cbegin(); it != m_desktopWidgetSnapshot.cend(); ++it) {
        if (!it->removed && it->applet && it->applet->immutability() == Plasma::Types::Mutable) {
            editedWidgets.append(m_containerForApplet.value(it.key()));
        }
    }
    QSet<QString> stagedShortcuts;
    for (const auto &item : editedWidgets) {
        if (!item) {
            continue;
        }
        if (!item->validateDesktopWidgetConfiguration()) {
            focusDesktopWidgetInspector(item);
            return;
        }
        const auto shortcut = item->desktopWidgetShortcutDraft().toString(QKeySequence::PortableText);
        if (!shortcut.isEmpty()) {
            if (stagedShortcuts.contains(shortcut)) {
                item->rejectDesktopWidgetShortcut();
                focusDesktopWidgetInspector(item);
                return;
            }
            stagedShortcuts.insert(shortcut);
        }
    }
    for (const auto &item : editedWidgets) {
        if (item && !item->applyDesktopWidgetConfigurationHooks()) {
            focusDesktopWidgetInspector(item);
            return;
        }
        if (!m_desktopWidgetEditing) {
            return;
        }
    }
    for (const auto &item : editedWidgets) {
        if (item && !item->commitDesktopWidgetConfiguration()) {
            focusDesktopWidgetInspector(item);
            return;
        }
        if (!m_desktopWidgetEditing) {
            return;
        }
    }
    finishDesktopWidgetEditing(lockStateUnchanged());
}

void AppletsLayout::finishDesktopWidgetEditing(bool apply)
{
    if (m_finishingDesktopWidgetEditing) {
        return;
    }
    const QScopedValueRollback finishing(m_finishingDesktopWidgetEditing, true);
    const auto snapshot = std::exchange(m_desktopWidgetSnapshot, {});
    const bool wasEditing = editMode();
    if (m_selectedDesktopWidget) {
        m_selectedDesktopWidget.clear();
        Q_EMIT selectedDesktopWidgetChanged();
    }
    QList<Plasma::Applet *> changed;
    QList<QPointer<Plasma::Applet>> removed;
    QList<QPointer<AppletContainer>> pendingSizeHints;
    for (auto it = snapshot.cbegin(); it != snapshot.cend(); ++it) {
        auto *applet = it.key();
        const auto &state = it.value();
        restoreDesktopWidgetRemoveAction(state);
        const QPointer<AppletContainer> item = m_containerForApplet.value(applet);
        if (!item) {
            continue;
        }
        if (item->editMode()) {
            item->cancelEdit();
        }
        if (item) {
            item->finishBackgroundPreview(apply && !state.removed);
        }
        if (item) {
            item->finishDesktopWidgetConfiguration(apply && !state.removed);
        }
        if (!item || m_containerForApplet.value(applet) != item) {
            continue;
        }
        if (!(apply && state.removed)
            && (layoutSizeHint(item, "minimumWidth", "minimumHeight") != state.minimumSize
                || layoutSizeHint(item, "preferredWidth", "preferredHeight") != state.preferredSize)) {
            pendingSizeHints.append(item);
        }
        if (apply) {
            if (state.removed) {
                removed.append(state.applet);
            } else if (state.managed && !m_layoutManager->itemIsManaged(item)) {
                // A resize can lose its grab before it returns to the grid.
                m_layoutManager->positionItemAndAssign(item);
            }
        } else if (state.removed || state.geometry != QRectF(item->position(), item->size()) || state.rotation != item->rotation()
                   || state.managed != m_layoutManager->itemIsManaged(item)) {
            changed.append(applet);
        }
    }

    // Release the changed items as a batch so swapped widgets can both reclaim
    // their original cells. Leave untouched placements and tab order alone.
    for (auto *applet : changed) {
        if (auto *item = m_containerForApplet.value(applet)) {
            m_layoutManager->releaseSpace(item);
        }
    }
    for (auto *applet : changed) {
        auto *item = m_containerForApplet.value(applet);
        if (!item) {
            continue;
        }
        const auto &state = snapshot[applet];
        item->setPosition(state.geometry.topLeft());
        item->setSize(state.geometry.size());
        item->setRotation(state.rotation);
        if (state.removed) {
            item->setVisible(state.visible);
        }
        if (state.managed) {
            m_layoutManager->assignSpace(item, state.geometry);
        }
    }
    // A native settings page can apply a new size constraint while the widget
    // is selected. Recheck it after all draft geometry has been settled.
    bool resizedForSettings = false;
    for (const auto &item : pendingSizeHints) {
        if (!item || item->layout() != this) {
            continue;
        }
        const QRectF before(item->position(), item->size());
        Q_EMIT item->sizeHintsChanged();
        resizedForSettings |= before != QRectF(item->position(), item->size());
    }
    hidePlaceHolder();
    m_desktopWidgetEditing = false;
    for (const auto &applet : removed) {
        if (applet) {
            applet->destroy();
        }
    }
    if (apply) {
        saveLayout();
    } else if (resizedForSettings || m_saveAfterDesktopWidgetEditing) {
        save();
    }
    m_saveAfterDesktopWidgetEditing = false;
    if (m_layoutChanges != NoChange) {
        m_layoutChangeTimer->start();
    }
    Q_EMIT desktopWidgetEditingChanged();
    if (wasEditing != editMode()) {
        Q_EMIT editModeChanged();
    }
}

ItemContainer *AppletsLayout::placeHolder() const
{
    return m_placeHolder;
}

void AppletsLayout::setPlaceHolder(ItemContainer *placeHolder)
{
    if (m_placeHolder == placeHolder) {
        return;
    }

    m_placeHolder = placeHolder;
    m_placeHolder->setParentItem(this);
    m_placeHolder->setZ(9999);
    m_placeHolder->setOpacity(false);

    Q_EMIT placeHolderChanged();
}

QQuickItem *AppletsLayout::eventManagerToFilter() const
{
    return m_eventManagerToFilter;
}

void AppletsLayout::setEventManagerToFilter(QQuickItem *item)
{
    if (m_eventManagerToFilter == item) {
        return;
    }

    m_eventManagerToFilter = item;
    if (m_eventManagerToFilter) {
        m_eventManagerToFilter->setAcceptTouchEvents(true);
    }
    setFiltersChildMouseEvents(m_eventManagerToFilter);
    Q_EMIT eventManagerToFilterChanged();
}

void AppletsLayout::save()
{
    if (!m_desktopWidgetEditing) {
        m_saveLayoutTimer->start();
    }
}

void AppletsLayout::saveLayout()
{
    // The save timer is suspended while a desktop draft is open. Only the
    // pre-draft placement and the explicitly accepted placement are written.
    if (m_configKey.isEmpty() || !m_containment || !m_containment->isUiReady()) {
        return;
    }
    const QString serializedConfig = m_layoutManager->serializeLayout();
    m_containment->config().writeEntry(m_configKey, serializedConfig);
    m_containment->config().writeEntry(m_fallbackConfigKey, serializedConfig);
    m_layoutManager->parseLayout(serializedConfig);
    m_savedSize = size();
    m_containment->corona()->requireConfigSync();
}

void AppletsLayout::showPlaceHolderAt(const QRectF &geom)
{
    if (!m_placeHolder) {
        return;
    }

    m_placeHolder->setPosition(geom.topLeft());
    m_placeHolder->setSize(geom.size());

    m_layoutManager->positionItem(m_placeHolder);
}

void AppletsLayout::showPlaceHolderForItem(ItemContainer *item)
{
    if (!m_placeHolder) {
        return;
    }

    m_placeHolder->setPreferredLayoutDirection(item->preferredLayoutDirection());
    m_placeHolder->setPosition(item->position());
    m_placeHolder->setSize(item->size());

    // Make the placeholder respect the minimum size defined by the applet
    m_placeHolder->m_layoutAttached = item->layoutAttached();

    m_layoutManager->positionItem(m_placeHolder);

    m_placeHolder->m_layoutAttached = nullptr;

    m_placeHolder->setProperty("opacity", 1);
}

void AppletsLayout::hidePlaceHolder()
{
    if (!m_placeHolder) {
        return;
    }

    m_placeHolder->setProperty("opacity", 0);
}

bool AppletsLayout::isRectAvailable(qreal x, qreal y, qreal width, qreal height)
{
    return m_layoutManager->isRectAvailable(QRectF(x, y, width, height));
}

bool AppletsLayout::itemIsManaged(ItemContainer *item)
{
    if (!item) {
        return false;
    }

    return m_layoutManager->itemIsManaged(item);
}

void AppletsLayout::positionItem(ItemContainer *item)
{
    if (!item) {
        return;
    }

    item->setParent(this);
    m_layoutManager->positionItemAndAssign(item);
}

void AppletsLayout::restoreItem(ItemContainer *item)
{
    m_layoutManager->restoreItem(item);
}

void AppletsLayout::releaseSpace(ItemContainer *item)
{
    if (!item) {
        return;
    }

    m_layoutManager->releaseSpace(item);
}

void AppletsLayout::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    // Ignore completely moves without resize
    if (newGeometry.size() == oldGeometry.size()) {
        QQuickItem::geometryChange(newGeometry, oldGeometry);
        return;
    }

    setDesktopWidgetEditing(false);

    // Don't care for anything happening before the containment is ready
    if (!m_containment || !m_containment->corona() || !m_containment->isUiReady()) {
        QQuickItem::geometryChange(newGeometry, oldGeometry);
        return;
    }

    // Only do a layouting procedure if we received a valid size
    if (!newGeometry.isEmpty() && newGeometry != oldGeometry) {
        m_layoutChanges |= SizeChange;
        m_layoutChangeTimer->start();
    }

    QQuickItem::geometryChange(newGeometry, oldGeometry);
}

void AppletsLayout::updatePolish()
{
    if (!m_desktopWidgetEditing) {
        m_layoutManager->resetLayout();
        m_savedSize = size();
    }
}

void AppletsLayout::componentComplete()
{
    if (!m_containment) {
        QQuickItem::componentComplete();
        return;
    }

    if (!m_configKey.isEmpty()) {
        const QString &serializedConfig = m_containment->config().readEntry(m_configKey, "");
        if (!serializedConfig.isEmpty()) {
            m_layoutManager->parseLayout(serializedConfig);
        } else {
            m_layoutManager->parseLayout(m_containment->config().readEntry(m_fallbackConfigKey, ""));
        }
    }

    for (auto *applet : m_containment->applets()) {
        PlasmaQuick::AppletQuickItem *appletItem = PlasmaQuick::AppletQuickItem::itemForApplet(applet);

        if (!appletItem) {
            continue;
        }

        AppletContainer *container = createContainerForApplet(appletItem);
        if (width() > 0 && height() > 0) {
            m_layoutManager->positionItemAndAssign(container);
        }
    }

    // layout all extra non applet items
    if (width() > 0 && height() > 0) {
        for (auto *child : childItems()) {
            auto *item = qobject_cast<ItemContainer *>(child);
            if (item && item != m_placeHolder && !m_layoutManager->itemIsManaged(item)) {
                m_layoutManager->positionItemAndAssign(item);
            }
        }
    }

    if (m_containment && m_containment->corona()) {
        // We inhibit save during startup, so actually save now that startup is completed
        connect(m_containment, &Plasma::Containment::uiReadyChanged, this, [this]() {
            save();
        });
        // When the screen geometry changes, we need to know the geometry just before it did, so we can apply out heuristic of keeping the distance with borders
        // constant
        connect(m_containment->corona(), &Plasma::Corona::screenGeometryChanged, this, [this](int id) {
            if (m_containment->screen() == id) {
                setDesktopWidgetEditing(false);
                m_geometryBeforeResolutionChange = QRectF(x(), y(), width(), height());
                m_layoutChangeTimer->start();
            }
        });
        // If the containment is moved to a different screen, treat it like a resolution change
        connect(m_containment, &Plasma::Containment::screenChanged, this, [this]() {
            setDesktopWidgetEditing(false);
            m_geometryBeforeResolutionChange = QRectF(x(), y(), width(), height());
            m_layoutChangeTimer->start();
        });
    }
    QQuickItem::componentComplete();
}

bool AppletsLayout::childMouseEventFilter(QQuickItem *item, QEvent *event)
{
    if (item != m_eventManagerToFilter) {
        return QQuickItem::childMouseEventFilter(item, event);
    }

    switch (event->type()) {
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchCancel:
    case QEvent::TouchEnd: {
        touchEvent(static_cast<QTouchEvent *>(event));
        break;
    }

    default:
        break;
    }

    return QQuickItem::childMouseEventFilter(item, event);
}

void AppletsLayout::mousePressEvent(QMouseEvent *event)
{
    // If any container is in edit mode, accept the press event so we can
    // cancel the edit mode. If not, don't accept the event so it can be
    // passed on to other parts.
    if (const auto children = childItems(); std::ranges::none_of(children, [](QQuickItem *child) {
            auto container = qobject_cast<ItemContainer *>(child);
            return container ? container->editMode() : false;
        })) {
        event->setAccepted(false);
    }
}

void AppletsLayout::mouseReleaseEvent(QMouseEvent *event)
{
    Q_UNUSED(event)
    handleReleaseEvent();
}

void AppletsLayout::touchEvent(QTouchEvent *event)
{
    const auto &point = *(event->points().cbegin());

    // Do a long press to go in edit mode only with a single point
    if (event->points().length() != 1) {
        m_pressAndHoldTimer->stop();
    }

    if (event->type() == QEvent::TouchCancel) {
        handleReleaseEvent();
        return;
    }

    switch (point.state()) {
    case QEventPoint::State::Pressed: {
        if (!editMode()) {
            if (m_editModeCondition == AppletsLayout::Manual) {
                break;
            } else if (m_editModeCondition == AppletsLayout::AfterPressAndHold && event->points().length() == 1) {
                m_pressAndHoldTimer->start(QGuiApplication::styleHints()->mousePressAndHoldInterval());
            }
        }
        forceActiveFocus(Qt::MouseFocusReason);
        m_touchDownWasEditMode = editMode();
        m_touchDownPosition = point.scenePosition();
        break;
    }

    case QEventPoint::State::Updated: {
        if (editMode()) {
            break;
        }
        if (m_editModeCondition == AppletsLayout::Manual) {
            break;
        } else if (QPointF(point.scenePosition() - m_touchDownPosition).manhattanLength() >= QGuiApplication::styleHints()->startDragDistance()) {
            m_pressAndHoldTimer->stop();
        }
        break;
    }

    case QEventPoint::State::Released: {
        handleReleaseEvent();
        break;
    }

    default:
        QQuickItem::touchEvent(event); // Ignore the event
        break;
    }
}

void AppletsLayout::touchUngrabEvent()
{
    m_pressAndHoldTimer->stop();
}

void AppletsLayout::appletAdded(Plasma::Applet *applet)
{
    if (m_finishingDesktopWidgetEditing) {
        QMetaObject::invokeMethod(
            this,
            [this, pending = QPointer(applet)] {
                if (pending && m_containment && m_containment->applets().contains(pending.data())) {
                    appletAdded(pending);
                }
            },
            Qt::QueuedConnection);
        return;
    }
    // External plugins may still add items while the dedicated editor is open.
    // Leave the draft before positioning such an item in the persisted layout.
    setDesktopWidgetEditing(false);
    PlasmaQuick::AppletQuickItem *appletItem = PlasmaQuick::AppletQuickItem::itemForApplet(applet);

    // maybe even an assert?
    if (!appletItem) {
        return;
    }

    QPointF pos(appletItem->x(), appletItem->y());

    if (m_acceptsAppletCallback.isCallable()) {
        QQmlEngine *engine = QQmlEngine::contextForObject(this)->engine();
        Q_ASSERT(engine);
        QJSValueList args;
        args << engine->newQObject(applet) << QJSValue(pos.x()) << QJSValue(pos.y());

        if (!m_acceptsAppletCallback.call(args).toBool()) {
            Q_EMIT appletRefused(applet, pos.x(), pos.y());
            return;
        }
    }

    AppletContainer *container = createContainerForApplet(appletItem);
    container->setPosition(pos);
    container->setVisible(true);

    m_layoutManager->positionItemAndAssign(container);
}

void AppletsLayout::appletRemoved(Plasma::Applet *applet)
{
    const auto snapshot = m_desktopWidgetSnapshot.find(applet);
    const bool removedDuringDraft = snapshot != m_desktopWidgetSnapshot.end();
    if (removedDuringDraft) {
        const auto state = snapshot.value();
        m_desktopWidgetSnapshot.erase(snapshot);
        restoreDesktopWidgetRemoveAction(state);
    }
    PlasmaQuick::AppletQuickItem *appletItem = PlasmaQuick::AppletQuickItem::itemForApplet(applet);

    AppletContainer *container = m_containerForApplet.value(applet);
    if (!container) {
        if (removedDuringDraft) {
            setDesktopWidgetEditing(false);
        }
        return;
    }

    m_layoutManager->releaseSpace(container);
    m_containerForApplet.remove(applet);
    m_saveAfterDesktopWidgetEditing |= m_finishingDesktopWidgetEditing;
    container->finishDesktopWidgetConfiguration(false);
    if (appletItem) {
        appletItem->setParentItem(nullptr);
    }
    container->setParentItem(nullptr);
    container->deleteLater();
    if (removedDuringDraft) {
        setDesktopWidgetEditing(false);
        save();
    }
}

AppletContainer *AppletsLayout::createContainerForApplet(PlasmaQuick::AppletQuickItem *appletItem)
{
    AppletContainer *container = m_containerForApplet.value(appletItem->applet());

    if (container) {
        return container;
    }

    bool createdFromQml = true;

    if (m_appletContainerComponent) {
        QQmlContext *context = QQmlEngine::contextForObject(this);
        Q_ASSERT(context);
        QObject *instance = m_appletContainerComponent->beginCreate(context);
        container = qobject_cast<AppletContainer *>(instance);
        if (container) {
            container->setParent(this);
            container->setParentItem(this);
        } else {
            qCWarning(CONTAINMENTLAYOUTMANAGER_DEBUG) << "Error: provided component not an AppletContainer instance";
            if (instance) {
                instance->deleteLater();
            }
            createdFromQml = false;
        }
    }

    if (!container) {
        container = new AppletContainer(this);
    }

    container->setVisible(false);

    const QSizeF appletSize = appletItem->size();
    container->setContentItem(appletItem);

    m_containerForApplet[appletItem->applet()] = container;
    container->setLayout(this);
    container->setKey(QLatin1String("Applet-") + QString::number(appletItem->applet()->id()));

    const bool geometryWasSaved = m_layoutManager->restoreItem(container);

    if (!geometryWasSaved) {
        container->setPosition(QPointF(appletItem->x() - container->leftPadding(), appletItem->y() - container->topPadding()));

        if (!appletSize.isEmpty()) {
            container->setSize(QSizeF(qMax(m_minimumItemSize.width(), appletSize.width() + container->leftPadding() + container->rightPadding()),
                                      qMax(m_minimumItemSize.height(), appletSize.height() + container->topPadding() + container->bottomPadding())));
        }
    }

    if (m_appletContainerComponent && createdFromQml) {
        m_appletContainerComponent->completeCreate();
    }

    // NOTE: This has to be done here as we need the component completed to have all the bindings evaluated
    if (!geometryWasSaved && appletSize.isEmpty()) {
        if (container->initialSize().width() > m_minimumItemSize.width() && container->initialSize().height() > m_minimumItemSize.height()) {
            const QSizeF size = m_layoutManager->cellAlignedContainingSize(container->initialSize());
            container->setSize(size);
        } else {
            container->setSize(
                QSizeF(qMax(m_minimumItemSize.width(), m_defaultItemSize.width()), qMax(m_minimumItemSize.height(), m_defaultItemSize.height())));
        }
    }

    container->setVisible(true);
    appletItem->setVisible(true);

    return container;
}

void AppletsLayout::handleReleaseEvent()
{
    m_pressAndHoldTimer->stop();

    if (m_desktopWidgetEditing) {
        clearDesktopWidgetSelection();
        return;
    }

    if (editMode()) {
        return;
    }

    // Click any empty area to exit the edit mode
    for (const auto children = childItems(); auto *child : children) {
        if (auto *item = qobject_cast<ItemContainer *>(child); item && item != m_placeHolder) {
            item->setEditMode(false);
        }
    }
}

#include "moc_appletslayout.cpp"
