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
                        contentHeight: dialogColumn.height + Theme.paddingLarge
                        VerticalScrollDecorator {}
                        Column {
                            id: dialogColumn
                            width: parent.width
                            spacing: Theme.paddingLarge
                            DialogHeader {
                                title: page.isRussian() ? "Очистить кэш зависимостей?" : "Clear dependency cache?"
                                acceptText: page.isRussian() ? "Удалить" : "Clear"
                            }
                            Label {
                                objectName: "clearCachePrompt"
                                x: Theme.horizontalPageMargin
                                width: parent.width - 2 * x
                                wrapMode: Text.Wrap
                                text: page.isRussian()
                                      ? "Удалить загруженные зависимости? Проекты и встроенный TinyTeX не будут затронуты."
                                      : "Remove downloaded dependencies? Projects and the bundled TinyTeX will not be affected."
                            }
                        }
                    }
                }
            }
            Connections {
                target: cacheController
                onFinished: {
                    if (ok)
                        page.cacheMessage = page.isRussian() ? "Кэш зависимостей очищен." : "Dependency cache cleared."
                    else if (error === "busy")
                        page.cacheMessage = page.isRussian() ? "Дождитесь окончания компиляции и попробуйте снова." : "Wait for compilation to finish and try again."
                    else if (error === "unauthorized")
                        page.cacheMessage = page.isRussian() ? "Не удалось подтвердить доступ к службе плагина." : "Could not authenticate access to the plugin service."
                    else if (error === "storage")
                        page.cacheMessage = page.isRussian() ? "Не удалось полностью очистить кэш зависимостей." : "Could not fully clear the dependency cache."
                    else
                        page.cacheMessage = page.isRussian() ? "Не удалось связаться со службой плагина." : "Could not contact the plugin service."
                    cacheController.refreshSize()
                }
            }
            SilicaFlickable {
                objectName: "infoScroll"
                anchors.fill: parent
                contentHeight: content.height + Theme.paddingLarge
                PullDownMenu {
                    MenuItem {
                        objectName: "clearCacheMenuItem"
                        text: page.isRussian() ? "Очистить кэш" : "Clear cache"
                        enabled: !cacheController.busy
                        onClicked: page.openClearCacheDialog()
                    }
                }
                VerticalScrollDecorator {}
                Column {
                    id: content
                    objectName: "infoContent"
                    width: parent.width
                    spacing: Theme.paddingLarge
                    PageHeader { title: page.isRussian() ? "Плагин TinyTeX" : "TinyTeX Plugin" }
                    Label {
                        objectName: "description"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: page.isRussian() ? "Офлайн-компиляция LaTeX-проектов в Abedul." : "Offline compilation of LaTeX projects in Abedul."
                    }
                    SectionHeader { text: page.isRussian() ? "О плагине" : "About the plugin" }
                    Label {
                        objectName: "details"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        color: Theme.secondaryColor
                        text: page.isRussian() ? "Движок: pdfLaTeX\nДистрибутив: TinyTeX-1, TeX Live 2026\nВерсия плагина: 0.1.0"
                                               : "Engine: pdfLaTeX\nDistribution: TinyTeX-1, TeX Live 2026\nPlugin version: 0.1.0"
                    }
                    Label {
                        objectName: "instructions"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        text: page.isRussian() ? "Для компиляции откройте локальный проект в Abedul." : "Open a local project in Abedul to compile it."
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
                        text: page.isRussian() ? "Загруженные зависимости можно удалить через меню. При необходимости они будут скачаны снова."
                                               : "Downloaded dependencies can be cleared from the menu and downloaded again when needed."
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
