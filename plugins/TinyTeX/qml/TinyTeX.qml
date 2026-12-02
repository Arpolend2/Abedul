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
            property bool confirmingClear: false
            property string cacheMessage: ""

            Connections {
                target: cacheController
                onFinished: {
                    page.confirmingClear = false
                    if (ok) {
                        page.cacheMessage = "Кэш зависимостей очищен."
                    } else if (error === "busy") {
                        page.cacheMessage = "Дождитесь окончания компиляции и попробуйте снова."
                    } else if (error === "unauthorized") {
                        page.cacheMessage = "Не удалось подтвердить доступ к службе плагина."
                    } else if (error === "storage") {
                        page.cacheMessage = "Не удалось полностью очистить кэш зависимостей."
                    } else {
                        page.cacheMessage = "Не удалось связаться со службой плагина."
                    }
                }
            }
            SilicaFlickable {
                objectName: "infoScroll"
                anchors.fill: parent
                contentHeight: content.height
                VerticalScrollDecorator {}

                Item {
                    id: content
                    objectName: "infoContent"
                    width: parent.width
                    height: cacheControls.y + cacheControls.height + Theme.paddingLarge

                    PageHeader {
                        id: header
                        title: Qt.locale().name.substring(0, 2) === "ru"
                               ? "Плагин TinyTeX" : "TinyTeX Plugin"
                    }

                    Label {
                        id: description
                        objectName: "description"
                        anchors.top: header.bottom
                        anchors.topMargin: Theme.paddingLarge
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        text: "Плагин для офлайн-компиляции LaTeX-проектов в Abedul."
                        wrapMode: Text.Wrap
                    }

                    Column {
                        id: cacheControls
                        objectName: "cacheControls"
                        anchors.top: instructions.bottom
                        anchors.topMargin: Theme.paddingLarge
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        spacing: Theme.paddingMedium

                        Label {
                            width: parent.width
                            text: "Загруженные зависимости можно удалить. При следующей компиляции они будут скачаны заново."
                            wrapMode: Text.Wrap
                            color: Theme.secondaryColor
                        }

                        Button {
                            objectName: "clearCacheButton"
                            width: Math.min(implicitWidth, parent.width)
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "Очистить кэш зависимостей"
                            visible: !page.confirmingClear
                            enabled: !cacheController.busy
                            onClicked: {
                                page.cacheMessage = ""
                                page.confirmingClear = true
                            }
                        }

                        Label {
                            width: parent.width
                            visible: page.confirmingClear
                            text: "Удалить все загруженные зависимости?"
                            wrapMode: Text.Wrap
                        }

                        Button {
                            objectName: "confirmClearButton"
                            width: Math.min(implicitWidth, parent.width)
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "Удалить"
                            visible: page.confirmingClear
                            enabled: !cacheController.busy
                            onClicked: cacheController.clear()
                        }

                        Button {
                            width: Math.min(implicitWidth, parent.width)
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "Отмена"
                            visible: page.confirmingClear
                            enabled: !cacheController.busy
                            onClicked: page.confirmingClear = false
                        }

                        Label {
                            objectName: "cacheMessage"
                            width: parent.width
                            visible: page.cacheMessage.length > 0
                            text: page.cacheMessage
                            wrapMode: Text.Wrap
                        }
                    }

                    SectionHeader {
                        id: section
                        anchors.top: description.bottom
                        anchors.topMargin: Theme.paddingLarge
                        text: "О плагине"
                    }

                    Label {
                        id: details
                        objectName: "details"
                        anchors.top: section.bottom
                        anchors.topMargin: Theme.paddingLarge
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        text: "Движок: pdfLaTeX\nДистрибутив: TinyTeX-1, TeX Live 2026\nВерсия плагина: 0.1.0\nАрхитектура: ARM64"
                        wrapMode: Text.Wrap
                        color: Theme.secondaryColor
                    }

                    Label {
                        id: instructions
                        objectName: "instructions"
                        anchors.top: details.bottom
                        anchors.topMargin: Theme.paddingLarge
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        text: "Для компиляции откройте локальный проект в Abedul."
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }
}
