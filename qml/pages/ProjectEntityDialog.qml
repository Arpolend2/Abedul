import QtQuick 2.0
import Sailfish.Silica 1.0

Dialog {
    id: dialog
    objectName: "projectEntityDialog"
    allowedOrientations: Orientation.All
    property string kind: "doc"
    property string extension: ".tex"
    readonly property string entityName: {
        var value = nameField.text.trim()
        return kind === "folder" ? value : value.replace(/\.(tex|typ)$/i, "") + extension
    }
    canAccept: nameField.text.trim().length > 0
               && nameField.text.trim() !== "." && nameField.text.trim() !== ".."
               && !/[\/\\:\r\n\u0000]/.test(nameField.text)
               && (kind === "folder" || nameField.text.trim().replace(/\.(tex|typ)$/i, "").length > 0)

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: content.height
        Column {
            id: content
            width: parent.width
            DialogHeader {
                title: dialog.kind === "folder" ? qsTr("Create folder") : qsTr("Create file")
            }
            TextField {
                id: nameField
                objectName: "newEntityName"
                width: parent.width
                label: dialog.kind === "folder" ? qsTr("Name") : qsTr("Name") + " (" + dialog.extension + ")"
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                EnterKey.onClicked: if (dialog.canAccept) dialog.accept()
            }
        }
        VerticalScrollDecorator {}
    }
}
