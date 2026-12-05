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
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSet>
#include <QStyleHints>
#include <QTimer>

// Plasma
#include <Plasma/Containment>
#include <Plasma/Corona>
#include <Plasma/PluginLoader>
#include <PlasmaQuick/AppletQuickItem>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

using namespace std::chrono_literals;

namespace
{
QSizeF layoutSizeHint(const ItemContainer *item, const char *widthProperty, const char *heightProperty)
{
    const auto *layout = item->layoutAttached();
    return layout ? QSizeF(layout->property(widthProperty).toReal(), layout->property(heightProperty).toReal()) : QSizeF();
}

KConfigGroup desktopWidgetConfigGroup(Plasma::Containment *containment, const Plasma::Applet *applet)
{
    return containment->config().group(QStringLiteral("Applets")).group(QString::number(applet->id()));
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
    for (const auto &state : snapshot) {
        if (state.added && state.applet && state.applet != m_desktopWidgetBeingAdded) {
            if (auto *owner = state.applet->containment()) {
                disconnect(owner, nullptr, this, nullptr);
            }
            state.applet->destroy();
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

bool AppletsLayout::configureDesktopWidgetsOnClick() const
{
    return m_configureDesktopWidgetsOnClick;
}

void AppletsLayout::setConfigureDesktopWidgetsOnClick(bool enabled)
{
    if (m_configureDesktopWidgetsOnClick == enabled) {
        return;
    }
    m_configureDesktopWidgetsOnClick = enabled;
    Q_EMIT configureDesktopWidgetsOnClickChanged();
}

bool AppletsLayout::desktopWidgetEditing() const
{
    return m_desktopWidgetEditing;
}

bool AppletsLayout::desktopWidgetDirty() const
{
    if (!m_desktopWidgetEditing) {
        return false;
    }
    const auto snapshot = m_desktopWidgetSnapshot;
    for (auto entry = snapshot.cbegin(); entry != snapshot.cend(); ++entry) {
        auto *item = m_containerForApplet.value(entry.key());
        if (entry->added || entry->removed || entry->geometryChanged || (item && item->hasDesktopWidgetSettingsChanges())) {
            return true;
        }
    }
    return false;
}

bool AppletsLayout::canUndoDesktopWidgetChange() const
{
    return m_desktopWidgetEditing && !m_desktopWidgetGeometryChange
        && std::ranges::any_of(m_desktopWidgetHistory, [](const DesktopWidgetChange &change) {
               return !change.item.isNull();
           });
}

bool AppletsLayout::desktopWidgetGestureActive(ItemContainer *item, QObject *owner) const
{
    return m_desktopWidgetGeometryChange && (!item || m_desktopWidgetGeometryChange->item == item)
        && (!owner || m_desktopWidgetGeometryChange->owner == owner);
}

bool AppletsLayout::desktopWidgetPlacementActive() const
{
    return m_desktopWidgetGeometryChange && m_desktopWidgetGeometryChange->showPlacementGuide;
}

bool AppletsLayout::beginDesktopWidgetGeometryChange(ItemContainer *item, QObject *owner, bool showPlacementGuide)
{
    auto *container = qobject_cast<AppletContainer *>(item);
    if (!m_desktopWidgetEditing || m_finishingDesktopWidgetEditing || m_applyingDesktopWidgetEditing || !container || item->layout() != this
        || !owner || !item->isVisible() || !container->isDesktopWidgetMutable()) {
        return false;
    }
    if (!m_desktopWidgetGeometryChange) {
        m_desktopWidgetGeometryChange = DesktopWidgetChange{
            item, QRectF(item->position(), item->size()), item->rotation(), itemIsManaged(item), false, owner, showPlacementGuide};
        Q_EMIT desktopWidgetDraftChanged();
    }
    return desktopWidgetGestureActive(item, owner);
}

void AppletsLayout::endDesktopWidgetGeometryChange(ItemContainer *item, QObject *owner)
{
    if (!item || !owner || !desktopWidgetGestureActive(item, owner)) {
        return;
    }
    const auto before = std::exchange(m_desktopWidgetGeometryChange, std::nullopt);
    if (m_desktopWidgetEditing && !m_finishingDesktopWidgetEditing
        && (before->geometry != QRectF(item->position(), item->size()) || before->rotation != item->rotation())) {
        m_desktopWidgetHistory.append(*before);
        updateDesktopWidgetGeometryDirty(item);
    }
    Q_EMIT desktopWidgetDraftChanged();
}

bool AppletsLayout::cancelDesktopWidgetGeometryChange()
{
    if (!m_desktopWidgetGeometryChange) {
        return false;
    }
    const auto before = std::exchange(m_desktopWidgetGeometryChange, std::nullopt);
    if (auto *grabber = window() ? window()->mouseGrabberItem() : nullptr) {
        grabber->ungrabMouse();
    }
    if (m_desktopWidgetEditing) {
        restoreDesktopWidgetGeometry(*before);
        hidePlaceHolder();
        Q_EMIT desktopWidgetDraftChanged();
    }
    return true;
}

bool AppletsLayout::undoDesktopWidgetChange()
{
    if (!canUndoDesktopWidgetChange() || m_applyingDesktopWidgetEditing || m_finishingDesktopWidgetEditing) {
        return false;
    }
    erase_if(m_desktopWidgetHistory, [](const DesktopWidgetChange &change) {
        return change.item.isNull();
    });
    const auto before = m_desktopWidgetHistory.takeLast();
    const bool undone = restoreDesktopWidgetGeometry(before);
    if (undone && before.item && !before.removed) {
        updateDesktopWidgetGeometryDirty(before.item);
    }
    if (!undone && m_desktopWidgetEditing) {
        m_desktopWidgetHistory.append(before);
    }
    Q_EMIT desktopWidgetDraftChanged();
    return undone;
}

bool AppletsLayout::restoreDesktopWidgetGeometry(const DesktopWidgetChange &before)
{
    const auto item = before.item;
    auto *container = qobject_cast<AppletContainer *>(item.data());
    auto *applet = container && container->applet() ? container->applet()->applet() : nullptr;
    if (!container || !container->isDesktopWidgetMutable() || item->layout() != this || !m_desktopWidgetSnapshot.contains(applet)) {
        return false;
    }

    const bool currentlyManaged = itemIsManaged(item);
    const QRectF current(item->position(), item->size());
    if (currentlyManaged) {
        m_layoutManager->releaseSpace(item);
    }
    if (before.managed && !m_layoutManager->assignSpace(item, before.geometry)) {
        if (currentlyManaged) {
            m_layoutManager->assignSpace(item, current);
        }
        return false;
    }

    item->setPosition(before.geometry.topLeft());
    if (!item) {
        return true;
    }
    item->setSize(before.geometry.size());
    if (!item) {
        return true;
    }
    item->setRotation(before.rotation);
    const auto state = m_desktopWidgetSnapshot.find(applet);
    if (item && before.removed && state != m_desktopWidgetSnapshot.end()) {
        state->removed = false;
        item->setVisible(true);
    }
    return true;
}

void AppletsLayout::setDesktopWidgetEditing(bool editing)
{
    if (m_finishingDesktopWidgetEditing || m_desktopWidgetEditing == editing) {
        return;
    }
    if (!editing) {
        discardDesktopWidgetChanges();
        return;
    }
    if (m_applyingDesktopWidgetEditing || m_editMode || m_configKey.isEmpty() || !m_containment || !m_containment->isUiReady()
        || m_containment->immutability() != Plasma::Types::Mutable) {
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
        trackDesktopWidget(it.key(), it.value(), false);
    }
    Q_EMIT desktopWidgetDraftChanged();
    Q_EMIT editModeChanged();
}

void AppletsLayout::trackDesktopWidget(Plasma::Applet *applet, AppletContainer *item, bool added)
{
    auto &state = m_desktopWidgetSnapshot[applet];
    state.applet = applet;
    state.added = added;
    state.mutableAtStart = item->isDesktopWidgetMutable();
    captureDesktopWidgetGeometry(state, item);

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

void AppletsLayout::captureDesktopWidgetGeometry(DesktopWidgetState &state, AppletContainer *item) const
{
    state.geometry = QRectF(item->position(), item->size());
    state.minimumSize = layoutSizeHint(item, "minimumWidth", "minimumHeight");
    state.preferredSize = layoutSizeHint(item, "preferredWidth", "preferredHeight");
    state.rotation = item->rotation();
    state.visible = item->isVisible();
    state.managed = m_layoutManager->itemIsManaged(item);
    state.geometryChanged = false;
}

void AppletsLayout::updateDesktopWidgetGeometryDirty(ItemContainer *item)
{
    auto *container = qobject_cast<AppletContainer *>(item);
    auto *quickItem = container ? container->applet() : nullptr;
    auto *applet = quickItem ? quickItem->applet() : nullptr;
    const auto state = m_desktopWidgetSnapshot.find(applet);
    if (state != m_desktopWidgetSnapshot.end()) {
        state->geometryChanged = state->geometry != QRectF(item->position(), item->size()) || state->rotation != item->rotation();
    }
}

QRectF AppletsLayout::desktopWidgetPlacement(const QSizeF &size, const QPointF &position, bool placedByDrop) const
{
    if (cellWidth() <= 0 || cellHeight() <= 0 || size.isEmpty() || size.width() > width() || size.height() > height()) {
        return {};
    }
    const int lastColumn = std::floor((width() - size.width()) / cellWidth());
    const int lastRow = std::floor((height() - size.height()) / cellHeight());
    const auto geometryAt = [this, size](int column, int row) {
        return QRectF(QPointF(column * cellWidth(), row * cellHeight()), size);
    };
    if (placedByDrop) {
        if (!contains(position) || !std::isfinite(position.x()) || !std::isfinite(position.y())) {
            return {};
        }
        const int column = std::clamp(qRound((position.x() - size.width() / 2) / cellWidth()), 0, lastColumn);
        const int row = std::clamp(qRound((position.y() - size.height() / 2) / cellHeight()), 0, lastRow);
        const auto geometry = geometryAt(column, row);
        return m_layoutManager->isRectAvailable(geometry) ? geometry : QRectF();
    }
    const bool rtl = QGuiApplication::layoutDirection() == Qt::RightToLeft;
    for (int row = 0; row <= lastRow; ++row) {
        for (int column = 0; column <= lastColumn; ++column) {
            const auto geometry = geometryAt(rtl ? lastColumn - column : column, row);
            if (m_layoutManager->isRectAvailable(geometry)) {
                return geometry;
            }
        }
    }
    return {};
}

QRectF AppletsLayout::desktopWidgetDropRect(const QPointF &position) const
{
    if (!m_desktopWidgetEditing || m_finishingDesktopWidgetEditing || cellWidth() <= 0 || cellHeight() <= 0) {
        return {};
    }
    const auto size = m_layoutManager->cellAlignedContainingSize(m_defaultItemSize.expandedTo(m_minimumItemSize));
    return desktopWidgetPlacement(size, position, true);
}

bool AppletsLayout::reserveDesktopWidgetFit(AppletContainer *item)
{
    if (!item || cellWidth() <= 0 || cellHeight() <= 0) {
        return false;
    }
    const QRectF current(item->position(), item->size());
    const auto minimum = layoutSizeHint(item, "minimumWidth", "minimumHeight").expandedTo(m_minimumItemSize);
    const bool managed = m_layoutManager->itemIsManaged(item);
    if (managed && current.width() >= minimum.width() && current.height() >= minimum.height()) {
        return true;
    }
    if (managed) {
        m_layoutManager->releaseSpace(item);
    }
    const auto findPlacement = [this, &current](const QSizeF &size) {
        const auto atCurrentPosition = QRectF(current.topLeft(), size);
        if (m_layoutManager->isRectAvailable(atCurrentPosition)) {
            return atCurrentPosition;
        }
        const auto nearby = desktopWidgetPlacement(size, current.center(), true);
        return nearby.isEmpty() ? desktopWidgetPlacement(size, current.center(), false) : nearby;
    };
    const auto size = m_layoutManager->cellAlignedContainingSize(current.size().expandedTo(minimum));
    auto candidate = findPlacement(size);
    const auto alignedMinimum = m_layoutManager->cellAlignedContainingSize(minimum);
    if (candidate.isEmpty() && !managed && size != alignedMinimum) {
        candidate = findPlacement(alignedMinimum);
    }
    if (candidate.isEmpty() || !m_layoutManager->assignSpace(item, candidate)) {
        if (managed) {
            m_layoutManager->assignSpace(item, current);
        }
        return false;
    }
    item->setPosition(candidate.topLeft());
    item->setSize(candidate.size());
    return true;
}

bool AppletsLayout::validateDesktopWidgetAdditions()
{
    const auto snapshot = m_desktopWidgetSnapshot;
    for (const auto &state : snapshot) {
        if (!state.added || state.removed) {
            continue;
        }
        const QPointer item(m_containerForApplet.value(state.applet));
        if (!reserveDesktopWidgetFit(item)) {
            focusDesktopWidgetInspector(item);
            Q_EMIT desktopWidgetPlacementRejected();
            return false;
        }
        if (!m_desktopWidgetEditing) {
            return false;
        }
        const auto validated = m_desktopWidgetSnapshot.find(state.applet);
        if (!item || validated == m_desktopWidgetSnapshot.end()) {
            return false;
        }
        validated->geometry = QRectF(item->position(), item->size());
    }
    return true;
}

bool AppletsLayout::addDesktopWidget(const QString &pluginId, const QPointF &position, bool placedByDrop)
{
    const QPointer self(this);
    const QPointer target(m_containment);
    const auto canAdd = [&] {
        return self && target && self->m_containment == target && self->m_desktopWidgetEditing && !self->m_finishingDesktopWidgetEditing
            && !self->m_applyingDesktopWidgetEditing && target->immutability() == Plasma::Types::Mutable;
    };
    if (!canAdd() || m_addingDesktopWidget || pluginId.isEmpty() || cellWidth() <= 0 || cellHeight() <= 0) {
        return false;
    }
    m_addingDesktopWidget = true;
    const auto endAdding = qScopeGuard([self] {
        if (self) {
            self->m_addingDesktopWidget = false;
        }
    });
    const auto preferredSize = m_layoutManager->cellAlignedContainingSize(m_defaultItemSize.expandedTo(m_minimumItemSize));
    auto placement = desktopWidgetPlacement(preferredSize, position, placedByDrop);
    if (placement.isEmpty() && !placedByDrop) {
        placement = desktopWidgetPlacement(m_layoutManager->cellAlignedContainingSize(m_minimumItemSize), position, false);
    }
    if (placement.isEmpty()) {
        return false;
    }

    auto applet = Plasma::PluginLoader::self()->loadApplet(pluginId);
    if (!canAdd() || m_desktopWidgetBeingAdded || !applet || !applet->pluginMetaData().isValid()) {
        return false;
    }
    if (const auto *nested = qobject_cast<Plasma::Containment *>(applet.get()); nested && nested->containmentType() != Plasma::Containment::CustomEmbedded) {
        return false;
    }
    auto *const pendingIdentity = applet.get();
    const QPointer pending(pendingIdentity);
    m_desktopWidgetBeingAdded = pending;
    m_desktopWidgetAdditionPlacement = placement;
    auto &state = m_desktopWidgetSnapshot[pending];
    state.applet = pending;
    state.added = true;
    state.mutableAtStart = true;
    const auto appletId = pending->id();
    bool marked = false;
    bool keep = false;
    const auto clearAddition = qScopeGuard([&] {
        if (self) {
            self->m_desktopWidgetBeingAdded.clear();
            self->m_desktopWidgetAdditionPlacement = {};
            if (!keep) {
                self->m_desktopWidgetSnapshot.remove(pendingIdentity);
                // Detach the rejected item before destroy() changes its
                // immutability. The remaining draft must stay open.
                if (pending && self->m_containerForApplet.contains(pendingIdentity)) {
                    self->appletRemoved(pendingIdentity);
                }
            }
        }
        if (!keep && marked && target) {
            if (pending && pending->containment() == target && !pending->destroyed()) {
                pending->destroy();
            } else {
                target->config().group(QStringLiteral("Applets")).group(QString::number(appletId)).deleteGroup();
            }
        }
    });

    // The native restore path discards a group marked transient. Leave the
    // applet itself mutable so it behaves normally in the draft. Mark the
    // group before plugin initialization can cause a sync.
    auto config = desktopWidgetConfigGroup(target, pending);
    if (config.isImmutable() || config.isEntryImmutable("transient")) {
        return false;
    }
    config.writeEntry("transient", true);
    marked = true;
    target->addApplet(std::move(applet), placement);
    if (!pending || !canAdd() || !m_desktopWidgetSnapshot.contains(pending)) {
        return false;
    }
    const QPointer item(m_containerForApplet.value(pending));
    if (!item || !m_layoutManager->itemIsManaged(item)) {
        if (item) {
            item->setVisible(false);
        }
        return false;
    }
    // Plasma connects its remove action during StartupCompletedConstraint.
    // Replace that action only after native insertion and startup return.
    trackDesktopWidget(pending, item, true);
    if (!pending || !canAdd() || !item || !m_desktopWidgetSnapshot.contains(pending)) {
        return false;
    }
    // The pre-existing marker bypasses libplasma's first-save branch.
    pending->save(config);
    if (!pending || !canAdd() || !item || !m_desktopWidgetSnapshot.contains(pending)) {
        return false;
    }
    Q_EMIT target->appletCreated(pending, placement);
    if (!pending || !canAdd() || !item || !m_desktopWidgetSnapshot.contains(pending)) {
        return false;
    }
    if (auto *corona = target->corona()) {
        corona->requestConfigSync();
    }
    focusDesktopWidgetInspector(item);
    keep = pending && canAdd() && item && m_desktopWidgetSnapshot.contains(pending);
    if (keep) {
        Q_EMIT desktopWidgetDraftChanged();
    }
    return keep;
}

void AppletsLayout::previewDesktopWidgetRemoval(Plasma::Applet *applet)
{
    const auto found = m_desktopWidgetSnapshot.find(applet);
    auto *item = m_containerForApplet.value(applet);
    if (!m_desktopWidgetEditing || found == m_desktopWidgetSnapshot.end() || found->removed || !item || applet->immutability() != Plasma::Types::Mutable) {
        return;
    }

    found->removed = true;
    m_desktopWidgetHistory.append(DesktopWidgetChange{item, QRectF(item->position(), item->size()), item->rotation(), itemIsManaged(item), true, {}});
    if (m_selectedDesktopWidget == item) {
        m_selectedDesktopWidget.clear();
        Q_EMIT selectedDesktopWidgetChanged();
    }
    item->cancelEdit();
    hidePlaceHolder();
    item->setVisible(false);
    m_layoutManager->releaseSpace(item);
    Q_EMIT desktopWidgetDraftChanged();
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
    if (m_selectedDesktopWidget == item) {
        Q_EMIT desktopWidgetSelected();
    }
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
    if (!m_desktopWidgetEditing || m_finishingDesktopWidgetEditing || m_applyingDesktopWidgetEditing || m_addingDesktopWidget
        || m_desktopWidgetGeometryChange) {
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
        discardDesktopWidgetChanges();
        return;
    }
    QList<QPointer<AppletContainer>> addedWidgets;
    QList<QPointer<AppletContainer>> existingWidgets;
    for (auto it = m_desktopWidgetSnapshot.cbegin(); it != m_desktopWidgetSnapshot.cend(); ++it) {
        if (!it->removed && it->applet && it->applet->immutability() == Plasma::Types::Mutable) {
            auto &widgets = it->added ? addedWidgets : existingWidgets;
            widgets.append(m_containerForApplet.value(it.key()));
        }
    }
    QSet<QString> stagedShortcuts;
    QList<std::pair<QPointer<Plasma::Applet>, QKeySequence>> shortcutChanges;
    const auto editedWidgets = addedWidgets + existingWidgets;
    for (const auto &item : editedWidgets) {
        if (!item) {
            continue;
        }
        const auto shortcut = item->desktopWidgetShortcutDraft();
        if (!item || !m_desktopWidgetEditing) {
            return;
        }
        if (!shortcut) {
            continue;
        }
        const auto key = shortcut->toString(QKeySequence::PortableText);
        if (!item->desktopWidgetShortcutAvailable(*shortcut) || (!key.isEmpty() && stagedShortcuts.contains(key))) {
            item->rejectDesktopWidgetShortcut();
            focusDesktopWidgetInspector(item);
            return;
        }
        if (!key.isEmpty()) {
            stagedShortcuts.insert(key);
        }
        shortcutChanges.append({item->applet()->applet(), *shortcut});
    }
    const auto runWidgetSettings = [this](const QList<QPointer<AppletContainer>> &widgets, bool (AppletContainer::*operation)()) {
        for (const auto &item : widgets) {
            if (!m_desktopWidgetEditing) {
                return false;
            }
            if (item && !(item.data()->*operation)()) {
                focusDesktopWidgetInspector(item);
                return false;
            }
        }
        return m_desktopWidgetEditing;
    };
    const auto prepareWidgetSettings = [&runWidgetSettings](const QList<QPointer<AppletContainer>> &widgets) {
        return runWidgetSettings(widgets, &AppletContainer::stageDesktopWidgetConfiguration)
            && runWidgetSettings(widgets, &AppletContainer::validateDesktopWidgetConfiguration);
    };
    // Only transient configuration may be written before placement is accepted.
    // Ordinary hooks can have external side effects or generate more cfg_* values.
    if (!prepareWidgetSettings(addedWidgets) || !runWidgetSettings(addedWidgets, &AppletContainer::commitDesktopWidgetConfiguration)
        || !validateDesktopWidgetAdditions() || !prepareWidgetSettings(existingWidgets)
        || !runWidgetSettings(editedWidgets, &AppletContainer::applyDesktopWidgetConfigurationHooks)
        || !runWidgetSettings(editedWidgets, &AppletContainer::commitDesktopWidgetConfiguration)) {
        return;
    }
    if (!lockStateUnchanged()) {
        discardDesktopWidgetChanges();
        return;
    }
    saveDesktopWidgetLayout();
    const QPointer containment(m_containment);
    for (const auto &[applet, shortcut] : shortcutChanges) {
        if (containment && applet && applet->containment() == containment && !applet->destroyed()
            && applet->immutability() == Plasma::Types::Mutable) {
            applet->setGlobalShortcut(shortcut);
        }
    }
    if (!shortcutChanges.isEmpty() && containment && containment->corona()) {
        containment->corona()->requireConfigSync();
    }
    runWidgetSettings(editedWidgets, &AppletContainer::rebaseDesktopWidgetConfiguration);
    m_desktopWidgetHistory.clear();
    m_desktopWidgetGeometryChange.reset();
    Q_EMIT desktopWidgetDraftChanged();
}

void AppletsLayout::saveDesktopWidgetLayout()
{
    const QScopedValueRollback finishing(m_finishingDesktopWidgetEditing, true);
    const auto snapshot = m_desktopWidgetSnapshot;
    for (const auto &state : snapshot) {
        const auto &applet = state.applet;
        if (!applet || !state.removed) {
            continue;
        }
        m_desktopWidgetSnapshot.remove(applet);
        restoreDesktopWidgetRemoveAction(state);
        if (applet) {
            applet->destroy();
        }
    }
    for (const auto &state : snapshot) {
        const auto &applet = state.applet;
        const QPointer item(m_containerForApplet.value(applet));
        if (!item || state.removed) {
            continue;
        }
        item->finishBackgroundPreview(true);
        if (!item || !applet) {
            continue;
        }
        if (state.added) {
            bool placed = reserveDesktopWidgetFit(item);
            if (item && !placed && !m_layoutManager->itemIsManaged(item)) {
                // A late size hint must not displace another reserved widget.
                placed = m_layoutManager->assignSpace(item, state.geometry);
                if (placed && item) {
                    item->setPosition(state.geometry.topLeft());
                    if (item) {
                        item->setSize(state.geometry.size());
                    }
                }
            }
            placed |= item && m_layoutManager->itemIsManaged(item);
            if (item) {
                item->cancelPendingSizeHintAdjustment();
            }
            if (placed && item && applet && m_containment) {
                desktopWidgetConfigGroup(m_containment, applet).deleteEntry("transient");
            } else {
                if (item && m_selectedDesktopWidget == item) {
                    m_selectedDesktopWidget.clear();
                    Q_EMIT selectedDesktopWidgetChanged();
                }
                m_desktopWidgetSnapshot.remove(applet);
                restoreDesktopWidgetRemoveAction(state);
                if (applet) {
                    applet->destroy();
                }
            }
        } else {
            if (state.managed && !m_layoutManager->itemIsManaged(item)) {
                m_layoutManager->positionItemAndAssign(item);
            }
            if (item && (layoutSizeHint(item, "minimumWidth", "minimumHeight") != state.minimumSize
                         || layoutSizeHint(item, "preferredWidth", "preferredHeight") != state.preferredSize)) {
                const bool selected = item == m_selectedDesktopWidget;
                item->setEditMode(false);
                if (item) {
                    Q_EMIT item->sizeHintsChanged();
                }
                if (item && selected) {
                    item->setEditMode(true);
                }
            }
        }
    }
    for (auto entry = m_desktopWidgetSnapshot.begin(); entry != m_desktopWidgetSnapshot.end(); ++entry) {
        if (auto *item = m_containerForApplet.value(entry.key())) {
            entry->added = false;
            captureDesktopWidgetGeometry(entry.value(), item);
        }
    }
    hidePlaceHolder();
    saveLayout();
    m_saveAfterDesktopWidgetEditing = false;
}

void AppletsLayout::discardDesktopWidgetChanges()
{
    if (m_finishingDesktopWidgetEditing) {
        return;
    }
    const QScopedValueRollback finishing(m_finishingDesktopWidgetEditing, true);
    m_desktopWidgetHistory.clear();
    m_desktopWidgetGeometryChange.reset();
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
        const bool discardAddition = state.added;
        if (discardAddition && state.applet != m_desktopWidgetBeingAdded) {
            removed.append(state.applet);
        }
        restoreDesktopWidgetRemoveAction(state);
        const QPointer<AppletContainer> item = m_containerForApplet.value(applet);
        if (!item) {
            continue;
        }
        if (item->editMode()) {
            item->cancelEdit();
        }
        if (item) {
            item->finishBackgroundPreview(false);
        }
        if (item) {
            item->finishDesktopWidgetConfiguration(false);
        }
        if (!item || m_containerForApplet.value(applet) != item) {
            continue;
        }
        if (discardAddition) {
            m_layoutManager->releaseSpace(item);
            item->setVisible(false);
            continue;
        }
        if (layoutSizeHint(item, "minimumWidth", "minimumHeight") != state.minimumSize
            || layoutSizeHint(item, "preferredWidth", "preferredHeight") != state.preferredSize) {
            pendingSizeHints.append(item);
        }
        if (state.removed || state.geometry != QRectF(item->position(), item->size()) || state.rotation != item->rotation()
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
        if (!item) {
            continue;
        }
        resizedForSettings |= before != QRectF(item->position(), item->size());
    }
    hidePlaceHolder();
    m_desktopWidgetEditing = false;
    for (const auto &applet : removed) {
        if (applet) {
            applet->destroy();
        }
    }
    if (resizedForSettings || m_saveAfterDesktopWidgetEditing) {
        save();
    }
    m_saveAfterDesktopWidgetEditing = false;
    if (m_layoutChanges != NoChange) {
        m_layoutChangeTimer->start();
    }
    Q_EMIT desktopWidgetEditingChanged();
    Q_EMIT desktopWidgetDraftChanged();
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
    const bool staged = m_desktopWidgetBeingAdded == applet;
    if (staged) {
        if (!m_desktopWidgetEditing || !m_desktopWidgetSnapshot.contains(applet)) {
            return;
        }
    } else {
        // External plugins may still add items while the dedicated editor is
        // open. Restore the original layout before positioning the new item.
        setDesktopWidgetEditing(false);
    }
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

    const QPointer self(this);
    const QPointer container(createContainerForApplet(appletItem));
    if (!self || !container) {
        return;
    }
    if (staged) {
        if (!m_desktopWidgetEditing || !m_desktopWidgetSnapshot.contains(applet)) {
            return;
        }
        const auto minimum = layoutSizeHint(container, "minimumWidth", "minimumHeight").expandedTo(m_minimumItemSize);
        const auto placement = m_desktopWidgetAdditionPlacement;
        const auto size = m_layoutManager->cellAlignedContainingSize(placement.size().expandedTo(minimum));
        container->setPosition(placement.topLeft());
        container->setSize(size);
        if (placement.size() != size || !m_layoutManager->assignSpace(container, placement)) {
            m_layoutManager->positionItemAndAssign(container);
        }
        return;
    }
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

    if (m_desktopWidgetEditing) {
        erase_if(m_desktopWidgetHistory, [container](const DesktopWidgetChange &change) {
            return !change.item || change.item == container;
        });
        if (m_desktopWidgetGeometryChange && m_desktopWidgetGeometryChange->item == container) {
            m_desktopWidgetGeometryChange.reset();
        }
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
