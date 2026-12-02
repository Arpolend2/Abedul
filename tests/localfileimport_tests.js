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
for (const name of ["finishInitialImport", "nextImport", "performImport", "joinPath", "affectsFile"]) {
    vm.runInContext(`function ${name}() {}`, context)
}
vm.runInContext("function finishInitialImport(success,error) {" + bodyAfter("function finishInitialImport(success, error)") + "}", context)
vm.runInContext("function nextImport() {" + bodyAfter("function nextImport()") + "}", context)
vm.runInContext("function performImport(overwrite) {" + bodyAfter("function performImport(overwrite)") + "}", context)
vm.runInContext("function joinPath(dir,name) {" + bodyAfter("function joinPath(dir, name)") + "}", context)
vm.runInContext("function affectsFile(path,type,file) {" + bodyAfter("function affectsFile(path, type, file)") + "}", context)
let results = [], imports = 0, existing = null, shouldFail = false
context.initialImportPage = { localProjectFileImportFinished(ok, error) { results.push([ok, error]) } }
context.initialImportPending = true
context.importQueue = [{ name: "paper.tex", url: "file:///paper.tex" }]
context.importCurrent = null
context.projectId = "project"
context.directory = ""
context.editorPage = { currentFile: "main.tex" }
context.findFile = () => existing
context.prepareMutation = () => true
context.reloadFiles = () => {}
context.importTimer = { restart() {} }
context.pageStack = { push() {} }
context.replaceDialog = {}
context.localProjects = { error: "copy error", importLocalFile() { ++imports; return !shouldFail } }
context.nextImport()
assert.strictEqual(imports, 1)
assert.deepStrictEqual(results, [[true, ""]])
context.finishInitialImport(false, "duplicate")
assert.strictEqual(results.length, 1)
context.initialImportPending = true
context.importQueue = [{ name: "paper.tex", url: "file:///paper.tex" }]
shouldFail = true
context.nextImport()
assert.deepStrictEqual(results[1], [false, "copy error"])
context.initialImportPending = true
context.importQueue = [{ name: "paper.tex", url: "file:///paper.tex" }]
existing = { type: "folder" }
context.nextImport()
assert.strictEqual(results[2][0], false)
assert(results[2][1].includes("folder"))
context.initialImportPending = false
context.importQueue = [{ name: "paper.tex", url: "file:///paper.tex" }]
context.nextImport()
assert.strictEqual(results.length, 3)
console.log("Initial local file import tests passed")
