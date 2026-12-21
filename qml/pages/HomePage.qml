import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

Item {
    id: homePage

    signal openMedia(string path, string presetId)
    signal openImage(string path, string targetExt)
    signal openDocument(string path)
    signal openFiles(var paths)
    signal openTextCodec()
    signal openSettings()

    function routeFile(localPath) {
        if (!localPath || localPath.length === 0) return
        if (ffmpeg.isImageFile(localPath)) {
            homePage.openImage(localPath, "")
        } else if (ffmpeg.isDocumentFile(localPath)) {
            homePage.openDocument(localPath)
        } else {
            homePage.openMedia(localPath, "")
        }
    }

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            width: parent.width
            spacing: 20

            Item { Layout.preferredHeight: 46 }

            // Hero Banner
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 28
                Layout.rightMargin: 28
                implicitHeight: heroRow.implicitHeight + 36
                radius: 18
                border.width: 1
                border.color: theme.accentBorderColor

                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0.0; color: theme.accentSoftColor }
                    GradientStop { position: 1.0; color: theme.surfaceColor }
                }

                RowLayout {
                    id: heroRow
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 18

                    Image {
                        Layout.preferredWidth: 54
                        Layout.preferredHeight: 54
                        sourceSize: Qt.size(108, 108)
                        source: "qrc:/icon.png"
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        mipmap: true
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        Label {
                            text: (i18n.locale, i18n.tr("home.welcome"))
                            color: theme.textColor
                            font.pixelSize: 20
                            font.weight: Font.Bold
                        }

                        Label {
                            Layout.fillWidth: true
                            text: ffmpeg.ffmpegVersion.length > 0
                                  ? ffmpeg.ffmpegVersion
                                  : (i18n.locale, i18n.tr("home.ffmpegHint"))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                    }

                    RowLayout {
                        spacing: 8
                        PillButton {
                            visible: ffmpeg.ffmpegVersion.length === 0
                            primary: true
                            iconName: "cog"
                            text: (i18n.locale, i18n.tr("home.configureNow"))
                            onClicked: homePage.openSettings()
                        }
                    }
                }
            }

            // Universal Smart Drop Canvas
            Rectangle {
                Layout.fillWidth: true
                Layout.leftMargin: 28
                Layout.rightMargin: 28
                Layout.preferredHeight: 200
                radius: 18
                color: smartDropArea.containsDrag
                       ? theme.accentSoftColor
                       : smartDropHover.hovered
                         ? theme.surfaceHoverColor
                         : theme.surfaceColor
                border.width: smartDropArea.containsDrag ? 2 : 1
                border.color: smartDropArea.containsDrag ? theme.color : theme.borderColor

                Behavior on color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
                Behavior on border.color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }

                HoverHandler { id: smartDropHover; cursorShape: Qt.PointingHandCursor }

                DropArea {
                    id: smartDropArea
                    anchors.fill: parent
                    onDropped: (drop) => {
                        if (drop.hasUrls) {
                            const paths = sysfetch.localPathsFromUrls(drop.urls)
                            if (paths.length > 0) homePage.openFiles(paths)
                        }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        const chosen = sysfetch.openFiles(
                            "All Supported (*.mp4 *.mkv *.mov *.avi *.webm *.mp3 *.mp2 *.m3u *.m3u8 *.flac *.wav *.png *.jpg *.jpeg *.jfif *.webp *.avif *.gif *.docx *.pptx *.xlsx *.pdf *.csv *.md *.txt *.json *.yaml *.py *.js *.mjs *.ts *.tsx *.jsx *.c *.h *.cc *.cpp *.cxx *.hpp *.hxx *.java *.kt *.cs *.go *.rs *.swift *.php *.rb *.sh *.bash *.zsh *.sql *.css *.scss *.less *.html *.htm *.xml *.toml *.ini *.cfg *.conf *.cmake *.mk *.ps1 *.vue *.svelte *.dart *.scala);;All Files (*)",
                            (i18n.locale, i18n.tr("home.smartDropTitle"))
                        )
                        if (chosen && chosen.length > 0) homePage.openFiles(chosen)
                    }
                }

                ColumnLayout {
                    anchors.centerIn: parent
                    spacing: 10

                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 52; Layout.preferredHeight: 52; radius: 26
                        color: theme.accentSoftColor
                        scale: smartDropArea.containsDrag ? 1.12 : (smartDropHover.hovered ? 1.06 : 1.0)
                        transform: Translate {
                            y: smartDropArea.containsDrag ? -4 : (smartDropHover.hovered ? -2 : 0)
                            Behavior on y { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
                        }
                        Behavior on scale { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

                        FaIcon { anchors.centerIn: parent; name: "cloud-upload-alt"; size: 22; color: theme.accentTextColor }
                    }

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: (i18n.locale, i18n.tr("home.smartDropTitle"))
                        color: theme.textColor
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: (i18n.locale, i18n.tr("home.smartDropSubtitle"))
                        color: theme.mutedTextColor
                        font.pixelSize: 12
                    }
                }
            }

            // Quick Workflows
            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 28
                Layout.rightMargin: 28
                spacing: 10

                Label {
                    text: (i18n.locale, i18n.tr("home.quickRecipes"))
                    color: theme.mutedTextColor
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 10

                    PillButton { iconName: "film"; text: (i18n.locale, i18n.tr("preset.mp4")); onClicked: homePage.openMedia("", "mp4_h264") }
                    PillButton { iconName: "compress-alt"; text: (i18n.locale, i18n.tr("preset.hevc")); onClicked: homePage.openMedia("", "mkv_h265") }
                    PillButton { iconName: "bolt"; text: (i18n.locale, i18n.tr("preset.remux")); onClicked: homePage.openMedia("", "remux") }
                    PillButton { iconName: "music"; text: (i18n.locale, i18n.tr("preset.audio")); onClicked: homePage.openMedia("", "audio_mp3") }
                    PillButton { iconName: "camera"; text: (i18n.locale, i18n.tr("preset.extractFrame")); onClicked: homePage.openMedia("", "extract_frame") }
                    PillButton { iconName: "video"; text: (i18n.locale, i18n.tr("preset.gifToVideo")); onClicked: homePage.openMedia("", "gif_to_video") }
                    PillButton { iconName: "image"; text: (i18n.locale, i18n.tr("preset.webp")); onClicked: homePage.openImage("", "webp") }
                    PillButton { iconName: "icons"; text: (i18n.locale, i18n.tr("preset.ico")); onClicked: homePage.openImage("", "ico") }
                    PillButton { iconName: "file-alt"; text: (i18n.locale, i18n.tr("preset.docs")); onClicked: homePage.openDocument("") }
                    PillButton { iconName: "square-binary"; text: (i18n.locale, i18n.tr("app.tab.textCodec")); onClicked: homePage.openTextCodec() }
                }
            }

            Item { Layout.preferredHeight: 16 }
        }
    }
}
