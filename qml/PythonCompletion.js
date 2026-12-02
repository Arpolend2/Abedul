.pragma library

var identifierStart = /[A-Za-z_\u00c0-\u02ff\u0370-\u1fff\u3040-\u30ff\u3400-\u9fff\uac00-\ud7a3]/
var identifierPart = /[A-Za-z_0-9\u00c0-\u02ff\u0370-\u1fff\u3040-\u30ff\u3400-\u9fff\uac00-\ud7a3]/
var identifier = "[A-Za-z_\\u00c0-\\u02ff\\u0370-\\u1fff\\u3040-\\u30ff\\u3400-\\u9fff\\uac00-\\ud7a3][A-Za-z_0-9\\u00c0-\\u02ff\\u0370-\\u1fff\\u3040-\\u30ff\\u3400-\\u9fff\\uac00-\\ud7a3]*"

var keywords = [
    "False", "None", "True", "and", "as", "assert", "async", "await", "break",
    "class", "continue", "def", "del", "elif", "else", "except", "finally",
    "for", "from", "global", "if", "import", "in", "is", "lambda", "nonlocal",
    "not", "or", "pass", "raise", "return", "try", "while", "with", "yield"
]
var builtins = [
    "abs", "all", "any", "ascii", "bin", "bool", "breakpoint", "bytearray", "bytes",
    "callable", "chr", "classmethod", "compile", "complex", "delattr", "dict", "dir",
    "divmod", "enumerate", "eval", "exec", "filter", "float", "format", "frozenset",
    "getattr", "globals", "hasattr", "hash", "help", "hex", "id", "input", "int",
    "isinstance", "issubclass", "iter", "len", "list", "locals", "map", "max",
    "memoryview", "min", "next", "object", "oct", "open", "ord", "pow", "print",
    "property", "range", "repr", "reversed", "round", "set", "setattr", "slice",
    "sorted", "staticmethod", "str", "sum", "super", "tuple", "type", "vars", "zip"
]

function mask(text) {
    var result = []
    var state = "code"
    var quote = ""
    var start = 0
    for (var i = 0; i < text.length; ++i) {
        var ch = text.charAt(i)
        if (state === "code") {
            if (ch === "#") {
                result.push(text.substring(start, i))
                start = i
                state = "comment"
            } else if (ch === "'" || ch === "\"") {
                result.push(text.substring(start, i))
                start = i
                quote = ch
                state = text.substr(i, 3) === ch + ch + ch ? "triple" : "string"
                if (state === "triple")
                    i += 2
            }
        } else if (state === "comment") {
            if (ch === "\n") {
                result.push(text.substring(start, i).replace(/[^\r\n]/g, " "))
                start = i
                state = "code"
            }
        } else if (ch === "\\") {
            ++i
        } else if (state === "triple" && text.substr(i, 3) === quote + quote + quote) {
            i += 2
            result.push(text.substring(start, i + 1).replace(/[^\r\n]/g, " "))
            start = i + 1
            state = "code"
        } else if (state === "string" && (ch === quote || ch === "\n")) {
            var end = ch === "\n" ? i : i + 1
            result.push(text.substring(start, end).replace(/[^\r\n]/g, " "))
            start = end
            state = "code"
        }
    }
    var tail = text.substring(start)
    result.push(state === "code" ? tail : tail.replace(/[^\r\n]/g, " "))
    return { text: result.join(""), state: state }
}

function identifiers(text, currentStart, currentEnd) {
    var masked = mask(text).text
    masked = masked.substring(0, currentStart)
            + new Array(currentEnd - currentStart + 1).join(" ")
            + masked.substring(currentEnd)
    var found = []
    var seen = {}
    function add(name) {
        if (name && !Object.prototype.hasOwnProperty.call(seen, name)) {
            seen[name] = true
            found.push(name)
        }
    }
    var declaration = new RegExp("\\b(?:def|class)\\s+(" + identifier + ")", "g")
    var match
    while ((match = declaration.exec(masked)))
        add(match[1])
    var lines = masked.split("\n")
    var assignment = new RegExp("^\\s*((?:" + identifier + "\\s*,\\s*)*" + identifier
                                + "\\s*,?)\\s*(?::[^=\\n]+)?=(?!=)")
    var assignedName = new RegExp(identifier, "g")
    for (var i = 0; i < lines.length; ++i) {
        var target = assignment.exec(lines[i])
        if (target) {
            assignedName.lastIndex = 0
            while ((match = assignedName.exec(target[1])))
                add(match[0])
        }
        var imported = /^\s*(?:from\s+[.\w]+\s+import\s+|import\s+)(.*)$/.exec(lines[i])
        if (!imported)
            continue
        var importText = imported[1]
        if (importText.indexOf("(") >= 0 && importText.indexOf(")") < 0) {
            while (++i < lines.length) {
                importText += " " + lines[i]
                if (lines[i].indexOf(")") >= 0)
                    break
            }
        }
        var names = importText.replace(/[()]/g, "").split(",")
        for (var j = 0; j < names.length; ++j) {
            var item = names[j].trim()
            var alias = new RegExp("^(" + identifier + ")(?:\\." + identifier + ")*(?:\\s+as\\s+(" + identifier + "))?(?:\\s|$)").exec(item)
            if (alias)
                add(alias[2] || alias[1])
        }
    }
    return found
}

function suggest(text, cursor) {
    if (cursor < 0 || cursor > text.length || (cursor < text.length && identifierPart.test(text.charAt(cursor))))
        return null
    var start = cursor
    while (start > 0 && identifierPart.test(text.charAt(start - 1)))
        --start
    var prefix = text.substring(start, cursor)
    if (!prefix.length || !identifierStart.test(prefix.charAt(0))
            || (start > 0 && text.charAt(start - 1) === "."))
        return null
    if (mask(text.substring(0, cursor)).state !== "code")
        return null
    var lineStart = text.lastIndexOf("\n", start - 1) + 1
    var indent = text.substring(lineStart, start)
    if (/^[ \t]*$/.test(indent) && (cursor === text.length || text.charAt(cursor) === "\n"
                                      || text.charAt(cursor) === "\r")) {
        var insertion = ""
        var offset = 0
        if (prefix === "def") {
            insertion = "def ():\n" + indent + "    "
            offset = 4
        } else if (prefix === "class") {
            insertion = "class :\n" + indent + "    "
            offset = 6
        } else if (prefix === "for") {
            insertion = "for  in :\n" + indent + "    "
            offset = 4
        } else if (prefix === "ifmain") {
            insertion = "if __name__ == \"__main__\":\n" + indent + "    "
            offset = insertion.length
        }
        if (insertion)
            return { snippet: true, pythonSnippet: true, prefixLength: prefix.length,
                     text: insertion, cursorOffset: offset, completion: "",
                     display: " -> " + insertion.split("\n")[0] }
    }
    var candidates = keywords.concat(builtins, ["ifmain"], identifiers(text, start, cursor))
    for (var i = 0; i < candidates.length; ++i) {
        if (candidates[i] === prefix)
            return null
    }
    for (i = 0; i < candidates.length; ++i) {
        if (candidates[i].indexOf(prefix) === 0) {
            var suffix = candidates[i].substring(prefix.length)
            return { snippet: false, python: true, completion: suffix, display: suffix }
        }
    }
    return null
}
