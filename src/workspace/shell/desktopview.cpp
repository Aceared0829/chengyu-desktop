/*
    SPDX-FileCopyrightText: 2013 Marco Martin <mart@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "desktopview.h"
#include "../../common/glass/theme.h"
#include "appletconfigmaterial.h"
#include "containmentconfigview.h"
#include "screenpool.h"
#include "shellcorona.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QGuiApplication>
#include <QMenu>
#include <QOpenGLShaderProgram>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QScopeGuard>
#include <QScreen>

#include <PlasmaQuick/AppletQuickItem>

#include <KAuthorized>
#include <KStartupInfo>
#include <KWaylandExtras>
#include <klocalizedstring.h>
#include <kwindowsystem.h>
#include <plasmaactivities/controller.h>

#include <KPackage/Package>

#include <LayerShellQt/Window>

using namespace Qt::StringLiterals;

namespace
{
const auto desktopWidgetsActionName = QStringLiteral("manage desktop widgets");
}

DesktopView::DesktopView(Plasma::Corona *corona, QScreen *targetScreen)
    : PlasmaQuick::ContainmentView(corona, nullptr)
    , m_accentColor(Qt::transparent)
{
    QObject::setParent(corona);

    setColor(Qt::black);
    setFlags(Qt::Window | Qt::FramelessWindowHint);

    m_layerWindow = LayerShellQt::Window::get(this);
    m_layerWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
    m_layerWindow->setExclusiveZone(-1);
    m_layerWindow->setLayer(LayerShellQt::Window::LayerBackground);
    m_layerWindow->setScope(QStringLiteral("desktop"));
    m_layerWindow->setCloseOnDismissed(false);
    m_layerWindow->setActivateOnShow(false);

    if (targetScreen) {
        setScreenToFollow(targetScreen);
    } else {
        setTitle(corona->kPackage().metadata().name());
    }

    rootContext()->setContextProperty(QStringLiteral("desktop"), this);
    if (desktopWidgetEditingAvailable()) {
        qGuiApp->installEventFilter(this);
    }
    setSource(corona->kPackage().fileUrl("views", QStringLiteral("Desktop.qml")));
    connect(this, &ContainmentView::containmentChanged, this, &DesktopView::slotContainmentChanged);
    connect(this, &DesktopView::editingDesktopWidgetsChanged, this, &DesktopView::updateDesktopWidgetsAction);

    connect(corona, &Plasma::Corona::editModeChanged, this, [this](bool editMode) {
        if (editMode) {
            cancelDesktopWidgetEditing();
        } else {
            m_enteredEditMode = false;
        }
        updateDesktopWidgetsAction();
    });

    QObject::connect(corona, &Plasma::Corona::kPackageChanged, this, &DesktopView::coronaPackageChanged);

    auto *m_activityController = new KActivities::Controller(this);

    QObject::connect(m_activityController, &KActivities::Controller::activityAdded, this, &DesktopView::candidateContainmentsChanged);
    QObject::connect(m_activityController, &KActivities::Controller::activityRemoved, this, &DesktopView::candidateContainmentsChanged);

    // KRunner settings: activation on typing is always enabled (no config flag)

    // Accent color setting
    connect(static_cast<ShellCorona *>(corona), &ShellCorona::accentColorFromWallpaperEnabledChanged, this, &DesktopView::usedInAccentColorChanged);
    connect(this, &DesktopView::usedInAccentColorChanged, this, [this] {
        if (!usedInAccentColor()) {
            resetAccentColor();
        }
    });

#if PROJECT_VERSION_PATCH >= 80 || PROJECT_VERSION_MINOR >= 80
    m_showPreviewBanner = KConfigGroup(KSharedConfig::openConfig(u"kdeglobals"_s), u"General"_s).readEntry("ShowDesktopPreviewBanner", true);
    Q_EMIT showPreviewBannerChanged();
#endif
}

DesktopView::~DesktopView()
{
    if (desktopWidgetEditingAvailable() && qGuiApp) {
        qGuiApp->removeEventFilter(this);
    }
    cancelDesktopWidgetEditing();
    unregisterDesktopWidgetsAction();
}

bool DesktopView::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::Show && m_desktopWidgetsAction && m_containment && m_containment->containmentType() == Plasma::Containment::Desktop) {
        auto *menu = qobject_cast<QMenu *>(object);
        auto *window = menu ? menu->windowHandle() : nullptr;
        auto *shell = corona();
        if (window && window->transientParent() == this && shell && !shell->isEditMode()) {
            // LibPlasma inserts the shared Corona action into desktop applet
            // menus. Remove it from this menu without changing the action.
            if (auto *editMode = shell->action(QStringLiteral("edit mode"))) {
                menu->removeAction(editMode);
            }
        }
    }
    return ContainmentView::eventFilter(object, event);
}

void DesktopView::showEvent(QShowEvent *e)
{
    QQuickWindow::showEvent(e);
    adaptToScreen();
}

void DesktopView::setScreenToFollow(QScreen *screen)
{
    Q_ASSERT(screen);
    if (screen == m_screenToFollow) {
        return;
    }

    // layer surfaces can't be moved between outputs, so hide and show the window on a new output
    const bool remap = isVisible();
    if (remap) {
        setVisible(false);
    }

    if (m_screenToFollow) {
        disconnect(m_screenToFollow.data(), &QScreen::geometryChanged, this, &DesktopView::screenGeometryChanged);
    }
    m_screenToFollow = screen;
    m_layerWindow->setScreen(screen);

    setScreen(screen);
    connect(m_screenToFollow.data(), &QScreen::geometryChanged, this, &DesktopView::screenGeometryChanged);

    if (remap) {
        setVisible(true);
    }

    QString rectString;
    QDebug(&rectString) << screen->geometry();
    setTitle(QStringLiteral("%1 @ %2").arg(corona()->kPackage().metadata().name()).arg(rectString));
    adaptToScreen();
    Q_EMIT screenToFollowChanged(screen);
}

QScreen *DesktopView::screenToFollow() const
{
    return m_screenToFollow;
}

void DesktopView::adaptToScreen()
{
    // This happens sometimes, when shutting down the process
    if (!m_screenToFollow) {
        return;
    }

    screenGeometryChanged();
}

bool DesktopView::usedInAccentColor() const
{
    if (!m_containment) {
        return false;
    }

    const bool notPrimaryDisplay = m_containment->screen() != 0;
    if (notPrimaryDisplay) {
        return false;
    }

    return static_cast<ShellCorona *>(corona())->accentColorFromWallpaperEnabled();
}

QColor DesktopView::accentColor() const
{
    return m_accentColor.value_or(QColor(Qt::transparent));
}

void DesktopView::setAccentColor(const QColor &accentColor)
{
    if (accentColor == m_accentColor) {
        return;
    }

    m_accentColor = accentColor;
    Q_EMIT accentColorChanged(accentColor);
    if (usedInAccentColor()) {
        Q_EMIT static_cast<ShellCorona *>(corona())->colorChanged(accentColor);
    }

    setAccentColorFromWallpaper(accentColor);
}

void DesktopView::resetAccentColor()
{
    if (!m_accentColor.has_value()) {
        return;
    }

    m_accentColor.reset();
    Q_EMIT accentColorChanged(Qt::transparent);
}

#if PROJECT_VERSION_PATCH >= 80 || PROJECT_VERSION_MINOR >= 80
#include <KIO/JobUiDelegateFactory>
#include <KIO/OpenUrlJob>
#include <KMessageBox>
#include <QClipboard>
#include <QGuiApplication>
#include <QMenu>

bool DesktopView::showPreviewBanner() const
{
    return m_showPreviewBanner;
}

QString DesktopView::previewBannerTitle() const
{
    if (Chengyu::isSession()) {
        return i18nc("@label %1 is the Chengyu Desktop version", "Chengyu Desktop %1 Preview", QStringLiteral(CHENGYU_DESKTOP_VERSION));
    }
    // Plasma 6 pre-release versions
    if constexpr (PROJECT_VERSION_MAJOR == 5 && PROJECT_VERSION_MINOR >= 80) {
        if constexpr (PROJECT_VERSION_PATCH == 80) {
            // Development
            return i18nc("@label %1 is the Plasma version", "KDE Plasma 6.0 Dev");
        } else if constexpr (PROJECT_VERSION_MINOR == 80) {
            // Alpha, 5.80.0
            return i18nc("@label %1 is the Plasma version", "KDE Plasma 6.0 Alpha");
        } else if constexpr (PROJECT_VERSION_MINOR == 90) {
            // Beta 1, 5.90.0
            return i18nc("@label %1 is the Plasma version", "KDE Plasma 6.0 Beta 1");
        } else if constexpr (PROJECT_VERSION_MINOR == 91) {
            // Beta 2, 5.91.0
            return i18nc("@label %1 is the Plasma version", "KDE Plasma 6.0 Beta 2");
        } else if constexpr (PROJECT_VERSION_MINOR == 92) {
            // RC1, 5.92.0
            return i18nc("@label %1 is the Plasma version, RC meaning Release Candidate", "KDE Plasma 6.0 RC1");
        } else if constexpr (PROJECT_VERSION_MINOR == 93) {
            // RC2, 5.93.0
            return i18nc("@label %1 is the Plasma version, RC meaning Release Candidate", "KDE Plasma 6.0 RC2");
        }
    }

    /*
     * Versions are reported as follows:
     *  Development, 5.27.80 -> KDE Plasma 6.0 Dev
     *  Beta,        5.27.90 -> KDE Plasma 6.0 Beta
     *  Development, 6.0.80  -> KDE Plasma 6.1 Dev
     *  Beta,        6.0.90  -> KDE Plasma 6.1 Beta
     *  Beta,        6.0.91  -> KDE Plasma 6.1 Beta 2
     */

    // finalMajor, finalMinor is the final version in the line and
    // should be updated after the final Plasma 6 release
    constexpr int finalMajor = 5;
    constexpr int finalMinor = 27;

    // Incremented minor, which is zeroed and major incremented when
    // we reach the final version in the major release line
    constexpr int major = (PROJECT_VERSION_MAJOR == finalMajor && PROJECT_VERSION_MINOR == finalMinor) ? PROJECT_VERSION_MAJOR + 1 : PROJECT_VERSION_MAJOR;
    constexpr int minor = (PROJECT_VERSION_MAJOR == finalMajor && PROJECT_VERSION_MINOR == finalMinor) ? 0 : PROJECT_VERSION_MINOR + 1;
    const QString version = QStringLiteral("%1.%2").arg(QString::number(major), QString::number(minor));

    if constexpr (PROJECT_VERSION_PATCH == 80) {
        // Development version
        return i18nc("@label %1 is the Plasma version", "KDE Plasma %1 Dev", version);
    } else if constexpr (PROJECT_VERSION_PATCH >= 90) {
        // Beta version
        if constexpr (PROJECT_VERSION_PATCH == 90) {
            return i18nc("@label %1 is the Plasma version", "KDE Plasma %1 Beta", version);
        } else {
            constexpr int betaNumber = PROJECT_VERSION_PATCH - 89;
            return i18nc("@label %1 is the Plasma version, %2 is the beta release number", "KDE Plasma %1 Beta %2", version, betaNumber);
        }
    } else {
        // Unrecognised version
        return i18nc("@label %1 is the Plasma version", "KDE Plasma %1", WORKSPACE_VERSION_STRING);
    }
}

QString DesktopView::previewBannerText() const
{
    return Chengyu::isSession() ? i18nc("@info:usagetip", "Report issues to ChengYuLinux") : i18nc("@info:usagetip", "Visit bugs.kde.org to report issues");
}

void DesktopView::showPreviewBannerMenu(const QPoint &pos)
{
    auto menu = new QMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);

    const bool chengyu = Chengyu::isSession();
    auto *copyVersionAction = new QAction(QIcon::fromTheme(u"edit-copy-symbolic"_s),
                                          chengyu ? i18nc("@action:button", "Copy Chengyu Version") : i18nc("@action:button", "Copy Plasma Version"));
    connect(copyVersionAction, &QAction::triggered, [chengyu] {
        QGuiApplication::clipboard()->setText(chengyu ? QStringLiteral(CHENGYU_DESKTOP_VERSION) : QStringLiteral(WORKSPACE_VERSION_STRING));
    });
    menu->addAction(copyVersionAction);

    auto *reportBugAction = new QAction(QIcon::fromTheme(u"tools-report-bug-symbolic"_s), i18nc("@action:button", "Report a Bug…"));
    connect(reportBugAction, &QAction::triggered, [chengyu] {
        auto job = new KIO::OpenUrlJob(QUrl(chengyu ? u"https://github.com/ChengYuLinux/chengyu-desktop/issues"_s : u"https://bugs.kde.org/"_s));
        job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, nullptr));
        job->start();
    });
    menu->addAction(reportBugAction);

    menu->addSeparator();

    auto hideMenu = menu->addMenu(QIcon::fromTheme(u"view-hidden-symbolic"_s), i18nc("@title:menu", "Hide Preview Banner"));

    auto *hidePreviewBannerTemporarilyAction = new QAction(i18nc("@action:button Hide the preview banner until the system is restarted", "Hide Until Restart"));
    connect(hidePreviewBannerTemporarilyAction, &QAction::triggered, [&]() {
        m_showPreviewBanner = false;
        Q_EMIT showPreviewBannerChanged();
    });
    hideMenu->addAction(hidePreviewBannerTemporarilyAction);

    auto *hidePreviewBannerPermenanentlyAction = new QAction(i18nc("@action:button Hide the preview banner permanently", "Hide Permanently…"));
    connect(hidePreviewBannerPermenanentlyAction, &QAction::triggered, [&]() {
        if (KMessageBox::warningContinueCancel(
                nullptr,
                xi18nc(
                    "@info",
                    "Are you sure you want to permanently hide the preview banner?<nl/><nl/>This action can only be undone by removing the line beginning with "
                    "<icode>ShowDesktopPreviewBanner</icode> in the <filename>kdeglobals</filename> config file."),
                i18nc("@title:window", "Hide Preview Banner?"))
            == KMessageBox::Continue) {
            KConfigGroup config(KSharedConfig::openConfig(u"kdeglobals"_s), u"General"_s);
            config.writeEntry("ShowDesktopPreviewBanner", false);
            config.sync();

            m_showPreviewBanner = false;
            Q_EMIT showPreviewBannerChanged();
        }
    });
    hideMenu->addAction(hidePreviewBannerPermenanentlyAction);

    menu->popup(pos);
}
#endif

QRect DesktopView::strictAvailableScreenRect() const
{
    if (!m_containment) {
        return {};
    }

    const uint screenId = m_containment->screen();

    QRect rect = static_cast<ShellCorona *>(corona())->strictAvailableScreenRect(screenId);
    // make it relative
    QRect geometry = corona()->screenGeometry(screenId);
    rect.moveTo(rect.topLeft() - geometry.topLeft());
    return rect;
}

QVariantMap DesktopView::candidateContainmentsGraphicItems() const
{
    QVariantMap map;
    if (!containment()) {
        return map;
    }

    for (auto cont : corona()->containmentsForScreen(containment()->screen())) {
        map[cont->activity()] = QVariant::fromValue(PlasmaQuick::AppletQuickItem::itemForApplet(cont));
    }
    return map;
}

Q_INVOKABLE QString DesktopView::fileFromPackage(const QString &key, const QString &fileName)
{
    return corona()->kPackage().filePath(key.toUtf8(), fileName);
}

bool DesktopView::event(QEvent *e)
{
    if (e->type() == QEvent::FocusOut) {
        m_krunnerText.clear();

        if (!m_krunnerFuture.isCanceled()) {
            m_krunnerFuture.cancel();
            m_krunnerFuture = {};
        }
    }

    return PlasmaQuick::ContainmentView::event(e);
}

bool DesktopView::handleKRunnerTextInput(QKeyEvent *e)
{
    // allow only Shift and GroupSwitch modifiers
    if (e->modifiers() & ~Qt::ShiftModifier & ~Qt::GroupSwitchModifier & ~Qt::KeypadModifier) {
        return false;
    }
    bool krunnerTextChanged = false;
    const QString eventText = e->text();
    for (const QChar ch : eventText) {
        if (!ch.isPrint()) {
            continue;
        }
        if (ch.isSpace() && m_krunnerText.isEmpty()) {
            continue;
        }
        m_krunnerText += ch;
        krunnerTextChanged = true;
    }
    if (krunnerTextChanged) {
        if (!KAuthorized::authorize(QStringLiteral("run_command"))) {
            return false;
        }
        if (KWindowSystem::isPlatformWayland()) {
            if (!m_krunnerFuture.isCanceled()) {
                m_krunnerFuture.cancel();
            }
            m_krunnerFuture = KWaylandExtras::xdgActivationToken(this, QString());
            m_krunnerFuture.then(this, [this](const QString &token) {
                auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.krunner"),
                                                              QStringLiteral("/org/kde/krunner"),
                                                              QStringLiteral("org.freedesktop.Application"),
                                                              QStringLiteral("ActivateAction"));
                message.setArguments({
                    QStringLiteral("Query"),
                    QVariantList{
                        m_krunnerText,
                    },
                    QVariantMap{
                        {QStringLiteral("activation-token"), token},
                    },
                });
                QDBusConnection::sessionBus().asyncCall(message);
            });
        } else {
            auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.krunner"),
                                                          QStringLiteral("/org/kde/krunner"),
                                                          QStringLiteral("org.freedesktop.Application"),
                                                          QStringLiteral("ActivateAction"));
            message.setArguments({
                QStringLiteral("Query"),
                QVariantList{
                    m_krunnerText,
                },
                QVariantMap{},
            });
            QDBusConnection::sessionBus().asyncCall(message);
        }
        return true;
    }
    return false;
}

void DesktopView::keyPressEvent(QKeyEvent *e)
{
    // Popups and shortcut recorders get Escape before the desktop editor.
    ContainmentView::keyPressEvent(e);
    if (e->isAccepted()) {
        return;
    }

    if (e->key() == Qt::Key_Escape) {
        if (m_editingDesktopWidgets) {
            Q_EMIT desktopWidgetExitRequested();
            e->accept();
            return;
        }
        if (KWindowSystem::showingDesktop()) {
            KWindowSystem::setShowingDesktop(false);
            e->accept();
            return;
        }
    }

    // When a key is pressed on desktop when nothing else is active and type-ahead is disabled in FolderView, forward the key to krunner
    if (handleKRunnerTextInput(e)) {
        e->accept();
        return;
    }
}

void DesktopView::showConfigurationInterface(Plasma::Applet *applet)
{
    auto *appletContainment = applet ? applet->containment() : nullptr;
    if (!appletContainment) {
        return;
    }
    if (desktopWidgetEditingAvailable() && applet != appletContainment) {
        openDesktopWidgetEditor(applet);
        return;
    }
    if (m_editingDesktopWidgets) {
        return;
    }
    auto *cont = qobject_cast<Plasma::Containment *>(applet);

    if (auto *previous = m_configView.data()) {
        if (previous->applet() == applet && previous->isVisible()) {
            previous->requestActivate();
            return;
        }
        m_configView.clear();
        previous->hide();
        previous->deleteLater();
    }
    applet->containment()->corona()->setEditMode(false);

    PlasmaQuick::ConfigView *configView;
    if (cont && cont->isContainment() && cont->containmentType() == Plasma::Containment::Desktop) {
        configView = new ContainmentConfigView(cont);
        connect(this, &ContainmentView::containmentChanged, configView, [this, configView]() {
            auto *nextContainment = containment();
            if (m_configView != configView || !configView->isVisible() || !nextContainment) {
                return;
            }
            if (nextContainment->property("wallpaperGraphicsObject").value<QObject *>()) {
                showConfigurationInterface(nextContainment);
            } else {
                // BUG 407619: wallpaperConfiguration is invalid after changing layout
                connect(
                    nextContainment,
                    &Plasma::Containment::wallpaperGraphicsObjectChanged,
                    configView,
                    [this, configView, nextContainment] {
                        if (m_configView == configView && configView->isVisible() && containment() == nextContainment) {
                            showConfigurationInterface(nextContainment);
                        }
                    },
                    Qt::SingleShotConnection);
            }
        });
    } else {
        configView = new PlasmaQuick::ConfigView(applet);
    }
    m_configView = configView;
    Chengyu::setupAppletConfigMaterial(configView);
    configView->init();
    configView->setTransientParent(this);
    connect(this, &QObject::destroyed, configView, [configView] {
        configView->hide();
        configView->deleteLater();
    });
    configView->show();
    configView->requestActivate();
}

void DesktopView::slotContainmentChanged()
{
    cancelDesktopWidgetEditing();
    unregisterDesktopWidgetsAction();
    if (m_containment) {
        disconnect(m_containment, &Plasma::Containment::screenChanged, this, &DesktopView::usedInAccentColorChanged);
        disconnect(m_containment, &Plasma::Containment::availableRelativeScreenRectChanged, this, &DesktopView::strictAvailableScreenRectChanged);
    }

    m_containment = containment();

    if (m_containment) {
        connect(m_containment, &Plasma::Containment::screenChanged, this, &DesktopView::usedInAccentColorChanged);
        Q_EMIT usedInAccentColorChanged();
        connect(m_containment, &Plasma::Containment::availableRelativeScreenRectChanged, this, &DesktopView::strictAvailableScreenRectChanged);

        auto *desktopEditMode = new QAction(QIcon::fromTheme(QStringLiteral("document-edit")), i18n("Enter Edit Mode"), m_containment);
        QAction *editMode = m_containment->corona()->action(QStringLiteral("edit mode"));
        m_containment->setInternalAction(QStringLiteral("desktop edit mode"), desktopEditMode);
        connect(desktopEditMode, &QAction::triggered, editMode, &QAction::triggered);
        connect(desktopEditMode, &QAction::triggered, [&]() {
            m_enteredEditMode = true;
        });
        connect(m_containment->corona(), &Plasma::Corona::editModeChanged, desktopEditMode, [desktopEditMode](bool editMode) {
            if (editMode) {
                desktopEditMode->setText(i18n("Exit Edit Mode"));
            } else {
                desktopEditMode->setText(i18n("Enter Edit Mode"));
            }
        });

        auto updateEditModeAction = [desktopEditMode](Plasma::Types::ImmutabilityType immutability) {
            switch (immutability) {
            case Plasma::Types::UserImmutable:
                desktopEditMode->setEnabled(false);
                desktopEditMode->setVisible(true);
                break;
            case Plasma::Types::SystemImmutable:
                desktopEditMode->setEnabled(false);
                desktopEditMode->setVisible(false);
                break;
            case Plasma::Types::Mutable:
            default:
                desktopEditMode->setEnabled(true);
                desktopEditMode->setVisible(true);
                break;
            }
        };

        connect(m_containment->corona(), &Plasma::Corona::immutabilityChanged, desktopEditMode, updateEditModeAction);
        updateEditModeAction(m_containment->corona()->immutability());

        if (desktopWidgetEditingAvailable()) {
            auto *containment = m_containment.data();
            auto *widgetsAction = new QAction(QIcon::fromTheme(QStringLiteral("view-group-symbolic")), i18n("Edit Desktop Widgets…"), containment);
            m_desktopWidgetsAction = widgetsAction;
            m_containment->setInternalAction(desktopWidgetsActionName, widgetsAction);
            connect(widgetsAction, &QAction::triggered, this, [this, widgetsAction]() {
                if (m_desktopWidgetsAction == widgetsAction) {
                    showDesktopWidgetLibrary();
                }
            });
            connect(m_containment, &Plasma::Containment::immutabilityChanged, this, &DesktopView::updateDesktopWidgetsAction);
            updateDesktopWidgetsAction();
        }
    }
}

void DesktopView::showDesktopWidgetLibrary()
{
    if (desktopWidgetEditingAvailable()) {
        openDesktopWidgetEditor(nullptr);
    }
}

void DesktopView::openDesktopWidgetEditor(Plasma::Applet *widget)
{
    const QPointer self(this);
    const auto target = m_containment;
    const QPointer shell(static_cast<ShellCorona *>(corona()));
    const QPointer requestedWidget(widget);
    const bool focusWidget = widget != nullptr;
    const auto canEdit = [&] {
        return self && target && shell && self->containment() == target && self->m_containment == target && target->immutability() == Plasma::Types::Mutable
            && (!focusWidget
                || (requestedWidget && requestedWidget->containment() == target && target->applets().contains(requestedWidget.data())
                    && requestedWidget->immutability() == Plasma::Types::Mutable));
    };
    if (m_startingDesktopWidgetEditing || !canEdit()) {
        return;
    }
    m_startingDesktopWidgetEditing = true;
    const auto openingEditor = qScopeGuard([self] {
        if (self) {
            self->m_startingDesktopWidgetEditing = false;
        }
    });
    // Hold Show Desktop across the handoff so standard edit mode cannot
    // restore covering windows while the widget inspector is opening.
    const auto endOpening = qScopeGuard([this, self, shell] {
        if (shell && (!self || !self->m_editingDesktopWidgets)) {
            shell->setDesktopWidgetEditorActive(this, false);
        }
    });
    shell->setDesktopWidgetEditorActive(this, true);
    if (!canEdit()) {
        return;
    }
    if (!m_editingDesktopWidgets) {
        if (shell->isEditMode()) {
            shell->setEditMode(false);
            if (!canEdit() || shell->isEditMode()) {
                return;
            }
        }
        m_editingDesktopWidgets = true;
        Q_EMIT editingDesktopWidgetsChanged();
    }
    if (canEdit() && self->m_editingDesktopWidgets && !shell->isEditMode()) {
        if (focusWidget) {
            Q_EMIT self->desktopWidgetConfigurationRequested(requestedWidget->id());
        } else {
            Q_EMIT self->desktopWidgetLibraryRequested();
        }
    }
}

void DesktopView::unregisterDesktopWidgetsAction()
{
    if (!m_containment) {
        m_desktopWidgetsAction.clear();
        return;
    }
    disconnect(m_containment, &Plasma::Containment::immutabilityChanged, this, &DesktopView::updateDesktopWidgetsAction);
    if (auto *widgetsAction = m_desktopWidgetsAction.data()) {
        m_desktopWidgetsAction.clear();
        disconnect(widgetsAction, &QObject::destroyed, m_containment, nullptr);
        if (m_containment->internalAction(desktopWidgetsActionName) == widgetsAction) {
            m_containment->removeInternalAction(desktopWidgetsActionName);
        } else {
            widgetsAction->deleteLater();
        }
    }
}

void DesktopView::updateDesktopWidgetsAction()
{
    if (m_desktopWidgetsAction) {
        m_desktopWidgetsAction->setData(m_editingDesktopWidgets);
        m_desktopWidgetsAction->setVisible(m_containment && m_containment->immutability() == Plasma::Types::Mutable && !corona()->isEditMode()
                                           && !m_editingDesktopWidgets);
    }
}

bool DesktopView::enteredEditMode() const
{
    return m_enteredEditMode;
}

bool DesktopView::editingDesktopWidgets() const
{
    return m_editingDesktopWidgets;
}

bool DesktopView::desktopWidgetEditingAvailable() const
{
    return Chengyu::isSession();
}

void DesktopView::cancelDesktopWidgetEditing()
{
    if (m_editingDesktopWidgets) {
        const QPointer self(this);
        const QPointer shell(static_cast<ShellCorona *>(corona()));
        m_editingDesktopWidgets = false;
        if (shell) {
            shell->setDesktopWidgetEditorActive(this, false);
        }
        if (self && !m_editingDesktopWidgets) {
            Q_EMIT editingDesktopWidgetsChanged();
        }
    }
}

void DesktopView::screenGeometryChanged()
{
    setGeometry(m_screenToFollow->geometry());
    Q_EMIT geometryChanged();
}

void DesktopView::coronaPackageChanged(const KPackage::Package &package)
{
    setContainment(nullptr);
    setSource(package.fileUrl("views", QStringLiteral("Desktop.qml")));
}

void DesktopView::setAccentColorFromWallpaper(const QColor &accentColor)
{
    if (!usedInAccentColor()) {
        return;
    }
    QDBusMessage applyAccentColor = QDBusMessage::createMethodCall(u"org.kde.plasmashell.accentColor"_s, u"/AccentColor"_s, QString(), u"setAccentColor"_s);
    applyAccentColor << accentColor.rgba();
    QDBusConnection::sessionBus().send(applyAccentColor);
}

#include "moc_desktopview.cpp"
