pragma Singleton
import QtQuick 2.0
QtObject {
    property real paddingSmall: 8
    property real horizontalPageMargin: 16
    property real iconSizeLarge: 64
    property real buttonWidthMedium: 160
    property real fontSizeSmall: 16
    property color secondaryColor: "gray"
    function dp(value) { return value }
}
