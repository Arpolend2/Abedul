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

            function isRussian() {
                return Qt.locale().name.substring(0, 2) === "ru"
            }

            function openClearCacheDialog() {
                pageStack.push(clearCacheDialog)
            }

            function formatBytes(bytes) {
                var value = Number(bytes)
                var units = isRussian() ? ["Б", "КиБ", "МиБ"] : ["B", "KiB", "MiB"]
                var unit = 0
                while (value >= 1024 && unit < units.length - 1) {
                    value /= 1024
                    unit++
                }
                return value.toLocaleString(Qt.locale(), "f", unit === 0 ? 0 : 1) + " " + units[unit]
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
                        contentHeight: Math.max(cacheDialogContent.implicitHeight,
                                                clearCacheDialogHeader.y + clearCacheDialogHeader.height,
                                                clearCachePrompt.y + clearCachePrompt.height)
                        VerticalScrollDecorator {}
                        Column {
                            id: cacheDialogContent
                            objectName: "cacheDialogContent"
                            width: parent.width
                            DialogHeader {
                                id: clearCacheDialogHeader
                                title: page.isRussian() ? "Очистить кэш пакетов?" : "Clear package cache?"
                                acceptText: page.isRussian() ? "Удалить" : "Clear"
                            }
                            Label {
                                id: clearCachePrompt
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
                    if (ok) {
                        page.cacheMessage = page.isRussian()
                                ? "Кэш очищен. Освобождено " + amount + "."
                                : "Cache cleared. " + amount + " freed."
                    } else if (error === "busy") {
                        page.cacheMessage = page.isRussian()
                                ? "Служба занята. Дождитесь окончания операции и попробуйте снова."
                                : "The service is busy. Wait for it to finish and try again."
                    } else if (error === "unauthorized") {
                        page.cacheMessage = page.isRussian()
                                ? "Не удалось подтвердить доступ к службе плагина."
                                : "Could not authenticate access to the plugin service."
                    } else if (error === "storage") {
                        page.cacheMessage = page.isRussian()
                                ? "Не удалось полностью очистить кэш. Освобождено " + amount + "."
                                : "Could not fully clear the cache. " + amount + " freed."
                    } else {
                        page.cacheMessage = page.isRussian()
                                ? "Не удалось связаться со службой плагина."
                                : "Could not contact the plugin service."
                    }
                }
            }

            SilicaFlickable {
                objectName: "infoScroll"
                anchors.fill: parent
                contentHeight: infoColumn.height
                VerticalScrollDecorator {}
                Item {
                    id: infoColumn
                    objectName: "infoContent"
                    width: parent.width
                    height: offlineLabel.y + offlineLabel.height + Theme.paddingLarge
                    PageHeader { id: header; title: "Плагин Typst" }
                    Label {
                        id: descriptionLabel
                        objectName: "description"
                        anchors.top: header.bottom
                        anchors.topMargin: Theme.paddingLarge
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: "Офлайн-компиляция Typst в PDF для Abedul."
                    }
                    Label {
                        id: statusLabel
                        objectName: "status"
                        anchors.top: descriptionLabel.bottom
                        anchors.topMargin: Theme.paddingLarge
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: runtimeReady ? "Typst " + runtimeVersion + " готов к работе."
                                           : "Компилятор недоступен: " + runtimeReason
                        color: runtimeReady ? Theme.highlightColor : Theme.errorColor
                    }
                    Label {
                        id: instructionsLabel
                        objectName: "instructions"
                        anchors.top: statusLabel.bottom
                        anchors.topMargin: Theme.paddingLarge
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: "Откройте Abedul → Проекты на устройстве → Typst. " +
                              "Создайте проект с файлом main.typ и нажмите «Компилировать»."
                    }
                    Column {
                        id: cacheControls
                        objectName: "cacheControls"
                        anchors.top: instructionsLabel.bottom
                        anchors.topMargin: Theme.paddingLarge
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        spacing: Theme.paddingMedium

                        Label {
                            objectName: "cacheDescription"
                            width: parent.width
                            wrapMode: Text.Wrap
                            text: page.isRussian()
                                    ? "Загруженные пакеты @preview хранятся здесь. Их можно удалить; при следующей компиляции они будут скачаны заново."
                                    : "Downloaded @preview packages are stored here. Clear them to free space; they will be downloaded again when needed."
                            color: Theme.secondaryColor
                        }
                        Button {
                            objectName: "clearCacheButton"
                            width: Math.min(implicitWidth, parent.width)
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: page.isRussian() ? "Очистить кэш пакетов" : "Clear package cache"
                            enabled: !cacheController.busy
                            onClicked: page.openClearCacheDialog()
                        }
                        Label {
                            objectName: "cacheMessage"
                            width: parent.width
                            visible: page.cacheMessage.length > 0
                            wrapMode: Text.Wrap
                            text: page.cacheMessage
                        }
                    }
                    Label {
                        id: offlineLabel
                        objectName: "offline"
                        anchors.top: cacheControls.bottom
                        anchors.topMargin: Theme.paddingLarge
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: "Недостающие пакеты @preview скачиваются автоматически. Первое скачивание требует интернета; " +
                              "файлы проекта и шрифты добавьте в проект."
                        color: Theme.secondaryColor
                    }
                }
            }
        }
    }
}
