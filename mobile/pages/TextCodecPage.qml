import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

Item {
    id: page

    property bool twoPane: false

    property string mode: "convert"
    property string sourceFormat: "text"
    property string targetFormat: "base64"
    property string inputText: ""
    property string outputText: ""
    property bool outputBinary: false
    property bool outputTruncated: false
    property int outputChars: 0
    property int inputByteCount: 0
    property bool hasResult: false
    property string statusText: ""
    property bool statusIsError: false
    property string warningText: ""
    property string resolvedReadCharset: ""
    property string readCharset: "auto"
    property string writeCharset: "utf-8"
    property bool optUppercase: true
    property bool optPadding: true
    property bool optWrap: false
    property int optWrapWidth: 76
    property bool optSpaced: false
    property string hashKey: ""
    property var hashRows: []
    property bool hashBase64: false
    property string hashStatus: ""
    property bool hashError: false
    property bool copied: false

    readonly property real pagePadding: width >= 900 ? 32 : (width >= 600 ? 24 : 16)
    readonly property bool inputIsBytes: catalog.isBytes(sourceFormat)
    readonly property bool outputIsBytes: catalog.isBytes(targetFormat)
    readonly property bool showReadCharset: mode === "convert" && inputIsBytes && !outputIsBytes
    readonly property bool showWriteCharset: !inputIsBytes && (mode === "hash" || !outputIsBytes)
    readonly property bool showUppercase: mode === "convert" && catalog.supportsUppercase(targetFormat)
    readonly property bool showSpaced: mode === "convert" && catalog.supportsSpacing(targetFormat)
    readonly property bool showPadding: mode === "convert" && catalog.supportsPadding(targetFormat)
    readonly property bool showWrap: mode === "convert" && catalog.supportsWrap(targetFormat)
    readonly property bool hasOptions: showUppercase || showSpaced || showPadding || showWrap

    readonly property var modeOptions: {
        i18n.locale
        return [
            { id: "convert", label: i18n.tr("textCodec.mode.convert") },
            { id: "hash", label: i18n.tr("textCodec.mode.hash") }
        ]
    }

    readonly property var readCharsetGroups: {
        i18n.locale
        var groups = [{ title: "", items: [{ id: "auto", label: catalog.charsetName("auto") }] }]
        return groups.concat(catalog.charsetGroups)
    }

    function formatOptions() {
        return {
            uppercase: optUppercase,
            padding: optPadding,
            wrap: optWrap,
            wrapWidth: optWrapWidth,
            spaced: optSpaced,
            readCharset: readCharset,
            writeCharset: writeCharset,
            saveCharset: writeCharset,
            viaBytes: false
        }
    }

    function errorText(res) {
        const code = (res && res.errorCode && res.errorCode.length > 0) ? res.errorCode : "generic"
        const key = "textCodec.error." + code
        let text = i18n.tr(key)
        if (text === key) text = i18n.tr("textCodec.error.generic")
        const arg = (res && res.errorArg !== undefined && res.errorArg !== null) ? String(res.errorArg) : ""
        if (arg.length > 0 && text.indexOf("%1") >= 0) text = text.replace("%1", arg)
        return text
    }

    function warningFor(code) {
        if (!code) return ""
        const key = "textCodec.warning." + code
        const text = i18n.tr(key)
        return text === key ? "" : text
    }

    function clearOutput() {
        outputText = ""
        outputBinary = false
        outputTruncated = false
        outputChars = 0
        inputByteCount = 0
        hasResult = false
        warningText = ""
        statusText = ""
        statusIsError = false
    }

    function runConvert() {
        if (mode !== "convert") return
        if (inputText.length === 0) {
            clearOutput()
            return
        }
        const res = textCodec.convert(inputText, sourceFormat, targetFormat, formatOptions())
        if (!res.ok) {
            clearOutput()
            statusText = errorText(res)
            statusIsError = true
            return
        }
        hasResult = true
        inputByteCount = res.inputBytes
        outputBinary = res.binary === true
        outputText = res.output
        outputTruncated = res.truncated === true
        outputChars = res.outputChars
        resolvedReadCharset = res.readCharset ? res.readCharset : ""
        warningText = res.warningCode ? warningFor(res.warningCode) : ""
        statusText = ""
        statusIsError = false
    }

    function runHashes() {
        if (mode !== "hash") return
        if (inputText.length === 0) {
            hashRows = []
            hashStatus = ""
            hashError = false
            warningText = ""
            return
        }
        const res = textCodec.hashes(inputText, sourceFormat, formatOptions(), hashKey)
        if (!res.ok) {
            hashRows = []
            hashError = true
            warningText = ""
            hashStatus = errorText(res)
            return
        }
        hashRows = res.rows
        hashError = false
        inputByteCount = res.inputBytes
        warningText = res.warningCode ? warningFor(res.warningCode) : ""
        hashStatus = res.keyed
                ? i18n.tr("textCodec.hash.inputKeyed").replace("%1", res.inputBytes)
                : i18n.tr("textCodec.hash.input").replace("%1", res.inputBytes)
    }

    function recompute() {
        statusText = ""
        statusIsError = false
        if (mode === "hash")
            runHashes()
        else
            runConvert()
    }

    function scheduleRecompute() {
        recomputeTimer.restart()
    }

    function clearInput() {
        inputText = ""
        copied = false
    }

    function selectTarget(id) {
        targetFormat = id
        optUppercase = catalog.supportsUppercase(id)
        optSpaced = catalog.defaultSpacing(id)
        optPadding = catalog.supportsPadding(id)
        optWrap = false
    }

    function copyText(value) {
        if (!value || value.length === 0) return
        clipboard.text = value
        clipboard.selectAll()
        clipboard.copy()
        copied = true
        copiedTimer.restart()
    }

    function copyOutput() {
        if (textCodec.copyResult()) {
            copied = true
            copiedTimer.restart()
        } else {
            copyText(outputText)
        }
    }

    function hashLabel(id) {
        const labels = {
            "md4": "MD4", "md5": "MD5", "sha1": "SHA-1", "sha224": "SHA-224",
            "sha256": "SHA-256", "sha384": "SHA-384", "sha512": "SHA-512",
            "sha3_256": "SHA3-256", "sha3_512": "SHA3-512",
            "blake2b256": "BLAKE2b-256", "blake2b512": "BLAKE2b-512",
            "blake2s256": "BLAKE2s-256", "crc32": "CRC32", "crc32c": "CRC32C",
            "adler32": "Adler-32", "hmac_md5": "HMAC-MD5", "hmac_sha1": "HMAC-SHA-1",
            "hmac_sha224": "HMAC-SHA-224", "hmac_sha256": "HMAC-SHA-256",
            "hmac_sha384": "HMAC-SHA-384", "hmac_sha512": "HMAC-SHA-512"
        }
        return labels[id] !== undefined ? labels[id] : id
    }

    onInputTextChanged: {
        if (inputArea && inputArea.text !== inputText)
            inputArea.text = inputText
        scheduleRecompute()
    }
    onModeChanged: scheduleRecompute()
    onSourceFormatChanged: scheduleRecompute()
    onTargetFormatChanged: scheduleRecompute()
    onReadCharsetChanged: scheduleRecompute()
    onWriteCharsetChanged: scheduleRecompute()
    onOptUppercaseChanged: scheduleRecompute()
    onOptPaddingChanged: scheduleRecompute()
    onOptWrapChanged: scheduleRecompute()
    onOptSpacedChanged: scheduleRecompute()
    onHashKeyChanged: scheduleRecompute()

    TextCodecFormats { id: catalog }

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
            spacing: 16

            MobilePageHeader {
                Layout.fillWidth: true
                title: (i18n.locale, i18n.tr("textCodec.title"))
                subtitle: (i18n.locale, i18n.tr("mobile.textCodec.subtitle"))
            }

            MobileSegmented {
                Layout.fillWidth: true
                Layout.preferredWidth: 320
                Layout.maximumWidth: 360
                Layout.alignment: Qt.AlignLeft
                options: page.modeOptions
                currentId: page.mode
                onSelected: (id) => page.mode = id
            }

            GridLayout {
                id: workGrid
                Layout.fillWidth: true
                columns: page.twoPane ? 2 : 1
                columnSpacing: 16
                rowSpacing: 14

                // Left column: input + formats
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: page.twoPane ? (workGrid.width - workGrid.columnSpacing) / 2 : -1
                    Layout.alignment: Qt.AlignTop
                    Layout.minimumWidth: 0
                    spacing: 14

                    MobileCard {
                        Layout.fillWidth: true
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Text {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr("textCodec.input"))
                                color: theme.textColor
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                            }

                            MobileButton {
                                text: (i18n.locale, i18n.tr("textCodec.clear"))
                                enabled: page.inputText.length > 0
                                onClicked: page.clearInput()
                            }
                        }

                        TextArea {
                            id: inputArea
                            Layout.fillWidth: true
                            Layout.preferredHeight: page.twoPane ? 230 : 170
                            placeholderText: (i18n.locale, i18n.tr("textCodec.inputPlaceholder"))
                            placeholderTextColor: theme.mutedTextColor
                            color: theme.textColor
                            selectionColor: theme.color
                            selectedTextColor: theme.onAccentColor
                            font.pixelSize: 15
                            wrapMode: TextEdit.Wrap
                            selectByMouse: true
                            persistentSelection: true
                            padding: 12
                            background: Rectangle {
                                radius: 16
                                color: theme.inputColor
                                border.width: 1
                                border.color: inputArea.activeFocus ? theme.accentBorderColor : theme.borderColor

                                Behavior on border.color {
                                    ColorAnimation { duration: 130 }
                                }
                            }
                            onTextChanged: {
                                if (text !== page.inputText)
                                    page.inputText = text
                            }
                        }
                    }

                    MobileCard {
                        Layout.fillWidth: true
                        spacing: 12

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("mobile.textCodec.formatSection"))
                            color: theme.textColor
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                        }

                        MobileChoiceField {
                            Layout.fillWidth: true
                            label: (i18n.locale, i18n.tr("mobile.textCodec.sourceFormat"))
                            value: (i18n.locale, catalog.nameFor(page.sourceFormat))
                            selectedId: page.sourceFormat
                            groups: catalog.sourceGroups
                            onSelected: (id) => page.sourceFormat = id
                        }

                        MobileChoiceField {
                            Layout.fillWidth: true
                            visible: page.mode === "convert"
                            label: (i18n.locale, i18n.tr("mobile.textCodec.targetFormat"))
                            value: (i18n.locale, catalog.nameFor(page.targetFormat))
                            selectedId: page.targetFormat
                            groups: catalog.targetGroups
                            onSelected: (id) => page.selectTarget(id)
                        }

                        MobileChoiceField {
                            Layout.fillWidth: true
                            visible: page.showReadCharset
                            label: (i18n.locale, i18n.tr("mobile.textCodec.readCharset"))
                            value: (i18n.locale, catalog.charsetName(page.readCharset))
                            selectedId: page.readCharset
                            groups: page.readCharsetGroups
                            onSelected: (id) => page.readCharset = id
                        }

                        MobileChoiceField {
                            Layout.fillWidth: true
                            visible: page.showWriteCharset
                            label: (i18n.locale, i18n.tr("mobile.textCodec.writeCharset"))
                            value: (i18n.locale, catalog.charsetName(page.writeCharset))
                            selectedId: page.writeCharset
                            groups: catalog.charsetGroups
                            onSelected: (id) => page.writeCharset = id
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: page.showReadCharset && page.readCharset === "auto"
                                     && page.resolvedReadCharset.length > 0
                            text: (i18n.locale, i18n.tr("textCodec.bridge.detectedAs").replace("%1", page.resolvedReadCharset))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Flow {
                            Layout.fillWidth: true
                            visible: page.hasOptions
                            spacing: 16

                            MobileToggle {
                                visible: page.showUppercase
                                text: (i18n.locale, i18n.tr("textCodec.options.uppercase"))
                                checked: page.optUppercase
                                onToggled: page.optUppercase = !page.optUppercase
                            }

                            MobileToggle {
                                visible: page.showSpaced
                                text: (i18n.locale, i18n.tr("textCodec.options.spaced"))
                                checked: page.optSpaced
                                onToggled: page.optSpaced = !page.optSpaced
                            }

                            MobileToggle {
                                visible: page.showPadding
                                text: (i18n.locale, i18n.tr("textCodec.options.padding"))
                                checked: page.optPadding
                                onToggled: page.optPadding = !page.optPadding
                            }

                            MobileToggle {
                                visible: page.showWrap
                                text: (i18n.locale, i18n.tr("textCodec.options.wrap"))
                                checked: page.optWrap
                                onToggled: page.optWrap = !page.optWrap
                            }
                        }
                    }
                }

                // Right column: result
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: page.twoPane ? (workGrid.width - workGrid.columnSpacing) / 2 : -1
                    Layout.alignment: Qt.AlignTop
                    Layout.minimumWidth: 0
                    spacing: 14

                    MobileCard {
                        Layout.fillWidth: true
                        visible: page.mode === "convert"
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text {
                                text: (i18n.locale, i18n.tr("textCodec.output"))
                                color: theme.textColor
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                            }

                            Rectangle {
                                Layout.preferredHeight: 22
                                Layout.preferredWidth: kindLabel.implicitWidth + 14
                                radius: 11
                                color: theme.subtleColor
                                border.width: 1
                                border.color: theme.borderColor

                                Text {
                                    id: kindLabel
                                    anchors.centerIn: parent
                                    text: page.outputIsBytes
                                          ? (i18n.locale, i18n.tr("textCodec.kind.bytes"))
                                          : (i18n.locale, i18n.tr("textCodec.kind.text"))
                                    color: theme.mutedTextColor
                                    font.pixelSize: 11
                                }
                            }

                            Item { Layout.fillWidth: true }

                            MobileButton {
                                text: (i18n.locale, i18n.tr("textCodec.copy"))
                                iconName: "copy"
                                enabled: page.hasResult
                                onClicked: page.copyOutput()
                            }
                        }

                        TextArea {
                            id: outputArea
                            Layout.fillWidth: true
                            Layout.preferredHeight: page.twoPane ? 310 : 205
                            text: page.outputText
                            placeholderText: (i18n.locale, i18n.tr("textCodec.outputPlaceholder"))
                            placeholderTextColor: theme.mutedTextColor
                            color: theme.textColor
                            selectionColor: theme.color
                            selectedTextColor: theme.onAccentColor
                            readOnly: true
                            wrapMode: TextEdit.WrapAnywhere
                            font.family: "monospace"
                            font.pixelSize: 14
                            selectByMouse: true
                            persistentSelection: true
                            padding: 12
                            background: Rectangle {
                                radius: 16
                                color: theme.inputColor
                                border.width: 1
                                border.color: theme.borderColor
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: page.copied
                            text: (i18n.locale, i18n.tr("textCodec.status.copied"))
                            color: theme.accentTextColor
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: page.statusText.length > 0
                            text: page.statusText
                            color: page.statusIsError ? (theme.dark ? "#FF9B9B" : "#B3261E") : theme.mutedTextColor
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: page.warningText.length > 0
                            text: page.warningText
                            color: theme.accentTextColor
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: page.outputTruncated
                            text: (i18n.locale, i18n.tr("mobile.textCodec.truncated").replace("%1", page.outputChars))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }
                    }

                    MobileCard {
                        Layout.fillWidth: true
                        visible: page.mode === "hash"
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            Text {
                                Layout.fillWidth: true
                                text: (i18n.locale, i18n.tr("textCodec.summary"))
                                color: theme.textColor
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                            }

                            MobileToggle {
                                text: (i18n.locale, i18n.tr("textCodec.hash.base64"))
                                checked: page.hashBase64
                                onToggled: page.hashBase64 = !page.hashBase64
                            }
                        }

                        TextField {
                            id: hashKeyField
                            Layout.fillWidth: true
                            text: page.hashKey
                            placeholderText: (i18n.locale, i18n.tr("textCodec.hash.keyPlaceholder"))
                            placeholderTextColor: theme.mutedTextColor
                            color: theme.textColor
                            selectionColor: theme.color
                            selectedTextColor: theme.onAccentColor
                            font.pixelSize: 14
                            padding: 12
                            background: Rectangle {
                                radius: 14
                                color: theme.inputColor
                                border.width: 1
                                border.color: hashKeyField.activeFocus ? theme.accentBorderColor : theme.borderColor
                            }
                            onTextChanged: if (text !== page.hashKey) page.hashKey = text
                        }

                        Text {
                            Layout.fillWidth: true
                            text: (i18n.locale, i18n.tr("textCodec.hash.note"))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: page.hashStatus.length > 0
                            text: page.hashStatus
                            color: page.hashError ? (theme.dark ? "#FF9B9B" : "#B3261E") : theme.mutedTextColor
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: page.warningText.length > 0
                            text: page.warningText
                            color: theme.accentTextColor
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Repeater {
                                model: page.hashRows

                                delegate: RowLayout {
                                    required property var modelData

                                    Layout.fillWidth: true
                                    spacing: 8

                                    Text {
                                        Layout.preferredWidth: 86
                                        text: page.hashLabel(modelData.id)
                                        color: modelData.keyed ? theme.accentTextColor : theme.mutedTextColor
                                        font.pixelSize: 11
                                        font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        text: page.hashBase64 ? modelData.base64 : modelData.hex
                                        color: theme.textColor
                                        font.family: "monospace"
                                        font.pixelSize: 11
                                        wrapMode: Text.WrapAnywhere
                                    }

                                    MobileButton {
                                        iconName: "copy"
                                        text: ""
                                        onClicked: page.copyText(page.hashBase64 ? modelData.base64 : modelData.hex)
                                    }
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: page.hashRows.length === 0 && !page.hashError
                            text: (i18n.locale, i18n.tr("textCodec.hash.empty"))
                            color: theme.mutedTextColor
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }

                        Text {
                            Layout.fillWidth: true
                            visible: page.copied
                            text: (i18n.locale, i18n.tr("textCodec.status.copied"))
                            color: theme.accentTextColor
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }
        }
    }

    Timer {
        id: recomputeTimer
        interval: 180
        repeat: false
        onTriggered: page.recompute()
    }

    Timer {
        id: copiedTimer
        interval: 1800
        repeat: false
        onTriggered: page.copied = false
    }

    Connections {
        target: i18n
        function onLocaleChanged() {
            page.scheduleRecompute()
        }
    }

    TextEdit {
        id: clipboard
        visible: false
        width: 1
        height: 1
    }
}
