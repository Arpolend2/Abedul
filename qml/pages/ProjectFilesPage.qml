import QtQuick 2.0
import Sailfish.Silica 1.0
import Sailfish.Pickers 1.0
import Aurora.Controls 1.0

Page {
    id: page
    PageOnboarding {
        hostPage: page; pageKey: "project-files"
        targets: ({
            create: { item: createFile, flickable: appBarScroll },
            upload: { item: uploadFiles, flickable: appBarScroll },
            list: { item: fileList.currentItem, flickable: fileList }
        })
    }
    allowedOrientations: Orientation.All
    property string projectId
    property string projectName
    property var editorPage
    property string externalError: ""
    property string directory: "/"
    property bool ownsFiles: true
    property var selectedItem
    property bool treeLoaded: false
    property var pendingFileOperation: null
    property var uploadQueue: []
    property var uploadCurrent: null
    property string refreshUploadedFile: ""
    property bool pullRefreshPending: false
    property var initialImport: null
    property var initialImportPage: null
    property bool initialImportPending: initialImport !== null
    property bool initialImportActive: false
    property bool initialImportUploaded: false
    backNavigation: !overleafClient.sourceBusy && !pendingFileOperation && !uploadCurrent

    function refreshFromPull() {
        if (pullRefreshPending || overleafClient.offline === true || overleafClient.filesBusy
                || overleafClient.sourceBusy || uploadCurrent) {
            fileList.PullToRefresh.refreshCompleted(false)
            return
        }
        treeLoaded = false
        overleafClient.loadProjectFiles(projectId)
        pullRefreshPending = true
        refreshStartTimer.restart()
    }

    function finishInitialImport(success, message, importedPath) {
        if (!initialImportPending && !initialImportActive)
            return
        initialImportPending = false
        initialImportActive = false
        var target = initialImportPage
        initialImportPage = null
        if (target && typeof target.cloudProjectFileImportFinished === "function")
            target.cloudProjectFileImportFinished(success, message, importedPath || "")
    }

    function uniqueInitialImportName(name) {
        var existing = overleafClient.projectFiles || []
        var dot = name.lastIndexOf(".")
        var base = dot > 0 ? name.substring(0, dot) : name
        var extension = dot > 0 ? name.substring(dot) : ""
        for (var suffix = 1; suffix <= 10000; ++suffix) {
            var candidate = suffix === 1 ? name : base + " (" + suffix + ")" + extension
            var wanted = joinPath(directory, candidate)
            var found = false
            for (var i = 0; i < existing.length; ++i) {
                var existingPath = existing[i].path || ""
                if (!existingPath.length)
                    continue
                var path = existingPath.charAt(0) === "/" ? existingPath : "/" + existingPath
                if (path === wanted) {
                    found = true
                    break
                }
            }
            if (!found)
                return candidate
        }
        return ""
    }

    function startInitialImport() {
        if (!initialImportPending || overleafClient.filesBusy || overleafClient.sourceBusy)
            return
        if (overleafClient.filesError.length) {
            finishInitialImport(false, overleafClient.filesError)
            return
        }
        if (initialImport.noOverwrite) {
            var availableName = uniqueInitialImportName(initialImport.name)
            if (!availableName.length) {
                finishInitialImport(false, qsTr("Could not find an available Python file name."))
                return
            }
            initialImport = { "name": availableName, "url": initialImport.url, "noOverwrite": true }
        }
        initialImportPending = false
        initialImportActive = true
        initialImportUploaded = false
        uploadSelected([initialImport])
        if (!uploadCurrent && !uploadQueue.length)
            finishInitialImport(false, externalError.length
                                ? externalError : qsTr("Could not start the TeX file import."))
    }

    function finishPullRefresh() {
        if (pullRefreshPending && !overleafClient.filesBusy) {
            pullRefreshPending = false
            fileList.PullToRefresh.refreshCompleted(overleafClient.filesError.length === 0)
        }
    }
    Timer {
        id: refreshStartTimer
        interval: 0
        onTriggered: page.finishPullRefresh()
    }

    function joinPath(dir, name) {
        return (dir === "/" ? "/" : dir + "/") + name
    }

    function createEntity(name, type) {
        externalError = ""
        var path = joinPath(directory, name)
        if (!canChange(path, type, path, false))
            return
        overleafClient.createProjectEntity(projectId, directory, type, name)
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
        var files = overleafClient.projectFiles
        var paths = []
        if (type === "doc" || (type === "file" && /\.(py|bib)$/i.test(path)))
            paths.push(path)
        if (type === "folder") {
            for (var i = 0; i < files.length; ++i) {
                var filePath = files[i].path.charAt(0) === "/" ? files[i].path : "/" + files[i].path
                if ((files[i].type === "doc" || /\.(py|bib)$/i.test(filePath))
                        && filePath.indexOf(path + "/") === 0)
                    paths.push(filePath)
            }
        }
        if (newPath && (type === "doc" || (type === "file" && /\.(py|bib)$/i.test(newPath))))
            paths.push(newPath)
        if (newPath && type === "folder") {
            var n = paths.length
            for (var j = 0; j < n; ++j)
                paths.push(newPath + paths[j].substring(path.length))
        }
        for (var k = 0; k < paths.length; ++k) {
            if (editorPage.currentFile === paths[k]) {
                if (allowCurrent && affectsFile(path, type, paths[k]))
                    continue
                externalError = qsTr("A local draft exists for this document. It was kept; this operation is blocked.")
                return false
            }
            if (!draftStore.loadFile(overleafClient.server, projectId, paths[k])) {
                externalError = draftStore.error
                return false
            }
            if (draftStore.exists && (!draftStore.baseKnown || draftStore.text !== draftStore.baseText)) {
                externalError = qsTr("A local draft exists for this document. It was kept; this operation is blocked.")
                return false
            }
        }
        return true
    }

    function startFileOperation(action, path, type, newPath, name, url) {
        if (pendingFileOperation || overleafClient.sourceBusy || overleafClient.filesBusy)
            return
        externalError = ""
        var affectsCurrent = affectsFile(path, type, editorPage.currentFile)
        if (!canChange(path, type, newPath, affectsCurrent))
            return
        pendingFileOperation = { action: action, path: path, type: type, newPath: newPath,
                                 name: name, url: url, currentFile: editorPage.currentFile }
        if (affectsCurrent) {
            if (!editorPage.saveBeforeFileOperation()) {
                pendingFileOperation = null
                externalError = draftStore.error.length ? draftStore.error
                                : qsTr("Could not save the open document before changing it.")
            }
        } else {
            runPendingFileOperation()
        }
    }

    function runPendingFileOperation() {
        var operation = pendingFileOperation
        if (!operation)
            return
        pendingFileOperation = null
        if (operation.action === "rename")
            overleafClient.renameProjectEntity(projectId, operation.path, operation.type, operation.name)
        else if (operation.action === "delete")
            overleafClient.deleteProjectEntity(projectId, operation.path, operation.type)
        else if (operation.action === "upload" || operation.action === "uploadReplace") {
            var parent = operation.path.substring(0, operation.path.lastIndexOf("/"))
            if (operation.action === "uploadReplace")
                overleafClient.overwriteProjectFile(projectId, parent.length ? parent : "/",
                                                    operation.url, operation.name, operation.type)
            else if (initialImportActive && initialImport && initialImport.noOverwrite)
                overleafClient.uploadProjectFileAs(projectId, parent.length ? parent : "/",
                                                   operation.url, uploadCurrent.name)
            else
                overleafClient.uploadProjectFile(projectId, parent.length ? parent : "/", operation.url)
        }
    }

    function uploadSelected(files) {
        if (!files.length || uploadCurrent || overleafClient.sourceBusy || overleafClient.filesBusy)
            return
        uploadQueue = files.slice(0)
        nextUpload()
    }

    function nextUpload() {
        if (overleafClient.sourceBusy || overleafClient.filesBusy) {
            uploadTimer.restart()
            return
        }
        if (externalError.length) {
            uploadCurrent = null
            uploadQueue = []
            if (initialImportActive)
                finishInitialImport(false, externalError)
            return
        }
        if (refreshUploadedFile.length) {
            var path = refreshUploadedFile
            refreshUploadedFile = ""
            if (!editorPage.openProjectFile(path)) {
                uploadCurrent = null
                uploadQueue = []
                externalError = qsTr("Could not reopen the replaced document.")
                if (initialImportActive)
                    finishInitialImport(false, qsTr("The TeX file was uploaded, but the open document could not be refreshed."))
                return
            }
            uploadTimer.restart()
            return
        }
        if (!uploadQueue.length) {
            uploadCurrent = null
            if (initialImportActive)
                finishInitialImport(true, "")
            return
        }
        var files = uploadQueue.slice(0)
        uploadCurrent = files.shift()
        uploadQueue = files
        startFileOperation("upload", joinPath(directory, uploadCurrent.name), "doc", "", "", uploadCurrent.url)
        if (externalError.length) {
            uploadCurrent = null
            uploadQueue = []
            if (initialImportActive)
                finishInitialImport(false, externalError)
        }
    }

    function openFile(item) {
        if (overleafClient.sourceBusy)
            return
        externalError = ""
        if (item.type === "folder")
            pageStack.push(Qt.resolvedUrl("ProjectFilesPage.qml"), {
                "projectId": projectId, "projectName": projectName,
                "editorPage": editorPage, "directory": item.path, "ownsFiles": false
            })
        else if (item.type === "file") {
            if (/\.(py|bib)$/i.test(item.path)) {
                if (editorPage.openProjectFile(item.path))
                    pageStack.pop(editorPage)
            } else {
                overleafClient.openProjectFileExternally(projectId, item.path)
            }
        } else if (item.type === "doc" && editorPage.openProjectFile(item.path)) {
            pageStack.pop(editorPage)
        }
    }

    Component.onCompleted: if (ownsFiles) overleafClient.loadProjectFiles(projectId)
    Component.onDestruction: {
        if (initialImportPending || initialImportActive)
            finishInitialImport(false, qsTr("TeX file import was cancelled."))
        if (ownsFiles)
            overleafClient.closeProjectFiles()
    }

    Connections {
        target: overleafClient
        ignoreUnknownSignals: true
        onReconnected: {
            if (page.ownsFiles)
                overleafClient.loadProjectFiles(page.projectId)
        }
        onFilesBusyChanged: {
            page.finishPullRefresh()
            if (!page.ownsFiles)
                return
            if (overleafClient.filesBusy)
                page.treeLoaded = false
            else if (!page.treeLoaded)
                treeTimer.restart()
        }
        onProjectFilesChanged: if (page.initialImportPending && !overleafClient.filesBusy)
                                   initialImportTimer.restart()
        onExternalFileReady: {
            if (page.status !== PageStatus.Active)
                return
            URIOpener.openUri(url, function() {}, function(error) {
                page.externalError = qsTr("Could not open the file: %1").arg(error)
            })
        }
        onSourceSaved: {
            var operation = page.pendingFileOperation
            if (!operation)
                return
            if (path !== operation.currentFile || !editorPage.finishFileOperationSave(path, text)) {
                page.pendingFileOperation = null
                page.uploadQueue = []
                page.uploadCurrent = null
                page.externalError = draftStore.error.length ? draftStore.error
                                     : qsTr("The open document changed while saving. Try again.")
                if (page.initialImportActive)
                    page.finishInitialImport(false, page.externalError)
                return
            }
            if (!page.canChange(operation.path, operation.type, operation.newPath, true)) {
                page.pendingFileOperation = null
                page.uploadQueue = []
                page.uploadCurrent = null
                if (page.initialImportActive)
                    page.finishInitialImport(false, page.externalError)
                return
            }
            page.runPendingFileOperation()
        }
        onSourceErrorChanged: {
            if (page.pendingFileOperation && !overleafClient.sourceBusy && overleafClient.sourceError.length) {
                page.pendingFileOperation = null
                page.externalError = overleafClient.sourceError
                page.uploadQueue = []
                page.uploadCurrent = null
                if (page.initialImportActive)
                    page.finishInitialImport(false, page.externalError)
            } else if (page.uploadCurrent && !overleafClient.sourceBusy && overleafClient.sourceError.length) {
                page.uploadQueue = []
                page.uploadCurrent = null
                page.externalError = page.initialImportUploaded
                        ? qsTr("The TeX file was uploaded, but the open document could not be refreshed: %1")
                          .arg(overleafClient.sourceError)
                        : overleafClient.sourceError
                if (page.initialImportActive)
                    page.finishInitialImport(false, page.externalError)
            }
        }
        onFilesErrorChanged: {
            if (page.initialImportPending && overleafClient.filesError.length) {
                page.finishInitialImport(false, overleafClient.filesError)
                return
            }
            if (page.uploadCurrent && overleafClient.filesError.length) {
                page.uploadQueue = []
                page.uploadCurrent = null
                if (page.initialImportActive)
                    page.finishInitialImport(false, page.initialImportUploaded
                        ? qsTr("The TeX file was uploaded, but the project file list could not be refreshed: %1")
                          .arg(overleafClient.filesError)
                        : overleafClient.filesError)
            }
        }
        onProjectFileOverwriteRequested: {
            if (!page.uploadCurrent)
                return
            if (page.initialImportActive && page.initialImport && page.initialImport.noOverwrite) {
                page.uploadQueue = []
                page.uploadCurrent = null
                page.finishInitialImport(false, qsTr("An item with this name already exists."))
                return
            }
            pageStack.push(overwriteDialog, { "path": path, "type": type, "entityId": entityId })
        }
        onProjectFileOperationFinished: {
            if (page.ownsFiles)
                editorPage.fileOperationFinished(action, path, type, newPath)
            if (page.uploadCurrent && action === "upload") {
                if (page.initialImportActive)
                    page.initialImportUploaded = true
                var target = page.joinPath(page.directory, page.uploadCurrent.name)
                if (target === editorPage.currentFile)
                    page.refreshUploadedFile = target
                else if (page.initialImportActive) {
                    page.uploadQueue = []
                    page.uploadCurrent = null
                    page.finishInitialImport(true, "", target)
                    return
                }
                uploadTimer.restart()
            }
        }
    }

    Timer {
        id: uploadTimer
        interval: 100
        onTriggered: page.nextUpload()
    }

    Timer {
        id: initialImportTimer
        interval: 0
        onTriggered: page.startInitialImport()
    }

    Timer {
        id: treeTimer
        interval: 100
        onTriggered: {
            if (!overleafClient.filesBusy && !overleafClient.sourceBusy) {
                page.treeLoaded = true
                overleafClient.loadProjectFileTree(page.projectId)
            }
        }
    }

    Component {
        id: picker
        MultiContentPickerDialog {
            title: qsTr("Select files to upload")
            onAccepted: {
                var files = []
                for (var i = 0; i < selectedContent.count; ++i) {
                    var item = selectedContent.get(i)
                    if (!item.url || !item.fileName) {
                        page.externalError = qsTr("Could not read the selected local file.")
                        return
                    }
                    files.push({ name: item.fileName, url: item.url })
                }
                page.externalError = ""
                page.uploadSelected(files)
            }
            onRejected: page.uploadQueue = []
        }
    }

    Component {
        id: overwriteDialog
        Dialog {
            property string path
            property string type
            property string entityId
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
            onAccepted: {
                page.startFileOperation("uploadReplace", path, type, "", entityId, page.uploadCurrent.url)
                if (page.externalError.length) {
                    page.uploadQueue = []
                    page.uploadCurrent = null
                    if (page.initialImportActive)
                        page.finishInitialImport(false, page.externalError)
                }
            }
            onRejected: {
                if (page.initialImportActive) {
                    page.uploadQueue = []
                    page.uploadCurrent = null
                    page.finishInitialImport(false, qsTr("TeX file import was cancelled."))
                } else {
                    uploadTimer.restart()
                }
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
            onAccepted: {
                var target = page.joinPath(page.directory, nameField.text)
                page.startFileOperation("rename", item.path, item.type, target, nameField.text, "")
            }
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
                        text: qsTr("Delete %1 from the project? Folders and their contents will be deleted.").arg(item.name)
                    }
                }
                VerticalScrollDecorator {}
            }
            onAccepted: {
                page.startFileOperation("delete", item.path, item.type, "", "", "")
            }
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
        height: filesAppBar.height
        visible: overleafClient.offline !== true
        contentWidth: Math.max(width, createFile.implicitWidth + createFolder.implicitWidth
                               + uploadFiles.implicitWidth + 2 * Theme.horizontalPageMargin)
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
        id: filesAppBar
        objectName: "projectFilesAppBar"
        parent: appBarScroll.contentItem
        width: appBarScroll.contentWidth
        background: true
        monochrome: true
        visible: overleafClient.offline !== true
        headerText: page.projectName
        AppBarButton {
            id: createFile
            objectName: "createProjectFile"
            text: qsTr("Create file .tex")
            context: text
            icon.source: "image://theme/icon-m-add"
            enabled: !overleafClient.filesBusy && !overleafClient.sourceBusy && !page.uploadCurrent
            onClicked: pageStack.push(createDialog, { "kind": "doc", "extension": ".tex" })
        }
        AppBarButton {
            id: createFolder
            objectName: "createProjectFolder"
            text: qsTr("Create folder")
            context: text
            icon.source: "image://theme/icon-m-folder"
            enabled: !overleafClient.filesBusy && !overleafClient.sourceBusy && !page.uploadCurrent
            onClicked: pageStack.push(createDialog, { "kind": "folder" })
        }
        AppBarButton {
            id: uploadFiles
            objectName: "projectFilesUpload"
            context: qsTr("Upload files")
            icon.source: "image://theme/icon-m-upload"
            visible: overleafClient.offline !== true
            enabled: !overleafClient.filesBusy && !overleafClient.sourceBusy && !page.uploadCurrent
            onClicked: pageStack.push(picker)
        }
    }

    SilicaListView {
        id: fileList
        objectName: "projectFileList"
        clip: true
        anchors.top: appBarScroll.visible ? appBarScroll.bottom : parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        PullToRefresh.enabled: overleafClient.offline !== true && !overleafClient.filesBusy
                               && !overleafClient.sourceBusy && !page.uploadCurrent
        PullToRefresh.description: qsTr("Pull down to refresh")
        PullToRefresh.refreshHandler: function() { page.refreshFromPull() }
        model: {
            var result = []
            var seen = {}
            var files = overleafClient.projectFiles
            var prefix = page.directory === "/" ? "/" : page.directory + "/"
            for (var i = 0; i < files.length; ++i) {
                var path = files[i].path
                if (path.charAt(0) !== "/")
                    path = "/" + path
                if (path.indexOf(prefix) !== 0)
                    continue
                var rest = path.substring(prefix.length)
                var slash = rest.indexOf("/")
                var name = slash < 0 ? rest : rest.substring(0, slash)
                if (!name.length || seen["item:" + name])
                    continue
                seen["item:" + name] = true
                result.push({name: name, path: page.joinPath(page.directory, name),
                             type: slash < 0 ? files[i].type : "folder"})
            }
            result.sort(function(a, b) {
                if (a.type === "folder" && b.type !== "folder") return -1
                if (b.type === "folder" && a.type !== "folder") return 1
                return a.name.localeCompare(b.name)
            })
            return result
        }
        header: Column {
            width: parent.width
            PageHeader {
                title: page.directory === "/" ? qsTr("Project files")
                       : page.directory.substring(page.directory.lastIndexOf("/") + 1)
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.errorColor
                visible: overleafClient.filesError.length > 0 || page.externalError.length > 0
                         || (overleafClient.offline === true && overleafClient.error && overleafClient.error.length > 0)
                text: page.externalError.length ? page.externalError
                      : overleafClient.filesError.length ? overleafClient.filesError
                      : overleafClient.error || ""
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: overleafClient.sourceBusy
                text: qsTr("Working…")
            }
        }
        delegate: ListItem {
            width: ListView.view.width
            contentHeight: Theme.itemSizeMedium
            enabled: !overleafClient.sourceBusy && !overleafClient.filesBusy && !page.uploadCurrent
            onClicked: page.openFile(modelData)
            menu: ContextMenu {
                MenuItem {
                    text: qsTr("Rename")
                    visible: overleafClient.offline !== true
                    onClicked: pageStack.push(renameDialog, { item: modelData })
                }
                MenuItem {
                    text: qsTr("Delete")
                    visible: overleafClient.offline !== true
                    onClicked: pageStack.push(deleteDialog, { item: modelData })
                }
            }
            Label {
                x: Theme.horizontalPageMargin
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 2 * x
                truncationMode: TruncationMode.Fade
                text: (modelData.type === "folder" ? "📁 " : "") + modelData.name
            }
        }
        ViewPlaceholder {
            enabled: overleafClient.filesBusy
            text: qsTr("Loading project files…")
        }
        ViewPlaceholder {
            enabled: !overleafClient.filesBusy && fileList.count === 0
                     && overleafClient.filesError.length === 0
            text: qsTr("No project files")
        }
        VerticalScrollDecorator {}
        WheelScroll { parent: fileList; flickable: fileList }
    }
}
