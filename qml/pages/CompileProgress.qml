import QtQuick 2.5
import Sailfish.Silica 1.0

Rectangle {
    id: root
    property var source: null
    property string projectId: ""
    property bool compiling: false
    property bool saving: false
    property bool typstPackages: false
    property bool downloading: false
    property string packageName: ""
    property string packageDetail: ""
    property real downloaded: 0
    property real total: 0
    readonly property bool knownTotal: total > 0 && downloaded <= total
    readonly property string downloadName: packageName === "TeX Live catalog"
        ? qsTr("TeX Live catalog") + (packageDetail.length ? " (" + packageDetail + ")" : "")
        : packageName.length ? packageName
                             : typstPackages ? qsTr("Typst package") : qsTr("TeX package information")

    anchors.centerIn: parent
    z: 3
    width: parent ? Math.max(0, Math.min(parent.width - 2 * Theme.horizontalPageMargin, Theme.dp(480)))
                  : Theme.dp(480)
    height: contents.implicitHeight + 4 * Theme.paddingLarge
    radius: Theme.paddingMedium
    visible: compiling || saving || downloading

    function resetDownload() {
        downloading = false
        packageName = ""
        packageDetail = ""
        downloaded = 0
        total = 0
    }

    function handlePackageProgress(state, name, detail, received, size) {
        if (!source || source.projectName !== projectId)
            return
        if (state !== "downloading") {
            resetDownload()
            return
        }
        packageName = name
        packageDetail = detail
        downloaded = received
        total = size
        downloading = true
    }

    function formatMegabytes(value) {
        return (value / 1000000).toLocaleString(Qt.locale(), "f", 2)
    }

    onSourceChanged: resetDownload()
    onProjectIdChanged: resetDownload()
    onCompilingChanged: if (!compiling && (!source || !source.compiling)) resetDownload()

    Connections {
        target: root.source
        onPackageProgress: root.handlePackageProgress(state, packageName, detail, downloaded, total)
        onStatusChanged: {
            if (!root.source || !root.source.compiling || root.source.projectName !== root.projectId)
                root.resetDownload()
        }
    }

    Column {
        id: contents
        anchors.centerIn: parent
        width: Math.max(0, parent.width - 4 * Theme.paddingLarge)
        spacing: Theme.paddingMedium
        BusyIndicator {
            objectName: "compileBusyIndicator"
            anchors.horizontalCenter: parent.horizontalCenter
            size: BusyIndicatorSize.Large
            visible: !root.downloading || !root.knownTotal
            running: root.visible && visible
        }
        Label {
            objectName: "compileProgressLabel"
            width: parent.width
            text: root.downloading ? qsTr("Downloading %1…").arg(root.downloadName)
                                  : root.compiling ? qsTr("Compiling…") : qsTr("Saving…")
            textFormat: Text.PlainText
            wrapMode: Text.WrapAnywhere
            maximumLineCount: 3
            elide: Text.ElideRight
            color: Theme.highlightColor
            horizontalAlignment: Text.AlignHCenter
        }
        ProgressBar {
            objectName: "compileDownloadBar"
            width: parent.width
            visible: root.downloading && root.knownTotal
            minimumValue: 0
            maximumValue: root.knownTotal ? root.total : 1
            value: root.downloaded
        }
        Label {
            objectName: "compileDownloadSize"
            width: parent.width
            visible: root.downloading
            text: root.knownTotal
                  ? qsTr("%1 / %2 MB").arg(root.formatMegabytes(root.downloaded)).arg(root.formatMegabytes(root.total))
                  : qsTr("%1 MB").arg(root.formatMegabytes(root.downloaded))
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeSmall
            horizontalAlignment: Text.AlignHCenter
            color: Theme.highlightColor
        }
    }
}
