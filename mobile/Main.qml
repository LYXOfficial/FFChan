import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "pages"
import "components"

ApplicationWindow {
    id: window

    visible: true
    width: 412
    height: 915
    title: "FFChan Mobile"
    color: theme.canvasColor

    readonly property bool isWide: width >= 600
    readonly property bool isExpanded: width >= 900
    readonly property bool isTwoPane: width >= 840 && height >= 520
    readonly property bool keyboardVisible: Qt.inputMethod.visible
    readonly property bool showBottomNav: !isWide && !keyboardVisible
    readonly property real railWidth: 88
    readonly property real navHeight: 68

    readonly property var navItems: {
        i18n.locale
        return [
            { icon: "home", label: i18n.tr("app.tab.home") },
            { icon: "image", label: i18n.tr("app.tab.pictures") },
            { icon: "video", label: i18n.tr("mobile.nav.video") },
            { icon: "text", label: i18n.tr("mobile.nav.text") },
            { icon: "settings", label: i18n.tr("app.tab.settings") }
        ]
    }

    property int currentPage: 0

    function selectPage(index) {
        if (index >= 0 && index < navItems.length)
            currentPage = index
    }

    function handleBack() {
        if (mobileUi.activePopup && mobileUi.activePopup.opened) {
            mobileUi.activePopup.close()
            return true
        }
        if (currentPage !== 0) {
            currentPage = 0
            return true
        }
        return false
    }

    Item {
        id: root
        objectName: "appRoot"
        anchors.fill: parent

        readonly property real safeTop: SafeArea.margins.top
        readonly property real safeBottom: SafeArea.margins.bottom
        readonly property real safeLeft: SafeArea.margins.left
        readonly property real safeRight: SafeArea.margins.right

        function handleBack() {
            return window.handleBack()
        }

        Rectangle {
            anchors.fill: parent
            color: theme.canvasColor
        }

        Item {
            id: safeContent
            anchors.fill: parent
            anchors.leftMargin: root.safeLeft
            anchors.rightMargin: root.safeRight
            anchors.topMargin: root.safeTop
            anchors.bottomMargin: root.safeBottom

            Row {
                id: shell
                anchors.fill: parent
                spacing: 0

                MobileRail {
                    id: rail
                    visible: window.isWide
                    width: window.isWide ? window.railWidth : 0
                    height: shell.height
                    items: window.navItems
                    currentPage: window.currentPage
                    onSelected: (index) => window.selectPage(index)
                }

                Rectangle {
                    visible: window.isWide
                    width: window.isWide ? 1 : 0
                    height: shell.height
                    color: theme.borderColor
                }

                Item {
                    id: pageHost
                    width: shell.width - (window.isWide ? window.railWidth + 1 : 0)
                    height: shell.height - (window.showBottomNav ? window.navHeight : 0)
                    clip: true

                    StackLayout {
                        anchors.fill: parent
                        currentIndex: window.currentPage

                        HomePage {
                            id: homePage
                            onOpenPictures: window.selectPage(1)
                            onOpenVideo: window.selectPage(2)
                            onOpenText: window.selectPage(3)
                        }

                        PicturesPage {
                            id: picturesPage
                            twoPane: window.isTwoPane
                        }

                        VideoPage {
                            id: videoPage
                            twoPane: window.isTwoPane
                        }

                        TextCodecPage {
                            id: textCodecPage
                            twoPane: window.isTwoPane
                        }

                        SettingsPage {
                            id: settingsPage
                        }
                    }
                }
            }

            MobileBottomNav {
                visible: window.showBottomNav
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: window.navHeight
                items: window.navItems
                currentPage: window.currentPage
                onSelected: (index) => window.selectPage(index)
            }
        }
    }
}
