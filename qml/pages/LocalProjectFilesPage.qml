import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.Pickers 1.0
import Aurora.Controls 1.0

Page {
    id: page
    PageOnboarding {
        hostPage: page; pageKey: "local-project-files"
        targets: ({
            create: { item: createFile, flickable: appBarScroll },
            upload: { item: importFiles, flickable: appBarScroll },
            list: { item: list.currentItem, flickable: list }
        })
    }
    objectName: "localProjectFilesPage"
    allowedOrientations: Orientation.All
    property string projectId
    property string projectName
    property var editorPage
    property string directory: ""
    property var initialImport: null
    property var initialImportPage: null
    property bool initialImportPending: false
    property string externalError: ""
    property var files: []
    property var importQueue: []
    property var importCurrent: null
    backNavigation: !importCurrent

    function finishInitialImport(success, error) {
        if (!initialImportPending)
            return
        initialImportPending = false
        if (initialImportPage && typeof initialImportPage.localProjectFileImportFinished === "function")
            initialImportPage.localProjectFileImportFinished(success, error || "")
    }

    function joinPath(dir, name) {
        return dir.length ? dir + "/" + name : name
    }

    function reloadFiles() {
        files = localProjects.localFileEntries(projectId, directory)
    }

    function createEntity(name, type) {
        externalError = ""
        var path = joinPath(directory, name)
        if (!canChange(path, type, path, false))
            return
        if (!localProjects.createLocalEntity(projectId, directory, name, type)) {
            externalError = localProjects.error
            return
        }
        reloadFiles()
    }

    function affectsFile(path, type, file) {
        return file.length > 0 && (file === path || (type === "folder" && file.indexOf(path + "/") === 0))
    }

    function canChange(path, type, newPath, allowCurrent) {
        editorPage.saveDraft()
        if (editorPage.dirty) {
            externalError = qsTr("Save the current draft before changing project files.")
            return false
        }

        var files = localProjects.localFiles(projectId)
        if (localProjects.error.length) {
            externalError = localProjects.error
            return false
        }
        var paths = []
        for (var i = 0; i < files.length; ++i) {
            var filePath = files[i].path
            if (!/\.(tex|typ|py|bib)$/i.test(filePath))
                continue
            if ((type === "doc" && filePath === path)
                    || (type === "folder" && filePath.indexOf(path + "/") === 0))
                paths.push(filePath)
        }
        if (newPath && type === "doc")
            paths.push(newPath)
        if (newPath && type === "folder") {
            var count = paths.length
            for (var j = 0; j < count; ++j)
                paths.push(newPath + paths[j].substring(path.length))
        }
        for (var k = 0; k < paths.length; ++k) {
            if (editorPage.currentFile === paths[k]) {
                if (allowCurrent && affectsFile(path, type, paths[k]))
                    continue
                externalError = qsTr("A local draft exists for this document. It was kept; this operation is blocked.")
                return false
            }
            if (!localDraftStore.loadFile("abedul-local", editorPage.draftProjectId, paths[k])) {
                externalError = localDraftStore.error
                return false
            }
            if (localDraftStore.exists
                    && (!localDraftStore.baseKnown || localDraftStore.text !== localDraftStore.baseText)) {
                externalError = qsTr("A local draft exists for this document. It was kept; this operation is blocked.")
                return false
            }
        }
        return true
    }

    function prepareMutation(path, type, newPath, allowCurrent) {
        externalError = ""
        if (!canChange(path, type, newPath, allowCurrent))
            return false
        if (affectsFile(path, type, editorPage.currentFile)) {
            if (!editorPage.saveBeforeFileOperation() || editorPage.dirty
                    || localProjectClient.sourceError.length) {
                externalError = localProjectClient.sourceError.length
                        ? localProjectClient.sourceError
                        : localDraftStore.error.length ? localDraftStore.error
                        : qsTr("Could not save the open document before changing it.")
                return false
            }
        }
        return true
    }

    function openFile(item) {
        externalError = ""
        if (item.type === "folder") {
            pageStack.push(Qt.resolvedUrl("LocalProjectFilesPage.qml"), {
                "projectId": projectId,
                "projectName": projectName,
                "editorPage": editorPage,
                "directory": item.path
            })
        } else if (item.type === "doc") {
            if (editorPage.openProjectFile(item.path))
                pageStack.pop(editorPage)
        } else {
            var url = localProjects.localFileUrl(projectId, item.path)
            if (!url.length) {
                externalError = localProjects.error
                return
            }
            URIOpener.openUri(url, function() {}, function(error) {
                page.externalError = qsTr("Could not open the file: %1").arg(error)
            })
        }
    }

    function renameItem(item, name) {
        var newPath = joinPath(directory, name)
        if (!prepareMutation(item.path, item.type, newPath, true))
            return
        if (!localProjects.renameLocalEntity(projectId, item.path, name)) {
            externalError = localProjects.error
            return
        }
        editorPage.fileOperationFinished("rename", item.path, item.type, newPath)
        reloadFiles()
    }

    function deleteItem(item) {
        if (!prepareMutation(item.path, item.type, "", true))
            return
        if (!localProjects.deleteLocalEntity(projectId, item.path)) {
            externalError = localProjects.error
            return
        }
        editorPage.fileOperationFinished("delete", item.path, item.type, "")
        reloadFiles()
    }

    function findFile(name) {
        for (var i = 0; i < files.length; ++i) {
            if (files[i].name === name)
                return files[i]
        }
        return null
    }

    function importSelected(selected) {
        if (!selected.length)
            return
        importQueue = selected.slice(0)
        nextImport()
    }

    function nextImport() {
        if (importCurrent || !importQueue.length)
            return
        var queue = importQueue.slice(0)
        importCurrent = queue.shift()
        importQueue = queue
        if (!importCurrent.url || !importCurrent.name) {
            externalError = qsTr("Could not read the selected local file.")
            importCurrent = null
            importQueue = []
            finishInitialImport(false, externalError)
            return
        }
        var existing = findFile(importCurrent.name)
        if (existing) {
            if (existing.type === "folder") {
                externalError = qsTr("A folder with this name already exists.")
                importCurrent = null
                importQueue = []
                finishInitialImport(false, externalError)
                return
            }
            pageStack.push(replaceDialog, { "path": existing.path })
            return
        }
        performImport(false)
    }

    function performImport(overwrite) {
        if (!importCurrent)
            return
        var path = joinPath(directory, importCurrent.name)
        var allowCurrent = affectsFile(path, "doc", editorPage.currentFile)
        if (!prepareMutation(path, "doc", path, allowCurrent)) {
            importQueue = []
            importCurrent = null
            finishInitialImport(false, externalError)
            return
        }
        if (!localProjects.importLocalFile(projectId, directory, importCurrent.url,
                                           importCurrent.name, overwrite)) {
            externalError = localProjects.error
            importQueue = []
            importCurrent = null
            finishInitialImport(false, externalError)
            return
        }
        if (allowCurrent && !editorPage.openProjectFile(path)) {
            externalError = qsTr("The file was imported, but the open document could not be refreshed.")
            importQueue = []
            importCurrent = null
            reloadFiles()
            finishInitialImport(false, externalError)
            return
        }
        externalError = ""
        reloadFiles()
        importCurrent = null
        finishInitialImport(true, "")
        importTimer.restart()
    }

    Component.onCompleted: {
        reloadFiles()
        if (initialImport) {
            initialImportPending = true
            initialImportTimer.start()
        }
    }
    Component.onDestruction: finishInitialImport(false, qsTr("The file import was cancelled."))

    Timer {
        id: initialImportTimer
        interval: 100
        onTriggered: {
            if (pageStack.busy || page.status !== PageStatus.Active) {
                restart()
                return
            }
            page.importSelected([page.initialImport])
        }
    }

    Timer {
        id: importTimer
        interval: 0
        onTriggered: page.nextImport()
    }

    Component {
        id: picker
        MultiContentPickerDialog {
            title: qsTr("Select files to import")
            onAccepted: {
                var selected = []
                for (var i = 0; i < selectedContent.count; ++i) {
                    var item = selectedContent.get(i)
                    if (!item.url || !item.fileName) {
                        page.externalError = qsTr("Could not read the selected local file.")
                        return
                    }
                    selected.push({ name: item.fileName, url: item.url })
                }
                page.importSelected(selected)
            }
            onRejected: {
                page.importQueue = []
                page.importCurrent = null
            }
        }
    }

    Component {
        id: replaceDialog
        Dialog {
            property string path
            Column {
                width: parent.width
                DialogHeader { title: qsTr("Replace file") }
                Label {
                    x: Theme.horizontalPageMargin
                    width: parent.width - 2 * x
                    wrapMode: Text.Wrap
                    text: qsTr("Replace the existing file %1?").arg(path)
                }
            }
            onAccepted: page.performImport(true)
            onRejected: {
                page.importCurrent = null
                page.finishInitialImport(false, qsTr("The file import was cancelled."))
                importTimer.restart()
            }
        }
    }

    Component {
        id: renameDialog
        Dialog {
            id: renamePage
            property var item
            canAccept: nameField.text.length > 0
            SilicaFlickable {
                anchors.fill: parent
                contentHeight: renameContents.height
                Column {
                    id: renameContents
                    width: parent.width
                    DialogHeader { title: qsTr("Rename") }
                    TextField {
                        id: nameField
                        width: parent.width
                        label: qsTr("Name")
                        text: renamePage.item.name
                    }
                }
                VerticalScrollDecorator {}
            }
            onAccepted: page.renameItem(item, nameField.text)
        }
    }

    Component {
        id: deleteDialog
        Dialog {
            property var item
            SilicaFlickable {
                anchors.fill: parent
                contentHeight: deleteContents.height
                Column {
                    id: deleteContents
                    width: parent.width
                    DialogHeader { title: qsTr("Delete") }
                    Label {
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: qsTr("Delete %1 from the project? Folders and their contents will be deleted.")
                              .arg(item.name)
                    }
                }
                VerticalScrollDecorator {}
            }
            onAccepted: page.deleteItem(item)
        }
    }

    Component {
        id: createDialog
        ProjectEntityDialog {
            onAccepted: page.createEntity(entityName, kind)
        }
    }

    Flickable {
        id: appBarScroll
        objectName: "filesAppBarScroll"
        z: Theme.ZOrderHeader
        width: parent.width
        height: appBar.height
        contentWidth: Math.max(width, createFile.implicitWidth + createFolder.implicitWidth
                               + importFiles.implicitWidth + 2 * Theme.horizontalPageMargin)
        contentHeight: height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        HorizontalScrollDecorator {}
        Rectangle {
            objectName: "filesAppBarBackground"
            parent: createFile.parent ? createFile.parent.parent : null
            anchors.fill: parent
            z: -1
            color: Theme.colorScheme === Theme.LightOnDark ? "black" : "white"
        }
    }

    AppBar {
        id: appBar
        objectName: "localFilesAppBar"
        parent: appBarScroll.contentItem
        width: appBarScroll.contentWidth
        background: true
        monochrome: true
        headerText: page.projectName
        AppBarButton {
            id: createFile
            objectName: "createProjectFile"
            text: localProjects.typstInstalled === true ? qsTr("Create file") : qsTr("Create file .tex")
            context: text
            icon.source: "image://theme/icon-m-add"
            enabled: !page.importCurrent
            onClicked: {
                if (localProjects.typstInstalled === true)
                    fileTypeMenu.open()
                else
                    pageStack.push(createDialog, { "kind": "doc", "extension": ".tex" })
            }
            PopupMenu {
                id: fileTypeMenu
                objectName: "projectFileTypeMenu"
                PopupMenuItem {
                    objectName: "createTeXFile"
                    text: ".tex"
                    onClicked: pageStack.push(createDialog, { "kind": "doc", "extension": ".tex" })
                }
                PopupMenuItem {
                    objectName: "createTypstFile"
                    text: "Typst (.typ)"
                    onClicked: pageStack.push(createDialog, { "kind": "doc", "extension": ".typ" })
                }
            }
        }
        AppBarButton {
            id: createFolder
            objectName: "createProjectFolder"
            text: qsTr("Create folder")
            context: text
            icon.source: "image://theme/icon-m-folder"
            enabled: !page.importCurrent
            onClicked: pageStack.push(createDialog, { "kind": "folder" })
        }
        AppBarButton {
            id: importFiles
            objectName: "localFilesImport"
            context: qsTr("Import files")
            icon.source: "image://theme/icon-m-upload"
            layoutDirection: Qt.LeftToRight
            enabled: !page.importCurrent
            onClicked: pageStack.push(picker)
        }
    }

    SilicaListView {
        id: list
        objectName: "localFilesList"
        clip: true
        anchors.top: appBarScroll.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        model: page.files
        header: Column {
            width: list.width
            PageHeader {
                title: page.directory.length
                       ? page.directory.substring(page.directory.lastIndexOf("/") + 1)
                       : qsTr("Project files")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.errorColor
                text: page.externalError.length ? page.externalError : localProjects.error
                visible: text.length > 0
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: localProjectClient.sourceError.length > 0
                wrapMode: Text.Wrap
                color: Theme.errorColor
                text: localProjectClient.sourceError
            }
        }
        delegate: ListItem {
            width: ListView.view.width
            contentHeight: Theme.itemSizeMedium
            enabled: !page.importCurrent
            onClicked: page.openFile(modelData)
            menu: ContextMenu {
                MenuItem {
                    text: qsTr("Rename")
                    onClicked: pageStack.push(renameDialog, { "item": modelData })
                }
                MenuItem {
                    text: qsTr("Delete")
                    onClicked: pageStack.push(deleteDialog, { "item": modelData })
                }
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                anchors.verticalCenter: parent.verticalCenter
                truncationMode: TruncationMode.Fade
                text: (modelData.type === "folder" ? "📁 " : "") + modelData.name
            }
        }
        ViewPlaceholder {
            enabled: list.count === 0 && !localProjects.error.length && !page.externalError.length
            text: qsTr("No project files")
        }
        VerticalScrollDecorator {}
        WheelScroll {
            parent: list
            flickable: list
        }
    }
}
