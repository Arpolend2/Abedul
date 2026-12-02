import QtQuick 2.0
import Sailfish.Silica 1.0
import Nemo.Notifications 1.0
import ru.auroraos.WebView 1.0
import "pages"

ApplicationWindow {
    id: appWindow
    initialPage: Component { LoginPage { cookieCleaner: freshLoginCleanup } }
    cover: Component {
        CoverPage { navigationStack: appWindow.pageStack }
    }
    allowedOrientations: Orientation.All
    property bool externalRequestActive: false
    Component.onCompleted: {
        overleafClient.applyDefaultTwoPaneLayout(Screen.sizeCategory >= Screen.Large)
        if (typeof openRequests !== "undefined") {
            if (openRequests.serviceError.length)
                showExternalError(qsTr("Could not receive open-file requests: %1").arg(openRequests.serviceError))
            if (openRequests.pending)
                externalOpenTimer.start()
        }
    }
    // Aurora 5.2 defaults each page, including picker subpages, to portrait.
    _defaultPageOrientations: Orientation.All
    TinyTeXDownloadNotification {
        source: tinyTeX
    }
    TinyTeXDownloadNotification {
        source: typst
        typstPackages: true
    }
    function showExternalError(message) {
        externalOpenNotification.body = message
        externalOpenNotification.previewBody = message
        externalOpenNotification.publish()
    }
    function saveOpenDrafts() {
        var blocked = false
        var visited = []
        function save(item) {
            if (item && visited.indexOf(item) < 0) {
                visited.push(item)
                if (typeof item.saveDraft === "function" && item.dirty) {
                    item.saveDraft()
                    if (item.dirty)
                        blocked = true
                }
            }
        }
        pageStack.find(function(item) {
            save(item)
            save(pageStack.nextPage(item))
            return false
        })
        return !blocked
    }
    function processExternalRequest() {
        if (typeof openRequests === "undefined" || !openRequests.pending || externalRequestActive)
            return
        if (pageStack.busy || !pageStack.currentPage) {
            externalOpenTimer.restart()
            return
        }
        if (!saveOpenDrafts()) {
            showExternalError(qsTr("Could not save an open draft. The file request was kept."))
            return
        }
        var document = localProjects.externalDocumentInfo(openRequests.take())
        if (!document.name) {
            showExternalError(localProjects.error)
            externalOpenTimer.restart()
            return
        }
        if (document.extension === "py") {
            externalRequestActive = true
            var pythonImport = pageStack.push(Qt.resolvedUrl("pages/ExternalPythonPage.qml"), {
                "document": document,
                "editorPage": overleafClient.coverEditor,
                "releaseRequest": appWindow.externalRequestFinished
            })
            if (!pythonImport) {
                externalRequestActive = false
                showExternalError(qsTr("Could not open the Python file destination menu."))
                externalOpenTimer.restart()
            }
            return
        }
        if (document.extension === "tex") {
            externalRequestActive = true
            var selection = pageStack.push(Qt.resolvedUrl("pages/ExternalTexPage.qml"), {
                "document": document,
                "editorPage": overleafClient.coverEditor,
                "releaseRequest": appWindow.externalRequestFinished
            })
            if (!selection) {
                externalRequestActive = false
                showExternalError(qsTr("Could not open the file destination menu."))
                externalOpenTimer.restart()
            }
            return
        }
        var imported = localProjects.importExternalDocument(document.url)
        if (!imported.project) {
            showExternalError(localProjects.error)
            externalOpenTimer.restart()
            return
        }
        var projects = pageStack.push(Qt.resolvedUrl("pages/LocalProjectsPage.qml"), {},
                                      PageStackAction.Immediate)
        if (!projects) {
            showExternalError(qsTr("The file was imported, but its project could not be opened."))
        } else {
            projects.openProject(imported.project, imported.file, imported.cursorPosition)
        }
        externalOpenTimer.restart()
    }
    function externalRequestFinished() {
        externalRequestActive = false
        if (typeof openRequests !== "undefined" && openRequests.pending)
            externalOpenTimer.restart()
    }
    Connections {
        target: typeof openRequests !== "undefined" ? openRequests : null
        onPendingChanged: if (openRequests.pending) externalOpenTimer.restart()
    }
    Connections {
        target: typeof draftStore !== "undefined" ? draftStore : null
        onErrorChanged: if (!draftStore.error.length && typeof openRequests !== "undefined"
                            && openRequests.pending) externalOpenTimer.restart()
    }
    Connections {
        target: typeof localDraftStore !== "undefined" ? localDraftStore : null
        onErrorChanged: if (!localDraftStore.error.length && typeof openRequests !== "undefined"
                            && openRequests.pending) externalOpenTimer.restart()
    }
    Timer {
        id: externalOpenTimer
        interval: 100
        onTriggered: appWindow.processExternalRequest()
    }
    Notification {
        id: externalOpenNotification
        appName: "Abedul"
        appIcon: "ru.abedul.abedul"
        summary: qsTr("Could not open the file")
        previewSummary: summary
    }
    Loader {
        id: backgroundCookies
        property bool started: false
        active: started
        source: Qt.resolvedUrl("pages/BackgroundCookieService.qml")
    }
    BackgroundLogin {
        client: overleafClient
    }
    ServerCookieRemoval {
        id: freshLoginCleanup
        client: overleafClient
        removeServerOnSuccess: false
    }
    Loader {
        id: serverRemoval
        property string requestedServer: ""
        active: false
        source: Qt.resolvedUrl("pages/ServerCookieRemovalService.qml")
        onLoaded: item.start(requestedServer)
        onStatusChanged: {
            if (status === Loader.Error) {
                overleafClient.setServerRemovalPending(false)
                overleafClient.reportAccountRemovalError(qsTr("Could not load browser cookie removal."))
                active = false
            }
        }
    }
    Connections {
        target: overleafClient
        ignoreUnknownSignals: true
        onInteractiveCookiePendingChanged: if (overleafClient.interactiveCookiePending) backgroundCookies.started = true
        onServerRemovalRequested: {
            serverRemoval.requestedServer = server
            if (serverRemoval.active)
                serverRemoval.item.start(server)
            else
                serverRemoval.active = true
        }
    }
    Notification {
        id: archiveNotification
        appName: "Abedul"
        appIcon: "ru.abedul.abedul"
        summary: qsTr("Project ZIP downloaded")
        body: qsTr("Saved in Downloads.")
    }
    Connections {
        target: overleafClient
        onArchiveDownloaded: archiveNotification.publish()
    }
    MouseNavigation {
        objectName: "mouseNavigation"
        stack: pageStack
    }
}
