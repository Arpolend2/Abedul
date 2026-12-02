const fs = require("fs")
const vm = require("vm")
const assert = require("assert")
const script = fs.readFileSync(process.argv[2], "utf8").replace(/^\.pragma library\s*/, "")
const python = {}
vm.createContext(python)
vm.runInContext(script, python)

function suggest(marked) {
    const position = marked.indexOf("|")
    assert(position >= 0)
    return python.suggest(marked.slice(0, position) + marked.slice(position + 1), position)
}

for (const [prefix, suffix] of [
    ["def", null], ["ret", "urn"], ["impor", "t"], ["asy", "nc"],
    ["prin", "t"], ["enumer", "ate"], ["isinst", "ance"], ["op", "en"]
]) {
    const result = suggest("value = " + prefix + "|")
    assert.strictEqual(result ? result.completion : null, suffix, prefix)
}

for (const [source, suffix] of [
    ["def calculate():\n    pass\ncalcu|", "late"],
    ["class Container:\n    pass\nConta|", "iner"],
    ["result_value = 1\nresult_|", "value"],
    ["first_value, second_value = pairs\nsecond_|", "value"],
    ["import numpy as arraylib\narrayl|", "ib"],
    ["from math import sqrt as square_root\nsquare_|", "root"],
    ["from math import (\n    sqrt as square_root,\n    floor as round_down,\n)\nround_d|", "own"],
    ["def constructor():\n    pass\nconstr|", "uctor"],
    ["\u0434\u0430\u043d\u043d\u044b\u0435 = 3\n\u0434\u0430\u043d|", "\u043d\u044b\u0435"]
]) {
    const result = suggest(source)
    assert(result, source)
    assert.strictEqual(result.completion, suffix, source)
}

for (const source of [
    "# pri|", "value = 'pri|", "value = \"pri|",
    "value = '''first\npri|\nlast'''", "value = \"\"\"first\npri|\nlast\"\"\"",
    "value = r'escaped \\' pri|", "value = f'pri|'", "object.pri|",
    "prin|t", "def unfinished|():\n    pass", "new_name| = 1",
    "text = 'calculation'\ncalcu|", "# calculated = 1\ncalcu|"
]) {
    assert.strictEqual(suggest(source), null, source)
}
assert.strictEqual(suggest("text = '''comment\n'''\npri|").completion, "nt")
assert.strictEqual(suggest("# comment\npri|").completion, "nt")
assert.strictEqual(suggest("value = 1\n  for|").text, "for  in :\n      ")
assert.strictEqual(suggest("\tdef|").text, "def ():\n\t    ")
assert.strictEqual(suggest("class|").text, "class :\n    ")
assert.strictEqual(suggest("  ifmain|").text, "if __name__ == \"__main__\":\n      ")
assert.strictEqual(suggest("  ifmain|").cursorOffset, "if __name__ == \"__main__\":\n      ".length)
assert.strictEqual(suggest("fo|").completion, "r")
assert.strictEqual(suggest("ifm|").completion, "ain")
assert.strictEqual(python.suggest("abc", -1), null)
assert.strictEqual(python.suggest("abc", 4), null)
console.log("Python completion tests passed")
