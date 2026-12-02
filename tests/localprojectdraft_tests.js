const fs = require("fs")
const vm = require("vm")
const assert = require("assert")
const editorQml = fs.readFileSync(process.argv[2], "utf8")
const filesQml = fs.readFileSync(process.argv[3], "utf8")

function extract(source, marker) {
    const start = source.indexOf(marker)
    assert(start >= 0, marker)
    const open = source.indexOf("{", start)
    let depth = 1, i = open + 1
    for (; i < source.length && depth; ++i) {
        if (source[i] === "{") ++depth
        if (source[i] === "}") --depth
    }
    assert.strictEqual(depth, 0)
    return source.slice(open + 1, i - 1)
}

const records = {
    "Paper/old": { standalone: "old draft", last: "old.tex", root: "old.tex", file: "old file" },
    "Keep/id": { standalone: "keep draft", last: "keep.tex", root: "keep.tex", file: "keep file" }
}
let id = "Paper/old", opened = "", lastLookup = ""
const store = {
    error: "", exists: false, text: "", baseKnown: false,
    loadCompileRoot(server, key) { lastLookup = key; return (records[key] || {}).root || "" },
    loadLastFile(server, key) { lastLookup = key; return (records[key] || {}).last || "" },
    load(server, key) {
        lastLookup = key
        this.text = (records[key] || {}).standalone || ""
        this.exists = !!this.text
        return true
    },
    loadFile(server, key) {
        lastLookup = key
        this.text = (records[key] || {}).file || ""
        this.exists = !!this.text
        this.baseKnown = false
        return true
    }
}
const context = {
    qsTr: x => x, localMode: true, projectId: "Paper", draftProjectId: "",
    started: false, offline: false, initialized: false, initialFile: "",
    hasStandaloneDraft: false, lastFileRestored: false, compileRoot: "",
    pageDraftStore: store, localDraftStore: store, draftServer: "abedul-local",
    editor: { text: "" },
    localProjects: {
        error: "", projectDraftId() { return id },
        localFiles() { return [{path: "main.tex"}] }
    },
    documentClient: { openMainProjectSource(name) { opened = name + "/main.tex" } },
    openProjectFile(path) { opened = path },
    console
}
context.page = context
vm.createContext(context)
for (const name of ["initializeEditor", "restoreLastFile"])
    vm.runInContext("function " + name + "() {" + extract(editorQml, "function " + name + "()") + "}", context)
context.initializeEditor()
assert.strictEqual(context.draftProjectId, "Paper/old")
assert.strictEqual(context.editor.text, "old draft")
assert.strictEqual(context.compileRoot, "old.tex")

id = "Paper/new"
context.started = context.initialized = context.hasStandaloneDraft = context.lastFileRestored = false
context.editor.text = ""
opened = ""
context.initializeEditor()
assert.strictEqual(context.draftProjectId, "Paper/new")
assert.strictEqual(context.editor.text, "")
assert.strictEqual(context.compileRoot, "")
assert.strictEqual(opened, "Paper/main.tex")

vm.runInContext("function canChange(path,type,newPath,allowCurrent) {"
                + extract(filesQml, "function canChange(path, type, newPath, allowCurrent)") + "}", context)
context.editorPage = { draftProjectId: "Paper/new", currentFile: "", dirty: false, saveDraft() {} }
assert.strictEqual(context.canChange("main.tex", "doc", "", false), true)
assert.strictEqual(lastLookup, "Paper/new")
context.editorPage.draftProjectId = "Paper/old"
assert.strictEqual(context.canChange("main.tex", "doc", "", false), false)
assert.strictEqual(records["Keep/id"].file, "keep file")
console.log("Local project draft identity integration tests passed")
