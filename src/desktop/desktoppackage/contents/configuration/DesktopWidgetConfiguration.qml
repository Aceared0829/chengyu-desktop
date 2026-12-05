// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import "ConfigValues.js" as ConfigValues

Item {
    id: root

    required property var widgetContainer
    readonly property var configuration: plasmoid.configuration
    property var categories: []
    property var pages: ({})
    property string currentKey: ""
    property int changeSequence: 0
    property bool pageUnavailable: false
    property bool saveRejected: false
    property bool shortcutRejected: false
    property bool nativeSettingsLocked: false
    property bool initializedPreview: false
    property bool rebasingConfigFields: false
    property color surfaceColor: Kirigami.Theme.backgroundColor
    readonly property Item currentPage: {
        const key = currentKey
        return pages[key]?.page ?? null
    }
    readonly property int selectedCategoryIndex: categories.findIndex(category => category.key === currentKey)
    readonly property string categoryLabel: i18ndc("plasma_shell_org.kde.plasma.desktop", "@label:listbox", "Settings category")
    readonly property int tabPadding: Kirigami.Units.smallSpacing + 2
    readonly property int tabGap: Math.max(1, Math.floor(Kirigami.Units.smallSpacing / 2))
    readonly property real tabContentWidth: categories.reduce((total, category) => total + categoryWidth(category.name), 0)
    readonly property real tabBarMinimumWidth: tabContentWidth + (categories.length + 1) * tabGap
    readonly property bool useCategoryTabs: {
        if (categories.length < 2 || categories.length > 5) {
            return false
        }
        return tabBarMinimumWidth <= width
    }

    anchors.fill: parent
    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    function applicationWindow() {
        return app
    }

    function categoryWidth(label) {
        return Math.ceil(tabMetrics.advanceWidth(label)) + 2 * tabPadding
    }

    function focusSettings() {
        if (useCategoryTabs) {
            categoryTabs.itemAt(selectedCategoryIndex)?.forceActiveFocus(Qt.TabFocusReason)
        } else {
            categoryPicker.forceActiveFocus(Qt.TabFocusReason)
        }
    }

    function refreshCategories() {
        if (!widgetContainer?.ownsDesktopWidgetConfiguration(root)) {
            return
        }
        const model = configDialog.configModel
        if (model && !initializedPreview) {
            initializedPreview = true
            model?.beginDesktopWidgetPreview?.(root)
            if (!widgetContainer?.ownsDesktopWidgetConfiguration(root)) {
                return
            }
        }
        const items = []
        for (let index = 0; model && index < model.count; ++index) {
            const category = model.get(index)
            if (category.visible && (category.source || (category.configUiModule && category.configUiComponent))) {
                items.push({
                    key: category.configUiModule && category.configUiComponent
                        ? `${category.configUiModule}/${category.configUiComponent}` : String(category.source),
                    name: category.name,
                    source: category.source,
                    configUiModule: category.configUiModule,
                    configUiComponent: category.configUiComponent,
                })
            }
        }
        items.push({ key: "shortcuts", source: Qt.resolvedUrl("ConfigurationShortcuts.qml"),
            name: i18ndc("plasma_shell_org.kde.plasma.desktop", "@title:group for configuration dialog page", "Keyboard Shortcuts") })
        items.push({ key: "about", source: Qt.resolvedUrl("AboutPlugin.qml"),
            name: i18ndc("plasma_shell_org.kde.plasma.desktop", "@title:group for About dialog page", "About") })
        categories = items
        openCategory(items.find(category => category.key === currentKey) ?? items[0])
    }

    function openCategory(category) {
        if (!category || currentKey === category.key || !widgetContainer?.ownsDesktopWidgetConfiguration(root)) {
            return
        }
        if (pages[currentKey]?.page) {
            pages[currentKey].page.visible = false
        }
        currentKey = category.key
        pageUnavailable = false
        const record = pages[category.key]
        if (record) {
            record.page.visible = true
            return
        }

        const component = category.configUiModule && category.configUiComponent
            ? Qt.createComponent(category.configUiModule, category.configUiComponent, Component.PreferSynchronous, root)
            : Qt.createComponent(category.source, Component.PreferSynchronous, root)
        if (component.status === Component.Loading) {
            component.statusChanged.connect(() => {
                if (component.status !== Component.Loading && currentKey === category.key && !pages[category.key]) {
                    createPage(category, component)
                }
            })
        } else {
            createPage(category, component)
        }
    }

    function createPage(category, component) {
        if (!widgetContainer?.ownsDesktopWidgetConfiguration(root)) {
            return
        }
        const properties = { title: category.name }
        if (configDialog.configModel?.embeddedPreview) {
            properties.embeddedDesktopWidgetPreview = true
        }
        if (configDialog.configModel?.desktopPreviewController) {
            properties.desktopPreviewController = configDialog.configModel.desktopPreviewController
        }
        if (category.key === "shortcuts") {
            properties.desktopWidgetContainer = widgetContainer
        }
        const configKeys = configuration?.keys() ?? []
        for (const key of configKeys) {
            properties["cfg_" + key] = configuration[key]
        }
        const page = widgetContainer.createDesktopWidgetConfigurationPage(root, component, pageHost, properties)
        if (!widgetContainer?.ownsDesktopWidgetConfiguration(root)) {
            return
        }
        if (!page) {
            pageUnavailable = true
            return
        }
        page.anchors.fill = pageHost
        const record = { page, keys: configKeys.filter(key => ("cfg_" + key) in page), initial: {}, order: {}, reportedDirty: false, deferredSave: false }
        const updatedPages = Object.assign({}, pages)
        updatedPages[category.key] = record
        pages = updatedPages
        for (const key of record.keys) {
            const property = "cfg_" + key
            record.initial[key] = snapshotConfigValue(page[property])
            page[property + "Changed"]?.connect(() => {
                if (root.rebasingConfigFields) {
                    return
                }
                if (configuration.isImmutable(key)) {
                    if (!ConfigValues.equal(page[property], configuration[key])) {
                        page[property] = configuration[key]
                    }
                    return
                }
                record.order[key] = ++root.changeSequence
                Qt.callLater(root.updatePreview)
            })
        }
        page.configurationChanged?.connect(() => {
            if (root.rebasingConfigFields) {
                return
            }
            if (page.unsavedChanges === undefined) {
                record.reportedDirty = true
            }
            Qt.callLater(root.updatePreview)
        })
        page.settingValueChanged?.connect(() => Qt.callLater(root.updatePreview))
        page.unsavedChangesChanged?.connect(() => Qt.callLater(root.updatePreview))
        page.visible = currentKey === category.key
    }

    function snapshotConfigValue(value) {
        return value && typeof value === "object" && typeof value.length === "number"
            ? Array.from(value, snapshotConfigValue) : value
    }

    function changedFields(record) {
        return record.page ? record.keys.filter(key => !configuration.isImmutable(key) && !ConfigValues.equal(record.page["cfg_" + key], record.initial[key])) : []
    }

    function pendingValues(includeSaved = false) {
        const order = {}
        const result = {}
        for (const record of Object.values(pages)) {
            for (const key of changedFields(record)) {
                const sequence = record.order[key] ?? 0
                if (!(key in order) || sequence >= order[key]) {
                    order[key] = sequence
                    result[key] = record.page["cfg_" + key]
                }
            }
        }
        if (!includeSaved) {
            for (const key of Object.keys(result)) {
                if (ConfigValues.equal(result[key], configuration[key])) {
                    delete result[key]
                }
            }
        }
        return result
    }

    function updatePreview() {
        if (widgetContainer?.ownsDesktopWidgetConfiguration(root)) {
            widgetContainer.previewDesktopWidgetSettings(root, pendingValues())
            widgetContainer.desktopWidgetSettingsChanged(root)
        }
    }

    function hasEmbeddedChanges() {
        return Object.keys(pendingValues()).length > 0
            || Object.values(pages).some(record => !record.page?.embeddedSaveStagesPreview
                && (record.page?.unsavedChanges || record.reportedDirty || record.deferredSave))
            || configDialog.configModel?.desktopWidgetPreviewHasChanges?.(root) === true
    }

    function stageEmbeddedPreview() {
        saveRejected = false
        shortcutRejected = false
        nativeSettingsLocked = false
        return runEmbeddedPageHooks(true)
    }

    function applyEmbeddedPageHooks() {
        return runEmbeddedPageHooks(false)
    }

    function runEmbeddedPageHooks(draftOnly) {
        const pending = []
        for (const category of categories) {
            if (category.key === "shortcuts") {
                continue
            }
            const record = pages[category.key]
            if (!record) {
                continue
            }
            const page = record.page
            const stagesPreview = !!page.embeddedSaveStagesPreview
            const dirty = changedFields(record).length > 0 || page.unsavedChanges || record.reportedDirty
            if (draftOnly && !stagesPreview && dirty && typeof page.saveConfig === "function") {
                // The transient applet's early commit can rebase its cfg_* fields before placement is accepted.
                record.deferredSave = true
            }
            if (stagesPreview === draftOnly && (dirty || record.deferredSave)) {
                pending.push({ category, record, order: pending.length })
            }
        }
        pending.sort((left, right) => {
            const priority = (right.record.page.embeddedSavePriority ?? 0) - (left.record.page.embeddedSavePriority ?? 0)
            return priority || left.order - right.order
        })
        for (const { category, record } of pending) {
            if (record.page.saveConfig?.() === false) {
                saveRejected = true
                openCategory(category)
                return false
            }
            if (!draftOnly) {
                record.reportedDirty = false
                record.deferredSave = false
            }
        }
        return true
    }

    function validateEmbeddedApply() {
        nativeSettingsLocked = configDialog.configModel?.validateDesktopWidgetPreview?.(root) === false
        return !nativeSettingsLocked
    }

    function embeddedShortcutDraft() {
        const page = pages.shortcuts?.page
        return page?.unsavedChanges ? page.pendingShortcut : undefined
    }

    function rejectEmbeddedShortcut() {
        shortcutRejected = true
        const category = categories.find(item => item.key === "shortcuts")
        if (category) {
            openCategory(category)
        }
    }

    function commitEmbeddedApply() {
        const values = pendingValues(true)
        const keys = Object.keys(values)
        if (configDialog.configModel?.commitDesktopWidgetPreview?.(root) === false) {
            saveRejected = true
            return false
        }
        const dirtyKeys = keys.filter(key => !ConfigValues.equal(values[key], configuration[key]))
        if (dirtyKeys.length > 0) {
            for (const key of dirtyKeys) {
                configuration[key] = values[key]
            }
            configuration.writeConfig()
        }
        if (keys.length > 0 && widgetContainer?.ownsDesktopWidgetConfiguration(root)) {
            rebaseConfigFields(keys)
        }
        return true
    }

    function rebaseConfigFields(keys) {
        rebasingConfigFields = true
        try {
            for (const record of Object.values(pages)) {
                for (const key of keys) {
                    if (!record.page || !record.keys.includes(key)) {
                        continue
                    }
                    const property = "cfg_" + key
                    const saved = configuration[key]
                    if (!ConfigValues.equal(record.page[property], saved)) {
                        record.page[property] = snapshotConfigValue(saved)
                    }
                    record.initial[key] = snapshotConfigValue(record.page[property])
                    delete record.order[key]
                }
            }
        } finally {
            rebasingConfigFields = false
        }
        Qt.callLater(root.updatePreview)
    }

    function rebaseEmbeddedApply() {
        for (const record of Object.values(pages)) {
            if (record.page?.embeddedSaveStagesPreview) {
                record.reportedDirty = false
            }
        }
        const page = pages.shortcuts?.page
        if (page) {
            page.unsavedChanges = String(page.pendingShortcut) !== String(plasmoid.globalShortcut)
        }
        updatePreview()
        return true
    }

    function discardEmbeddedPreview() {
        for (const record of Object.values(pages)) {
            record.page.discardPreview?.()
        }
    }

    function endEmbeddedPreview() {
        for (const record of Object.values(pages)) {
            const page = record.page
            if (page) {
                page.visible = false
                page.anchors.fill = null
                page.parent = null
            }
        }
        configDialog.configModel?.finishDesktopWidgetPreview?.(root)
    }

    Connections {
        target: configDialog.configModel
        ignoreUnknownSignals: true
        function onCountChanged() { Qt.callLater(root.refreshCategories) }
        function onDataChanged() { Qt.callLater(root.refreshCategories) }
        function onDesktopWidgetPreviewChanged() { Qt.callLater(root.updatePreview) }
    }

    Binding {
        target: root.currentPage?.background ?? null
        property: "color"
        when: target instanceof Rectangle
        value: root.surfaceColor
    }

    FontMetrics {
        id: tabMetrics
        font: measureLabel.font
    }

    QQC2.Label {
        id: measureLabel
        visible: false
        font.weight: Font.DemiBold
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Kirigami.Units.smallSpacing

        QQC2.TabBar {
            id: categoryTabs
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitWidth: root.tabBarMinimumWidth
            visible: root.useCategoryTabs
            currentIndex: root.selectedCategoryIndex
            padding: root.tabGap
            spacing: root.tabGap
            Accessible.name: root.categoryLabel
            Keys.onLeftPressed: event => moveCategory(mirrored ? 1 : -1)
            Keys.onRightPressed: event => moveCategory(mirrored ? -1 : 1)

            function moveCategory(offset) {
                const index = Math.max(0, Math.min(root.categories.length - 1, root.selectedCategoryIndex + offset))
                root.openCategory(root.categories[index])
                itemAt(index)?.forceActiveFocus(Qt.TabFocusReason)
            }

            background: Rectangle {
                radius: Kirigami.Units.cornerRadius + 2
                color: Qt.alpha(Kirigami.Theme.textColor, 0.065)
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.10)
                border.width: 1
            }

            Repeater {
                model: root.categories

                delegate: QQC2.TabButton {
                    id: categoryTab
                    required property var modelData
                    text: modelData.name
                    font.weight: checked ? Font.DemiBold : Font.Normal
                    leftPadding: root.tabPadding
                    rightPadding: root.tabPadding
                    topPadding: Kirigami.Units.smallSpacing
                    bottomPadding: topPadding
                    width: {
                        const spare = root.width - root.tabBarMinimumWidth
                        return root.categoryWidth(text) + Math.max(0, spare) / root.categories.length
                    }
                    onClicked: root.openCategory(modelData)
                    Keys.priority: Keys.BeforeItem
                    Keys.onLeftPressed: event => {
                        categoryTabs.moveCategory(categoryTabs.mirrored ? 1 : -1)
                        event.accepted = true
                    }
                    Keys.onRightPressed: event => {
                        categoryTabs.moveCategory(categoryTabs.mirrored ? -1 : 1)
                        event.accepted = true
                    }

                    contentItem: QQC2.Label {
                        text: categoryTab.text
                        font: categoryTab.font
                        color: Kirigami.Theme.textColor
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }

                    background: Rectangle {
                        radius: Kirigami.Units.cornerRadius
                        color: categoryTab.checked ? Qt.alpha(Kirigami.Theme.highlightColor, 0.27)
                            : Qt.alpha(Kirigami.Theme.textColor, categoryTab.hovered ? 0.09 : 0)
                        border.width: categoryTab.checked || categoryTab.visualFocus ? 1 : 0
                        border.color: Qt.alpha(Kirigami.Theme.highlightColor, categoryTab.visualFocus ? 0.9 : 0.37)
                    }
                }
            }
        }

        QQC2.ComboBox {
            id: categoryPicker
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: !root.useCategoryTabs
            model: root.categories
            textRole: "name"
            currentIndex: root.selectedCategoryIndex
            Accessible.name: root.categoryLabel
            onActivated: index => root.openCategory(root.categories[index])
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: root.pageUnavailable || root.saveRejected || root.shortcutRejected || root.nativeSettingsLocked
            type: Kirigami.MessageType.Warning
            text: {
                if (root.shortcutRejected) {
                    return i18ndc("plasma_shell_org.kde.plasma.desktop", "@info", "This keyboard shortcut is already in use.")
                }
                if (root.nativeSettingsLocked) {
                    return i18ndc("plasma_shell_org.kde.plasma.desktop", "@info", "Some of this widget’s settings are locked and could not be applied.")
                }
                return root.saveRejected
                    ? i18ndc("plasma_shell_org.kde.plasma.desktop", "@info", "This page could not apply its settings.")
                    : i18ndc("plasma_shell_org.kde.plasma.desktop", "@info", "This settings page could not be loaded.")
            }
        }

        Kirigami.ApplicationItem {
            id: app
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "transparent"
            footer: Item { implicitHeight: 0 }
            pageStack.globalToolBar.style: Kirigami.ApplicationHeaderStyle.None

            Item {
                id: pageHost
                parent: app.pageStack
                anchors.fill: parent
                clip: true
            }
        }
    }
}
