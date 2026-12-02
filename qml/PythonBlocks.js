.pragma library

// Only standalone block delimiters are accepted; ambiguous or incomplete blocks are never run.
function extract(text, cursor, typst) {
    if (cursor < 0 || cursor > text.length)
        return { ok: false, error: "Invalid cursor position." }
    var lines = text.split("\n")
    var offset = 0
    var block = null
    var commentDepth = 0
    var quoted = false
    var texFalseDepth = 0
    for (var i = 0; i < lines.length; ++i) {
        var line = lines[i].replace(/\r$/, "")
        var start = offset
        var end = offset + lines[i].length
        offset = end + 1
        if (block) {
            var closing = null
            var codeEnd = start
            var cursorEnd = end
            if (typst) {
                closing = new RegExp("^\\s*`{" + block.ticks + "}\\s*$").test(line)
            } else {
                closing = new RegExp("^(.*?)\\\\end\\{"
                                     + block.name.replace("*", "\\*") + "\\}\\s*(?:%.*)?$").exec(line)
                if (closing) {
                    codeEnd = start + closing[1].length
                    if (!/\S/.test(closing[1]))
                        codeEnd = start
                    else
                        cursorEnd = codeEnd
                }
            }
            if (closing) {
                if (cursor >= block.start && cursor <= cursorEnd) {
                    if (!block.python)
                        return { ok: false, error: "The block under the cursor is not Python." }
                    return { ok: true, source: text.slice(block.content, codeEnd),
                             start: block.content, end: codeEnd }
                }
                block = null
            }
            continue
        }
        if (typst) {
            var raw = !commentDepth && !quoted && /^\s*(`{3,})([A-Za-z0-9_+-]*)\s*$/.exec(line)
            if (raw) {
                block = { start: start, content: offset, ticks: raw[1].length,
                          python: raw[2].toLowerCase() === "python" }
                continue
            }
            var otherRaw = !commentDepth && !quoted && /^\s*(`{3,})(.*)$/.exec(line)
            if (otherRaw) {
                if (otherRaw[2].indexOf(otherRaw[1]) === -1)
                    block = { start: start, content: offset, ticks: otherRaw[1].length, python: false }
                continue
            }
            for (var j = 0; j < line.length; ++j) {
                if (commentDepth) {
                    if (line.substr(j, 2) === "/*") { ++commentDepth; ++j }
                    else if (line.substr(j, 2) === "*/") { --commentDepth; ++j }
                } else if (quoted) {
                    if (line.charAt(j) === "\\") ++j
                    else if (line.charAt(j) === "\"") quoted = false
                } else if (line.substr(j, 2) === "/*") {
                    commentDepth = 1; ++j
                } else if (line.substr(j, 2) === "//") {
                    break
                } else if (line.charAt(j) === "\"") {
                    quoted = true
                } else if (line.charAt(j) === "`") {
                    var k = j
                    while (k < line.length && line.charAt(k) === "`") ++k
                    var delimiter = line.slice(j, k)
                    var close = line.indexOf(delimiter, k)
                    if (close < 0) {
                        block = { start: start, content: offset, ticks: k - j, python: false }
                        break
                    }
                    j = close + delimiter.length - 1
                }
            }
        } else {
            var texCode = line.replace(/(^|[^\\])%.*$/, "$1")
            var conditions = /\\(iffalse|if[a-zA-Z]*|fi)(?![a-zA-Z])/g
            var condition
            while ((condition = conditions.exec(texCode))) {
                if (condition[1] === "fi") {
                    if (texFalseDepth) --texFalseDepth
                } else if (texFalseDepth || condition[1] === "iffalse") {
                    ++texFalseDepth
                }
            }
            if (texFalseDepth || /^\s*\\fi\b/.test(texCode))
                continue
            var begin = /^\s*\\begin\{(python|minted\*?|lstlisting\*?|verbatim\*?|Verbatim\*?|BVerbatim|LVerbatim|SaveVerbatim|filecontents\*?|comment|alltt|macrocode)\}(.*)$/.exec(line)
            if (!begin)
                continue
            var tail = begin[2].replace(/%.*$/, "")
            var python = false
            if (begin[1] === "python")
                python = /^\s*$/.test(tail)
            else if (begin[1] === "minted")
                python = /^\s*(?:\[[^\]\r\n]*\]\s*)?\{python\}\s*$/i.test(tail)
            else if (begin[1] === "lstlisting") {
                var options = /^\s*\[([^\]\r\n]*)\]\s*$/.exec(tail)
                python = !!options && /(?:^|,)\s*language\s*=\s*(?:\{python\}|python)\s*(?:,|$)/i.test(options[1])
            }
            block = { start: start, content: offset, name: begin[1], python: python }
        }
    }
    if (block && cursor >= block.start)
        return { ok: false, error: "The block under the cursor is not closed." }
    return { ok: false, error: "Place the cursor inside a Python block." }
}
