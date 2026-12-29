import QtQuick 2.0
import Sailfish.Silica 1.0

Item {
    id: birches
    objectName: "seasonalBirches"
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    height: parent.height / 6
    property bool active: false
    property int month: new Date().getMonth()
    readonly property string season: month === 11 || month < 2 ? "winter"
                                     : month < 5 ? "spring"
                                     : month < 8 ? "summer" : "autumn"
    readonly property string theme: Theme.colorScheme === Theme.LightOnDark ? "dark" : "light"
    readonly property real groupWidth: Math.min(width, height * 630 / 230)

    onActiveChanged: if (active) month = new Date().getMonth()
    Timer {
        interval: 3600000
        repeat: true
        running: birches.active
        onTriggered: birches.month = new Date().getMonth()
    }

    Image {
        objectName: "seasonalBirchesLeft"
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: parent.groupWidth
        height: parent.height
        source: Qt.resolvedUrl("../icons/birches/" + parent.season + "-left-" + parent.theme + ".png")
    }
    Image {
        objectName: "seasonalBirchesRight"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: parent.groupWidth
        height: parent.height
        visible: parent.width >= 3 * parent.groupWidth
        source: Qt.resolvedUrl("../icons/birches/" + parent.season + "-right-" + parent.theme + ".png")
    }
}
