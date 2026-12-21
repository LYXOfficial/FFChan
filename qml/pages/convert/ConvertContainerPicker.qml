import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"
import "../../components/UncommonReason.js" as UncommonReason

// Two-column output container picker (video | audio).
ColumnLayout {
    required property var page
    Layout.fillWidth: true; spacing: 5
    visible: page.containerPickerVisible
    onVisibleChanged: if (!visible) containerPopup.close()
    RowLayout {
        Layout.fillWidth: true
        Label { text: (i18n.locale, i18n.tr("convert.outputFormat")); color: theme.mutedTextColor; font.pixelSize: 12; font.weight: Font.Medium }
        Item { Layout.fillWidth: true }
        Label { visible: ffmpeg.isAudioOnlyContainer(page.currentContainer()); text: (i18n.locale, i18n.tr("convert.audioOnlyTag")); color: theme.accentTextColor; font.pixelSize: 11 }
    }
    // Two-Column Container Selector (Video | Audio, ordered by popularity)
    Rectangle {
        id: containerTrigger
        Layout.fillWidth: true
        Layout.preferredHeight: 36
        radius: 9
        color: containerPopup.visible
               ? theme.surfaceColor
               : containerTriggerHover.hovered
                 ? theme.surfaceHoverColor
                 : theme.inputColor
        border.width: containerPopup.visible ? 1.5 : 1
        border.color: containerPopup.visible
                      ? theme.accentTextColor
                      : containerTriggerHover.hovered
                        ? theme.accentBorderColor
                        : theme.borderColor

        Behavior on color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
        Behavior on border.color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }

        HoverHandler { id: containerTriggerHover; cursorShape: Qt.PointingHandCursor }
        MouseArea {
            anchors.fill: parent
            onClicked: {
                if (containerPopup.opened || containerPopup.visible) {
                    containerPopup.close()
                } else if (Date.now() - containerPopup.lastHideMs > 250) {
                    containerPopup.open()
                }
            }
        }

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 14; anchors.rightMargin: 11
            spacing: 8

            Label {
                text: page.currentContainer().toUpperCase()
                color: theme.textColor
                font.pixelSize: 13; font.weight: Font.DemiBold
            }
            Label {
                text: ffmpeg.isAudioOnlyContainer(page.currentContainer())
                      ? (i18n.locale, i18n.tr("convert.containerAudio"))
                      : (i18n.locale, i18n.tr("convert.containerVideo"))
                color: theme.mutedTextColor
                font.pixelSize: 11
            }
            Item { Layout.fillWidth: true }
            FaIcon {
                name: "chevron-down"
                size: 11
                color: (containerPopup.visible || containerTriggerHover.hovered) ? theme.accentTextColor : theme.mutedTextColor
                rotation: containerPopup.visible ? 180 : 0
                Behavior on rotation { NumberAnimation { duration: 170; easing.type: Easing.OutCubic } }
            }
        }

        Popup {
            id: containerPopup
            property double lastHideMs: 0
            y: containerTrigger.height + 5
            width: Math.max(containerTrigger.width, 300)
            height: 310
            topMargin: 8; bottomMargin: 8
            padding: 8
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
            onAboutToHide: lastHideMs = Date.now()

            // The two lists are taller than the popup: scroll each one to the
            // selected container so the highlight is fully visible on open
            // instead of silently staying above/below the viewport.
            function revealSelected(list, model) {
                const sel = page.selectedContainer
                for (let i = 0; i < model.length; ++i) {
                    if (model[i] === sel) {
                        list.positionViewAtIndex(i, ListView.Contain)
                        return
                    }
                }
            }
            onOpened: Qt.callLater(function() {
                revealSelected(videoContList, page.videoContainers)
                revealSelected(audioContList, page.audioContainers)
            })

            enter: Transition {
                ParallelAnimation {
                    NumberAnimation { property: "opacity"; from: 0.0; to: 1.0; duration: 150; easing.type: Easing.OutCubic }
                    NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: 150; easing.type: Easing.OutCubic }
                }
            }
            exit: Transition {
                ParallelAnimation {
                    NumberAnimation { property: "opacity"; from: 1.0; to: 0.0; duration: 110; easing.type: Easing.InCubic }
                    NumberAnimation { property: "scale"; from: 1.0; to: 0.97; duration: 110; easing.type: Easing.InCubic }
                }
            }

            background: Rectangle {
                radius: 12
                color: theme.surfaceColor
                border.width: 1
                border.color: theme.borderColor
            }

            RowLayout {
                anchors.fill: parent
                spacing: 8

                // Left Column: Video Containers
                ColumnLayout {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    spacing: 6
                    Label {
                        Layout.leftMargin: 6
                        text: (i18n.locale, i18n.tr("convert.containerVideo"))
                        color: theme.mutedTextColor
                        font.pixelSize: 11; font.weight: Font.DemiBold
                    }
                    ListView {
                        id: videoContList
                        Layout.fillWidth: true; Layout.fillHeight: true
                        clip: true
                        interactive: true
                        flickableDirection: Flickable.VerticalFlick
                        boundsBehavior: Flickable.StopAtBounds
                        spacing: 2
                        model: page.videoContainers
                        ScrollBar.vertical: ScrollBar {
                            policy: videoContList.contentHeight > videoContList.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                            interactive: true
                            width: 6
                        }
                        WheelHandler {
                            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                            onWheel: (event) => {
                                const minY = videoContList.originY
                                const maxY = minY + Math.max(0, videoContList.contentHeight - videoContList.height)
                                if (maxY > minY) {
                                    const delta = event.pixelDelta.y !== 0 ? event.pixelDelta.y : (event.angleDelta.y / 120.0) * 64
                                    videoContList.contentY = Math.max(minY, Math.min(maxY, videoContList.contentY - delta))
                                }
                                event.accepted = true
                            }
                        }
                        delegate: Rectangle {
                            required property string modelData
                            readonly property bool isSel: page.selectedContainer === modelData
                            readonly property bool uncommonCont: ffmpeg.isUncommonContainer(modelData)
                            readonly property int badgeWidth: uncommonCont ? Math.max(30, vContBadgeText.implicitWidth + 6) : 0
                            width: videoContList.width - 8
                            height: 30; radius: 7
                            color: vDelHover.hovered
                                   ? theme.surfaceHoverColor
                                   : isSel ? theme.accentSoftColor : "transparent"
                            HoverHandler { id: vDelHover; cursorShape: Qt.PointingHandCursor }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    page.selectContainer(modelData, true)
                                    containerPopup.close()
                                }
                            }
                            Rectangle {
                                visible: parent.isSel
                                width: 3; height: 14; radius: 1.5
                                color: theme.accentTextColor
                                anchors.left: parent.left; anchors.leftMargin: 4
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Label {
                                anchors.fill: parent; anchors.leftMargin: 13
                                anchors.rightMargin: parent.uncommonCont ? parent.badgeWidth + 12 : 8
                                verticalAlignment: Text.AlignVCenter
                                text: parent.modelData.toUpperCase()
                                color: parent.isSel ? theme.accentTextColor : theme.textColor
                                font.pixelSize: 12
                                font.weight: parent.isSel ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                id: vContBadge
                                visible: parent.uncommonCont
                                anchors.right: parent.right; anchors.rightMargin: 6
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.badgeWidth
                                height: 14; radius: 3
                                color: theme.accentSoftColor
                                border.width: 1; border.color: theme.accentBorderColor

                                readonly property string reasonText: {
                                    void i18n.locale
                                    return parent.uncommonCont
                                           ? (i18n.locale, i18n.tr(UncommonReason.containerReason(parent.modelData)))
                                           : ""
                                }

                                Text {
                                    id: vContBadgeText
                                    anchors.centerIn: parent
                                    text: (i18n.locale, i18n.tr("common.notRecommendedShort"))
                                    color: theme.accentTextColor
                                    font.pixelSize: 8; font.weight: Font.DemiBold
                                }

                                HoverHandler { id: vContBadgeHover; cursorShape: Qt.WhatHandCursor }
                                HelpToolTip { visible: vContBadgeHover.hovered; text: vContBadge.reasonText }
                            }
                        }
                    }
                }

                Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: theme.borderColor }

                // Right Column: Audio Containers
                ColumnLayout {
                    Layout.fillWidth: true; Layout.fillHeight: true
                    spacing: 6
                    Label {
                        Layout.leftMargin: 6
                        text: (i18n.locale, i18n.tr("convert.containerAudio"))
                        color: theme.mutedTextColor
                        font.pixelSize: 11; font.weight: Font.DemiBold
                    }
                    ListView {
                        id: audioContList
                        Layout.fillWidth: true; Layout.fillHeight: true
                        clip: true
                        interactive: true
                        flickableDirection: Flickable.VerticalFlick
                        boundsBehavior: Flickable.StopAtBounds
                        spacing: 2
                        model: page.audioContainers
                        ScrollBar.vertical: ScrollBar {
                            policy: audioContList.contentHeight > audioContList.height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                            interactive: true
                            width: 6
                        }
                        WheelHandler {
                            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                            onWheel: (event) => {
                                const minY = audioContList.originY
                                const maxY = minY + Math.max(0, audioContList.contentHeight - audioContList.height)
                                if (maxY > minY) {
                                    const delta = event.pixelDelta.y !== 0 ? event.pixelDelta.y : (event.angleDelta.y / 120.0) * 64
                                    audioContList.contentY = Math.max(minY, Math.min(maxY, audioContList.contentY - delta))
                                }
                                event.accepted = true
                            }
                        }
                        delegate: Rectangle {
                            required property string modelData
                            readonly property bool isSel: page.selectedContainer === modelData
                            readonly property bool uncommonCont: ffmpeg.isUncommonContainer(modelData)
                            readonly property int badgeWidth: uncommonCont ? Math.max(30, aContBadgeText.implicitWidth + 6) : 0
                            width: audioContList.width - 8
                            height: 30; radius: 7
                            color: aDelHover.hovered
                                   ? theme.surfaceHoverColor
                                   : isSel ? theme.accentSoftColor : "transparent"
                            HoverHandler { id: aDelHover; cursorShape: Qt.PointingHandCursor }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    page.selectContainer(modelData, true)
                                    containerPopup.close()
                                }
                            }
                            Rectangle {
                                visible: parent.isSel
                                width: 3; height: 14; radius: 1.5
                                color: theme.accentTextColor
                                anchors.left: parent.left; anchors.leftMargin: 4
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Label {
                                anchors.fill: parent; anchors.leftMargin: 13
                                anchors.rightMargin: parent.uncommonCont ? parent.badgeWidth + 12 : 8
                                verticalAlignment: Text.AlignVCenter
                                text: parent.modelData.toUpperCase()
                                color: parent.isSel ? theme.accentTextColor : theme.textColor
                                font.pixelSize: 12
                                font.weight: parent.isSel ? Font.DemiBold : Font.Normal
                                elide: Text.ElideRight
                            }
                            Rectangle {
                                id: aContBadge
                                visible: parent.uncommonCont
                                anchors.right: parent.right; anchors.rightMargin: 6
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.badgeWidth
                                height: 14; radius: 3
                                color: theme.accentSoftColor
                                border.width: 1; border.color: theme.accentBorderColor

                                readonly property string reasonText: {
                                    void i18n.locale
                                    return parent.uncommonCont
                                           ? (i18n.locale, i18n.tr(UncommonReason.containerReason(parent.modelData)))
                                           : ""
                                }

                                Text {
                                    id: aContBadgeText
                                    anchors.centerIn: parent
                                    text: (i18n.locale, i18n.tr("common.notRecommendedShort"))
                                    color: theme.accentTextColor
                                    font.pixelSize: 8; font.weight: Font.DemiBold
                                }

                                HoverHandler { id: aContBadgeHover; cursorShape: Qt.WhatHandCursor }
                                HelpToolTip { visible: aContBadgeHover.hovered; text: aContBadge.reasonText }
                            }
                        }
                    }
                }
            }
        }
    }
}
