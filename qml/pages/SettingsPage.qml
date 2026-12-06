import QtQuick 2.0
import QtGraphicalEffects 1.0
import Sailfish.Silica 1.0
import Aurora.Controls 1.0
import Abedul 1.0

Page {
    id: page
    allowedOrientations: Orientation.All
    PageOnboarding {
        hostPage: page; pageKey: "settings"
        targets: ({
            layout: { item: layoutOptions, flickable: settingsScroll },
            actions: { item: actionPreviewContainer, flickable: settingsScroll },
            plugins: { item: pluginOptions, flickable: settingsScroll }
        })
    }
    property string aiSettingError: ""
    property string sciHubSettingError: ""
    property string aboutLinkError: ""
    property string wolframLinkError: ""
    property string pluginOpenStatus: ""
    readonly property var installer: typeof pluginInstaller === "undefined" ? null : pluginInstaller
    readonly property bool portraitLayout: width <= height
    readonly property var editorActions: [
        { name: "downloadProjectArchive", label: qsTr("Download saved project ZIP"), icon: "image://theme/icon-splus-downloads" },
        { name: "openCachedPdf", label: qsTr("Open PDF in another app"), icon: "image://theme/icon-m-file-pdf" },
        { name: "editorSearch", label: qsTr("Find and replace"), icon: "image://theme/icon-m-search" },
        { name: "projectChat", label: qsTr("Chat"), icon: "image://theme/icon-m-chat" },
        { name: "projectHistory", label: qsTr("History"), icon: "image://theme/icon-m-clock" },
        { name: "projectSharing", label: qsTr("Access"), icon: "image://theme/icon-m-share" },
        { name: "projectComments", label: qsTr("Comments"), icon: Qt.resolvedUrl("../icons/comments.png") },
        { name: "editorReverso", label: qsTr("Reverso"), icon: Qt.resolvedUrl("../icons/translate.png"), image: true },
        { name: "editorDoi", label: qsTr("BibTeX from DOI"), icon: "", bibtex: true },
        { name: "editorWolframAlpha", label: qsTr("WolframAlpha"),
          icon: Qt.resolvedUrl(Theme.colorScheme === Theme.LightOnDark ? "../icons/rheniumbeta-dark.png" : "../icons/rheniumbeta-light.png"), image: true },
        { name: "editorSciHub", label: qsTr("Sci-Hub"),
          icon: Qt.resolvedUrl(Theme.colorScheme === Theme.LightOnDark ? "../icons/scihub-light.png" : "../icons/scihub.png"), image: true },
        { name: "editorAiAssistant", label: qsTr("Generate with AI"), icon: Qt.resolvedUrl("../icons/ai.png") },
        { name: "editorKeyboardShortcuts", label: qsTr("Keyboard shortcuts"), icon: "image://theme/icon-m-keyboard" },
        { name: "editorSettings", label: qsTr("Settings"), icon: "image://theme/icon-splus-setting" }
    ]

    function toggleEditorAction(name) {
        var hidden = []
        var wasHidden = false
        for (var i = 0; i < overleafClient.hiddenEditorActions.length; ++i) {
            var action = overleafClient.hiddenEditorActions[i]
            if (action === name)
                wasHidden = true
            else
                hidden.push(action)
        }
        if (!wasHidden)
            hidden.push(name)
        else {
            var priority = [name]
            for (var j = 0; j < overleafClient.editorActionPriority.length; ++j) {
                var previous = overleafClient.editorActionPriority[j]
                if (previous !== name)
                    priority.push(previous)
            }
            overleafClient.editorActionPriority = priority
        }
        overleafClient.hiddenEditorActions = hidden
    }
    OpenRouterClient { id: aiClient; objectName: "settingsAiClient" }
    WolframAlphaClient { id: wolframAlphaClient; objectName: "settingsWolframAlphaClient" }

    SilicaFlickable {
        id: settingsScroll
        objectName: "settingsFlickable"
        anchors.fill: parent
        contentHeight: content.height
        Column {
            id: content
            objectName: "settingsContent"
            width: parent.width
            PageHeader { title: qsTr("Settings") }
            SectionHeader { text: qsTr("Editor layout") }
            Label {
                objectName: "portraitLayoutHint"
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: page.portraitLayout
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                text: qsTr("Portrait orientation always uses the focused layout. Your chosen layout returns in landscape.")
            }
            Grid {
                id: layoutOptions
                objectName: "layoutOptions"
                width: parent.width
                columns: width >= Theme.dp(600) ? 2 : 1
                enabled: !page.portraitLayout
                opacity: enabled ? 1 : Theme.opacityLow
                Repeater {
                    model: [
                        { name: "focusedLayoutSetting", twoPane: false, title: qsTr("Focused"),
                          description: qsTr("Show the editor and PDF on separate pages.") },
                        { name: "twoPaneLayoutSetting", twoPane: true, title: qsTr("Two-pane"),
                          description: qsTr("Show the editor and PDF side by side.") }
                    ]
                    BackgroundItem {
                        id: layoutOption
                        objectName: modelData.name
                        property bool selected: (!page.portraitLayout && overleafClient.twoPaneLayout) === modelData.twoPane
                        width: layoutOptions.width / layoutOptions.columns
                        height: illustration.height + optionDetails.height
                        onClicked: overleafClient.twoPaneLayout = modelData.twoPane
                        Item {
                            id: illustration
                            objectName: "layoutIllustration-" + modelData.name
                            width: parent.width
                            height: Theme.itemSizeLarge * 1.5
                            Rectangle {
                                anchors.centerIn: parent
                                width: Math.max(0, Math.min(parent.width - 2 * Theme.horizontalPageMargin, height * 1.8))
                                height: parent.height - 2 * Theme.paddingSmall
                                radius: Theme.paddingMedium
                                color: Theme.rgba(Theme.highlightColor, 0.12)
                                border.color: Theme.rgba(Theme.highlightColor, 0.5)
                                Rectangle {
                                    anchors {
                                        left: parent.left
                                        right: parent.right
                                        top: parent.top
                                        margins: Theme.paddingSmall
                                    }
                                    height: Theme.paddingSmall
                                    radius: height / 2
                                    color: Theme.rgba(Theme.highlightColor, 0.5)
                                }
                                Item {
                                    anchors {
                                        left: parent.left
                                        right: parent.right
                                        top: parent.top
                                        bottom: parent.bottom
                                        margins: Theme.paddingSmall
                                        topMargin: 3 * Theme.paddingSmall
                                    }
                                    Rectangle {
                                        objectName: "layoutPreviewEditor-" + modelData.name
                                        x: modelData.twoPane && overleafClient.pdfOnLeft
                                           ? parent.width / 2 + Theme.paddingSmall / 2 : 0
                                        width: modelData.twoPane ? parent.width / 2 - Theme.paddingSmall / 2 : parent.width
                                        height: parent.height
                                        radius: Theme.paddingSmall
                                        color: Theme.rgba(Theme.primaryColor, 0.1)
                                        Column {
                                            anchors { fill: parent; margins: Theme.paddingMedium }
                                            spacing: Theme.paddingSmall
                                            Repeater {
                                                model: 4
                                                Rectangle {
                                                    width: parent.width * (index % 2 ? 0.55 : 0.8)
                                                    height: Math.max(2, Theme.paddingSmall / 3)
                                                    radius: height / 2
                                                    color: Theme.rgba(Theme.highlightColor, 0.7)
                                                }
                                            }
                                        }
                                        Rectangle {
                                            objectName: "layoutPreviewBadge-" + modelData.name
                                            visible: !modelData.twoPane
                                            anchors { right: parent.right; bottom: parent.bottom; margins: Theme.paddingSmall }
                                            width: pdfBadge.width + 2 * Theme.paddingSmall
                                            height: pdfBadge.height + Theme.paddingSmall
                                            radius: Theme.paddingSmall
                                            color: Theme.rgba(Theme.highlightColor, 0.3)
                                            Label {
                                                id: pdfBadge
                                                anchors.centerIn: parent
                                                text: "PDF"
                                                font.pixelSize: Theme.fontSizeExtraSmall
                                            }
                                        }
                                    }
                                    Rectangle {
                                        objectName: "layoutPreviewPdf-" + modelData.name
                                        visible: modelData.twoPane
                                        x: overleafClient.pdfOnLeft ? 0 : parent.width / 2 + Theme.paddingSmall / 2
                                        width: parent.width / 2 - Theme.paddingSmall / 2
                                        height: parent.height
                                        radius: Theme.paddingSmall
                                        color: Theme.rgba(Theme.primaryColor, 0.2)
                                        Label {
                                            anchors.centerIn: parent
                                            text: "PDF"
                                            color: Theme.primaryColor
                                            font.pixelSize: Theme.fontSizeSmall
                                        }
                                    }
                                }
                            }
                        }
                        Item {
                            id: optionDetails
                            y: illustration.height
                            width: parent.width
                            height: Math.max(Theme.itemSizeMedium, optionText.height + 2 * Theme.paddingSmall)
                            Rectangle {
                                id: selectionIndicator
                                x: Theme.horizontalPageMargin
                                anchors.verticalCenter: parent.verticalCenter
                                width: Theme.paddingLarge
                                height: width
                                radius: width / 2
                                color: "transparent"
                                border.width: Theme.dp(2)
                                border.color: layoutOption.selected ? Theme.highlightColor : Theme.secondaryColor
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: parent.width / 2
                                    height: width
                                    radius: width / 2
                                    color: Theme.highlightColor
                                    visible: layoutOption.selected
                                }
                            }
                            Column {
                                id: optionText
                                x: selectionIndicator.x + selectionIndicator.width + Theme.paddingMedium
                                width: parent.width - x - Theme.horizontalPageMargin
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: Theme.paddingSmall
                                Label {
                                    objectName: "layoutOptionTitle-" + modelData.name
                                    width: parent.width
                                    text: modelData.title
                                    color: layoutOption.selected ? Theme.highlightColor : Theme.primaryColor
                                    wrapMode: Text.Wrap
                                }
                                Label {
                                    width: parent.width
                                    text: modelData.description
                                    font.pixelSize: Theme.fontSizeSmall
                                    color: Theme.secondaryColor
                                    wrapMode: Text.Wrap
                                }
                            }
                        }
                    }
                }
            }
            TextSwitch {
                objectName: "pdfOnLeftSetting"
                width: parent.width
                visible: overleafClient.twoPaneLayout
                enabled: !page.portraitLayout
                opacity: enabled ? 1 : Theme.opacityLow
                text: qsTr("PDF on the left")
                description: qsTr("Swap the editor and PDF when displayed side by side.")
                checked: overleafClient.pdfOnLeft
                onClicked: overleafClient.pdfOnLeft = checked
            }
            SectionHeader { text: qsTr("Editor toolbar") }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                text: qsTr("Tap a button to move it between the editor toolbar and More. Swipe or use the arrows to see all buttons.")
            }
            Item {
                id: actionPreviewContainer
                width: parent.width
                height: actionPreviewFrame.height
                readonly property real naturalWidth: page.editorActions.length * Theme.dp(72)
                    + Theme.dp(36) + Theme.dp(4)
                readonly property real availableWidth: Math.max(0, width - 2 * Theme.horizontalPageMargin)

                IconButton {
                    objectName: "editorActionsPreviewPrevious"
                    x: actionPreviewFrame.x - width
                    anchors.verticalCenter: actionPreviewFrame.verticalCenter
                    width: Theme.dp(48)
                    height: Theme.dp(72)
                    icon.source: "image://theme/icon-m-left-alt"
                    Accessible.name: qsTr("Previous toolbar buttons")
                    visible: actionPreviewScroller.interactive
                    enabled: actionPreviewScroller.contentX > 0.5
                    onClicked: actionPreviewScroller.contentX = Math.max(
                                   0, actionPreviewScroller.contentX
                                   - Math.max(Theme.dp(72), actionPreviewScroller.width - Theme.dp(72)))
                }
                IconButton {
                    objectName: "editorActionsPreviewNext"
                    x: actionPreviewFrame.x + actionPreviewFrame.width
                    anchors.verticalCenter: actionPreviewFrame.verticalCenter
                    width: Theme.dp(48)
                    height: Theme.dp(72)
                    icon.source: "image://theme/icon-m-right-alt"
                    Accessible.name: qsTr("Next toolbar buttons")
                    visible: actionPreviewScroller.interactive
                    enabled: actionPreviewScroller.contentX < actionPreviewScroller.contentWidth - actionPreviewScroller.width - 0.5
                    onClicked: actionPreviewScroller.contentX = Math.min(
                                   actionPreviewScroller.contentWidth - actionPreviewScroller.width,
                                   actionPreviewScroller.contentX
                                   + Math.max(Theme.dp(72), actionPreviewScroller.width - Theme.dp(72)))
                }
                Item {
                    id: actionPreviewFrame
                    objectName: "editorActionsPreviewFrame"
                    x: (parent.width - width) / 2
                    width: Math.max(0, Math.min(actionPreviewContainer.naturalWidth,
                                                actionPreviewContainer.availableWidth
                                                - (actionPreviewContainer.naturalWidth > actionPreviewContainer.availableWidth
                                                   ? 2 * Theme.dp(48) : 0)))
                    height: actionPreviewScroller.height + 2 * Theme.paddingSmall

                    Canvas {
                        id: actionPreviewBackground
                        objectName: "editorActionsPreviewBackground"
                        anchors.fill: parent
                        property color panelColor: Theme.rgba(Theme.primaryColor, 0.20)
                        property color edgeColor: Theme.rgba(Theme.primaryColor, 0.25)
                        onPanelColorChanged: requestPaint()
                        onEdgeColorChanged: requestPaint()
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()
                        onPaint: {
                            var ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            var fadeWidth = Math.min(width, Theme.dp(36))
                            var fill = ctx.createLinearGradient(0, 0, fadeWidth, 0)
                            fill.addColorStop(0, "transparent")
                            fill.addColorStop(1, panelColor)
                            var edge = ctx.createLinearGradient(0, 0, fadeWidth, 0)
                            edge.addColorStop(0, "transparent")
                            edge.addColorStop(1, edgeColor)
                            var radius = Math.min(Theme.paddingMedium, height / 2)
                            ctx.beginPath()
                            ctx.moveTo(0, 0)
                            ctx.lineTo(width - radius, 0)
                            ctx.quadraticCurveTo(width, 0, width, radius)
                            ctx.lineTo(width, height - radius)
                            ctx.quadraticCurveTo(width, height, width - radius, height)
                            ctx.lineTo(0, height)
                            ctx.closePath()
                            ctx.fillStyle = fill
                            ctx.fill()
                            ctx.strokeStyle = edge
                            ctx.lineWidth = Theme.dp(1)
                            ctx.stroke()
                        }
                    }
                    Flickable {
                        id: actionPreviewScroller
                        objectName: "editorActionsPreviewScroller"
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        height: actionPreview.height
                        clip: true
                        contentWidth: Math.max(width, actionPreviewContainer.naturalWidth)
                        contentHeight: height
                        flickableDirection: Flickable.HorizontalFlick
                        boundsBehavior: Flickable.StopAtBounds
                        interactive: contentWidth > width
                        Component.onCompleted: contentX = Math.max(0, contentWidth - width)
                        onWidthChanged: contentX = Math.max(0, Math.min(contentX, contentWidth - width))
                        onContentWidthChanged: contentX = Math.max(0, Math.min(contentX, contentWidth - width))
                        HorizontalScrollDecorator {}

                        Item {
                            id: actionPreview
                            objectName: "editorActionsPreview"
                            parent: actionPreviewScroller.contentItem
                            width: actionPreviewScroller.contentWidth
                            height: Theme.dp(72)
                            Row {
                                anchors.right: parent.right
                                anchors.rightMargin: Theme.dp(4)
                                height: parent.height
                                Repeater {
                                    model: page.editorActions
                                    IconButton {
                                        objectName: "preview-" + modelData.name
                                        readonly property real fadeOpacity: {
                                            // mapToItem() does not track position changes for bindings.
                                            var scrollPosition = actionPreviewScroller.contentX
                                            var viewportWidth = actionPreviewScroller.width
                                            var itemPosition = x
                                            var center = mapToItem(actionPreviewScroller, width / 2, 0).x
                                            return Math.max(0, Math.min(1, (center + Theme.dp(16)) / Theme.dp(32)))
                                        }
                                        width: Theme.dp(72)
                                        height: parent.height
                                        opacity: fadeOpacity * (overleafClient.hiddenEditorActions.indexOf(modelData.name) === -1
                                                                ? 1 : Theme.opacityLow)
                                        icon.source: modelData.image ? "" : modelData.icon
                                        icon.sourceSize: Qt.size(Theme.iconSizeSmallPlus, Theme.iconSizeSmallPlus)
                                        Image {
                                            anchors.centerIn: parent
                                            width: Theme.iconSizeSmallPlus
                                            height: width
                                            fillMode: Image.PreserveAspectFit
                                            source: modelData.image ? modelData.icon : ""
                                            visible: !!modelData.image
                                        }
                                        BibtexIcon {
                                            anchors.centerIn: parent
                                            visible: modelData.bibtex === true
                                            color: parent.down ? Theme.highlightColor : Theme.primaryColor
                                        }
                                        onClicked: page.toggleEditorAction(modelData.name)
                                    }
                                }
                            }
                        }
                    }
                }
            }
            Slider {
                objectName: "editorFontScaleSetting"
                width: parent.width
                label: qsTr("Editor font size")
                minimumValue: 70
                maximumValue: 160
                stepSize: 10
                value: overleafClient.editorFontScale
                valueText: Math.round(value) + "%"
                onValueChanged: overleafClient.editorFontScale = Math.round(value)
            }
            Label {
                objectName: "zoomShortcutHint"
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                text: qsTr("To zoom the editor or PDF, point at the desired area and use Ctrl++ / Ctrl+- or Ctrl + mouse wheel.")
            }
            Label {
                objectName: "saveShortcutHint"
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                text: qsTr("Press Ctrl+S to save and compile.")
            }
            SectionHeader { text: qsTr("WolframAlpha") }
            TextField {
                id: wolframAlphaAppId
                objectName: "wolframAlphaAppIdSetting"
                width: parent.width
                label: qsTr("WolframAlpha AppID")
                placeholderText: qsTr("Enter your AppID")
                echoMode: TextInput.Password
                text: wolframAlphaClient.appId
                Connections {
                    target: wolframAlphaAppId._editor
                    onEditingFinished: wolframAlphaClient.appId = wolframAlphaAppId.text
                }
            }
            Label {
                objectName: "wolframAlphaApiHint"
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                textFormat: Text.RichText
                text: qsTr("A Full Results API AppID is required. Register a free Wolfram ID and create an AppID on the developer portal. %1")
                      .arg('<a href="https://products.wolframalpha.com/api">' + qsTr("Get a WolframAlpha AppID") + '</a>')
                onLinkActivated: page.wolframLinkError = Qt.openUrlExternally(link) ? "" : qsTr("Could not open the link.")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                text: qsTr("Press Ctrl+W in a LaTeX equation to send it to WolframAlpha.")
            }
            Label {
                objectName: "wolframAlphaSettingError"
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: page.wolframLinkError.length > 0 || wolframAlphaClient.error.length > 0
                wrapMode: Text.Wrap
                color: Theme.errorColor
                text: page.wolframLinkError.length > 0 ? page.wolframLinkError : wolframAlphaClient.error
            }
            SectionHeader { text: qsTr("Sci-Hub") }
            TextField {
                id: sciHubAddress
                objectName: "sciHubAddressSetting"
                width: parent.width
                label: qsTr("Sci-Hub address")
                placeholderText: "https://sci-hub.ru"
                text: overleafClient.sciHubAddress
                inputMethodHints: Qt.ImhUrlCharactersOnly
                Connections {
                    target: sciHubAddress._editor
                    onEditingFinished: {
                        if (overleafClient.setSciHubAddress(sciHubAddress.text))
                            page.sciHubSettingError = ""
                        else
                            page.sciHubSettingError = qsTr("Enter a valid HTTPS address without credentials, query or fragment.")
                    }
                }
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: page.sciHubSettingError.length > 0
                wrapMode: Text.Wrap
                color: Theme.errorColor
                text: page.sciHubSettingError
            }
            SectionHeader { text: qsTr("AI assistant") }
            TextSwitch {
                objectName: "aiEnabledSetting"
                width: parent.width
                text: qsTr("Enable AI assistant")
                description: qsTr("Normal autocomplete stays on. Press Ctrl+I for an AI suggestion, then Tab to accept.")
                checked: aiClient.aiEnabled
                onClicked: {
                    if (!checked) {
                        aiClient.cancel()
                    }
                    aiClient.aiEnabled = checked
                    page.aiSettingError = aiClient.aiEnabled === checked ? "" : aiClient.error
                }
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: aiClient.aiEnabled
                wrapMode: Text.Wrap
                text: qsTr("Open AI generation from the editor menu or with Ctrl+Shift+I.")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: aiClient.aiEnabled
                wrapMode: Text.Wrap
                text: qsTr("AI editing sends the whole open file and your request to OpenRouter and an AI provider. Autocomplete sends nearby document text. Free models have usage limits. The saved API key is stored in a private app file, not encrypted.")
            }
            Button {
                objectName: "aiSignIn"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: aiClient.aiEnabled && !aiClient.authenticated
                enabled: !aiClient.busy
                text: qsTr("Sign in to OpenRouter")
                onClicked: {
                    aiClient.beginSignIn()
                    if (aiClient.authorizationUrl.length)
                        pageStack.push(Qt.resolvedUrl("OpenRouterLoginPage.qml"), { "client": aiClient })
                }
            }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: aiClient.aiEnabled && aiClient.authenticated
                enabled: !aiClient.busy
                text: qsTr("Sign out of OpenRouter")
                onClicked: aiClient.signOut()
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: page.aiSettingError.length > 0
                         || (aiClient.aiEnabled && (aiClient.busy || aiClient.error.length > 0))
                wrapMode: Text.Wrap
                color: page.aiSettingError.length || aiClient.error.length ? Theme.errorColor : Theme.secondaryColor
                text: page.aiSettingError.length ? page.aiSettingError
                      : aiClient.error.length ? aiClient.error : qsTr("Waiting for OpenRouter…")
            }
            SectionHeader { text: qsTr("Plugins") }
            Grid {
                id: pluginOptions
                objectName: "pluginOptions"
                width: parent.width
                columns: width >= Theme.dp(900) ? 3 : 1
                Repeater {
                    model: [
                        { id: "tinytex", title: "TinyTeX", icon: "../icons/plugin-tinytex.png",
                          description: qsTr("Compile LaTeX projects on your device.") },
                        { id: "typst", title: "Typst", icon: "../icons/plugin-typst.png",
                          description: qsTr("Compile Typst projects on your device.") },
                        { id: "python", title: "Python", icon: "../icons/plugin-python.png",
                          description: qsTr("Run Python files and code blocks.") }
                    ]
                    Column {
                        objectName: "pluginOption-" + modelData.id
                        width: pluginOptions.width / pluginOptions.columns
                        spacing: Theme.paddingSmall
                        Image {
                            id: pluginIcon
                            objectName: "pluginIcon-" + modelData.id
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Theme.iconSizeLarge
                            height: width
                            source: modelData.icon
                            fillMode: Image.PreserveAspectFit
                            layer.enabled: true
                            layer.effect: OpacityMask {
                                maskSource: Rectangle {
                                    objectName: "pluginMask-" + modelData.id
                                    width: pluginIcon.width
                                    height: pluginIcon.height
                                    radius: width * 0.22
                                    antialiasing: true
                                }
                            }
                        }
                        Label {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: modelData.title
                        }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: Math.max(0, parent.width - 2 * x)
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.Wrap
                            font.pixelSize: Theme.fontSizeSmall
                            color: Theme.secondaryColor
                            text: modelData.description
                        }
                        Button {
                            objectName: "downloadPlugin-" + modelData.id
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Math.min(Theme.buttonWidthMedium, parent.width)
                            text: qsTr("Download")
                            enabled: page.installer && !page.installer.busy
                            onClicked: {
                                page.pluginOpenStatus = ""
                                page.installer.download(modelData.id)
                            }
                        }
                    }
                }
            }
            Label {
                objectName: "pluginDownloadStatus"
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: page.installer && (page.installer.status.length || page.installer.error.length || page.pluginOpenStatus.length)
                wrapMode: Text.Wrap
                color: page.installer && page.installer.error.length ? Theme.errorColor : Theme.secondaryColor
                text: !page.installer ? "" : page.installer.error.length ? page.installer.error
                      : page.pluginOpenStatus.length ? page.pluginOpenStatus
                      : page.installer.status + (page.installer.busy && page.installer.total > 0
                        ? " " + page.installer.received + " / " + page.installer.total + " B" : "")
            }
            ProgressBar {
                objectName: "pluginDownloadProgress"
                width: parent.width
                visible: page.installer && page.installer.busy && page.installer.total > 0
                minimumValue: 0
                maximumValue: page.installer ? Math.max(1, page.installer.total) : 1
                value: page.installer ? page.installer.received : 0
            }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                visible: page.installer && page.installer.busy
                text: qsTr("Cancel")
                onClicked: page.installer.cancel()
            }
            Button {
                objectName: "openPluginPackage"
                anchors.horizontalCenter: parent.horizontalCenter
                visible: page.installer && !page.installer.busy && page.installer.fileUrl.toString().length > 0
                text: qsTr("Open package")
                onClicked: {
                    URIOpener.openUri(page.installer.fileUrl,
                        function() { page.pluginOpenStatus = qsTr("Package opened. Confirm installation in the system installer.") },
                        function(error) { page.pluginOpenStatus = qsTr("Could not open package: %1. Open it from Downloads in Files.").arg(error) })
                }
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: page.installer && !page.installer.busy && page.installer.fileUrl.toString().length > 0
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                font.pixelSize: Theme.fontSizeSmall
                text: qsTr("If no installer opens, find the downloaded RPM in Downloads using Files and choose Install: %1")
                      .arg(page.installer ? page.installer.filePath : "")
            }
            SectionHeader { text: qsTr("About") }
            Item {
                id: aboutHeader
                objectName: "aboutHeader"
                width: parent.width
                height: Math.max(aboutIcon.height, aboutText.height)
                Image {
                    id: aboutIcon
                    objectName: "aboutIcon"
                    x: Theme.horizontalPageMargin
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(2 * Theme.iconSizeLarge,
                                    Math.max(0, parent.width - 2 * Theme.horizontalPageMargin - Theme.paddingMedium) * 0.35)
                    height: width
                    source: "../icons/abedul-about.png"
                    fillMode: Image.PreserveAspectFit
                }
                Item {
                    id: aboutText
                    x: aboutIcon.x + aboutIcon.width + Theme.paddingMedium
                    width: Math.max(0, parent.width - x - Theme.horizontalPageMargin)
                    height: aboutVersion.height + Theme.paddingSmall + aboutDescription.height
                    anchors.verticalCenter: parent.verticalCenter
                    Label {
                        id: aboutVersion
                        objectName: "aboutVersion"
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "Abedul " + appVersion
                    }
                    Label {
                        id: aboutDescription
                        objectName: "aboutDescription"
                        anchors.top: aboutVersion.bottom
                        anchors.topMargin: Theme.paddingSmall
                        width: parent.width
                        wrapMode: Text.Wrap
                        font.pixelSize: Theme.fontSizeExtraSmall
                        color: Theme.secondaryColor
                        text: qsTr("Abedul is a unique 4-in-1 mathematical IDE for working on scientific papers. Edit Overleaf documents, translate text with Reverso, check formulas with WolframAlpha and find publications through Sci-Hub without interrupting your work.")
                    }
                }
            }
            BackgroundItem {
                objectName: "aboutLinks"
                property string url: "https://github.com/Arpolend2/Abedul"
                width: parent.width
                onClicked: page.aboutLinkError = Qt.openUrlExternally(url) ? "" : qsTr("Could not open the link.")
                Label {
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2 * x
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Source repository")
                    color: parent.highlighted ? Theme.highlightColor : Theme.primaryColor
                }
            }
            SectionHeader { text: qsTr("What's new in this version") }
            Label {
                objectName: "aboutReleaseNotes"
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("- Onboarding for new users;\n- Download plugins from GitHub through settings;\n- Draggable divider between the editor and PDF;\n- Fixed text selection with a mouse and finger; it now works like on a PC;\n- Download progress for TinyTeX and Typst dependencies during the first compilation;")
            }
            SectionHeader {
                objectName: "aboutReferencesHeading"
                text: qsTr("References and third-party components")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("This list also includes components of the separately installed TinyTeX, Typst and Python plugins. License notices are included with the corresponding components.")
            }
            Repeater {
                model: [
                    { name: "Overleaf for VS Code", url: "https://github.com/augustiniusliang/overleaf-for-vscode" },
                    { name: "PDF Viewer (AmberPDF)", url: "https://gitlab.com/omprussia/examples/PdfViewer" },
                    { name: "PDFium", url: "https://github.com/bblanchon/pdfium-binaries" },
                    { name: "libjpeg-turbo", url: "https://github.com/libjpeg-turbo/libjpeg-turbo" },
                    { name: "RheniumBeta", url: "https://gitlab.com/Danyok/rheniumbeta" },
                    { name: "SyncTeX", url: "https://github.com/TeX-Live/texlive-source/tree/002dcd3eac30db5c352f53d4181737961cc7ee9a/texk/web2c/synctexdir" },
                    { name: "zlib", url: "https://zlib.net/" },
                    { name: "TinyTeX", url: "https://github.com/rstudio/tinytex-releases" },
                    { name: "TeX Live", url: "https://www.tug.org/texlive/" },
                    { name: "CM-Super", url: "https://ctan.org/pkg/cm-super" },
                    { name: "GnuPG (gpgv)", url: "https://gnupg.org/" },
                    { name: "Typst", url: "https://github.com/typst/typst" },
                    { name: "CPython (Python)", url: "https://www.python.org/" },
                    { name: "NumPy", url: "https://numpy.org/" },
                    { name: "Matplotlib", url: "https://matplotlib.org/" },
                    { name: "Pillow", url: "https://python-pillow.github.io/" }
                ]
                delegate: BackgroundItem {
                    objectName: "aboutReferenceLink"
                    property string url: modelData.url
                    width: parent.width
                    onClicked: page.aboutLinkError = Qt.openUrlExternally(url) ? "" : qsTr("Could not open the link.")
                    Label {
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.name
                        truncationMode: TruncationMode.Fade
                        color: parent.highlighted ? Theme.highlightColor : Theme.primaryColor
                    }
                }
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: page.aboutLinkError.length > 0
                wrapMode: Text.Wrap
                color: Theme.errorColor
                text: page.aboutLinkError
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                text: qsTr("This software is based in part on the work of the Independent JPEG Group.")
            }
            Item { width: 1; height: Theme.paddingLarge }
        }
        VerticalScrollDecorator {}
    }
}
