import QtQuick 2.0
import Sailfish.Silica 1.0
import Aurora.Controls 1.0

Page {
    id: page
    objectName: "externalTexDestinationPage"
    allowedOrientations: Orientation.All
    PageOnboarding {
        hostPage: page; pageKey: "external-tex"
        targets: ({
            name: { item: projectNameField, flickable: externalScroll },
            cloud: { item: cloudOptions, flickable: externalScroll },
            device: { item: deviceOptions, flickable: externalScroll }
        })
    }
    backNavigation: !overleafClient.externalTexProjectImportBusy

    property var document
    property var editorPage
    property var releaseRequest
    property bool requestReleased: false
    property bool cloudImportStarted: false
    property int selectedAccountIndex: -1
    property string externalError: ""
    property string projectName: document && document.baseName ? document.baseName : ""

    readonly property var accounts: {
        var result = []
        var saved = overleafClient.cachedAccounts || []
        for (var i = 0; i < saved.length; ++i)
            result.push(saved[i])
        if (overleafClient.authenticated && overleafClient.server.length
                && overleafClient.userId.length) {
            var found = false
            for (var j = 0; j < result.length; ++j) {
                if (result[j].server === overleafClient.server
                        && result[j].userId === overleafClient.userId) {
                    found = true
                    break
                }
            }
            if (!found)
                result.unshift({ server: overleafClient.server, userId: overleafClient.userId,
                                 label: overleafClient.userId })
        }
        return result
    }

    function releaseExternalRequest() {
        if (requestReleased)
            return
        requestReleased = true
        if (typeof releaseRequest === "function")
            releaseRequest()
    }

    function chooseDefaultAccount() {
        if (!accounts.length) {
            selectedAccountIndex = -1
            return
        }
        for (var i = 0; i < accounts.length; ++i) {
            if (accounts[i].server === overleafClient.server
                    && accounts[i].userId === overleafClient.userId) {
                selectedAccountIndex = i
                return
            }
        }
        selectedAccountIndex = 0
    }

    function createCloudProject() {
        externalError = ""
        if (!document || !document.url || selectedAccountIndex < 0
                || selectedAccountIndex >= accounts.length) {
            externalError = qsTr("Choose an Overleaf account and a readable TeX file.")
            return
        }
        if (!projectName.trim().length) {
            externalError = qsTr("Enter a project name.")
            return
        }
        cloudImportStarted = overleafClient.createProjectFromExternalTex(
                    accounts[selectedAccountIndex].server,
                    accounts[selectedAccountIndex].userId, projectName, document.url)
        if (!cloudImportStarted)
            externalError = overleafClient.externalTexProjectImportError
    }

    function addToOpenProject() {
        externalError = ""
        if (!document || !document.url || !editorPage || editorPage.localMode
                || overleafClient.offline === true) {
            externalError = qsTr("There is no available open cloud project.")
            return
        }
        pageStack.push(Qt.resolvedUrl("ProjectFilesPage.qml"), {
            "projectId": editorPage.projectId,
            "projectName": editorPage.projectName,
            "editorPage": editorPage,
            "initialImport": { name: document.name, url: document.url },
            "initialImportPage": page
        })
    }

    function addToOpenLocalProject() {
        externalError = ""
        if (!document || !document.url || !editorPage || !editorPage.localMode) {
            externalError = qsTr("There is no available open device project.")
            return
        }
        pageStack.push(Qt.resolvedUrl("LocalProjectFilesPage.qml"), {
            "projectId": editorPage.projectId,
            "projectName": editorPage.projectName,
            "editorPage": editorPage,
            "initialImport": { name: document.name, url: document.url },
            "initialImportPage": page
        })
    }

    function createLocalProject() {
        externalError = ""
        if (!document || !document.url) {
            externalError = qsTr("Could not read the selected TeX file.")
            return
        }
        var result = localProjects.importExternalDocument(document.url)
        if (!result || !result.project || !result.file) {
            externalError = localProjects.error.length
                    ? localProjects.error : qsTr("Could not create a device project from this file.")
            return
        }
        var projectsPage = pageStack.push(Qt.resolvedUrl("LocalProjectsPage.qml"), {},
                                          PageStackAction.Immediate)
        if (!projectsPage) {
            externalError = qsTr("The project was created, but the project list could not be opened.")
            return
        }
        projectsPage.openProject(result.project, result.file)
        page.releaseExternalRequest()
    }

    function cloudProjectFileImportFinished(success, message) {
        if (success) {
            externalError = ""
            releaseExternalRequest()
            if (editorPage && pageStack.nextPage(page) === editorPage)
                pageStack.pop(editorPage)
            else
                pageStack.pop()
            return
        }
        externalError = message || qsTr("The file could not be added to the cloud project.")
        releaseExternalRequest()
    }

    function localProjectFileImportFinished(success, message) {
        if (success) {
            externalError = ""
            releaseExternalRequest()
            if (editorPage && pageStack.nextPage(page) === editorPage)
                pageStack.pop(editorPage)
            else
                pageStack.pop()
            return
        }
        externalError = message || qsTr("The file could not be added to the device project.")
        releaseExternalRequest()
    }

    Component.onCompleted: chooseDefaultAccount()
    Component.onDestruction: releaseExternalRequest()

    Connections {
        target: overleafClient
        ignoreUnknownSignals: true
        onExternalTexProjectImportConflict: {
            if (page.cloudImportStarted)
                pageStack.push(overwriteDialog, { "path": path, "type": type })
        }
        onExternalTexProjectImportFinished: {
            if (!page.cloudImportStarted)
                return
            page.cloudImportStarted = false
            if (success) {
                page.externalError = ""
                page.releaseExternalRequest()
                if (page.editorPage && pageStack.nextPage(page) === page.editorPage)
                    pageStack.pop(page.editorPage)
                else
                    pageStack.pop()
            } else {
                page.externalError = message
                page.releaseExternalRequest()
            }
        }
    }

    Component {
        id: overwriteDialog
        Dialog {
            property string path
            property string type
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
            onAccepted: overleafClient.resolveExternalTexProjectConflict(true)
            onRejected: overleafClient.resolveExternalTexProjectConflict(false)
        }
    }

    SilicaFlickable {
        id: externalScroll
        objectName: "externalTexScroll"
        anchors.fill: parent
        contentHeight: content.height
        VerticalScrollDecorator {}

        Column {
            id: content
            objectName: "externalTexContent"
            width: parent.width
            spacing: Theme.paddingMedium

            PageHeader { title: qsTr("Import TeX file") }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                text: qsTr("Only the selected .tex file will be copied. The original and neighboring files are not changed, and nothing is compiled automatically.")
            }

            TextField {
                id: projectNameField
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                label: qsTr("Project name")
                text: page.projectName
                onTextChanged: page.projectName = text
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.errorColor
                visible: page.externalError.length > 0
                text: page.externalError
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                visible: overleafClient.externalTexProjectImportBusy
                text: qsTr("Creating the project and uploading the TeX file…")
            }

            Flow {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                spacing: Theme.paddingLarge

                Column {
                    id: cloudOptions
                    objectName: "externalTexCloudOptions"
                    width: page.width > page.height
                           ? Math.max(0, (parent.width - Theme.paddingLarge) / 2)
                           : parent.width
                    spacing: Theme.paddingSmall

                    SectionHeader { text: qsTr("Overleaf") }
                    Label {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("Create a new cloud project in one of your saved accounts, or add this file to the currently open cloud project. TinyTeX is not required.")
                    }
                    ComboBox {
                        id: accountPicker
                        width: parent.width
                        label: qsTr("Overleaf account")
                        currentIndex: page.selectedAccountIndex
                        enabled: !overleafClient.externalTexProjectImportBusy
                        menu: ContextMenu {
                            Repeater {
                                model: page.accounts
                                MenuItem {
                                    text: (modelData.label || modelData.userId) + " — " + modelData.server
                                }
                            }
                        }
                        onCurrentIndexChanged: page.selectedAccountIndex = currentIndex
                    }
                    Button {
                        objectName: "externalTexCreateCloud"
                        width: parent.width
                        text: qsTr("Create new cloud project")
                        enabled: page.accounts.length > 0 && !overleafClient.externalTexProjectImportBusy
                        onClicked: page.createCloudProject()
                    }
                    Button {
                        objectName: "externalTexAddCloud"
                        width: parent.width
                        visible: !!page.editorPage && !page.editorPage.localMode
                                 && overleafClient.offline !== true
                        enabled: !overleafClient.externalTexProjectImportBusy
                        text: qsTr("Add to current cloud project")
                        onClicked: page.addToOpenProject()
                    }
                }

                Column {
                    id: deviceOptions
                    objectName: "externalTexDeviceOptions"
                    width: page.width > page.height
                           ? Math.max(0, (parent.width - Theme.paddingLarge) / 2)
                           : parent.width
                    spacing: Theme.paddingSmall

                    SectionHeader { text: qsTr("On device") }
                    Label {
                        objectName: "externalTexPluginInfo"
                        width: parent.width
                        wrapMode: Text.Wrap
                        visible: localProjects.tinyTeXInstalled !== true
                        text: qsTr("Install the TinyTeX plugin to create or update TeX projects on the device. Cloud options work without the plugin.")
                    }
                    Label {
                        width: parent.width
                        wrapMode: Text.Wrap
                        visible: localProjects.tinyTeXInstalled === true
                        text: qsTr("With TinyTeX installed, create a new TeX project on the device or add this file to the currently open device project.")
                    }
                    Button {
                        objectName: "externalTexCreateDevice"
                        width: parent.width
                        visible: localProjects.tinyTeXInstalled === true
                        enabled: !overleafClient.externalTexProjectImportBusy
                        text: qsTr("Create new project on device")
                        onClicked: page.createLocalProject()
                    }
                    Button {
                        objectName: "externalTexAddDevice"
                        width: parent.width
                        visible: localProjects.tinyTeXInstalled === true && !!page.editorPage
                                 && page.editorPage.localMode
                        enabled: !overleafClient.externalTexProjectImportBusy
                        text: qsTr("Add to current device project")
                        onClicked: page.addToOpenLocalProject()
                    }
                }
            }
        }
    }
}
