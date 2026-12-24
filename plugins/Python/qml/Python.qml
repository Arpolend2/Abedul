import QtQuick 2.5
import Sailfish.Silica 1.0

ApplicationWindow {
    allowedOrientations: Orientation.All
    _defaultPageOrientations: Orientation.All
    initialPage: Component {
        Page {
            id: page
            objectName: "pythonInfoPage"
            allowedOrientations: Orientation.All
            SilicaFlickable {
                objectName: "pythonInfoScroll"
                anchors.fill: parent
                contentHeight: content.y + content.height + Theme.paddingLarge
                VerticalScrollDecorator {}
                ShaderEffect {
                    id: backgroundLogo
                    objectName: "backgroundLogo"
                    width: Math.min(page.width, page.height) / 2
                    height: width
                    x: -width * 0.16
                    y: -height * 0.16
                    property variant source: logoImage
                    fragmentShader: "varying highp vec2 qt_TexCoord0;\n"
                                  + "uniform sampler2D source;\n"
                                  + "uniform lowp float qt_Opacity;\n"
                                  + "void main() {\n"
                                  + "    highp float distanceToCorner = (qt_TexCoord0.x + qt_TexCoord0.y) * 0.5;\n"
                                  + "    lowp float fade = mix(1.0, 0.65, smoothstep(0.0, 1.0, distanceToCorner));\n"
                                  + "    gl_FragColor = texture2D(source, qt_TexCoord0) * (0.45 * fade * qt_Opacity);\n"
                                  + "}\n"
                    Image {
                        id: logoImage
                        objectName: "backgroundLogoImage"
                        anchors.fill: parent
                        source: "icons/python-background.png"
                        fillMode: Image.PreserveAspectFit
                        visible: false
                    }
                }
                Text {
                    id: headerLine
                    objectName: "headerLine"
                    visible: false
                    text: "M"
                    font.pixelSize: Theme.fontSizeLarge
                    font.family: Theme.fontFamilyHeading
                }
                PageHeader {
                    id: infoHeader
                    objectName: "infoHeader"
                    wrapMode: Text.Wrap
                    title: qsTr("Run Python blocks in Abedul")
                }
                Column {
                    id: content
                    objectName: "pythonInfoContent"
                    width: parent.width
                    y: Math.max(Math.max(4 * headerLine.implicitHeight,
                                         backgroundLogo.y + backgroundLogo.height + Theme.paddingLarge,
                                         infoHeader.y + infoHeader.height + Theme.paddingLarge) / 1.8,
                                infoHeader.y + infoHeader.height + Theme.paddingLarge)
                    spacing: Theme.paddingLarge
                    SectionHeader {
                        objectName: "aboutSection"
                        text: qsTr("About the plugin")
                    }
                    Label {
                        objectName: "version"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        color: Theme.secondaryColor
                        text: qsTr("Plugin version: %1").arg(Qt.application.version)
                    }
                    Label {
                        objectName: "instructions"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: qsTr("Run Python blocks in Abedul with Ctrl+P.")
                    }
                }
            }
        }
    }
}
