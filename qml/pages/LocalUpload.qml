import QtQuick 2.0
import Sailfish.Silica 1.0

QtObject {
    id: upload
    property var owner

    function start(project) {
        owner.navigationError = ""
        owner.localMessage = ""
        var fingerprint = localProjects.serverCopyFingerprint(
                    overleafClient.server, overleafClient.userId, project.id)
        if (localProjects.error.length) {
            owner.navigationError = localProjects.error
            return
        }
        if (!fingerprint.length) {
            owner.navigationError = qsTr("No saved local copy is linked to this project.")
            return
        }
        pageStack.push(uploadDialog, { "project": project, "fingerprint": fingerprint })
    }

    property var statusConnections: Connections {
        target: overleafClient
        ignoreUnknownSignals: true
        onLocalUploadStatusChanged: {
            if (!upload.owner.uploadingLocal || overleafClient.localUploadBusy)
                return
            upload.owner.uploadingLocal = false
            localProjects.releaseUploadSnapshot()
            if (overleafClient.localUploadError.length)
                upload.owner.navigationError = overleafClient.localUploadError
            else
                upload.owner.localMessage = qsTr("Local project uploaded. Cloud-only files were left unchanged.")
        }
    }

    property Component uploadDialog: Component {
        Dialog {
            id: dialog
            property var project
            property string fingerprint: ""
            canAccept: !overleafClient.localUploadBusy
            onAccepted: {
                var entries = localProjects.snapshotServerCopy(
                            overleafClient.server, overleafClient.userId,
                            project.id, fingerprint)
                if (localProjects.error.length) {
                    upload.owner.navigationError = localProjects.error
                    return
                }
                upload.owner.uploadingLocal = true
                overleafClient.uploadLocalProject(project.id, entries)
            }
            SilicaFlickable {
                anchors.fill: parent
                contentHeight: uploadContents.height
                Column {
                    id: uploadContents
                    width: parent.width
                    DialogHeader {
                        title: qsTr("Upload local copy?")
                        acceptText: qsTr("Upload")
                    }
                    Label {
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: qsTr("Replace matching cloud files in “%1” with the current local copy? Cloud-only files will be kept. Folders may be created; nothing will be deleted. Unsaved Overleaf drafts remain on this device and may need conflict resolution. A failure can leave some files uploaded.").arg(dialog.project.name)
                    }
                }
                VerticalScrollDecorator {}
            }
        }
    }
}
