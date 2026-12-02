import QtQuick 2.0
import Sailfish.Silica 1.0
import Aurora.Controls 1.0

Page {
    id: page
    objectName: "localProjectsPage"
    allowedOrientations: Orientation.All
    property string navigationError: ""
    property string localMessage: ""
    property bool uploadingLocal: false
    readonly property bool texInstalled: localProjects.tinyTeXInstalled === undefined
                                         ? localProjects.pluginInstalled : localProjects.tinyTeXInstalled
    readonly property bool typstInstalled: localProjects.typstInstalled === true
    readonly property var groupedProjects: {
        var groups = [[], [], []]
        for (var i = 0; i < localProjects.projects.length; ++i) {
            var item = localProjects.projects[i]
            groups[item.type === "typst" ? 1 : item.type === "" ? 2 : 0].push(item)
        }
        var result = []
        if (page.texInstalled && page.typstInstalled || groups[0].length)
            result.push({ header: true, type: "tex" })
        result = result.concat(groups[0])
        if (page.texInstalled && page.typstInstalled || groups[1].length)
            result.push({ header: true, type: "typst" })
        result = result.concat(groups[1])
        if (groups[2].length)
            result.push({ header: true, type: "" })
        return result.concat(groups[2])
    }

    LocalUpload {
        id: localUpload
        owner: page
    }

    function linkedProject(name) {
        if (!page.texInstalled || typeof localProjects.linkedServerProjectId !== "function"
                || !overleafClient.projects || !overleafClient.server || !overleafClient.userId)
            return null
        var id = localProjects.linkedServerProjectId(name, overleafClient.server, overleafClient.userId)
        if (!id.length)
            return null
        for (var i = 0; i < overleafClient.projects.length; ++i) {
            var project = overleafClient.projects[i]
            if (project.id === id && !project.trashed
                    && localProjects.hasServerCopy(overleafClient.server, overleafClient.userId, id))
                return project
        }
        return null
    }

    function deleteProject(name) {
        if (page.status !== PageStatus.Active || pageStack.busy || pageStack.currentPage !== page)
            return
        if ((typeof tinyTeX !== "undefined" && tinyTeX.compiling && tinyTeX.projectName === name)
                || (typeof typst !== "undefined" && typst.compiling && typst.projectName === name)) {
            navigationError = qsTr("Wait for this project to finish compiling before deleting it.")
            return
        }
        var attached = pageStack.nextPage(page)
        var coverEditor = overleafClient.coverEditor
        if (coverEditor && coverEditor !== attached && coverEditor.localMode
                && coverEditor.projectId === name) {
            navigationError = qsTr("Close this project before deleting it.")
            return
        }
        if (attached && attached.localMode && attached.projectId === name && attached.dirty) {
            attached.saveDraft()
            if (attached.dirty) {
                navigationError = localDraftStore.error
                return
            }
        }
        navigationError = ""
        if (!localProjects.deleteProject(name))
            return
        if (attached && attached.localMode && attached.projectId === name)
            pageStack.popAttached(page, PageStackAction.Immediate)
    }

    function openProject(name, initialFile, initialCursorPosition) {
        var attached = pageStack.nextPage(page)
        if (!attached || !attached.localMode || attached.projectId !== name) {
            if (attached && attached.localMode && attached.dirty) {
                attached.saveDraft()
                if (attached.dirty) {
                    navigationError = localDraftStore.error
                    return
                }
            }
            pageStack.pushAttached(Qt.resolvedUrl("EditorPage.qml"), {
                "projectId": name,
                "projectName": name,
                "localMode": true,
                "initialFile": initialFile || "",
                "initialCursorPosition": typeof initialCursorPosition === "number"
                                         ? initialCursorPosition : -1,
                "deferOpen": true
            })
        }
        navigationError = ""
        pageStack.navigateForward()
    }

    Component.onCompleted: {
        localProjects.refresh()
        if (typeof tinyTeX !== "undefined" && texInstalled)
            tinyTeX.probe()
        if (typeof typst !== "undefined" && typstInstalled)
            typst.probe()
    }
    onStatusChanged: {
        if (status === PageStatus.Active)
            overleafClient.coverShowsProjects = true
    }

    Flickable {
        id: appBarScroller
        objectName: "localProjectsAppBarScroller"
        anchors.top: parent.top
        width: Math.max(0, parent.width - (page.forwardNavigation ? Theme.pageStackIndicatorWidth : 0))
        height: appBar.height
        z: Theme.ZOrderHeader
        clip: true
        contentWidth: Math.max(width, createProject.implicitWidth + projectSettings.implicitWidth
                               + 2 * Theme.horizontalPageMargin + Theme.paddingMedium)
        contentHeight: height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentWidth > width
        onWidthChanged: contentX = Math.max(0, Math.min(contentX, contentWidth - width))
        onContentWidthChanged: contentX = Math.max(0, Math.min(contentX, contentWidth - width))
        HorizontalScrollDecorator {}
    }

    AppBar {
        id: appBar
        objectName: "localProjectsAppBar"
        parent: appBarScroller.contentItem
        width: appBarScroller.contentWidth
        headerText: qsTr("On device")
        AppBarButton {
            id: createProject
            objectName: "createLocalProject"
            text: qsTr("New project")
            context: qsTr("New project")
            icon.source: "image://theme/icon-m-add"
            layoutDirection: Qt.LeftToRight
            enabled: page.texInstalled || page.typstInstalled
            onClicked: {
                if (page.texInstalled && page.typstInstalled)
                    projectTypePopup.open()
                else
                    pageStack.push(createDialog, { "projectType": page.typstInstalled ? "typst" : "tex" })
            }
            PopupMenu {
                id: projectTypePopup
                objectName: "localProjectTypePopup"
                preferredWidth: Math.min(page.width - 2 * Theme.horizontalPageMargin, Theme.dp(420))
                PopupMenuItem {
                    objectName: "createTeXProject"
                    text: "TeX"
                    onClicked: pageStack.push(createDialog, { "projectType": "tex" })
                }
                PopupMenuItem {
                    objectName: "createTypstProject"
                    text: "Typst"
                    onClicked: pageStack.push(createDialog, { "projectType": "typst" })
                }
            }
        }
        AppBarButton {
            id: projectSettings
            objectName: "localProjectSettings"
            text: qsTr("Settings")
            context: qsTr("Settings")
            icon.source: "image://theme/icon-splus-setting"
            layoutDirection: Qt.LeftToRight
            onClicked: pageStack.push(Qt.resolvedUrl("SettingsPage.qml"), {})
        }
    }

    SilicaListView {
        id: list
        objectName: "localProjectsList"
        anchors.top: appBarScroller.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        model: page.groupedProjects
        header: Column {
            width: list.width
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.errorColor
                text: page.navigationError.length ? page.navigationError : localProjects.error
                visible: text.length > 0
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                text: page.localMessage
                visible: text.length > 0
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.errorColor
                text: typeof tinyTeX !== "undefined" ? tinyTeX.error : ""
                visible: text.length > 0
            }
            Button {
                objectName: "retryTinyTeX"
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Retry plugin connection")
                visible: typeof tinyTeX !== "undefined" && page.texInstalled
                         && !tinyTeX.ready && !tinyTeX.busy
                onClicked: tinyTeX.probe()
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.errorColor
                text: typeof typst !== "undefined" ? typst.error : ""
                visible: text.length > 0
            }
            Button {
                anchors.horizontalCenter: parent.horizontalCenter
                text: qsTr("Retry Typst connection")
                visible: typeof typst !== "undefined" && page.typstInstalled
                         && !typst.ready && !typst.busy
                onClicked: typst.probe()
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                text: typeof typst !== "undefined" && typst.compiling ? qsTr("Compiling local project…")
                      : typeof typst !== "undefined" && typst.pdfPath.length
                        ? qsTr("Compilation finished for “%1”.").arg(typst.projectName) : ""
                visible: text.length > 0
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                text: typeof tinyTeX !== "undefined" && tinyTeX.compiling ? qsTr("Compiling local project…")
                      : typeof tinyTeX !== "undefined" && tinyTeX.pdfPath.length
                        ? qsTr("Compilation finished for “%1”.").arg(tinyTeX.projectName) : ""
                visible: text.length > 0
            }
        }
        delegate: ListItem {
            id: localRow
            objectName: modelData.header ? "localSectionRow-" + modelData.type : "localProject-" + modelData.name
            width: ListView.view.width
            contentHeight: modelData.header ? sectionHeader.implicitHeight : Theme.itemSizeMedium
            onClicked: if (!modelData.header) page.openProject(modelData.name)
            menu: modelData.header ? null : projectMenu
            ContextMenu {
                id: projectMenu
                MenuItem {
                    objectName: "sendLocalProject"
                    property var project: modelData.header ? null : page.linkedProject(modelData.name)
                    text: qsTr("Send to server")
                    visible: !!project
                    enabled: overleafClient.authenticated && overleafClient.offline !== true
                             && !overleafClient.busy && !overleafClient.archiveBusy
                             && !overleafClient.localUploadBusy
                    onClicked: localUpload.start(project)
                }
                MenuItem {
                    objectName: "deleteLocalProject"
                    text: qsTr("Delete")
                    onClicked: {
                        var name = modelData.name
                        localRow.remorseAction(qsTr("Deleting project"), function() {
                            page.deleteProject(name)
                        })
                    }
                }
            }
            SectionHeader {
                id: sectionHeader
                objectName: "localSection-" + (modelData.type || "unknown")
                visible: !!modelData.header
                text: modelData.type === "typst" ? "Typst"
                      : modelData.type === "" ? qsTr("Unknown type") : "TeX"
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                height: Theme.itemSizeMedium
                visible: !modelData.header
                verticalAlignment: Text.AlignVCenter
                truncationMode: TruncationMode.Fade
                text: modelData.name || ""
            }
        }
        ViewPlaceholder {
            enabled: localProjects.projects.length === 0 && !localProjects.error.length
                     && !(page.texInstalled && page.typstInstalled)
            text: qsTr("No local projects")
        }
        VerticalScrollDecorator {}
        WheelScroll {
            parent: list
            flickable: list
        }
    }

    Component {
        id: createDialog
        Dialog {
            id: dialog
            objectName: "createLocalProjectDialog"
            property string projectType: "tex"
            canAccept: projectName.text.trim().length > 0
            onAccepted: {
                if (typeof localProjects.createTypedProject === "function")
                    localProjects.createTypedProject(projectName.text, projectType)
                else
                    localProjects.createProject(projectName.text)
            }
            SilicaFlickable {
                anchors.fill: parent
                contentHeight: contents.height
                Column {
                    id: contents
                    width: parent.width
                    DialogHeader { title: qsTr("New project") }
                    TextField {
                        id: projectName
                        objectName: "localProjectName"
                        width: parent.width
                        placeholderText: qsTr("Project name")
                        EnterKey.enabled: dialog.canAccept
                        EnterKey.onClicked: dialog.accept()
                    }
                }
                VerticalScrollDecorator {}
            }
        }
    }
}
