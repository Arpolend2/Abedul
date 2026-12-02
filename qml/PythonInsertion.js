.pragma library

function uncommentedTexLine(line) {
    var escaped = false
    for (var i = 0; i < line.length; ++i) {
        if (line.charAt(i) === "%" && !escaped)
            return line.substring(0, i)
        escaped = line.charAt(i) === "\\" ? !escaped : false
    }
    return line
}

function hasListingsPackage(text) {
    var lines = text.split("\n")
    var packagePattern = /\\usepackage\s*(?:\[[^\]]*\])?\s*\{[^}]*\blistings\b[^}]*\}/
    for (var i = 0; i < lines.length; ++i) {
        if (packagePattern.test(uncommentedTexLine(lines[i])))
            return true
    }
    return false
}

function addListingsPackage(text) {
    var lines = text.split("\n")
    var offset = 0
    var documentStart = -1
    for (var i = 0; i < lines.length; ++i) {
        var line = uncommentedTexLine(lines[i])
        if (documentStart < 0) {
            var match = /\\begin\s*\{\s*document\s*\}/.exec(line)
            if (match)
                documentStart = offset + match.index
        }
        offset += lines[i].length + 1
    }

    var preamble = documentStart >= 0 ? text.substring(0, documentStart) : text
    if (hasListingsPackage(preamble))
        return { text: text, position: -1, length: 0 }
    var position = documentStart >= 0 ? documentStart : text.length
    var insertion = "\\usepackage{listings}\n"
    if (position > 0 && text.charAt(position - 1) !== "\n")
        insertion = "\n" + insertion
    if (position < text.length && text.charAt(position) !== "\n")
        insertion += "\n"
    return {
        text: text.substring(0, position) + insertion + text.substring(position),
        position: position,
        length: insertion.length
    }
}

function insertTextAtCursor(text, cursor, fragment, cursorOffset) {
    var package = addListingsPackage(text)
    text = package.text
    if (package.position >= 0 && package.position <= cursor)
        cursor += package.length

    var before = text.substring(0, cursor)
    var after = text.substring(cursor)
    var prefix = before.length && before.charAt(before.length - 1) !== "\n" ? "\n" : ""
    var suffix = after.length && after.charAt(0) !== "\n" ? "\n" : ""
    return {
        text: before + prefix + fragment + suffix + after,
        cursorPosition: cursor + prefix.length + cursorOffset
    }
}

function insertBlock(text, cursor, source) {
    var code = source.replace(/\r\n/g, "\n").replace(/\r/g, "\n")
    if (code.charAt(0) === "\ufeff")
        code = code.substring(1)
    if (/\\end\s*\{\s*lstlisting\s*\}/i.test(code))
        return { error: "contains-closing-tag" }
    if (code.charAt(code.length - 1) !== "\n")
        code += "\n"
    var opening = "\\begin{lstlisting}[language=Python]\n"
    return insertTextAtCursor(text, cursor, opening + code + "\\end{lstlisting}", opening.length)
}

function insertListingReference(text, cursor, path) {
    var normalizedPath = path.replace(/\\/g, "/")
    if (!normalizedPath.length || normalizedPath.indexOf("}") >= 0)
        return { error: "invalid-path" }
    var command = "\\lstinputlisting[language=Python]{\\detokenize{"
            + normalizedPath + "}}"
    return insertTextAtCursor(text, cursor, command, command.length)
}
