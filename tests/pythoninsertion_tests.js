const fs = require("fs")
const vm = require("vm")
const assert = require("assert")
const script = fs.readFileSync(process.argv[2], "utf8").replace(/^\.pragma library\s*/, "")
const context = {}
vm.createContext(context)
vm.runInContext(script, context)

const original = "\\documentclass{article}\n\\begin{document}\nleftRIGHT\n\\end{document}\n"
const cursor = original.indexOf("RIGHT")
const inserted = context.insertBlock(original, cursor, "print('hello')\r\n")
assert.strictEqual(inserted.error, undefined)
assert(inserted.text.includes("\\usepackage{listings}\n"))
assert.strictEqual((inserted.text.match(/\\usepackage\{listings\}/g) || []).length, 1)
assert(!inserted.text.includes("\\lstset"))
assert(inserted.text.includes(
    "left\n\\begin{lstlisting}[language=Python]\nprint('hello')\n\\end{lstlisting}\nRIGHT"))
assert.strictEqual(inserted.text.slice(inserted.cursorPosition, inserted.cursorPosition + 7), "print('")

const existingPackage = "\\documentclass{article}\n% \\usepackage{listings}\n"
    + "\\usepackage[utf8]{other,listings}\n\\begin{document}\n"
const reference = context.insertListingReference(existingPackage, existingPackage.length, "script (2).py")
assert.strictEqual(reference.error, undefined)
assert(reference.text.includes("\\lstinputlisting[language=Python]{\\detokenize{script (2).py}}"))
assert.strictEqual((reference.text.match(/\\usepackage(?:\[[^\]]*\])?\{other,listings\}/g) || []).length, 1)
assert(reference.text.startsWith(existingPackage))
const repeated = context.insertBlock(reference.text, reference.text.length, "print(2)")
assert(!repeated.text.includes("\\lstset"))
const referenceWithoutPackage = context.insertListingReference(original, cursor, "script.py")
assert(referenceWithoutPackage.text.includes("\\usepackage{listings}\n"))
assert(!referenceWithoutPackage.text.includes("\\lstset"))
const configured = "\\documentclass{article}\n\\usepackage{listings}\n"
    + "\\lstset{numbers=left}\n\\begin{document}\n\\end{document}\n"
assert.strictEqual(context.addListingsPackage(configured).text, configured)

const closingTag = context.insertBlock(original, cursor, "print('\\end{lstlisting}')")
assert.strictEqual(closingTag.error, "contains-closing-tag")
assert.strictEqual(closingTag.text, undefined)
assert.strictEqual(context.insertListingReference(original, cursor, "bad}.py").error, "invalid-path")

console.log("Python listing insertion tests passed")
