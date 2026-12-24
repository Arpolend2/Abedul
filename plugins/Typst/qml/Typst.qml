import QtQuick 2.0
import Sailfish.Silica 1.0

ApplicationWindow {
    allowedOrientations: Orientation.All
    _defaultPageOrientations: Orientation.All
    initialPage: Component {
        Page {
            id: page
            objectName: "infoPage"
            allowedOrientations: Orientation.All
            property string cacheMessage: ""

            function isRussian() { return Qt.locale().name.substring(0, 2) === "ru" }
            function formatBytes(bytes) {
                var value = Number(bytes)
                var units = isRussian() ? ["Б", "КиБ", "МиБ", "ГиБ"] : ["B", "KiB", "MiB", "GiB"]
                var unit = 0
                while (value >= 1024 && unit < units.length - 1) {
                    value /= 1024
                    unit++
                }
                return value.toLocaleString(Qt.locale(), "f", unit === 0 ? 0 : 1) + " " + units[unit]
            }
            function openClearCacheDialog() {
                if (!cacheController.busy)
                    pageStack.push(clearCacheDialog)
            }
            onStatusChanged: if (status === PageStatus.Active) cacheController.refreshSize()
            Timer {
                interval: 5000
                repeat: true
                running: page.status === PageStatus.Active && !cacheController.busy && !cacheController.sizeLoading
                onTriggered: cacheController.refreshSize()
            }

            Component {
                id: clearCacheDialog
                Dialog {
                    objectName: "clearCacheDialog"
                    allowedOrientations: Orientation.All
                    canAccept: !cacheController.busy
                    onAccepted: {
                        page.cacheMessage = ""
                        cacheController.clear()
                    }
                    SilicaFlickable {
                        objectName: "cacheDialogScroll"
                        anchors.fill: parent
                        contentHeight: dialogColumn.implicitHeight + Theme.paddingLarge
                        VerticalScrollDecorator {}
                        Column {
                            id: dialogColumn
                            width: parent.width
                            spacing: Theme.paddingLarge
                            DialogHeader {
                                title: page.isRussian() ? "Очистить кэш пакетов?" : "Clear package cache?"
                                acceptText: page.isRussian() ? "Удалить" : "Clear"
                            }
                            Label {
                                objectName: "clearCachePrompt"
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                wrapMode: Text.Wrap
                                text: page.isRussian()
                                      ? "Удалить сохранённые пакеты Typst? Проекты и установленный компилятор не будут затронуты."
                                      : "Remove cached Typst packages? Projects and the installed compiler will not be affected."
                            }
                        }
                    }
                }
            }
            Connections {
                target: cacheController
                onFinished: {
                    var amount = page.formatBytes(bytesFreed)
                    if (ok)
                        page.cacheMessage = page.isRussian() ? "Кэш очищен. Освобождено " + amount + "." : "Cache cleared. " + amount + " freed."
                    else if (error === "busy")
                        page.cacheMessage = page.isRussian() ? "Служба занята. Дождитесь окончания операции и попробуйте снова." : "The service is busy. Wait for it to finish and try again."
                    else if (error === "unauthorized")
                        page.cacheMessage = page.isRussian() ? "Не удалось подтвердить доступ к службе плагина." : "Could not authenticate access to the plugin service."
                    else if (error === "storage")
                        page.cacheMessage = page.isRussian() ? "Не удалось полностью очистить кэш. Освобождено " + amount + "." : "Could not fully clear the cache. " + amount + " freed."
                    else
                        page.cacheMessage = page.isRussian() ? "Не удалось связаться со службой плагина." : "Could not contact the plugin service."
                    cacheController.refreshSize()
                }
            }
            SilicaFlickable {
                objectName: "infoScroll"
                anchors.fill: parent
                contentHeight: content.y + content.height + Theme.paddingLarge
                PullDownMenu {
                    MenuItem {
                        objectName: "clearCacheMenuItem"
                        text: page.isRussian() ? "Очистить кэш" : "Clear cache"
                        enabled: !cacheController.busy
                        onClicked: page.openClearCacheDialog()
                    }
                }
                VerticalScrollDecorator {}
                ShaderEffect {
                    id: backgroundLogo
                    objectName: "backgroundLogo"
                    width: Math.min(page.width, page.height) / 2
                    height: logoImage.implicitWidth > 0 ? width * logoImage.implicitHeight / logoImage.implicitWidth : 0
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
                        source: "icons/typst-background.png"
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
                    title: page.isRussian() ? "Офлайн компиляция Typst в PDF для Abedul"
                                            : "Offline Typst-to-PDF compilation for Abedul"
                }
                Column {
                    id: content
                    objectName: "infoContent"
                    width: parent.width
                    y: Math.max(Math.max(4 * headerLine.implicitHeight,
                                         backgroundLogo.y + backgroundLogo.height + Theme.paddingLarge,
                                         infoHeader.y + infoHeader.height + Theme.paddingLarge) / 1.8,
                                infoHeader.y + infoHeader.height + Theme.paddingLarge)
                    spacing: Theme.paddingLarge
                    SectionHeader { text: page.isRussian() ? "О плагине" : "About the plugin" }
                    Label {
                        objectName: "status"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: runtimeReady ? (page.isRussian() ? "Typst " + runtimeVersion + " готов к работе." : "Typst " + runtimeVersion + " is ready.")
                                           : (page.isRussian() ? "Компилятор недоступен: " : "Compiler unavailable: ") + runtimeReason
                        color: runtimeReady ? Theme.highlightColor : Theme.errorColor
                    }
                    Label {
                        objectName: "pluginVersion"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        color: Theme.secondaryColor
                        text: (page.isRussian() ? "Версия плагина: " : "Plugin version: ") + Qt.application.version
                    }
                    Label {
                        objectName: "instructions"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: page.isRussian() ? "Откройте Abedul → Проекты на устройстве → Typst. Создайте проект с файлом main.typ и нажмите «Компилировать»."
                                               : "Open Abedul → Projects on device → Typst. Create a project with main.typ and select Compile."
                    }
                    SectionHeader { text: page.isRussian() ? "Кэш" : "Cache" }
                    Label {
                        objectName: "cacheSize"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: (page.isRussian() ? "Размер кэша: " : "Cache size: ")
                              + (cacheController.sizeLoading ? (page.isRussian() ? "подсчёт…" : "calculating…")
                                 : cacheController.cacheSize < 0 ? (page.isRussian() ? "недоступен" : "unavailable")
                                 : page.formatBytes(cacheController.cacheSize))
                    }
                    Label {
                        objectName: "cacheDescription"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        color: Theme.secondaryColor
                        text: page.isRussian() ? "Загруженные пакеты @preview можно удалить через меню. При необходимости они будут скачаны снова."
                                               : "Downloaded @preview packages can be cleared from the menu and downloaded again when needed."
                    }
                    Label {
                        objectName: "offline"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        color: Theme.secondaryColor
                        text: page.isRussian() ? "Первое скачивание пакетов требует интернета; файлы проекта и шрифты добавьте в проект."
                                               : "Downloading packages requires Internet access; add project files and fonts to the project."
                    }
                    Label {
                        objectName: "cacheMessage"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        visible: text.length > 0
                        height: visible ? implicitHeight : 0
                        wrapMode: Text.Wrap
                        text: page.cacheMessage
                    }
                }
            }
        }
    }
}
