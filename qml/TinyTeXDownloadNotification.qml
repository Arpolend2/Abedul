import QtQuick 2.0
import Nemo.Notifications 1.0

Item {
    id: root
    visible: false
    property var source: null
    property bool typstPackages: false
    property bool active: false
    property string pendingMessage: ""
    property int pendingPercent: -1

    function handlePackageProgress(state, packageName, detail, downloaded, total) {
        var message
        if (state === "resolving")
            message = qsTr("Finding required TeX packages…")
        else if (state === "downloading")
            message = typstPackages ? qsTr("Downloading Typst package %1…").arg(packageName)
                                    : packageName.length ? qsTr("Downloading TeX package %1…").arg(packageName)
                                                         : qsTr("Downloading TeX package information…")
        else if (state === "cached" && typstPackages)
            message = qsTr("Using cached Typst package %1…").arg(packageName)
        else if (state === "installing")
            message = typstPackages ? qsTr("Installing Typst package %1…").arg(packageName)
                                    : qsTr("Installing TeX package %1…").arg(packageName)
        else if (state === "retrying")
            message = qsTr("Packages installed. Retrying compilation…")
        else if (state === "error") {
            message = typstPackages
                    ? (detail.length ? qsTr("Could not install Typst packages: %1").arg(detail)
                                     : qsTr("Could not install Typst packages."))
                    : (detail.length ? qsTr("Could not install TeX packages: %1").arg(detail)
                                     : qsTr("Could not install TeX packages."))
            if (active) {
                finishDownload(message)
            } else {
                progressNotification.replacesId = 0
                publishBanner(message)
                pendingMessage = message
                pendingPercent = -1
                publishPending(true)
            }
            return
        } else {
            console.warn("Unknown package status:", state)
            return
        }
        var percent = state === "downloading" && total > 0 && downloaded <= total
                ? Math.floor(downloaded * 100 / total) : -1
        updateDownload(message, percent)
    }

    Connections {
        target: root.source
        onPackageProgress: root.handlePackageProgress(state, packageName, detail, downloaded, total)
        onStatusChanged: {
            if (root.active && !root.source.compiling)
                root.finishDownload(root.source.error.length
                                    ? qsTr("Compilation failed: %1").arg(root.source.error)
                                    : (root.typstPackages ? qsTr("Typst packages installed; compilation finished.")
                                                          : qsTr("TeX packages installed; compilation finished.")))
        }
    }

    function updateDownload(message, percent) {
        pendingMessage = message
        pendingPercent = percent
        if (!active) {
            active = true
            progressNotification.replacesId = 0
            publishBanner(message)
            publishPending(false)
        } else if (!updateTimer.running) {
            updateTimer.start()
        }
    }

    function publishBanner(message) {
        banner.previewSummary = typstPackages ? qsTr("Typst packages") : qsTr("TeX packages")
        banner.previewBody = message
        banner.replacesId = 0
        banner.publish()
    }

    function finishDownload(message) {
        if (!active)
            return
        updateTimer.stop()
        pendingMessage = message
        pendingPercent = -1
        publishPending(true)
        active = false
    }

    function publishPending(complete) {
        progressNotification.summary = typstPackages ? qsTr("Typst packages") : qsTr("TeX packages")
        progressNotification.body = pendingPercent >= 0 && !complete
                ? qsTr("%1 %2%").arg(pendingMessage).arg(pendingPercent) : pendingMessage
        progressNotification.previewSummary = progressNotification.summary
        progressNotification.previewBody = progressNotification.body
        progressNotification.previewSummary = ""
        progressNotification.previewBody = ""
        progressNotification.progress = complete ? undefined
                : pendingPercent < 0 ? Notification.ProgressIndeterminate : pendingPercent / 100
        progressNotification.publish()
    }

    Component.onDestruction: {
        if (active)
            finishDownload(qsTr("Abedul closed before the package download finished."))
    }

    Notification {
        id: banner
        appName: "Abedul"
        appIcon: "ru.abedul.abedul"
    }
    Notification {
        id: progressNotification
        appName: "Abedul"
        appIcon: "ru.abedul.abedul"
    }
    Timer {
        id: updateTimer
        interval: 1000
        onTriggered: root.publishPending(false)
    }
}
