import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

Item {
    id: page

    readonly property real pagePadding: width >= 900 ? 32 : (width >= 600 ? 24 : 16)

    readonly property var appearanceOptions: {
        i18n.locale
        return [
            { id: "auto", label: i18n.tr("mobile.settings.appearanceAuto") },
            { id: "light", label: i18n.tr("mobile.settings.appearanceLight") },
            { id: "dark", label: i18n.tr("mobile.settings.appearanceDark") }
        ]
    }

    readonly property var languageOptions: {
        i18n.locale
        return [
            { id: "zh_CN", label: i18n.tr("mobile.settings.languageZh") },
            { id: "en", label: i18n.tr("mobile.settings.languageEn") }
        ]
    }

    Flickable {
        id: scroll
        anchors.fill: parent
        contentWidth: width
        contentHeight: content.implicitHeight + page.pagePadding * 2
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
        }

        ColumnLayout {
            id: content
            x: (scroll.width - width) / 2
            y: page.pagePadding
            width: Math.min(scroll.width - page.pagePadding * 2, 760)
            spacing: 16

            MobilePageHeader {
                Layout.fillWidth: true
                title: (i18n.locale, i18n.tr("app.tab.settings"))
                subtitle: (i18n.locale, i18n.tr("mobile.settings.subtitle"))
            }

            MobileCard {
                Layout.fillWidth: true
                spacing: 12

                Text {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("mobile.settings.appearance"))
                    color: theme.textColor
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                MobileSegmented {
                    Layout.fillWidth: true
                    options: page.appearanceOptions
                    currentId: theme.mode
                    onSelected: (id) => theme.setMode(id)
                }

                Text {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("mobile.settings.appearanceHint"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }
            }

            MobileCard {
                Layout.fillWidth: true
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 9

                    MobileIcon {
                        name: "language"
                        size: 20
                        color: theme.accentTextColor
                    }

                    Text {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("mobile.settings.language"))
                        color: theme.textColor
                        font.pixelSize: 16
                        font.weight: Font.DemiBold
                    }
                }

                MobileSegmented {
                    Layout.fillWidth: true
                    options: page.languageOptions
                    currentId: i18n.locale
                    onSelected: (id) => i18n.setLocale(id)
                }
            }

            MobileCard {
                Layout.fillWidth: true
                spacing: 10

                Text {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("mobile.settings.about"))
                    color: theme.textColor
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Text {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("mobile.settings.version"))
                        color: theme.mutedTextColor
                        font.pixelSize: 13
                    }

                    Text {
                        text: appVersion
                        color: theme.textColor
                        font.pixelSize: 13
                        font.family: "monospace"
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: theme.borderColor
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Text {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("mobile.settings.license"))
                        color: theme.mutedTextColor
                        font.pixelSize: 13
                    }

                    Text {
                        text: (i18n.locale, i18n.tr("mobile.settings.licenseValue"))
                        color: theme.textColor
                        font.pixelSize: 13
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: theme.borderColor
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Text {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("mobile.settings.platform"))
                        color: theme.mutedTextColor
                        font.pixelSize: 13
                    }

                    Text {
                        text: (i18n.locale, i18n.tr("mobile.settings.platformValue"))
                        color: theme.textColor
                        font.pixelSize: 13
                    }
                }

                Text {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    text: (i18n.locale, i18n.tr("mobile.settings.source"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                    lineHeight: 1.35
                    wrapMode: Text.WordWrap
                }
            }

            MobileCard {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("mobile.settings.layoutTitle"))
                    color: theme.textColor
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }

                Text {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("mobile.settings.layoutBody"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                    lineHeight: 1.35
                    wrapMode: Text.WordWrap
                }
            }
        }
    }
}
