import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

ColumnLayout {
    Layout.fillWidth: true
    spacing: 12

    // Task queue behaviour: history, overwrite prompts, parallelism.
    SettingsCard {
        title: (i18n.locale, i18n.tr("settings.taskQueueTitle"))
        description: (i18n.locale, i18n.tr("settings.taskQueueDesc"))

        SettingsRow {
            title: (i18n.locale, i18n.tr("settings.historyTitle"))
            description: (i18n.locale, i18n.tr("settings.historyDesc"))

            AppSwitch {
                checked: settings.get("history/enabled", "false") === "true"
                onToggled: {
                    settings.set("history/enabled", checked ? "true" : "false")
                    taskQueue.setHistoryEnabled(checked)
                }
            }
        }

        SettingsRow {
            title: (i18n.locale, i18n.tr("settings.overwriteWarnTitle"))
            description: (i18n.locale, i18n.tr("settings.overwriteWarnDesc"))

            AppSwitch {
                checked: settings.get("overwrite/warn", "false") === "true"
                onToggled: {
                    settings.set("overwrite/warn", checked ? "true" : "false")
                    taskQueue.setOverwriteWarnEnabled(checked)
                }
            }
        }

        SettingsRow {
            title: (i18n.locale, i18n.tr("settings.concurrencyTitle"))
            description: (i18n.locale, i18n.tr("settings.concurrencyDesc"))
            controlWidth: 160

            // Spin box instead of a fixed 1..8 combo: the range is the same,
            // but typing a value or stepping is faster than opening a popup.
            AppSpinBox {
                id: concurrencyBox
                value: {
                    const saved = parseInt(settings.get("queue/concurrency", "2"))
                    return isNaN(saved) ? 2 : Math.max(1, Math.min(8, saved))
                }
                from: 1
                to: 8
                onValueModified: (v) => {
                    settings.set("queue/concurrency", String(v))
                    // Q_INVOKABLE (clamps 1..8) and re-dispatches queued jobs
                    // immediately instead of only updating the stored value.
                    taskQueue.setMaxConcurrency(v)
                }
            }
        }
    }

    // Dropped-file behaviour: replace vs append, and parameter clearing.
    SettingsCard {
        id: dropCard

        title: (i18n.locale, i18n.tr("settings.dropBehaviorTitle"))
        description: (i18n.locale, i18n.tr("settings.dropCardDesc"))

        property string behavior: settings.get("open/behavior", "replace")
        property bool clearParams: settings.get("open/clear-params", "true") === "true"
        readonly property bool replaceMode: behavior !== "append"

        SettingsRow {
            title: (i18n.locale, i18n.tr("settings.dropModeTitle"))
            description: (i18n.locale, i18n.tr("settings.dropBehaviorDesc"))
            controlWidth: 220

            AppComboBox {
                Layout.fillWidth: true
                model: [(i18n.locale, i18n.tr("settings.dropBehaviorReplace")),
                        (i18n.locale, i18n.tr("settings.dropBehaviorAppend"))]
                currentIndex: dropCard.replaceMode ? 0 : 1
                onActivated: (idx) => {
                    dropCard.behavior = idx === 0 ? "replace" : "append"
                    settings.set("open/behavior", dropCard.behavior)
                }
            }
        }

        SettingsRow {
            visible: dropCard.replaceMode
            title: (i18n.locale, i18n.tr("settings.dropClearParamsTitle"))
            description: (i18n.locale, i18n.tr("settings.dropClearParamsDesc"))

            AppSwitch {
                checked: dropCard.clearParams
                onToggled: {
                    dropCard.clearParams = checked
                    settings.set("open/clear-params", checked ? "true" : "false")
                }
            }
        }

        SettingsRow {
            visible: dropCard.replaceMode && dropCard.clearParams
            title: (i18n.locale, i18n.tr("settings.dropConfirmTitle"))
            description: (i18n.locale, i18n.tr("settings.dropConfirmDesc"))

            AppSwitch {
                checked: settings.get("open/confirm-clear", "true") === "true"
                onToggled: settings.set("open/confirm-clear", checked ? "true" : "false")
            }
        }
    }
}
