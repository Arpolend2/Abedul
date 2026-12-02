import QtQuick 2.0
import Abedul 1.0

QtObject {
    id: completion
    property string text: ""
    property int cursor: 0
    property string file: ""
    property bool active: false
    property var snapshot: null
    property var replacement: null
    property string display: ""
    readonly property var suggestion: display.length
        ? ({ doi: true, ready: !!replacement, completion: "", display: "  " + display }) : null
    property DoiClient client: DoiClient {
        onChanged: {
            if (!completion.snapshot || busy)
                return
            if (error.length) {
                completion.display = ""
                completion.replacement = null
            } else if (bibtex.length && completion.current()) {
                var saved = completion.snapshot
                var document = saved.text.substring(0, saved.start) + saved.text.substring(saved.end)
                var result = prepareInsertion(bibtex, document, saved.start)
                if (!result.text)
                    return
                result.start = saved.start
                result.end = saved.end
                completion.replacement = result
                completion.display = preview(bibtex)
                    + (result.renamed ? " (" + qsTr("Citation key: %1").arg(result.key) + ")" : "")
            }
        }
    }
    property Timer debounce: Timer {
        interval: 500
        onTriggered: {
            var candidate = completion.client.doiAtCursor(completion.text, completion.cursor)
            if (!completion.active || !candidate.doi)
                return
            completion.snapshot = {
                text: completion.text, cursor: completion.cursor, file: completion.file,
                start: candidate.start, end: candidate.end
            }
            completion.client.request(candidate.doi)
        }
    }
    function current() {
        return active && snapshot && text === snapshot.text && cursor === snapshot.cursor && file === snapshot.file
    }
    function reset() {
        debounce.stop()
        snapshot = null
        replacement = null
        display = ""
        client.cancel()
        if (active && client.doiAtCursor(text, cursor).doi)
            debounce.restart()
    }
    function insertion() {
        return current() ? replacement : null
    }
    onTextChanged: reset()
    onCursorChanged: reset()
    onFileChanged: reset()
    onActiveChanged: reset()
    Component.onDestruction: client.cancel()
}
