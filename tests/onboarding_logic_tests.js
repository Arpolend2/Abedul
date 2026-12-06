var isNode = typeof process !== "undefined" && process.versions && process.versions.node
var path = isNode ? process.argv[2] : WScript.Arguments(0)
var source
if (isNode) {
    source = require("fs").readFileSync(path, "utf8")
} else {
    var file = new ActiveXObject("Scripting.FileSystemObject").OpenTextFile(path, 1)
    source = file.ReadAll()
    file.Close()
}

function check(condition, message) {
    if (!condition) throw new Error(message)
}
function functionBody(name) {
    var start = source.indexOf("    function " + name + "(")
    check(start >= 0, "missing " + name)
    var open = source.indexOf("{", start)
    var depth = 1
    var end = open + 1
    while (depth && end < source.length) {
        if (source.charAt(end) === "{") ++depth
        if (source.charAt(end) === "}") --depth
        ++end
    }
    check(depth === 0, "unclosed " + name)
    return source.substring(open + 1, end - 1)
}
var active = 2
var seen = {}
var fail = false
var disabled = false
var state = {
    hostPage: { status: active },
    ready: false,
    guide: [{ key: "source" }, { key: "missing" }, { key: "files" }],
    pageKey: "editor",
    showing: false,
    eligible: false,
    saveError: false,
    stepIndex: -1,
    targetRect: null,
    PageStatus: { Active: active },
    targetFor: function (index) {
        return index === 1 ? null : { item: { index: index } }
    },
    scrollTo: function () {},
    visibleRect: function (item) { return { x: item.index, y: 1, width: 10, height: 10 } },
    client: {
        onboardingSeen: function (key) { return !!seen[key] },
        onboardingDisabled: function () { return disabled },
        finishOnboarding: function (key) {
            if (fail) return false
            seen[key] = true
            return true
        },
        disableOnboarding: function () {
            if (fail) return false
            disabled = true
            return true
        }
    }
}
state.findStep = new Function("start", "direction", "with (this) {" + functionBody("findStep") + "}")
state.updateGuide = new Function("with (this) {" + functionBody("updateGuide") + "}")
state.finish = new Function("with (this) {" + functionBody("finish") + "}")
state.disableAll = new Function("with (this) {" + functionBody("disableAll") + "}")
state.closeWithoutSaving = new Function("with (this) {" + functionBody("closeWithoutSaving") + "}")
state.updateGuide()
check(!state.showing, "not ready must not open onboarding")
state.ready = true
state.hostPage.status = 0
state.updateGuide()
check(!state.showing, "inactive page must not open onboarding")
state.hostPage.status = active
state.updateGuide()
check(state.showing, "first visit must show onboarding")
check(state.stepIndex === 0, "first available target selected")
check(state.findStep(1, 1) && state.stepIndex === 2, "missing target skipped")
check(state.findStep(1, -1) && state.stepIndex === 0, "back skips missing target")
state.closeWithoutSaving()
check(state.showing, "closing without saving must be available only after an error")
fail = true
state.finish()
check(state.showing && state.saveError && !seen.editor, "failed save must remain visible")
state.closeWithoutSaving()
check(!state.showing && !seen.editor, "close without saving must not mark the page seen")
state.hostPage.status = 0
state.updateGuide()
state.hostPage.status = active
state.updateGuide()
check(state.showing && !state.saveError, "reopening the page must show the guide again")
fail = false
state.finish()
check(!state.showing && seen.editor && !state.saveError, "skip must persist the current page")
state.updateGuide()
check(!state.showing, "revisiting a completed page must not show onboarding")
state.pageKey = "settings"
state.updateGuide()
check(state.showing && !seen.settings, "another page must still show onboarding")
fail = true
state.disableAll()
check(state.saveError && state.showing && !disabled, "failed global disable must be reported")
fail = false
state.disableAll()
check(disabled && !state.showing && seen.editor && !seen.settings, "global disable preserves page history")
state.pageKey = "login"
state.updateGuide()
check(!state.showing, "global disable suppresses other pages")
if (isNode) console.log("Onboarding logic tests passed")
else WScript.Echo("Onboarding logic tests passed")
