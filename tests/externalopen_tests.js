const fs = require("fs")
const vm = require("vm")
const assert = require("assert")
const page = fs.readFileSync(process.argv[2], "utf8")
function bodyAfter(marker) {
    const start = page.indexOf(marker)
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
vm.runInContext("function processExternalRequest() {" + bodyAfter("function processExternalRequest()") + "}", context)
vm.runInContext("function saveOpenDrafts() {" + bodyAfter("function saveOpenDrafts()") + "}", context)
let queue = [], opened = [], errors = [], imports = [], saved = 0, failSave = false
const editor = { dirty: true, saveDraft() { ++saved; this.dirty = failSave } }
context.externalRequestActive = false
context.appWindow = { externalRequestFinished() {} }
context.openRequests = {
    get pending() { return queue.length > 0 },
    take() { return queue.shift() }
}
context.externalOpenTimer = { restart() {} }
context.showExternalError = message => errors.push(message)
context.localProjects = {
    error: "bad file",
    externalDocumentInfo(url) {
        const extension = url.split(".").pop()
        return extension === "invalid" ? {} : {
            name: url, extension, url,
            text: extension === "py" ? "print('external')" : undefined
        }
    },
    importExternalDocument(url) {
        assert(!url.endsWith(".tex") && !url.endsWith(".py"),
               "TeX and Python must be routed to destination selection")
        imports.push(url)
        return { project: url + "-project", file: url }
    }
}
context.overleafClient = { coverEditor: editor }
context.Qt = { resolvedUrl: url => url }
context.PageStackAction = { Immediate: 0 }
context.pageStack = {
    busy: false,
    currentPage: {},
    find(fn) { fn(editor) },
    nextPage() { return null },
    push(url, properties) {
        if (url.endsWith("ExternalTexPage.qml")) {
            opened.push({ type: "tex", properties })
            return {}
        }
        if (url.endsWith("ExternalPythonPage.qml")) {
            opened.push({ type: "python", properties })
            return {}
        }
        return { openProject(project, file, cursorPosition) {
            opened.push({ type: "local", project, file, cursorPosition })
        } }
    }
}
queue = ["one.typ", "two.py"]
failSave = true
context.processExternalRequest()
assert.strictEqual(queue.length, 2)
assert.strictEqual(opened.length, 0)
assert(errors[0].includes("draft"))
failSave = false
context.processExternalRequest()
context.processExternalRequest()
assert.deepStrictEqual(opened.map(x => x.type), ["local", "python"])
assert.strictEqual(opened[0].file, "one.typ")
assert.strictEqual(opened[1].properties.document.text, "print('external')")
assert.strictEqual(saved, 2)
assert.deepStrictEqual(imports, ["one.typ"])
context.externalRequestActive = false
queue = ["broken.invalid", "three.tex", "four.py"]
context.processExternalRequest()
assert.strictEqual(errors[1], "bad file")
context.processExternalRequest()
assert.strictEqual(opened[2].type, "tex")
assert.strictEqual(opened[2].properties.document.url, "three.tex")
assert.strictEqual(opened[2].properties.editorPage, editor)
context.processExternalRequest()
assert.deepStrictEqual(queue, ["four.py"])
context.externalRequestActive = false
context.processExternalRequest()
assert.strictEqual(opened[3].type, "python")
assert.strictEqual(opened[3].properties.document.name, "four.py")
console.log("External open queue integration tests passed")
