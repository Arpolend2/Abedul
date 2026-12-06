import QtQuick 2.5
import Sailfish.Silica 1.0

ApplicationWindow {
    allowedOrientations: Orientation.All
    _defaultPageOrientations: Orientation.All
    initialPage: Component {
        Page {
            objectName: "pythonInfoPage"
            allowedOrientations: Orientation.All
            SilicaFlickable {
                objectName: "pythonInfoScroll"
                anchors.fill: parent
                contentHeight: content.height + Theme.paddingLarge
                VerticalScrollDecorator {}
                Column {
                    id: content
                    objectName: "pythonInfoContent"
                    width: parent.width
                    spacing: Theme.paddingLarge
                    PageHeader { title: qsTr("Python Plugin") }
                    Label {
                        objectName: "description"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: qsTr("Run Python blocks in Abedul.")
                    }
                    SectionHeader { text: qsTr("About the plugin") }
                    Label {
                        objectName: "instructions"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: qsTr("Run Python blocks in Abedul with Ctrl+P.")
                    }
                }
            }
        }
    }
}
