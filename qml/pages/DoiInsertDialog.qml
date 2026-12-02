import QtQuick 2.0
import Sailfish.Silica 1.0
import Abedul 1.0

Dialog {
    id: dialog
    objectName: "doiInsertDialog"
    allowedOrientations: Orientation.All
    property string documentText: ""
    property int insertionPosition: 0
    property var insertion: null
    property bool editable: true
    canAccept: editable && !!insertion && !!insertion.text && !client.busy
    DoiClient {
        id: client
        onChanged: {
            dialog.insertion = bibtex.length
                ? prepareInsertion(bibtex, dialog.documentText, dialog.insertionPosition) : null
        }
    }
    Component.onDestruction: client.cancel()
    onRejected: client.cancel()
    SilicaFlickable {
        anchors.fill: parent
        contentHeight: content.height
        Column {
            id: content
            width: parent.width
            spacing: Theme.paddingMedium
            DialogHeader {
                title: qsTr("Insert from DOI…")
                acceptText: qsTr("Insert")
            }
            TextField {
                id: doiField
                objectName: "doiInput"
                width: parent.width
                label: qsTr("DOI or doi.org URL")
                placeholderText: "10.1000/xyz"
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhUrlCharactersOnly
                onTextChanged: client.cancel()
                EnterKey.onClicked: if (!client.busy) client.request(text)
            }
            Button {
                objectName: "doiLookup"
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Get BibTeX")
                enabled: doiField.text.trim().length > 0 && !client.busy
                onClicked: client.request(doiField.text)
            }
            ProgressBar {
                width: parent.width
                visible: client.busy
                indeterminate: true
                label: qsTr("Loading BibTeX…")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: !dialog.editable
                text: qsTr("This document is read-only.")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "doiError"
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: client.error.length > 0
                text: client.error
                textFormat: Text.PlainText
                color: Theme.errorColor
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "doiKeyNotice"
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: !!dialog.insertion && dialog.insertion.renamed === true
                text: visible ? qsTr("The citation key already exists. Using %1.").arg(dialog.insertion.key) : ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "doiPreview"
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                text: dialog.insertion && dialog.insertion.text ? dialog.insertion.text : ""
                visible: text.length > 0
                textFormat: Text.PlainText
                font.family: "monospace"
                font.pixelSize: Theme.fontSizeSmall
                wrapMode: Text.WrapAnywhere
            }
        }
        VerticalScrollDecorator {}
    }
}
