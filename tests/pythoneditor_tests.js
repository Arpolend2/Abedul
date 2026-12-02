const fs = require("fs")
const vm = require("vm")
const assert = require("assert")
const page = fs.readFileSync(process.argv[2], "utf8")
const blocks = fs.readFileSync(process.argv[3], "utf8").replace(/^\.pragma library\s*/, "")
function bodyAfter(marker, from = 0) {
    const start = page.indexOf(marker, from)
    assert(start >= 0, marker)
    const open = page.indexOf("{", start)
    let depth = 1, i = open + 1
    for (; i < page.length && depth; ++i) {
        if (page[i] === "{") ++depth
        if (page[i] === "}") --depth
    }
    assert.strictEqual(depth, 0)
    return page.slice(open + 1, i - 1)
}
const context = { qsTr: x => x, console }
vm.createContext(context)
vm.runInContext(blocks, context)
context.PythonBlocks = { extract: context.extract }
vm.runInContext("function clearPythonHighlight() {" + bodyAfter("function clearPythonHighlight()") + "}", context)
vm.runInContext("function runPythonBlock() {" + bodyAfter("function runPythonBlock()") + "}", context)
vm.runInContext("function compilationChanged() {" + bodyAfter("onCompileInProgressChanged:") + "}", context)
vm.runInContext("function pythonFinished(standardOutput, standardError, error, plots, executed) {"
                + bodyAfter("onFinished:", page.indexOf("target: page.python")) + "}", context)
vm.runInContext("function currentFileChanged() {" + bodyAfter("onCurrentFileChanged:") + "}", context)
vm.runInContext("function editorTextChanged() {"
                + bodyAfter("onTextChanged:", page.indexOf('objectName: "draftEditor"')) + "}", context)
let source = null, navigations = 0, invalidations = 0
context.python = {
    busy: false,
    invalidate() { ++invalidations },
    run(s) { source = s }
}
context.editor = { text: "\\begin{python}\nprint('unsaved')\n\\end{python}",
                   _editor: { cursorPosition: 20 } }
context.currentFile = "main.tex"
context.panes = { sideBySide: true }
context.attachedPdfPage = {}
context.page = context
context.status = 1
context.PageStatus = { Active: 1 }
context.pageStack = { navigateForward() { ++navigations } }
context.pythonWaiting = false
context.pythonFormatting = false
let highlighted = null, highlightClears = 0
context.highlighter = {
    clearPythonHighlight() { highlighted = null; ++highlightClears },
    highlightPythonRange(start, length) { highlighted = [start, length] },
    highlightPythonFocus(start, length) { highlighted = [start, length] }
}
context.closeWolframResult = () => {}
context.aiGeneratorPopup = { close() {} }
context.reversoPopup = { showing: false, reverseDirection: false, close() {} }
context.runPythonBlock()
assert.strictEqual(source, "print('unsaved')\n")
assert.strictEqual(context.editor.text, "\\begin{python}\nprint('unsaved')\n\\end{python}")
assert.strictEqual(context.pendingPythonHighlightStart, context.editor.text.indexOf("print"))
assert.strictEqual(context.pendingPythonHighlightLength, source.length)
assert.strictEqual(context.pythonResultVisible, true)
assert.strictEqual(navigations, 0)
assert.deepStrictEqual(highlighted, [context.editor.text.indexOf("print"), source.length])
context.pythonFinished("", "", "failure", [], false)
assert(highlighted)
context.editorTextChanged()
assert(highlighted)
assert(highlightClears > 0)
context.runPythonBlock()
context.pythonFinished("result\n", "", "", [], true)
assert(highlighted)
context.compileInProgress = true
context.compilationChanged()
assert.strictEqual(context.pythonResultVisible, false)
assert.strictEqual(context.pythonWaiting, false)
assert.strictEqual(highlighted, null)
assert.strictEqual(invalidations, 1)
context.currentFile = "main.typ"
context.editor.text = "```python\nprint(42)\n```"
context.editor._editor.cursorPosition = 15
context.panes.sideBySide = false
context.runPythonBlock()
assert.strictEqual(source, "print(42)\n")
assert.strictEqual(context.pendingPythonHighlightStart, context.editor.text.indexOf("print"))
assert.strictEqual(navigations, 1)
context.pythonWaiting = false
source = null
context.editor._editor.cursorPosition = 0
context.editor.text = "ordinary document"
const beforeInvalid = [context.pythonResultVisible, context.pythonResultText, highlighted, navigations, invalidations]
context.runPythonBlock()
assert.strictEqual(source, null)
assert.deepStrictEqual([context.pythonResultVisible, context.pythonResultText, highlighted, navigations, invalidations], beforeInvalid)
context.currentFile = "main.tex"
for (const text of [
    "ordinary document",
    "\\begin{python}\nprint(42)",
    "\\begin{lstlisting}[language=C]\nint x;\n\\end{lstlisting}"
]) {
    context.editor.text = text
    context.editor._editor.cursorPosition = Math.floor(text.length / 2)
    context.runPythonBlock()
    assert.strictEqual(source, null)
    assert.deepStrictEqual([context.pythonResultVisible, context.pythonResultText, highlighted, navigations, invalidations], beforeInvalid)
}
context.pythonWaiting = false
source = null
context.currentFile = "script.py"
context.editor.text = "print('unsaved standalone')\n"
context.runPythonBlock()
assert.strictEqual(source, context.editor.text)
assert.strictEqual(context.pendingPythonHighlightStart, 0)
assert.strictEqual(context.pendingPythonHighlightLength, context.editor.text.length)
context.pythonFinished("", "", "", [], true)
assert.strictEqual(highlighted, null)
context.currentFileChanged()
assert.strictEqual(highlighted, null)
assert.strictEqual(context.pythonResultVisible, false)
console.log("Python editor integration tests passed")
