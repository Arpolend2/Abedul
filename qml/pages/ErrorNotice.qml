import QtQuick 2.0
import Sailfish.Silica 1.0
import Nemo.Notifications 1.0
import "ErrorNotices.js" as ErrorNotices

Item {
    id: root
    property string text: ""
    property string lastPublished: ""
    visible: false
    width: 0
    height: 0

    property Item hostPage: null
    // Cover action errors are the only ones allowed while the application is minimized.
    property bool coverAction: false

    function findHostPage() {
        for (var item = parent; item; item = item.parent) {
            if (item.hasOwnProperty("__stack_container") && item.hasOwnProperty("backNavigation"))
                return item
        }
        return null
    }

    // Pages left below the top of the stack keep their bindings; only the visible page may notify.
    function pageActive() {
        if (coverAction)
            return Qt.application.state !== Qt.ApplicationActive
        if (!hostPage)
            hostPage = findHostPage()
        return Qt.application.state === Qt.ApplicationActive
                && (!hostPage || hostPage.status === PageStatus.Active)
    }

    function show(message) {
        var body = (message || "").trim()
        if (!body.length || !pageActive() || !ErrorNotices.claim(body, Date.now()))
            return
        lastPublished = body
        notification.body = body
        notification.previewBody = body
        notification.publish()
    }

    onTextChanged: publishTimer.restart()
    Component.onCompleted: if (text.length) publishTimer.restart()

    // Coalesce bindings that briefly pass through several values in one update.
    Timer {
        id: publishTimer
        interval: 100
        onTriggered: root.show(root.text)
    }
    Notification {
        id: notification
        appName: "Abedul"
        appIcon: "ru.abedul.abedul"
        summary: qsTr("Error")
        previewSummary: summary
    }
}
