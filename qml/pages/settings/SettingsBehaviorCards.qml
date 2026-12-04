import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    spacing: 20

    // Task history
    Card {
        Layout.fillWidth: true
        contentPadding: 18
        contentSpacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                Layout.minimumWidth: 0
                spacing: 2
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.historyTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.historyDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
            }
            AppSwitch {
                checked: settings.get("history/enabled", "false") === "true"
                onToggled: {
                    settings.set("history/enabled", checked ? "true" : "false")
                    taskQueue.setHistoryEnabled(checked)
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                Layout.minimumWidth: 0
                spacing: 2
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.overwriteWarnTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.overwriteWarnDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
            }
            AppSwitch {
                checked: settings.get("overwrite/warn", "true") === "true"
                onToggled: {
                    settings.set("overwrite/warn", checked ? "true" : "false")
                    taskQueue.setOverwriteWarnEnabled(checked)
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                Layout.minimumWidth: 0
                spacing: 2
                Label { Layout.fillWidth: true; text: (i18n.locale, i18n.tr("settings.concurrencyTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.concurrencyDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
            }
            AppComboBox {
                id: concurrencyBox
                Layout.preferredWidth: 120
                model: ["1", "2", "3", "4", "5", "6", "7", "8"]
                Component.onCompleted: {
                    const saved = parseInt(settings.get("queue/concurrency", "2"))
                    const n = isNaN(saved) ? 2 : Math.max(1, Math.min(8, saved))
                    currentIndex = n - 1
                }
                onActivated: (idx) => {
                    settings.set("queue/concurrency", String(idx + 1))
                    // Q_INVOKABLE (clamps 1..8) and re-dispatches queued jobs
                    // immediately instead of only updating the stored value.
                    taskQueue.setMaxConcurrency(idx + 1)
                }
            }
        }
    }

    // Dropped-file behavior (replace vs append + parameter clearing)
    Card {
        id: dropCard
        Layout.fillWidth: true
        contentPadding: 18
        contentSpacing: 12

        property string behavior: settings.get("open/behavior", "replace")
        property bool clearParams: settings.get("open/clear-params", "true") === "true"
        readonly property bool replaceMode: behavior !== "append"

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label { text: (i18n.locale, i18n.tr("settings.dropBehaviorTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.dropBehaviorDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
            }
            AppComboBox {
                Layout.preferredWidth: 150
                model: [(i18n.locale, i18n.tr("settings.dropBehaviorReplace")),
                        (i18n.locale, i18n.tr("settings.dropBehaviorAppend"))]
                currentIndex: dropCard.replaceMode ? 0 : 1
                onActivated: (idx) => {
                    dropCard.behavior = idx === 0 ? "replace" : "append"
                    settings.set("open/behavior", dropCard.behavior)
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: theme.borderColor; visible: dropCard.replaceMode }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            visible: dropCard.replaceMode
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label { text: (i18n.locale, i18n.tr("settings.dropClearParamsTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.dropClearParamsDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
            }
            AppSwitch {
                checked: dropCard.clearParams
                onToggled: {
                    dropCard.clearParams = checked
                    settings.set("open/clear-params", checked ? "true" : "false")
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            visible: dropCard.replaceMode && dropCard.clearParams
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label { text: (i18n.locale, i18n.tr("settings.dropConfirmTitle")); color: theme.textColor; font.pixelSize: 14; font.weight: Font.DemiBold }
                Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: (i18n.locale, i18n.tr("settings.dropConfirmDesc")); color: theme.mutedTextColor; font.pixelSize: 11 }
            }
            AppSwitch {
                checked: settings.get("open/confirm-clear", "true") === "true"
                onToggled: settings.set("open/confirm-clear", checked ? "true" : "false")
            }
        }
    }
}
