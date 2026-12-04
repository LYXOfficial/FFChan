import QtQuick
import QtQuick.Controls
import "../../components"

// Full-window preview lightbox (Esc / backdrop / close button).
Popup {
    id: previewLightbox
    required property var previewImageItem

    parent: Overlay.overlay
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    x: 0
    y: 0
    padding: 0
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape

    background: Rectangle {
        color: Qt.rgba(0, 0, 0, 0.84)
    }

    contentItem: Item {
        MouseArea {
            anchors.fill: parent
            onClicked: previewLightbox.close()
        }

        Image {
            anchors.fill: parent
            anchors.margins: 38
            source: previewImageItem ? previewImageItem.source : ""
            cache: false
            asynchronous: false
            smooth: true
            mipmap: true
            fillMode: Image.PreserveAspectFit

            MouseArea {
                anchors.fill: parent
            }
        }

        PillButton {
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 18
            iconName: "times"
            text: (i18n.locale, i18n.tr("codeShot.close"))
            onClicked: previewLightbox.close()
        }

        Label {
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottomMargin: 14
            text: codeShot.previewWidth + " × " + codeShot.previewHeight + " px"
            color: "#e8e8e8"
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
    }
}
