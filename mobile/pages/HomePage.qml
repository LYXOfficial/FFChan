import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: page

    signal openText()
    signal openPictures()
    signal openVideo()

    readonly property real pagePadding: width >= 900 ? 32 : (width >= 600 ? 24 : 16)
    readonly property bool widePage: width >= 600
    readonly property int toolColumns: width >= 900 ? 3 : (width >= 600 ? 2 : 1)

    readonly property var tools: {
        i18n.locale
        return [
            { id: "text", icon: "text", state: "available",
              stateText: i18n.tr("mobile.home.available"),
              title: i18n.tr("textCodec.title"),
              subtitle: i18n.tr("mobile.home.textBody") },
            { id: "code", icon: "code", state: "planned",
              stateText: i18n.tr("mobile.home.planned"),
              title: i18n.tr("app.tab.codeShot"),
              subtitle: i18n.tr("mobile.home.codeShotBody") },
            { id: "image", icon: "image", state: "available",
              stateText: i18n.tr("mobile.home.available"),
              title: i18n.tr("app.tab.pictures"),
              subtitle: i18n.tr("mobile.home.picturesBody") },
            { id: "video", icon: "video", state: "available",
              stateText: i18n.tr("mobile.home.available"),
              title: i18n.tr("app.tab.convert"),
              subtitle: i18n.tr("mobile.home.convertBody") },
            { id: "document", icon: "document", state: "later",
              stateText: i18n.tr("mobile.home.later"),
              title: i18n.tr("app.tab.documents"),
              subtitle: i18n.tr("mobile.home.documentsBody") }
        ]
    }

    readonly property var scopeItems: {
        i18n.locale
        return [
            i18n.tr("mobile.home.scope1"),
            i18n.tr("mobile.home.scope2"),
            i18n.tr("mobile.home.scope3")
        ]
    }

    function activateTool(id) {
        if (id === "text")
            openText()
        else if (id === "image")
            openPictures()
        else if (id === "video")
            openVideo()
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
            width: Math.min(scroll.width - page.pagePadding * 2, 1120)
            spacing: 20

            // Hero
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: hero.implicitHeight + 48
                radius: 28
                color: theme.surfaceColor
                border.width: 1
                border.color: theme.borderColor
                clip: true

                Rectangle {
                    width: 190
                    height: 190
                    radius: 95
                    x: parent.width - 80
                    y: -95
                    color: theme.accentSoftColor
                }
                Rectangle {
                    width: 100
                    height: 100
                    radius: 50
                    x: parent.width - 150
                    y: 70
                    color: theme.accentSoftColor
                    opacity: 0.6
                }

                RowLayout {
                    id: hero
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 24
                    spacing: 16

                    Image {
                        Layout.preferredWidth: page.widePage ? 76 : 62
                        Layout.preferredHeight: page.widePage ? 76 : 62
                        Layout.alignment: Qt.AlignTop
                        source: "qrc:/icon.png"
                        sourceSize: Qt.size(152, 152)
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5

                        Rectangle {
                            Layout.preferredHeight: 24
                            Layout.preferredWidth: badgeText.implicitWidth + 18
                            radius: 12
                            color: theme.accentSoftColor

                            Text {
                                id: badgeText
                                anchors.centerIn: parent
                                text: (i18n.locale, i18n.tr("mobile.home.badge"))
                                color: theme.accentTextColor
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("app.title"))
                            color: theme.textColor
                            font.pixelSize: page.widePage ? 32 : 28
                            font.weight: Font.DemiBold
                        }

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("mobile.home.tagline"))
                            color: theme.textColor
                            font.pixelSize: 15
                            font.weight: Font.Medium
                        }

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("mobile.home.subtitle"))
                            color: theme.mutedTextColor
                            font.pixelSize: 13
                            lineHeight: 1.3
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }

            // Tool grid
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                Text {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("mobile.home.toolsTitle"))
                    color: theme.textColor
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                }

                Text {
                    Layout.fillWidth: true
                    text: (i18n.locale, i18n.tr("mobile.home.toolsSubtitle"))
                    color: theme.mutedTextColor
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                }
            }

            GridLayout {
                Layout.fillWidth: true
                columns: page.toolColumns
                columnSpacing: 12
                rowSpacing: 12

                Repeater {
                    model: page.tools

                    delegate: ToolCard {
                        required property var modelData

                        Layout.fillWidth: true
                        Layout.preferredHeight: 148
                        Layout.minimumWidth: 0
                        iconName: modelData.icon
                        title: modelData.title
                        subtitle: modelData.subtitle
                        state: modelData.state
                        stateText: modelData.stateText
                        onActivated: page.activateTool(modelData.id)
                    }
                }
            }

            // Scope + privacy
            GridLayout {
                id: infoGrid
                Layout.fillWidth: true
                columns: page.width >= 900 ? 2 : 1
                columnSpacing: 14
                rowSpacing: 14

                MobileCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: infoGrid.columns > 1 ? (infoGrid.width - infoGrid.columnSpacing) / 2 : -1
                    Layout.alignment: Qt.AlignTop
                    spacing: 10

                    Text {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("mobile.home.scopeTitle"))
                        color: theme.textColor
                        font.pixelSize: 17
                        font.weight: Font.DemiBold
                    }

                    Repeater {
                        model: page.scopeItems

                        delegate: RowLayout {
                            required property string modelData

                            Layout.fillWidth: true
                            spacing: 9

                            Rectangle {
                                Layout.preferredWidth: 6
                                Layout.preferredHeight: 6
                                radius: 3
                                color: theme.accentTextColor
                            }

                            Text {
                                Layout.fillWidth: true
                                text: modelData
                                color: theme.mutedTextColor
                                font.pixelSize: 13
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }

                MobileCard {
                    Layout.fillWidth: true
                    Layout.preferredWidth: infoGrid.columns > 1 ? (infoGrid.width - infoGrid.columnSpacing) / 2 : -1
                    Layout.alignment: Qt.AlignTop
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 9

                        MobileIcon {
                            name: "lock"
                            size: 20
                            color: theme.accentTextColor
                        }

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("mobile.home.privacyTitle"))
                            color: theme.textColor
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: (i18n.locale, i18n.tr("mobile.home.privacyBody"))
                        color: theme.mutedTextColor
                        font.pixelSize: 13
                        lineHeight: 1.35
                        wrapMode: Text.WordWrap
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: (i18n.locale, i18n.tr("mobile.home.footer").replace("%1", appVersion))
                color: theme.mutedTextColor
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
        }
    }
}
