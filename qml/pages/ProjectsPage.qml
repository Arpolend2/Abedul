import QtQuick 2.0
import Sailfish.Silica 1.0
import Aurora.Controls 1.0

Page {
    id: page
    PageOnboarding {
        hostPage: page; pageKey: "projects"
        targets: ({
            create: { item: createProjectButton },
            archive: { item: archiveButton },
            trash: { item: trashButton },
            settings: { item: settingsButton },
            list: { item: projectList.currentItem, flickable: projectList }
        })
    }
    objectName: "projectsPage"
    allowedOrientations: Orientation.All
    canNavigateForward: (!overleafClient.busy || overleafClient.projectsCached) && !pendingDetachedProject.length
    property bool showArchived: false
    property bool showTrash: false
    property string lastProjectId: ""
    property string navigationError: ""
    property string pendingDetachedProject: ""
    property bool pullRefreshPending: false
    property bool savingLocal: false
    property bool uploadingLocal: false
    property string localMessage: ""

    LocalUpload {
        id: localUpload
        owner: page
    }

    function saveOnDevice(project) {
        navigationError = ""
        localMessage = ""
        var exists = localProjects.hasServerCopy(overleafClient.server, overleafClient.userId, project.id)
        if (localProjects.error.length) {
            navigationError = localProjects.error
            return
        }
        pageStack.push(saveLocalDialog, { "project": project, "overwrite": exists })
    }

    function uploadLocalCopy(project) {
        localUpload.start(project)
    }

    function rememberProject(project) {
        lastProjectId = project.id
        if (!draftStore.saveLastProject(overleafClient.server, project.id))
            navigationError = draftStore.error
        else
            navigationError = ""
    }

    function attachLastProject() {
        var attached = pageStack.nextPage(page)
        if (attached && attached.projectId === lastProjectId)
            return
        for (var i = 0; i < overleafClient.projects.length; ++i) {
            var project = overleafClient.projects[i]
            if (project.id === lastProjectId && !project.trashed) {
                pageStack.pushAttached(Qt.resolvedUrl("EditorPage.qml"), {
                    "projectId": project.id,
                    "projectName": project.name,
                    "deferOpen": true
                })
                return
            }
        }
    }

    function refreshProjectsFromPull() {
        if (pullRefreshPending || overleafClient.busy || overleafClient.backgroundCookiePending)
            return
        pullRefreshPending = true
        overleafClient.refreshProjects()
        pullRefreshStartTimer.restart()
    }

    function finishPullRefreshIfIdle() {
        if (!pullRefreshPending || overleafClient.busy || overleafClient.backgroundCookiePending)
            return
        pullRefreshPending = false
        if (overleafClient.error.length)
            projectList.PullToRefresh.refreshCompletedCustom("", "")
        else
            projectList.PullToRefresh.refreshCompleted(true)
    }

    function openCreateProjectDialog() {
        pageStack.push(createProjectDialog)
    }

    function openProjectActionDialog(project, action) {
        var editor = overleafClient.coverEditor
        if (action === "trash" && editor && editor.projectId === project.id && editor.dirty) {
            editor.saveDraft()
            if (editor.dirty) {
                navigationError = draftStore.error
                return
            }
        }
        pageStack.push(projectActionDialog, { "project": project, "action": action })
    }

    Connections {
        target: overleafClient
        ignoreUnknownSignals: true
        onProjectsChanged: if (page.status === PageStatus.Active) attachTimer.restart()
        onBusyChanged: page.finishPullRefreshIfIdle()
        onBackgroundCookiePendingChanged: page.finishPullRefreshIfIdle()
        onArchiveBusyChanged: {
            if (page.savingLocal && !overleafClient.archiveBusy) {
                if (overleafClient.archiveError.length)
                    page.navigationError = overleafClient.archiveError
                page.savingLocal = false
            }
        }
        onArchiveStatusChanged: {
            if (page.savingLocal && overleafClient.archiveError.length)
                page.navigationError = overleafClient.archiveError
            if (page.savingLocal && !overleafClient.archiveBusy)
                page.savingLocal = false
        }
        onProjectTrashChanged: {
            if (action !== "trash" && action !== "delete")
                return
            if (page.lastProjectId === projectId) {
                page.lastProjectId = ""
                if (!draftStore.saveLastProject(overleafClient.server, ""))
                    page.navigationError = draftStore.error
            }
            if (overleafClient.coverEditor && overleafClient.coverEditor.projectId === projectId)
                overleafClient.setCoverEditor(null)
            page.pendingDetachedProject = projectId
            detachTimer.restart()
        }
    }
    Connections {
        target: typeof localProjects !== "undefined" ? localProjects : null
        ignoreUnknownSignals: true
        onChanged: {
            if (page.savingLocal && localProjects.error.length)
                page.navigationError = localProjects.error
        }
        onServerCopySaved: {
            if (page.savingLocal)
                page.localMessage = qsTr("Project saved on the device.")
        }
    }
    Timer {
        id: detachTimer
        interval: 100
        onTriggered: {
            if (!page.pendingDetachedProject.length)
                return
            if (page.status !== PageStatus.Active || pageStack.busy || pageStack.currentPage !== page) {
                restart()
                return
            }
            var attached = pageStack.nextPage(page)
            if (attached && attached.projectId === page.pendingDetachedProject)
                pageStack.popAttached(attached, PageStackAction.Immediate)
            page.pendingDetachedProject = ""
        }
    }
    Component.onCompleted: {
        lastProjectId = draftStore.loadLastProject(overleafClient.server)
        if (draftStore.error.length)
            navigationError = draftStore.error
    }
    onStatusChanged: {
        if (status === PageStatus.Active) {
            overleafClient.coverShowsProjects = true
            if (typeof localProjects !== "undefined")
                localProjects.refresh()
            attachTimer.restart()
        }
    }
    Timer {
        id: attachTimer
        interval: 0
        onTriggered: {
            if (page.status === PageStatus.Active && pageStack.currentPage === page)
                page.attachLastProject()
        }
    }
    Timer {
        id: pullRefreshStartTimer
        interval: 250
        onTriggered: page.finishPullRefreshIfIdle()
    }
    AppBar {
        id: projectsAppBar
        objectName: "projectsAppBar"
        property bool actionsMeasured: false
        readonly property bool compactActions: {
            var requiredWidth = 2 * Theme.horizontalPageMargin
            if (createProjectButton.visible)
                requiredWidth += createProjectButton.labeledWidth
            if (archiveButton.visible)
                requiredWidth += archiveButton.labeledWidth
            if (trashButton.visible)
                requiredWidth += trashButton.labeledWidth
            if (serverButton.visible)
                requiredWidth += serverButton.labeledWidth
            if (settingsButton.visible)
                requiredWidth += settingsButton.labeledWidth
            if (projectStatus.visible)
                requiredWidth += projectStatus.fixedWidth
            return actionsMeasured && requiredWidth > width
        }
        Component.onCompleted: projectsAppBarMeasurementTimer.start()
        headerText: page.showTrash ? qsTr("Trash")
                                   : page.showArchived ? qsTr("Archived projects")
                                                       : qsTr("Projects")
        maximumHeaderWidth: Theme.dp(180)

        AppBarSpacer {
            id: projectStatus
            objectName: "projectsStatus"
            readonly property bool loading: overleafClient.busy || overleafClient.backgroundCookiePending === true
            readonly property string caption: loading ? qsTr("Loading") : qsTr("Offline")
            visible: loading || overleafClient.offline === true
            fixedWidth: Theme.iconSizeSmall + 3 * Theme.paddingSmall + statusLabel.implicitWidth
            Accessible.role: Accessible.StaticText
            Accessible.name: caption

            Row {
                anchors.centerIn: parent
                spacing: Theme.paddingSmall

                Item {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.iconSizeSmall
                    height: width

                    BusyIndicator {
                        anchors.centerIn: parent
                        size: BusyIndicatorSize.Small
                        running: projectStatus.loading && projectStatus.visible
                        visible: projectStatus.loading
                    }
                    Image {
                        anchors.fill: parent
                        source: "image://theme/icon-s-wlan-no-signal?" + Theme.secondaryColor
                        fillMode: Image.PreserveAspectFit
                        visible: !projectStatus.loading && projectStatus.visible
                    }
                }
                Label {
                    id: statusLabel
                    objectName: "projectsStatusLabel"
                    anchors.verticalCenter: parent.verticalCenter
                    text: projectStatus.caption
                    font.pixelSize: Theme.fontSizeExtraSmall
                    color: Theme.secondaryColor
                    Accessible.ignored: true
                }
            }
        }
        AppBarButton {
            id: createProjectButton
            objectName: "createProject"
            property real labeledWidth: 0
            text: projectsAppBar.compactActions ? "" : qsTr("New project")
            context: qsTr("New project")
            Accessible.name: qsTr("New project")
            icon.source: "image://theme/icon-m-add"
            layoutDirection: Qt.LeftToRight
            visible: !page.showArchived && !page.showTrash
            enabled: overleafClient.authenticated && overleafClient.offline !== true && !overleafClient.busy
                     && !overleafClient.projectCreationBusy
            Component.onCompleted: labeledWidth = implicitWidth
            onImplicitWidthChanged: if (!projectsAppBar.compactActions) labeledWidth = implicitWidth
            onClicked: page.openCreateProjectDialog()
        }
        AppBarButton {
            id: archiveButton
            objectName: "showArchived"
            property real labeledWidth: 0
            text: projectsAppBar.compactActions ? "" : page.showArchived ? qsTr("Projects") : qsTr("Archive")
            context: page.showArchived ? qsTr("Projects") : qsTr("Archive")
            Accessible.name: context
            icon.source: "image://theme/icon-m-file-archive-folder"
            layoutDirection: Qt.LeftToRight
            visible: !page.showTrash
            Component.onCompleted: labeledWidth = implicitWidth
            onImplicitWidthChanged: if (!projectsAppBar.compactActions) labeledWidth = implicitWidth
            onClicked: page.showArchived = !page.showArchived
        }
        AppBarButton {
            id: trashButton
            objectName: "showTrash"
            property real labeledWidth: 0
            text: projectsAppBar.compactActions ? "" : page.showTrash ? qsTr("Projects") : qsTr("Trash")
            context: page.showTrash ? qsTr("Projects") : qsTr("Trash")
            Accessible.name: context
            icon.source: page.showTrash ? "image://theme/icon-m-file-folder"
                                         : "image://theme/icon-m-delete"
            layoutDirection: Qt.LeftToRight
            Component.onCompleted: labeledWidth = implicitWidth
            onImplicitWidthChanged: if (!projectsAppBar.compactActions) labeledWidth = implicitWidth
            onClicked: {
                page.showTrash = !page.showTrash
                page.showArchived = false
            }
        }
        AppBarButton {
            id: serverButton
            objectName: "changeServer"
            property real labeledWidth: 0
            text: projectsAppBar.compactActions ? "" : qsTr("Server")
            context: qsTr("Server")
            Accessible.name: qsTr("Server")
            icon.source: "image://theme/icon-m-lan"
            layoutDirection: Qt.LeftToRight
            enabled: !overleafClient.busy
            Component.onCompleted: labeledWidth = implicitWidth
            onImplicitWidthChanged: if (!projectsAppBar.compactActions) labeledWidth = implicitWidth
            onClicked: pageStack.pop()
        }
        AppBarButton {
            id: settingsButton
            objectName: "projectSettings"
            property real labeledWidth: 0
            text: projectsAppBar.compactActions ? "" : qsTr("Settings")
            context: qsTr("Settings")
            Accessible.name: qsTr("Settings")
            icon.source: "image://theme/icon-splus-setting"
            layoutDirection: Qt.LeftToRight
            Component.onCompleted: labeledWidth = implicitWidth
            onImplicitWidthChanged: if (!projectsAppBar.compactActions) labeledWidth = implicitWidth
            onClicked: pageStack.push(Qt.resolvedUrl("SettingsPage.qml"))
        }
    }

    Timer {
        id: projectsAppBarMeasurementTimer
        interval: 0
        onTriggered: projectsAppBar.actionsMeasured = true
    }

    SeasonalBirches { active: page.status === PageStatus.Active }

    SilicaListView {
        id: projectList
        objectName: "projectList"
        anchors.top: projectsAppBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        PullToRefresh.enabled: !overleafClient.busy && !overleafClient.backgroundCookiePending
        PullToRefresh.description: qsTr("Pull down to refresh projects")
        PullToRefresh.refreshHandler: function() { page.refreshProjectsFromPull() }
        header: Column {
            width: parent.width
            Label {
                objectName: "projectCreationBusy"
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                visible: overleafClient.projectCreationBusy
                text: qsTr("Creating project…")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                text: page.savingLocal ? qsTr("Saving project on the device…")
                      : page.uploadingLocal ? qsTr("Uploading local project…") : page.localMessage
                visible: text.length > 0
            }
        }
        model: {
            var result = []
            var projects = overleafClient.projects
            for (var i = 0; i < projects.length; ++i) {
                if (page.showTrash ? projects[i].trashed
                                   : !projects[i].trashed && projects[i].archived === page.showArchived)
                    result.push(projects[i])
            }
            return result
        }
        delegate: ListItem {
            width: ListView.view.width
            contentHeight: Theme.itemSizeMedium
            enabled: !overleafClient.busy || overleafClient.projectsCached
            onClicked: {
                if (page.showTrash)
                    return
                page.rememberProject(modelData)
                page.attachLastProject()
                pageStack.navigateForward()
            }
            Label {
                x: Theme.horizontalPageMargin
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 2 * x
                truncationMode: TruncationMode.Fade
                color: modelData.id === page.lastProjectId ? Theme.highlightColor : Theme.primaryColor
                text: modelData.name
            }
            menu: ContextMenu {
                MenuItem {
                    objectName: "saveProjectOnDevice"
                    visible: !page.showTrash && typeof localProjects !== "undefined"
                             && (localProjects.tinyTeXInstalled === undefined
                                 ? localProjects.pluginInstalled : localProjects.tinyTeXInstalled)
                    enabled: overleafClient.authenticated && overleafClient.offline !== true
                             && !overleafClient.busy && !overleafClient.archiveBusy
                             && !overleafClient.localUploadBusy
                    text: qsTr("Save on device")
                    onClicked: page.saveOnDevice(modelData)
                }
                MenuItem {
                    objectName: "uploadLocalProject"
                    visible: !page.showTrash && typeof localProjects !== "undefined"
                             && (localProjects.tinyTeXInstalled === undefined
                                 ? localProjects.pluginInstalled : localProjects.tinyTeXInstalled)
                             && localProjects.hasServerCopy(overleafClient.server,
                                                            overleafClient.userId, modelData.id)
                    enabled: overleafClient.authenticated && overleafClient.offline !== true
                             && !overleafClient.busy && !overleafClient.archiveBusy
                             && !overleafClient.localUploadBusy
                    text: qsTr("Upload local copy")
                    onClicked: page.uploadLocalCopy(modelData)
                }
                MenuItem {
                    visible: !page.showTrash && !overleafClient.projectsCached && !overleafClient.busy
                    text: qsTr("Move to trash")
                    onClicked: page.openProjectActionDialog(modelData, "trash")
                }
                MenuItem {
                    visible: page.showTrash && !overleafClient.projectsCached && !overleafClient.busy
                    text: qsTr("Restore")
                    onClicked: overleafClient.changeProjectTrash(modelData.id, "restore")
                }
                MenuItem {
                    visible: page.showTrash && !overleafClient.projectsCached && !overleafClient.busy && modelData.accessLevel === "owner"
                    text: qsTr("Delete permanently")
                    onClicked: page.openProjectActionDialog(modelData, "delete")
                }
            }
        }
        ViewPlaceholder {
            enabled: !projectStatus.loading && projectList.count === 0
            text: overleafClient.error.length ? ""
                  : page.showTrash ? qsTr("Trash is empty")
                  : page.showArchived ? qsTr("No archived projects") : qsTr("No projects")
        }
        VerticalScrollDecorator {}
        ErrorNotice {
            text: page.navigationError
        }
        WheelScroll {
            parent: projectList
            flickable: projectList
        }
    }

    Component {
        id: saveLocalDialog
        Dialog {
            id: localDialog
            property var project
            property bool overwrite: false
            onAccepted: {
                if (overleafClient.archiveBusy) {
                    page.navigationError = qsTr("Another project archive is being downloaded.")
                    return
                }
                page.savingLocal = true
                overleafClient.downloadProjectForLocal(project.id, overwrite)
            }
            SilicaFlickable {
                anchors.fill: parent
                contentHeight: localContents.height
                Column {
                    id: localContents
                    width: parent.width
                    DialogHeader {
                        title: localDialog.overwrite ? qsTr("Replace local project?") : qsTr("Save on device")
                        acceptText: localDialog.overwrite ? qsTr("Replace") : qsTr("Save")
                    }
                    Label {
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: localDialog.overwrite
                              ? qsTr("Replace the entire local copy of “%1” with the saved server version? Local changes will be lost. Unsaved Overleaf drafts are not included.").arg(localDialog.project.name)
                              : qsTr("Save the server version of “%1” in Documents? Unsaved Overleaf drafts are not included.").arg(localDialog.project.name)
                    }
                }
                VerticalScrollDecorator {}
            }
        }
    }

    Component {
        id: projectActionDialog
        Dialog {
            id: actionDialog
            property var project
            property string action
            canAccept: !overleafClient.busy
            onAccepted: overleafClient.changeProjectTrash(project.id, action)
            SilicaFlickable {
                anchors.fill: parent
                contentHeight: actionContents.height
                Column {
                    id: actionContents
                    width: parent.width
                    DialogHeader {
                        title: actionDialog.action === "trash" ? qsTr("Move to trash") : qsTr("Delete permanently")
                        acceptText: actionDialog.action === "trash" ? qsTr("Move") : qsTr("Delete")
                    }
                    Label {
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: actionDialog.action === "trash"
                              ? qsTr("Move “%1” to the trash? You can restore it later.").arg(actionDialog.project.name)
                              : qsTr("Permanently delete “%1”? This cannot be undone.").arg(actionDialog.project.name)
                    }
                }
                VerticalScrollDecorator {}
            }
        }
    }

    Component {
        id: createProjectDialog
        Dialog {
            id: dialog
            objectName: "createProjectDialog"
            canAccept: projectName.text.trim().length > 0 && !overleafClient.projectCreationBusy
            onAccepted: overleafClient.createProject(projectName.text.trim())

            SilicaFlickable {
                anchors.fill: parent
                contentHeight: createContents.height
                Column {
                    id: createContents
                    width: parent.width
                    DialogHeader {
                        title: qsTr("New project")
                    }
                    TextField {
                        id: projectName
                        objectName: "projectNameInput"
                        width: parent.width
                        placeholderText: qsTr("Project name")
                        text: qsTr("Untitled project")
                        EnterKey.enabled: text.trim().length > 0
                        EnterKey.onClicked: dialog.accept()
                    }
                }
                VerticalScrollDecorator {}
            }
        }
    }
}
