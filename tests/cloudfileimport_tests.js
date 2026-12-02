const fs = require("fs")
const vm = require("vm")
const assert = require("assert")
const source = fs.readFileSync(process.argv[2], "utf8")

function bodyAfter(marker) {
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

function scenario() {
    const results = []
    const context = {
        qsTr: text => text,
        initialImportPending: false,
        initialImportActive: true,
        initialImportUploaded: false,
        initialImportPage: {
            cloudProjectFileImportFinished(ok, error, path) { results.push([ok, error, path || ""]) }
        },
        initialImport: null,
        uploadCurrent: { name: "selected.tex", url: "file:///selected.tex" },
        uploadQueue: [],
        externalError: "",
        directory: "/",
        ownsFiles: true,
        pendingFileOperation: null,
        overleafClient: {
            sourceBusy: false, filesBusy: false, filesError: "", sourceError: "",
            projectFiles: []
        },
        draftStore: { error: "" },
        editorPage: {
            currentFile: "/main.tex",
            fileOperationFinished() {},
            finishFileOperationSave() { return true }
        },
        uploadTimer: { restart() {} },
        joinPath(dir, name) { return (dir === "/" ? "/" : dir + "/") + name },
        uploadSelected(files) { this.uploaded = files },
        canChange() { return true },
        runPendingFileOperation() { throw Error("Unexpected upload after failed draft protection") }
    }
    context.uploadSelected = files => { context.uploaded = files }
    context.page = context
    vm.createContext(context)
    vm.runInContext("function finishInitialImport(success,message,importedPath) {" +
        bodyAfter("function finishInitialImport(success, message, importedPath)") + "}", context)
    vm.runInContext("function uniqueInitialImportName(name) {" +
        bodyAfter("function uniqueInitialImportName(name)") + "}", context)
    vm.runInContext("function startInitialImport() {" +
        bodyAfter("function startInitialImport()") + "}", context)
    vm.runInContext("function runPendingFileOperation() {" +
        bodyAfter("function runPendingFileOperation()") + "}", context)
    vm.runInContext("function overwriteRequested(path,type,entityId) {" +
        bodyAfter("onProjectFileOverwriteRequested:") + "}", context)
    vm.runInContext("function sourceSaved(path,text) {" + bodyAfter("onSourceSaved:") + "}", context)
    vm.runInContext("function operationFinished(action,path,type,newPath) {" +
        bodyAfter("onProjectFileOperationFinished:") + "}", context)
    return { context, results }
}

{
    const { context, results } = scenario()
    context.operationFinished("upload", "/", "folder", "")
    assert.deepStrictEqual(results, [[true, "", "/selected.tex"]])
    assert.strictEqual(context.initialImportUploaded, true)
    context.finishInitialImport(false, "duplicate")
    assert.strictEqual(results.length, 1)
}

{
    const { context, results } = scenario()
    context.pendingFileOperation = { currentFile: "/main.tex" }
    context.sourceSaved("/other.tex", "changed")
    assert.strictEqual(results.length, 1)
    assert.strictEqual(results[0][0], false)
    assert(results[0][1].includes("changed while saving"))
    assert.strictEqual(context.pendingFileOperation, null)
}

{
    const { context, results } = scenario()
    context.pendingFileOperation = { currentFile: "/main.tex", path: "/main.tex", type: "doc", newPath: "" }
    context.canChange = () => { context.externalError = "Draft was kept"; return false }
    context.sourceSaved("/main.tex", "saved")
    assert.deepStrictEqual(results, [[false, "Draft was kept", ""]])
    assert.strictEqual(context.pendingFileOperation, null)
}

{
    const { context, results } = scenario()
    context.initialImportPending = true
    context.initialImportActive = false
    context.overleafClient.filesError = "Cannot read project"
    context.startInitialImport()
    assert.deepStrictEqual(results, [[false, "Cannot read project", ""]])
}

{
    const { context } = scenario()
    context.initialImportPending = true
    context.initialImportActive = false
    context.initialImport = { name: "script.py", url: "file:///script.py", noOverwrite: true }
    context.overleafClient.projectFiles = [
        { path: "/script.py" }, { path: "/script (2).py" }
    ]
    context.startInitialImport()
    assert.strictEqual(context.initialImport.name, "script (3).py")
    assert.strictEqual(context.uploaded[0].name, "script (3).py")
}

{
    const { context, results } = scenario()
    context.initialImport = { name: "script (3).py", noOverwrite: true }
    context.uploadCurrent = { name: "script (3).py", url: "file:///script.py" }
    context.pendingFileOperation = {
        action: "upload", path: "/script (3).py", url: "file:///script.py"
    }
    context.projectId = "project"
    context.overleafClient.uploadProjectFileAs = (...args) => { context.uploadArgs = args }
    context.runPendingFileOperation()
    assert.deepStrictEqual(Array.from(context.uploadArgs),
        ["project", "/", "file:///script.py", "script (3).py"])
    context.overwriteRequested("/script (3).py", "file", "existing")
    assert.strictEqual(results.length, 1)
    assert.strictEqual(results[0][0], false)
    assert(results[0][1].includes("already exists"))
}

console.log("Initial cloud file import tests passed")
