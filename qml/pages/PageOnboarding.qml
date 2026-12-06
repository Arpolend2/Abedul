import QtQuick 2.0
import Sailfish.Silica 1.0

Item {
    id: onboarding
    objectName: "pageOnboarding"
    anchors.fill: parent
    z: 10000
    property var hostPage
    property string pageKey: ""
    property var targets: ({})
    property bool ready: true
    property bool showing: false
    property bool eligible: false
    property bool saveError: false
    property int stepIndex: -1
    property var targetRect: null
    property var client: typeof overleafClient !== "undefined" ? overleafClient : null
    readonly property var guides: ({
        "login": [
            { key: "address", text: qsTr("Enter your Overleaf server address here.") },
            { key: "signIn", text: qsTr("Sign in to the selected server.") },
            { key: "device", text: qsTr("Open projects stored on this device.") }
        ],
        "web-login": [
            { key: "browser", text: qsTr("Sign in on the server's web page.") },
            { key: "continue", text: qsTr("After signing in, tap here to open your projects.") }
        ],
        "projects": [
            { key: "create", text: qsTr("Create a new cloud project.") },
            { key: "archive", text: qsTr("Switch between active and archived projects.") },
            { key: "trash", text: qsTr("Open the trash to restore or delete projects.") },
            { key: "list", text: qsTr("Tap a project to open it. Long-press for project actions.") },
            { key: "settings", text: qsTr("Open application settings.") }
        ],
        "local-projects": [
            { key: "create", text: qsTr("Create a project on the device.") },
            { key: "list", text: qsTr("Tap a project to open it. Long-press for project actions.") },
            { key: "settings", text: qsTr("Open application settings.") }
        ],
        "project-files": [
            { key: "create", text: qsTr("Create a file or folder in this project.") },
            { key: "upload", text: qsTr("Upload files to the current folder.") },
            { key: "list", text: qsTr("Open a file or folder. Long-press an item for more actions.") }
        ],
        "local-project-files": [
            { key: "create", text: qsTr("Create a file or folder in this project.") },
            { key: "upload", text: qsTr("Import files into the current folder.") },
            { key: "list", text: qsTr("Open a file or folder. Long-press an item for more actions.") }
        ],
        "editor": [
            { key: "source", text: qsTr("Edit your document here.") },
            { key: "compile", text: qsTr("Save and compile the document to update the PDF.") },
            { key: "files", text: qsTr("Open the project's files and folders.") },
            { key: "pdf", text: qsTr("View the compiled PDF here.") }
        ],
        "settings": [
            { key: "layout", text: qsTr("Choose the editor and PDF layout for landscape.") },
            { key: "actions", text: qsTr("Choose which actions appear in the editor toolbar.") },
            { key: "plugins", text: qsTr("Download optional plugins for local tools.") }
        ],
        "collaboration-chat": [
            { key: "list", text: qsTr("Read messages here. Pull down to refresh.") },
            { key: "input", text: qsTr("Write and send a message.") }
        ],
        "collaboration-comments": [
            { key: "list", text: qsTr("Select a thread to read and reply. Pull down to refresh.") },
            { key: "input", text: qsTr("Write a reply to the selected thread.") }
        ],
        "collaboration-history": [
            { key: "list", text: qsTr("Browse recent changes. Tap an available location to open it.") }
        ],
        "collaboration-share": [
            { key: "list", text: qsTr("View and manage project collaborators.") },
            { key: "input", text: qsTr("Invite a collaborator by email.") }
        ],
        "openrouter-login": [
            { key: "browser", text: qsTr("Sign in here to connect your OpenRouter account.") }
        ],
        "external-tex": [
            { key: "name", text: qsTr("Choose a name for a new project.") },
            { key: "cloud", text: qsTr("Create a cloud project or add the file to an open one.") },
            { key: "device", text: qsTr("Create or update a project on the device.") }
        ],
        "external-python": [
            { key: "insert", text: qsTr("Insert the Python code at the cursor.") },
            { key: "file", text: qsTr("Add the file and insert a listing reference.") }
        ]
    })
    readonly property var guide: guides[pageKey] || []
    readonly property var currentStep: stepIndex >= 0 && stepIndex < guide.length ? guide[stepIndex] : null
    readonly property bool hasPrevious: { targetRect; return hasStep(stepIndex - 1, -1) }
    readonly property bool hasNext: { targetRect; return hasStep(stepIndex + 1, 1) }
    visible: showing && ready && hostPage && hostPage.status === PageStatus.Active

    function updateGuide() {
        if (!hostPage || hostPage.status !== PageStatus.Active || !ready || !guide.length
                || !client || typeof client.onboardingSeen !== "function") {
            eligible = false
            return
        }
        eligible = !(typeof client.onboardingDisabled === "function" && client.onboardingDisabled())
                   && !client.onboardingSeen(pageKey)
        if (!eligible) {
            showing = false
            return
        }
        if (!showing) {
            saveError = false
            stepIndex = -1
            findStep(0, 1)
        }
    }

    function targetFor(index) {
        var step = guide[index]
        var target = step && targets ? targets[step.key] : null
        return target && target.item && target.item.visible && target.item.width > 0
                && target.item.height > 0 ? target : null
    }

    function scrollTo(target) {
        var flick = target.flickable
        if (!flick || !flick.contentItem || !flick.visible)
            return
        var p = target.item.mapToItem(flick.contentItem, 0, 0)
        var maxX = Math.max(0, flick.contentWidth - flick.width)
        var maxY = Math.max(0, flick.contentHeight - flick.height)
        if (p.x < flick.contentX || p.x + target.item.width > flick.contentX + flick.width)
            flick.contentX = Math.max(0, Math.min(maxX, p.x))
        if (p.y < flick.contentY || p.y + target.item.height > flick.contentY + flick.height)
            flick.contentY = Math.max(0, Math.min(maxY, p.y))
    }

    function visibleRect(item) {
        var p = item.mapToItem(onboarding, 0, 0)
        var left = Math.max(0, p.x), top = Math.max(0, p.y)
        var right = Math.min(width, p.x + item.width), bottom = Math.min(height, p.y + item.height)
        var ancestor = item.parent
        while (ancestor && ancestor !== hostPage) {
            if (ancestor.clip) {
                var clip = ancestor.mapToItem(onboarding, 0, 0)
                left = Math.max(left, clip.x)
                top = Math.max(top, clip.y)
                right = Math.min(right, clip.x + ancestor.width)
                bottom = Math.min(bottom, clip.y + ancestor.height)
            }
            ancestor = ancestor.parent
        }
        return right > left && bottom > top
                ? { x: left, y: top, width: right - left, height: bottom - top } : null
    }

    function findStep(start, direction) {
        for (var i = start; i >= 0 && i < guide.length; i += direction) {
            var target = targetFor(i)
            if (!target)
                continue
            scrollTo(target)
            var rect = visibleRect(target.item)
            if (rect) {
                stepIndex = i
                targetRect = rect
                showing = true
                return true
            }
        }
        return false
    }

    function hasStep(start, direction) {
        for (var i = start; i >= 0 && i < guide.length; i += direction) {
            if (targetFor(i))
                return true
        }
        return false
    }

    function next() {
        if (!findStep(stepIndex + 1, 1))
            finish()
    }
    function previous() {
        findStep(stepIndex - 1, -1)
    }
    function finish() {
        if (client && typeof client.finishOnboarding === "function"
                && client.finishOnboarding(pageKey)) {
            saveError = false
            showing = false
            eligible = false
        } else {
            saveError = true
        }
    }
    function disableAll() {
        if (client && typeof client.disableOnboarding === "function" && client.disableOnboarding()) {
            saveError = false
            showing = false
            eligible = false
        } else {
            saveError = true
        }
    }
    function closeWithoutSaving() {
        if (saveError) {
            showing = false
            eligible = false
        }
    }
    function refreshTarget() {
        if (!eligible)
            return
        if (!showing) {
            findStep(0, 1)
            return
        }
        var target = targetFor(stepIndex)
        if (target)
            scrollTo(target)
        var rect = target ? visibleRect(target.item) : null
        if (rect) {
            targetRect = rect
        } else if (!findStep(stepIndex + 1, 1) && !findStep(stepIndex - 1, -1)) {
            showing = false
        }
    }
    function arrowPoint() {
        var r = targetRect
        if (!r)
            return null
        var candidates = [
            { x: r.x, y: r.y, width: Math.max(0, Math.min(r.x + r.width, callout.x) - r.x), height: r.height },
            { x: Math.max(r.x, callout.x + callout.width), y: r.y,
              width: Math.max(0, r.x + r.width - Math.max(r.x, callout.x + callout.width)), height: r.height },
            { x: r.x, y: r.y, width: r.width, height: Math.max(0, Math.min(r.y + r.height, callout.y) - r.y) },
            { x: r.x, y: Math.max(r.y, callout.y + callout.height), width: r.width,
              height: Math.max(0, r.y + r.height - Math.max(r.y, callout.y + callout.height)) }
        ]
        var best = null
        for (var i = 0; i < candidates.length; ++i) {
            var candidate = candidates[i]
            if (!best || candidate.width * candidate.height > best.width * best.height)
                best = candidate
        }
        return best && best.width > 0 && best.height > 0
                ? { x: best.x + best.width / 2, y: best.y + best.height / 2 } : null
    }

    Component.onCompleted: updateGuide()
    onReadyChanged: updateGuide()
    onPageKeyChanged: updateGuide()
    onHostPageChanged: updateGuide()
    onTargetRectChanged: arrow.requestPaint()
    Connections {
        target: onboarding.hostPage
        onStatusChanged: onboarding.updateGuide()
    }
    Timer {
        interval: 120
        repeat: true
        running: onboarding.eligible && onboarding.hostPage
                 && onboarding.hostPage.status === PageStatus.Active && onboarding.ready
        onTriggered: onboarding.refreshTarget()
    }
    MouseArea { anchors.fill: parent }
    Rectangle { x: 0; y: 0; width: parent.width; height: targetRect ? targetRect.y : 0; color: "#99000000" }
    Rectangle {
        x: 0; y: targetRect ? targetRect.y : 0
        width: targetRect ? targetRect.x : 0; height: targetRect ? targetRect.height : 0
        color: "#99000000"
    }
    Rectangle {
        x: targetRect ? targetRect.x + targetRect.width : 0; y: targetRect ? targetRect.y : 0
        width: targetRect ? Math.max(0, parent.width - x) : 0; height: targetRect ? targetRect.height : 0
        color: "#99000000"
    }
    Rectangle {
        x: 0; y: targetRect ? targetRect.y + targetRect.height : 0
        width: parent.width; height: targetRect ? Math.max(0, parent.height - y) : 0
        color: "#99000000"
    }
    Rectangle {
        objectName: "onboardingHighlight"
        x: targetRect ? targetRect.x : 0; y: targetRect ? targetRect.y : 0
        width: targetRect ? targetRect.width : 0; height: targetRect ? targetRect.height : 0
        color: "transparent"; border.width: 3; border.color: Theme.highlightColor
        radius: Theme.paddingSmall
    }
    Canvas {
        id: arrow
        anchors.fill: parent
        onPaint: {
            var ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            if (!onboarding.targetRect || !onboarding.showing)
                return
            var point = onboarding.arrowPoint()
            if (!point) return
            var ex = point.x, ey = point.y
            var sx = Math.max(callout.x, Math.min(ex, callout.x + callout.width))
            var sy = Math.max(callout.y, Math.min(ey, callout.y + callout.height))
            var angle = Math.atan2(ey - sy, ex - sx)
            ctx.strokeStyle = Theme.highlightColor
            ctx.lineWidth = 3
            ctx.beginPath()
            ctx.moveTo(sx, sy)
            ctx.lineTo(ex, ey)
            ctx.moveTo(ex - 14 * Math.cos(angle - 0.5), ey - 14 * Math.sin(angle - 0.5))
            ctx.lineTo(ex, ey)
            ctx.lineTo(ex - 14 * Math.cos(angle + 0.5), ey - 14 * Math.sin(angle + 0.5))
            ctx.stroke()
        }
    }
    Rectangle {
        id: callout
        objectName: "onboardingCallout"
        readonly property real margin: Theme.paddingMedium
        width: Math.max(0, Math.min(parent.width - 2 * margin, Theme.dp(480)))
        height: Math.max(0, Math.min(panelContent.height + 2 * margin, parent.height * 0.65))
        x: {
            if (!targetRect) return margin
            if (targetRect.x >= width + 2 * margin) return margin
            if (parent.width - targetRect.x - targetRect.width >= width + 2 * margin)
                return parent.width - width - margin
            return Math.max(margin, (parent.width - width) / 2)
        }
        y: {
            if (!targetRect) return margin
            if (x + width <= targetRect.x || x >= targetRect.x + targetRect.width)
                return Math.max(margin, Math.min(parent.height - height - margin,
                                                  targetRect.y + (targetRect.height - height) / 2))
            if (targetRect.y >= height + 2 * margin) return margin
            if (parent.height - targetRect.y - targetRect.height >= height + 2 * margin)
                return parent.height - height - margin
            return targetRect.y + targetRect.height / 2 < parent.height / 2
                    ? parent.height - height - margin : margin
        }
        color: Theme.colorScheme === Theme.LightOnDark ? "#202020" : "white"
        border.color: Theme.highlightColor
        border.width: 2
        radius: Theme.paddingMedium
        onXChanged: arrow.requestPaint()
        onYChanged: arrow.requestPaint()
        onWidthChanged: arrow.requestPaint()
        onHeightChanged: arrow.requestPaint()
        SilicaFlickable {
            anchors.fill: parent
            anchors.margins: callout.margin
            contentHeight: panelContent.height
            clip: true
            Column {
                id: panelContent
                width: parent.width
                spacing: Theme.paddingSmall
                Label {
                    width: parent.width
                    objectName: "onboardingText"
                    text: onboarding.currentStep ? onboarding.currentStep.text : ""
                    wrapMode: Text.Wrap
                }
                Label {
                    width: parent.width
                    visible: onboarding.saveError
                    color: Theme.errorColor
                    wrapMode: Text.Wrap
                    text: qsTr("Could not save your choice. Try again or close without saving; this guide will appear again when you reopen the page.")
                }
                Grid {
                    width: parent.width
                    columns: 2
                    Button {
                        objectName: "onboardingBack"
                        width: parent.width / 2
                        preferredWidth: Theme.buttonWidthExtraSmall
                        enabled: onboarding.hasPrevious
                        text: qsTr("Back")
                        onClicked: onboarding.previous()
                    }
                    Button {
                        objectName: "onboardingDone"
                        width: parent.width / 2
                        preferredWidth: Theme.buttonWidthExtraSmall
                        text: onboarding.hasNext ? qsTr("Next") : qsTr("Done")
                        onClicked: onboarding.next()
                    }
                    Button {
                        objectName: "onboardingSkip"
                        width: parent.width / 2
                        preferredWidth: Theme.buttonWidthExtraSmall
                        text: qsTr("Skip page")
                        onClicked: onboarding.finish()
                    }
                    Button {
                        objectName: "onboardingDisable"
                        width: parent.width / 2
                        preferredWidth: Theme.buttonWidthExtraSmall
                        text: qsTr("Disable all")
                        onClicked: onboarding.disableAll()
                    }
                }
                Button {
                    objectName: "onboardingCloseWithoutSaving"
                    width: Math.min(parent.width, Theme.buttonWidthLarge)
                    anchors.horizontalCenter: panelContent.horizontalCenter
                    visible: onboarding.saveError
                    text: qsTr("Close without saving")
                    onClicked: onboarding.closeWithoutSaving()
                }
            }
            VerticalScrollDecorator {}
        }
    }
}
