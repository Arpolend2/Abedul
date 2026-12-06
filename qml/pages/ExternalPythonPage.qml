import QtQuick 2.0
import Sailfish.Silica 1.0
import Aurora.Controls 1.0

Page {
    id: page
    objectName: "externalPythonDestinationPage"
    allowedOrientations: Orientation.All
    PageOnboarding {
        hostPage: page; pageKey: "external-python"
        targets: ({
            insert: { item: insertBlockButton, flickable: externalScroll },
            file: { item: addFileButton, flickable: externalScroll }
        })
    }

    property var document
    property var editorPage
    property var releaseRequest
    property bool requestReleased: false
    property string externalError: ""
    property bool fallbackToFile: false

    readonly property bool editorAvailable: !!editorPage
        && typeof editorPage.canInsertPythonAtCursor === "function"
        && editorPage.canInsertPythonAtCursor()
    readonly property string sourceCode: document && typeof document.text === "string"
                                         ? document.text : ""

    function releaseExternalRequest() {
        if (requestReleased)
            return
        requestReleased = true
        if (typeof releaseRequest === "function")
            releaseRequest()
    }

    function returnToEditor() {
        releaseExternalRequest()
        if (editorPage && pageStack.nextPage(page) === editorPage)
            pageStack.pop(editorPage)
        else
            pageStack.pop()
    }

    function insertBlock() {
        externalError = ""
        if (!editorAvailable) {
            externalError = qsTr("Open a TeX document in the current project first.")
            return
        }
        fallbackToFile = /\\end\s*\{\s*lstlisting\s*\}/i.test(sourceCode)
        if (fallbackToFile) {
            addPythonFile()
            return
        }
        if (!editorPage.insertPythonBlock(sourceCode)) {
            externalError = editorPage.actionError.length
                    ? editorPage.actionError : qsTr("Could not insert the Python block.")
            return
        }
        returnToEditor()
    }

    function uniqueLocalName(name) {
        var files = localProjects.localFiles(editorPage.projectId)
        if (localProjects.error.length) {
            externalError = localProjects.error
            return ""
        }
        var dot = name.lastIndexOf(".")
        var base = dot > 0 ? name.substring(0, dot) : name
        var extension = dot > 0 ? name.substring(dot) : ""
        for (var suffix = 1; suffix <= 10000; ++suffix) {
            var candidate = suffix === 1 ? name : base + " (" + suffix + ")" + extension
            var exists = false
            for (var i = 0; i < files.length; ++i) {
                if (files[i].path === candidate) {
                    exists = true
                    break
                }
            }
            if (!exists)
                return candidate
        }
        externalError = qsTr("Could not find an available Python file name.")
        return ""
    }

    function addPythonFile() {
        externalError = ""
        if (!editorAvailable || !document || !document.url || !document.name) {
            externalError = qsTr("Open a TeX document in the current project first.")
            return
        }
        if (editorPage.localMode) {
            var localName = uniqueLocalName(document.name)
            if (!localName.length)
                return
            if (!localProjects.importLocalFile(editorPage.projectId, "", document.url,
                                               localName, false)) {
                externalError = localProjects.error
                return
            }
            if (!editorPage.insertPythonListingReference(localName)) {
                externalError = qsTr("The Python file was added, but its listing reference could not be inserted.")
                releaseExternalRequest()
                return
            }
            returnToEditor()
            return
        }
        if (overleafClient.offline === true) {
            externalError = qsTr("The cloud project is offline. Connect or open a local project first.")
            return
        }
        var filesPage = pageStack.push(Qt.resolvedUrl("ProjectFilesPage.qml"), {
            "projectId": editorPage.projectId,
            "projectName": editorPage.projectName,
            "editorPage": editorPage,
            "initialImport": { "name": document.name, "url": document.url, "noOverwrite": true },
            "initialImportPage": page
        })
        if (!filesPage)
            externalError = qsTr("Could not open the project file list.")
    }

    function cloudProjectFileImportFinished(success, message, path) {
        if (!success) {
            externalError = message || qsTr("Could not add the Python file to the current project.")
            releaseExternalRequest()
            return
        }
        var projectPath = (path || document.name).replace(/^\/+/, "")
        if (!editorPage.insertPythonListingReference(projectPath)) {
            externalError = qsTr("The Python file was added, but its listing reference could not be inserted.")
            releaseExternalRequest()
            return
        }
        returnToEditor()
    }

    Component.onCompleted: {
        if (!document || document.extension !== "py" || typeof document.text !== "string")
            externalError = qsTr("Could not read the selected .py file.")
        else if (!editorAvailable)
            externalError = qsTr("Open a TeX document in the current project before importing this Python file.")
    }
    Component.onDestruction: releaseExternalRequest()

    SilicaFlickable {
        id: externalScroll
        objectName: "externalPythonScroll"
        anchors.fill: parent
        contentHeight: content.height
        VerticalScrollDecorator {}

        Column {
            id: content
            objectName: "externalPythonContent"
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            spacing: Theme.paddingMedium

            PageHeader { title: qsTr("Import Python file") }

            Label {
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("Choose how to add this Python file to the currently open TeX project.")
            }

            Label {
                objectName: "externalPythonNoEditor"
                width: parent.width
                wrapMode: Text.Wrap
                visible: !page.editorAvailable
                text: qsTr("Open a TeX document in a project first. No new project will be created.")
            }

            Label {
                width: parent.width
                wrapMode: Text.Wrap
                color: Theme.errorColor
                visible: page.externalError.length > 0
                text: page.externalError
            }

            Button {
                id: insertBlockButton
                objectName: "externalPythonInsertBlock"
                width: parent.width
                enabled: page.editorAvailable && !page.externalError.length
                text: qsTr("Insert Python block at cursor")
                onClicked: page.insertBlock()
            }

            Button {
                id: addFileButton
                objectName: "externalPythonAddFile"
                width: parent.width
                enabled: page.editorAvailable && !!page.document && !!page.document.url
                text: qsTr("Add .py file and insert a listing reference here")
                onClicked: page.addPythonFile()
            }
        }
    }
}
