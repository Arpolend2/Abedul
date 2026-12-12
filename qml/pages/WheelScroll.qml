import QtQuick 2.0
import Sailfish.Silica 1.0

MouseArea {
    property var flickable
    property bool controlWheelZoom: false
    property bool trackPointer: false
    signal zoomRequested(int direction)
    signal pointerEntered()
    signal pointerMoved(real x, real y)
    signal pointerLeft()
    signal wheelProcessed(real delta, bool zoom, real before, real after)

    anchors.fill: parent
    z: 100
    acceptedButtons: Qt.NoButton
    hoverEnabled: trackPointer
    onEntered: {
        pointerEntered()
        pointerMoved(mouseX, mouseY)
    }
    onPositionChanged: {
        if (trackPointer && containsMouse)
            pointerMoved(mouse.x, mouse.y)
    }
    onExited: pointerLeft()

    function moveWheel(delta) {
        var minimum = flickable.originY
        var maximum = minimum + Math.max(0, flickable.contentHeight - flickable.height)
        flickable.cancelFlick()
        flickable.contentY = Math.max(minimum,
                                      Math.min(maximum, flickable.contentY - delta))
    }
    function processWheel(angleDelta, pixelDelta, modifiers) {
        if (!enabled || !visible || !flickable)
            return false
        var delta = pixelDelta !== 0 ? pixelDelta : angleDelta * Theme.itemSizeSmall / 120
        if (delta === 0)
            return false
        if (controlWheelZoom && (modifiers & Qt.ControlModifier)) {
            zoomRequested(delta > 0 ? 1 : -1)
            wheelProcessed(delta, true, flickable.contentY, flickable.contentY)
            return true
        }
        var before = flickable.contentY
        moveWheel(delta)
        wheelProcessed(delta, false, before, flickable.contentY)
        return true
    }
    onWheel: {
        wheel.accepted = processWheel(wheel.angleDelta.y, wheel.pixelDelta.y, wheel.modifiers)
    }
}
