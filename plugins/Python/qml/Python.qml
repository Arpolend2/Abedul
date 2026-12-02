import QtQuick 2.5
import Sailfish.Silica 1.0
import Aurora.Controls 1.0

ApplicationWindow {
    initialPage: Component {
        Page {
            objectName: "pythonInfoPage"
            allowedOrientations: Orientation.All
            Column {
                objectName: "pythonInfoContent"
                anchors.centerIn: parent
                width: parent.width - 2 * Theme.horizontalPageMargin
                spacing: Theme.paddingLarge
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Плагин Python")
                    font.pixelSize: Theme.fontSizeLarge
                }
                Label {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("Run Python blocks in Abedul with Ctrl+P.")
                }
            }
        }
    }
}
