import QtQuick 2.0
import Sailfish.Silica 1.0

Canvas {
    id: icon
    property color color: Theme.primaryColor
    implicitWidth: Theme.dp(64)
    implicitHeight: Theme.dp(32)
    readonly property var outlines: [
        "M2 4H18C34 4 35 23 23 25C40 27 38 47 20 47H2V45H7V6H2ZM12 6V24H17C28 24 28 6 17 6ZM12 26V45H19C32 45 32 26 19 26Z",
        "M36 15H51V17H46V45H51V47H36V45H41V17H36Z",
        "M53 15H65C77 15 79 29 69 31C81 33 80 47 66 47H53V45H57V17H53ZM61 17V30H65C73 30 73 17 65 17ZM61 32V45H66C76 45 76 32 66 32Z",
        "M80 4H112L113 15H111C110 9 107 6 101 6H99V45H105V47H88V45H94V6H91C85 6 82 9 81 15H79Z",
        "M110 17H140L141 27H139C138 21 135 19 129 19H120V36H127C132 36 133 34 133 30H135V45H133C133 40 132 38 127 38H120V57H130C137 57 139 54 141 48H143L140 59H110V57H115V19H110Z",
        "M143 4H157V6H153L162 21L171 6H166V4H180V6H174L163.5 24L176 45H181V47H165V45H170L160 28L149 45H155V47H140V45H146L158.5 25L147 6H143Z"
    ]
    function trace(context, path) {
        var tokens = path.match(/[A-Z]|[0-9]+(?:\.[0-9]+)?/g)
        var x = 0, y = 0, i = 0
        while (i < tokens.length) {
            var command = tokens[i++]
            if (command === "Z") {
                context.closePath()
            } else if (command === "M" || command === "L") {
                x = Number(tokens[i++])
                y = Number(tokens[i++])
                if (command === "M")
                    context.moveTo(x, y)
                else
                    context.lineTo(x, y)
            } else if (command === "H") {
                x = Number(tokens[i++])
                context.lineTo(x, y)
            } else if (command === "V") {
                y = Number(tokens[i++])
                context.lineTo(x, y)
            } else if (command === "C") {
                var x1 = Number(tokens[i++]), y1 = Number(tokens[i++])
                var x2 = Number(tokens[i++]), y2 = Number(tokens[i++])
                x = Number(tokens[i++])
                y = Number(tokens[i++])
                context.bezierCurveTo(x1, y1, x2, y2, x, y)
            }
        }
    }
    onPaint: {
        var context = getContext("2d")
        context.clearRect(0, 0, width, height)
        var scale = Math.min(width / 182, height / 60)
        context.save()
        context.translate((width - 182 * scale) / 2, (height - 60 * scale) / 2)
        context.scale(scale, scale)
        context.beginPath()
        for (var i = 0; i < outlines.length; ++i)
            trace(context, outlines[i])
        context.fillStyle = color
        context.fill()
        context.restore()
    }
    onColorChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
}
