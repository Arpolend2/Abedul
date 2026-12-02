import QtQuick 2.0

Item {
    id: controller
    property var client
    property var cookieManager
    property var siteDataManager
    property string server: ""
    property var pendingCookies: []
    property string phase: ""
    property bool timedOut: false
    property bool verifying: false
    property bool removeServerOnSuccess: true
    signal finished(bool success, string error)

    function failureMessage(removalMessage, loginMessage) {
        return removeServerOnSuccess ? removalMessage : loginMessage
    }

    function fail(message) {
        timeout.stop()
        phase = ""
        pendingCookies = []
        client.setInteractiveCookiePending(false)
        if (removeServerOnSuccess) {
            client.setServerRemovalPending(false)
            client.reportAccountRemovalError(message)
        } else {
            finished(false, message)
        }
    }

    function start(address) {
        if (phase.length || client.interactiveCookiePending)
            return false
        server = address
        timedOut = false
        client.setInteractiveCookiePending(true)
        readCookies(false)
        return true
    }

    function readFailed() {
        fail(verifying
             ? failureMessage(qsTr("Could not verify browser cookie removal. The server was not removed."),
                              qsTr("Could not verify browser cookies were cleared for sign-in."))
             : failureMessage(qsTr("Cannot access browser cookies. Open the sign-in page and try again."),
                              qsTr("Cannot access browser cookies for a fresh sign-in.")))
    }

    function readCookies(verify) {
        verifying = verify
        phase = "waiting"
        timeout.restart()
        if (siteDataManager.ready)
            refreshSiteData()
    }

    function refreshSiteData() {
        phase = "refreshing"
        if (!siteDataManager.updateBrowsingDataInfo())
            readFailed()
    }

    function requestCookieList(count) {
        timeout.stop()
        phase = "reading"
        // Chromium's cookie visitor never reports an empty list in Aurora 5.2.
        if (count === 0) {
            cookiesAvailable([])
            return
        }
        if (!cookieManager.retrieveAllCookies()) {
            readFailed()
            return
        }
        timeout.restart()
    }

    function cookiesAvailable(cookies) {
        if (phase !== "reading")
            return
        if (timedOut) {
            fail(failureMessage(qsTr("Removing browser cookies timed out. The server was not removed."),
                                qsTr("Clearing browser cookies timed out. Please wait and try again.")))
            return
        }
        timeout.stop()
        var pending = []
        var seen = {}
        for (var i = 0; i < cookies.length; ++i) {
            var cookie = cookies[i]
            var url = client.cookieRemovalUrl(server, cookie.domain, cookie.path)
            if (!url.length) {
                if (client.cookieRemovalUrl(server, cookie.domain, "/").length) {
                    fail(failureMessage(qsTr("Could not remove browser cookies. The server was not removed."),
                                        qsTr("Could not clear browser cookies for a fresh sign-in.")))
                    return
                }
                continue
            }
            if (!cookie.name) {
                fail(failureMessage(qsTr("Could not remove browser cookies. The server was not removed."),
                                    qsTr("Could not clear browser cookies for a fresh sign-in.")))
                return
            }
            if (verifying) {
                fail(failureMessage(qsTr("Some browser cookies could not be removed. The server was not removed."),
                                    qsTr("Some browser cookies could not be cleared for sign-in.")))
                return
            }
            var key = url + "\n" + cookie.name
            if (seen[key])
                continue
            seen[key] = true
            pending.push({ "url": url, "name": cookie.name })
        }
        if (verifying) {
            phase = ""
            client.setInteractiveCookiePending(false)
            if (removeServerOnSuccess) {
                client.removeSavedServer(server)
                client.setServerRemovalPending(false)
            } else {
                finished(true, "")
            }
            return
        }
        pendingCookies = pending
        removeNext()
    }

    function removeNext() {
        if (!pendingCookies.length) {
            readCookies(true)
            return
        }
        phase = "deleting"
        var cookie = pendingCookies.shift()
        if (!cookieManager.deleteCookies(cookie.url, cookie.name)) {
            fail(failureMessage(qsTr("Could not remove browser cookies. The server was not removed."),
                                qsTr("Could not clear browser cookies for a fresh sign-in.")))
            return
        }
        timeout.restart()
    }

    Timer {
        id: timeout
        interval: 10000
        onTriggered: {
            controller.timedOut = true
            var message = controller.failureMessage(
                        qsTr("Removing browser cookies timed out. The server was not removed."),
                        qsTr("Clearing browser cookies timed out. Please wait and try again."))
            if (controller.removeServerOnSuccess)
                controller.client.reportAccountRemovalError(message)
            else
                controller.finished(false, message)
        }
    }
    Connections {
        target: controller.siteDataManager || null
        onReadyChanged: {
            if (controller.phase === "waiting" && controller.siteDataManager.ready)
                controller.refreshSiteData()
        }
        onBrowsingDataInfoUpdated: {
            if (controller.phase !== "refreshing")
                return
            controller.phase = "counting"
            if (!controller.siteDataManager.getSiteDataInfo(controller.server))
                controller.readFailed()
        }
        onSiteDataInfoAvailable: {
            if (controller.phase === "counting"
                    && (url === controller.server || url === controller.server + "/"))
                controller.requestCookieList(allCookiesCount)
        }
    }
    Connections {
        target: controller.cookieManager || null
        onAllCookiesAvailable: controller.cookiesAvailable(cookies)
        onCookiesDeleted: {
            if (controller.phase !== "deleting")
                return
            if (controller.timedOut) {
                controller.fail(controller.failureMessage(
                                    qsTr("Removing browser cookies timed out. The server was not removed."),
                                    qsTr("Clearing browser cookies timed out. Please wait and try again.")))
                return
            }
            timeout.stop()
            controller.removeNext()
        }
    }
}
