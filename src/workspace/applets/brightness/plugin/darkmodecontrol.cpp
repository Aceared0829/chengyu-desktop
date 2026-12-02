/*
 * SPDX-FileCopyrightText: 2025 Kai Uwe Broulik <kde@broulik.de>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "darkmodecontrol.h"

#include <QLocale>
#include <QLoggingCategory>
#include <QVariantMap>

#include <KPackage/PackageLoader>

#include "brightness_kdeglobalssettings.h"
#include "../../../../common/settings/themepreview.h"

Q_LOGGING_CATEGORY(DARKMODE_CONTROL, "org.kde.plasma.darkmodecontrol")

using namespace Qt::Literals::StringLiterals;

DarkModeControl::DarkModeControl(QObject *parent)
    : QObject(parent)
    , m_settings(new BrightnessGlobalsSettings(this))
    , m_settingsWatcher(KConfigWatcher::create(m_settings->sharedConfig()))
{
    connect(m_settingsWatcher.get(), &KConfigWatcher::configChanged, this, [this](const auto &group, const auto &keys) {
        Q_UNUSED(keys);
        if (group.name() == "KDE"_L1) {
            m_settings->load();
        }
    });

    connect(m_settings, &BrightnessGlobalsSettings::lookAndFeelPackageChanged, this, &DarkModeControl::updateCurrentTheme);

    connect(m_settings, &BrightnessGlobalsSettings::defaultLightLookAndFeelChanged, this, &DarkModeControl::updateOtherTheme);
    connect(m_settings, &BrightnessGlobalsSettings::defaultDarkLookAndFeelChanged, this, [this] {
        updateDarkMode();
    });

    connect(&m_applyProcess, &QProcess::stateChanged, this, &DarkModeControl::applyingChanged);
    connect(&m_applyProcess, &QProcess::errorOccurred, this, [this] {
        qCWarning(DARKMODE_CONTROL) << "Could not run the theme switch:" << m_applyProcess.errorString();
    });
    connect(&m_applyProcess, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            qCWarning(DARKMODE_CONTROL) << "Could not apply the theme:" << m_applyProcess.arguments().constLast()
                                        << m_applyProcess.readAllStandardOutput().trimmed()
                                        << m_applyProcess.readAllStandardError().trimmed();
        }
        m_settings->sharedConfig()->reparseConfiguration();
        m_settings->load();
    });

    updateCurrentTheme();
}

DarkModeControl::~DarkModeControl() = default;

bool DarkModeControl::darkMode() const
{
    return m_darkMode;
}

void DarkModeControl::setDarkMode(bool enable)
{
    if (darkMode() == enable) {
        return;
    }

    applyTheme(enable ? m_settings->defaultDarkLookAndFeel() : m_settings->defaultLightLookAndFeel());
}

void DarkModeControl::updateDarkMode()
{
    const bool oldDarkMode = m_darkMode;

    m_darkMode = m_settings->lookAndFeelPackage() == m_settings->defaultDarkLookAndFeel();

    if (m_darkMode != oldDarkMode) {
        Q_EMIT darkModeChanged();
    }

    updateOtherTheme();
}

QString DarkModeControl::currentTheme() const
{
    return m_currentTheme;
}

QString DarkModeControl::currentThemeId() const
{
    return m_settings->lookAndFeelPackage();
}

QVariantList DarkModeControl::themes() const
{
    const bool chinese = QLocale().language() == QLocale::Chinese;
    const struct Theme {
        QLatin1String id;
        const char *englishName;
        const char *chineseName;
    } themes[] = {
        {QLatin1String("org.chengyu.light"), "Light", "亮色"},
        {QLatin1String("org.chengyu.dark"), "Dark", "暗色"},
        {QLatin1String("org.chengyu.light-glass"), "Light Glass", "亮色玻璃"},
        {QLatin1String("org.chengyu.desktop"), "Dark Glass", "暗色玻璃"},
    };

    QVariantList list;
    for (const auto &theme : themes) {
        const QString id(theme.id);
        const auto preview = Chengyu::themePreview(id);
        list.append(QVariantMap{
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), QString::fromUtf8(chinese ? theme.chineseName : theme.englishName)},
            {QStringLiteral("swatch"), preview.value(QStringLiteral("surface"))},
            {QStringLiteral("edge"), preview.value(QStringLiteral("edge"))},
            {QStringLiteral("glass"), Chengyu::isGlass(Chengyu::plasmaThemeForPreset(id))},
        });
    }
    return list;
}

void DarkModeControl::applyTheme(const QString &packageId)
{
    if (isApplying() || packageId.isEmpty() || packageId == currentThemeId()) {
        return;
    }

    m_applyProcess.start(u"plasma-apply-lookandfeel"_s, {u"--apply"_s, packageId});
}

bool DarkModeControl::isApplying() const
{
    return m_applyProcess.state() != QProcess::NotRunning;
}

static QString lookAndFeelName(const QString &packageId)
{
    auto package = KPackage::PackageLoader::self()->loadPackage(u"Plasma/LookAndFeel"_s);
    package.setPath(packageId);

    if (package.metadata().isValid()) {
        return package.metadata().name();
    }

    // Fallback.
    return packageId;
}

void DarkModeControl::updateCurrentTheme()
{
    m_currentTheme = lookAndFeelName(currentThemeId());
    Q_EMIT currentThemeChanged();
    updateDarkMode();
}

QString DarkModeControl::otherTheme() const
{
    return m_otherTheme;
}

void DarkModeControl::updateOtherTheme()
{
    // The theme it will switch to when toggling.
    const QString otherThemeId = darkMode() ? m_settings->defaultLightLookAndFeel() : m_settings->defaultDarkLookAndFeel();
    const QString otherThemeName = lookAndFeelName(otherThemeId);

    if (m_otherTheme != otherThemeName) {
        m_otherTheme = otherThemeName;
        Q_EMIT otherThemeChanged();
    }
}

#include "moc_darkmodecontrol.cpp"
