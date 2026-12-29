import QtQuick 2.5
import Sailfish.Silica 1.0
import Aurora.Controls 1.0
import ru.auroraos.amberpdf 1.0
import Abedul 1.0
import "../PythonBlocks.js" as PythonBlocks
import "../PythonInsertion.js" as PythonInsertion
import "../PythonCompletion.js" as PythonCompletion

Page {
    id: page
    PageOnboarding {
        id: editorOnboarding
        hostPage: page
        pageKey: "editor"
        targets: ({
            compile: { item: compileAction, flickable: editorAppBarScroller },
            files: { item: filesAction, flickable: editorAppBarScroller },
            source: { item: editor },
            pdf: { item: pdfPane }
        })
    }
    allowedOrientations: Orientation.All
    property string projectId
    property string projectName
    property bool localMode: false
    property string initialFile: ""
    property int initialCursorPosition: -1
    readonly property bool typstProject: localMode && typeof localProjects !== "undefined"
                                         && typeof localProjects.projectType === "function"
                                         && localProjects.projectType(projectId) === "typst"
    readonly property var localCompiler: typstProject
                                         ? (typeof typst !== "undefined" ? typst : null)
                                         : (typeof tinyTeX !== "undefined" ? tinyTeX : null)
    readonly property var python: typeof pythonClient !== "undefined" ? pythonClient : null
    readonly property var documentClient: localMode ? localProjectClient : overleafClient
    readonly property var pageDraftStore: localMode ? localDraftStore : draftStore
    readonly property string draftServer: localMode ? "abedul-local" : overleafClient.server
    property string draftProjectId: ""
    readonly property bool offline: !localMode && overleafClient.offline === true
    readonly property bool localCompilationLogAvailable: localMode && !!localCompiler
        && localCompiler.projectName === projectId && !localCompiler.busy && localCompiler.log.length > 0
    property string compileRoot: ""
    property string currentFile: ""
    readonly property bool bibliographyFile: /\.bib$/i.test(currentFile)
    property string doiNotice: ""
    property bool largeScreen: Screen.sizeCategory >= Screen.Large
    readonly property bool wideTablet: largeScreen && width > height
    readonly property real editorToolbarSideMargin: editorAppBar._landscape && !Screen._isTablet
                                                     ? Theme.horizontalPageMargin : Theme.dp(4)
    readonly property real editorToolbarLeftMargin: editorAppBar._leftCutoutInset
                                                    + editorToolbarSideMargin
    readonly property real editorToolbarRightMargin: overleafClient.twoPaneLayout
        ? Math.max(editorAppBar._rightCutoutInset + Theme.dp(4), editorToolbarSideMargin)
        : Math.max(editorAppBar._rightCutoutInset,
                   page.forwardNavigation ? Theme.iconSizeSmall : 0)
    readonly property real editorToolbarMargins: editorToolbarLeftMargin + editorToolbarRightMargin
    readonly property bool compactToolbarLabels: editorAppBarScroller.width
        < editorToolbarMargins + 2 * Theme.dp(72) + 2 * Theme.horizontalPageMargin
          + filesLabelMetrics.width + moreLabelMetrics.width
          + (focusedPdfPreviewAction.visible ? focusedPdfPreviewAction.implicitWidth : 0)
    property TextMetrics filesLabelMetrics: TextMetrics {
        text: qsTr("Files")
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeSmall
    }
    property TextMetrics moreLabelMetrics: TextMetrics {
        text: qsTr("More")
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontSizeSmall
    }
    readonly property var editorToolbarLayout: {
        var actions = [
            { item: archiveAction, available: !page.localMode },
            { item: externalPdfAction, available: !page.localMode },
            { item: searchAction, available: true },
            { item: chatAction, available: !page.offline && !page.localMode },
            { item: historyAction, available: !page.offline && !page.localMode },
            { item: sharingAction, available: !page.offline && !page.localMode },
            { item: commentsAction, available: !page.offline && !page.localMode },
            { item: reversoAction, available: true },
            { item: doiAction, available: page.bibliographyFile },
            { item: wolframAction, available: true },
            { item: sciHubAction, available: true },
            { item: aiAction, available: page.aiEnabled },
            { item: shortcutsAction, available: true },
            { item: settingsAction, available: true },
            { item: compilationLogAction, available: page.localMode },
            { item: compileAction, available: true }
        ]
        var hidden = overleafClient.hiddenEditorActions
        var pdfPreviewWidth = focusedPdfPreviewAction.visible
                              ? focusedPdfPreviewAction.implicitWidth : 0
        var available = editorAppBarScroller.width - page.editorToolbarMargins
                        - filesAction.implicitWidth - pdfPreviewWidth
        var candidates = []
        var required = 0
        var hasHidden = false
        for (var i = 0; i < actions.length; ++i) {
            var action = actions[i]
            if (!action.available)
                continue
            if (hidden.indexOf(action.item.objectName) !== -1) {
                hasHidden = true
            } else {
                candidates.push(action.item)
                required += action.item.implicitWidth
            }
        }
        if (hasHidden || required > available)
            available -= moreAction.implicitWidth
        var overflow = []
        var ordered = []
        // Prefer actions explicitly restored in Settings, then core actions.
        var priority = overleafClient.editorActionPriority
        for (var p = 0; p < priority.length; ++p) {
            for (var k = 0; k < candidates.length; ++k) {
                if (candidates[k].objectName === priority[p] && ordered.indexOf(candidates[k]) === -1)
                    ordered.push(candidates[k])
            }
        }
        for (var j = candidates.length - 1; j >= 0; --j) {
            if ((candidates[j] === compileAction || candidates[j] === compilationLogAction)
                    && ordered.indexOf(candidates[j]) === -1)
                ordered.push(candidates[j])
        }
        for (var r = candidates.length - 1; r >= 0; --r) {
            if (ordered.indexOf(candidates[r]) === -1)
                ordered.push(candidates[r])
        }
        for (var n = 0; n < ordered.length; ++n) {
            var item = ordered[n]
            if (item.implicitWidth <= available)
                available -= item.implicitWidth
            else
                overflow.push(item.objectName)
        }
        return { overflow: overflow, hasHidden: hasHidden }
    }
    function editorActionShown(name) {
        return overleafClient.hiddenEditorActions.indexOf(name) === -1
    }
    function editorActionOnToolbar(name) {
        return page.editorActionShown(name) && page.editorToolbarLayout.overflow.indexOf(name) === -1
    }
    function editorActionInMore(name) {
        return !page.editorActionShown(name) || page.editorToolbarLayout.overflow.indexOf(name) !== -1
    }
    function openCompilationLog() {
        if (localCompilationLogAvailable)
            pageStack.push(compilationLogPage, {
                "logText": localCompiler.log,
                "diagnostics": page.typstProject ? localCompiler.diagnostics : []
            })
    }
    function openCompileDiagnostic(diagnostic) {
        if (!page.typstProject || !diagnostic || !diagnostic.path)
            return false
        if (diagnostic.path !== currentFile && !openProjectFile(diagnostic.path))
            return false
        var lines = editor.text.split("\n")
        var row = Math.min(diagnostic.line, lines.length) - 1
        var position = 0
        for (var i = 0; i < row; ++i)
            position += lines[i].length + 1
        position += Math.min(diagnostic.column - 1, lines[row].length)
        editor._editor.cursorPosition = position
        editor._editor.forceActiveFocus()
        var rect = editor._editor.positionToRectangle(position)
        var mapped = editor._editor.mapToItem(codePane.contentItem, rect.x, rect.y)
        codePane.contentY = Math.max(0, Math.min(codePane.contentHeight - codePane.height,
                                               mapped.y - codePane.height / 2))
        return true
    }
    property var attachedPdfPage: null
    property bool hasStandaloneDraft: false
    property bool showingCachedFile: false
    property bool initialized: false
    property bool dirty: false
    property string baseText: ""
    property bool baseKnown: false
    property string actionError: ""
    property bool pythonResultVisible: false
    property bool pythonWaiting: false
    property string pythonResultText: ""
    property var pythonResultPlots: []
    property string pythonFullScreenSource: ""
    property int pendingPythonHighlightStart: -1
    property int pendingPythonHighlightLength: 0
    property string pendingPythonHighlightText: ""
    property string pendingPythonHighlightFile: ""
    property bool pythonFormatting: false
    property string pendingCompileRoot: ""
    property bool deferOpen: false
    property bool started: false
    property bool lastFileRestored: false
    property bool compileHintShown: false
    property bool searchVisible: false
    property string searchMessage: ""
    readonly property string keyboardShortcutHintText: {
        var shortcuts = [
            qsTr("Ctrl+S: Save and compile"),
            qsTr("Ctrl+P: Run the Python block under the cursor"),
            qsTr("Ctrl+Y: Redo"),
            qsTr("Ctrl+F: Find and replace"),
            qsTr("Ctrl+W: Solve the equation with WolframAlpha"),
            qsTr("Ctrl+R: Translate the selection or word with Reverso"),
            qsTr("Ctrl++ / Ctrl+-: Zoom the editor or PDF"),
            qsTr("Ctrl+mouse wheel: Zoom under the pointer"),
            qsTr("Tab: Accept a completion or replace a search match"),
            qsTr("Up / Down: Previous / next search result"),
            qsTr("Escape: Close search")
        ]
        if (aiEnabled) {
            shortcuts.push(qsTr("Ctrl+I: Request an AI completion"))
            shortcuts.push(qsTr("Ctrl+Shift+I: Open AI generation"))
        }
        return shortcuts.join("\n")
    }
    property string zoomTarget: "editor"
    property string coverSnippet: ""
    property string coverSnippetFile: ""
    property bool coverHasEdits: false
    readonly property bool coverSideBySide: panes.sideBySide
    function typstSuggestion(text, cursor) {
        var state = "normal", depth = 0
        for (var i = 0; i < cursor; ++i) {
            var pair = text.substr(i, 2), triple = text.substr(i, 3), c = text.charAt(i)
            if (state === "comment") {
                if (pair === "/*") { ++depth; ++i }
                else if (pair === "*/") { if (--depth === 0) state = "normal"; ++i }
            } else if (state === "line") {
                if (c === "\n") state = "normal"
            } else if (state === "rawblock") {
                if (triple === "```") { state = "normal"; i += 2 }
            } else if (state === "string" || state === "raw") {
                if (c === "\\") ++i
                else if (c === (state === "string" ? "\"" : "`")) state = "normal"
            } else if (triple === "```") { state = "rawblock"; i += 2 }
            else if (pair === "/*") { state = "comment"; depth = 1; ++i }
            else if (pair === "//") { state = "line"; ++i }
            else if (c === "\"") state = "string"
            else if (c === "`") state = "raw"
            else if (c === "\\") ++i
        }
        if (state !== "normal" || /[a-zA-Z0-9_-]/.test(text.charAt(cursor)))
            return null
        var match = text.substring(0, cursor).match(/#([a-zA-Z][a-zA-Z0-9_-]*)$/)
        if (!match)
            return null
        var slashCount = 0
        for (var s = cursor - match[0].length - 1; s >= 0 && text.charAt(s) === "\\"; --s)
            ++slashCount
        if (slashCount % 2)
            return null
        var commands = ["set", "show", "let", "import", "include", "if", "for", "while",
                        "text", "heading", "par", "align", "center", "page", "image",
                        "figure", "table", "grid", "link", "ref", "cite", "bibliography",
                        "math", "strong", "emph", "underline", "strike", "raw", "list", "enum"]
        for (var j = 0; j < commands.length; ++j) {
            if (commands[j] === match[1])
                return null
        }
        for (j = 0; j < commands.length; ++j) {
            if (commands[j].indexOf(match[1]) === 0) {
                var suffix = commands[j].substring(match[1].length)
                return { completion: suffix, display: suffix, snippet: false }
            }
        }
        return null
    }
    readonly property var latexSuggestion: {
        var input = editor._editor
        if (page.aiSuggestion.length || !page.initialized || !editor.enabled || input.inputMethodComposing
                || input.selectionStart !== input.selectionEnd)
            return null
        var text = input.text
        var cursor = input.cursorPosition
        if (/\.py$/i.test(currentFile))
            return page.offline ? null : PythonCompletion.suggest(text, cursor)
        if (page.bibliographyFile && doiCompletion.suggestion)
            return doiCompletion.suggestion
        if (page.offline)
            return null
        if (/\.typ$/i.test(currentFile))
            return page.typstSuggestion(text, cursor)
        if (currentFile.length && !/\.(tex|sty|cls|bib)$/i.test(currentFile))
            return null
        var start = text.lastIndexOf("\n", cursor - 1) + 1
        var line = text.substring(start, cursor)
        var escaped = false
        for (var i = 0; i < line.length; ++i) {
            if (line.charAt(i) === "%" && !escaped)
                return null
            escaped = line.charAt(i) === "\\" ? !escaped : false
        }
        var snippetMatch = line.match(/^\s*\\([a-zA-Z]+)$/)
        if (snippetMatch && (cursor === text.length || text.charAt(cursor) === "\n")) {
            var snippets = {
                eqn: "eqnarray", eqnarray: "eqnarray",
                equ: "equation", equation: "equation",
                tab: "tabular", tabular: "tabular",
                fig: "figure", figure: "figure", table: "table",
                align: "align", gather: "gather", itemize: "itemize",
                enumerate: "enumerate", center: "center", quote: "quote",
                verbatim: "verbatim", lstlisting: "lstlisting",
                lstpython: "lstlisting"
            }
            if (snippets.hasOwnProperty(snippetMatch[1])) {
                var name = snippets[snippetMatch[1]]
                var options = snippetMatch[1] === "lstpython" ? "[language=Python]" : ""
                return { completion: "", display: " -> \\begin{" + name + "}" + options + "...",
                         snippet: true, environment: name, environmentOptions: options,
                         prefixLength: snippetMatch[1].length + 1 }
            }
        }
        var environment = line.match(/\\(?:begin|end)\{([a-zA-Z*]*)$/)
        if (environment) {
            var environmentStart = line.length - environment[0].length
            var previousSlashes = 0
            for (i = environmentStart - 1; i >= 0 && line.charAt(i) === "\\"; --i)
                ++previousSlashes
            if (previousSlashes % 2)
                return null
            var closingBrace = text.charAt(cursor) === "}"
            if (/[a-zA-Z*]/.test(text.charAt(cursor)) && cursor < text.length)
                return null
            var environments = [
                "eqnarray", "equation", "align", "gather", "multline",
                "document", "figure", "table", "tabular", "itemize",
                "enumerate", "description", "abstract", "verbatim",
                "lstlisting",
                "array", "cases", "center", "flushleft", "flushright",
                "matrix", "pmatrix", "bmatrix", "vmatrix", "theorem",
                "proof", "quote", "quotation", "minipage", "tikzpicture"
            ]
            for (i = 0; i < environments.length; ++i) {
                if (environments[i].indexOf(environment[1]) === 0) {
                    var remaining = environments[i].substring(environment[1].length)
                    var completion = remaining + (closingBrace ? "" : "}")
                    if (completion.length)
                        return { completion: completion, display: completion, snippet: false }
                    return null
                }
            }
            return null
        }
        var match = line.match(/\\[a-zA-Z]*$/)
        if (!match)
            return null
        var commandStart = line.length - match[0].length
        var precedingSlashes = 0
        for (i = commandStart - 1; i >= 0 && line.charAt(i) === "\\"; --i)
            ++precedingSlashes
        if (precedingSlashes % 2)
            return null
        if (cursor < text.length && /[a-zA-Z]/.test(text.charAt(cursor)))
            return null
        var commands = [
            "begin{}", "end{}", "section{}", "subsection{}", "subsubsection{}",
            "chapter{}", "paragraph{}", "documentclass{}", "usepackage{}",
            "textbf{}", "textit{}", "emph{}", "cite{}", "ref{}", "label{}",
            "includegraphics{}", "frac{}{}", "sqrt{}", "item", "centering",
            "caption{}", "footnote{}", "newline", "alpha", "beta", "gamma", "delta",
            "epsilon", "varepsilon", "zeta", "eta", "theta", "vartheta", "iota",
            "kappa", "lambda", "mu", "nu", "xi", "pi", "varpi", "rho", "varrho",
            "sigma", "varsigma", "tau", "upsilon", "phi", "varphi", "chi", "psi",
            "omega", "Gamma", "Delta", "Theta", "Lambda", "Xi", "Pi", "Sigma",
            "Upsilon", "Phi", "Psi", "Omega", "sum", "prod", "int", "iint", "oint",
            "lim", "sin", "cos", "tan", "log", "ln", "exp", "min", "max", "sup",
            "inf", "infty", "partial", "nabla", "in", "notin", "subset", "subseteq",
            "supset", "supseteq", "cup", "cap", "times", "cdot", "pm", "mp", "div",
            "leq", "geq", "neq", "approx", "equiv", "sim", "propto",
            "rightarrow", "leftarrow", "leftrightarrow", "Rightarrow", "Leftarrow",
            "Leftrightarrow", "mapsto", "forall", "exists", "neg", "land", "lor",
            "mathbb{}", "mathbf{}", "mathcal{}", "mathrm{}", "mathit{}", "mathsf{}",
            "text{}", "texttt{}", "underline{}", "overline{}", "overbrace{}",
            "underbrace{}", "vec{}", "hat{}", "bar{}", "dot{}", "ddot{}", "tilde{}",
            "left", "right", "big", "Big", "bigg", "Bigg", "quad", "qquad",
            "hspace{}", "vspace{}", "dots", "ldots", "cdots", "vdots", "ddots",
            "limits", "displaystyle", "textstyle", "operatorname{}",
            "newcommand{}{}", "renewcommand{}{}", "providecommand{}{}",
            "newenvironment{}{}{}", "input{}", "include{}", "bibliography{}",
            "bibliographystyle{}", "pageref{}", "url{}", "href{}{}", "title{}",
            "author{}", "date{}", "maketitle", "tableofcontents", "appendix",
            "part{}", "subparagraph{}", "clearpage", "newpage",
            "hline", "cline{}", "multicolumn{}{}{}", "textwidth", "linewidth",
            "raggedright", "raggedleft", "today", "LaTeX", "TeX"
        ]
        var prefix = match[0].substring(1)
        for (i = 0; i < commands.length; ++i) {
            if (commands[i].split("{")[0] === prefix) {
                var exactSuffix = text.charAt(cursor) === "{" ? "" : commands[i].substring(prefix.length)
                return exactSuffix.length
                        ? { completion: exactSuffix, display: exactSuffix, snippet: false } : null
            }
        }
        for (i = 0; i < commands.length; ++i) {
            var name = commands[i].split("{")[0]
            if (name.indexOf(prefix) !== 0)
                continue
            var candidate = commands[i]
            if (text.charAt(cursor) === "{")
                candidate = name
            if (candidate.length > prefix.length) {
                var suffix = candidate.substring(prefix.length)
                return { completion: suffix, display: suffix, snippet: false }
            }
        }
        return null
    }
    readonly property string latexCompletion: latexSuggestion ? latexSuggestion.completion : ""
    readonly property bool completionAvailable: editor._editor.activeFocus && !!latexSuggestion
        && !editor._editor.readOnly
        && (!latexSuggestion.doi || latexSuggestion.ready)
    property bool completionTabHintActive: false
    property bool completionWasAvailable: false
    readonly property bool aiEnabled: aiClient.aiEnabled
    property string aiSuggestion: ""
    property string aiCompletionOriginal: ""
    property string aiCompletionError: ""
    property string aiClientOtherError: ""
    property int aiCompletionStart: -1
    property int aiCompletionEnd: -1
    property string aiRequestText: ""
    property string aiRequestFile: ""
    property int aiRequestPosition: -1
    property bool aiCompletionPending: false
    onAiEnabledChanged: clearAiCompletion()
    onOfflineChanged: if (page.offline) clearAiCompletion()
    DoiCompletion {
        id: doiCompletion
        objectName: "editorDoiCompletion"
        text: editor.text
        cursor: editor._editor.cursorPosition
        file: page.currentFile
        active: page.bibliographyFile && page.initialized && editor.enabled
                && page.status === PageStatus.Active && editor._editor.activeFocus
                && !editor._editor.inputMethodComposing && !page.aiSuggestion.length
                && editor._editor.selectionStart === editor._editor.selectionEnd
    }
    function acceptDoiCompletion() {
        var result = doiCompletion.insertion()
        if (!result || editor._editor.readOnly || !completionKeys.replace(result.start, result.end, result.text)) {
            page.actionError = qsTr("The document changed or cannot be edited. Request the BibTeX entry again.")
            return
        }
        editor._editor.cursorPosition = result.start + result.text.length
        if (result.renamed)
            page.doiNotice = qsTr("The citation key already exists. Using %1.").arg(result.key)
    }
    function openDoiDialog() {
        if (!page.bibliographyFile || !page.initialized || !editor.enabled)
            return
        var source = editor.text
        var file = page.currentFile
        var position = editor._editor.cursorPosition
        var dialog = pageStack.push(Qt.resolvedUrl("DoiInsertDialog.qml"), {
            documentText: source, insertionPosition: position, editable: !editor._editor.readOnly
        })
        dialog.accepted.connect(function() {
            if (!page.initialized || editor._editor.readOnly || !editor.enabled || page.currentFile !== file
                    || editor.text !== source || !dialog.insertion || !dialog.insertion.text
                    || !completionKeys.replace(position, position, dialog.insertion.text)) {
                page.actionError = qsTr("The document changed or cannot be edited. Request the BibTeX entry again.")
                return
            }
            editor._editor.cursorPosition = position + dialog.insertion.text.length
            if (dialog.insertion.renamed)
                page.doiNotice = qsTr("The citation key already exists. Using %1.").arg(dialog.insertion.key)
        })
    }
    OpenRouterClient {
        id: aiClient
        objectName: "editorAiClient"
        onResultReady: {
            if (!page.aiCompletionPending)
                return
            page.aiCompletionPending = false
            if (page.aiCompletionCurrent())
                page.receiveAiCompletion(text)
        }
        onErrorChanged: {
            if (page.aiCompletionPending && error.length) {
                page.aiCompletionError = error
                page.aiCompletionPending = false
            } else {
                page.aiClientOtherError = error
            }
        }
    }
    OpenRouterClient {
        id: aiGeneratorClient
        objectName: "aiGeneratorClient"
    }
    property bool wolframVisible: false
    property bool wolframInputVisible: false
    property bool wolframInputSubmitted: false
    readonly property bool utilityPopupOpen: wolframVisible || wolframInputVisible
                                             || sciHubPopup.visible || reversoPopup.showing
                                             || aiGeneratorPopup.showing
    function dismissUtilityPopups() {
        closeWolframResult()
        closeWolframInput()
        sciHubPopup.visible = false
        reversoPopup.close()
        aiGeneratorPopup.close()
        if (page.status === PageStatus.Active && editor.enabled)
            editor._editor.forceActiveFocus()
    }
    WolframAlphaClient {
        id: wolframClient
        objectName: "editorWolframAlphaClient"
        onErrorChanged: if (error.length) page.wolframVisible = false
    }
    function closeWolframResult() {
        if (page.wolframVisible)
            wolframClient.cancel()
        page.wolframVisible = false
    }
    function requestWolframResult() {
        if (page.status !== PageStatus.Active || !page.initialized || !editor.enabled
                || !editor._editor.activeFocus || editor._editor.inputMethodComposing || wolframClient.busy)
            return
        var equation = wolframClient.equationAtCursor(editor.text, editor._editor.cursorPosition)
        if (!equation.length)
            return
        page.closeWolframInput()
        sciHubPopup.visible = false
        reversoPopup.close()
        aiGeneratorPopup.close()
        page.clearAiCompletion()
        wolframClient.reload()
        if (wolframClient.error.length) {
            wolframErrorNotice.show(wolframClient.error)
            return
        }
        page.wolframVisible = true
        wolframClient.request(equation)
    }
    function openWolframInput() {
        if (page.wolframInputVisible) {
            wolframInput.forceActiveFocus()
            return
        }
        page.closeWolframResult()
        sciHubPopup.visible = false
        reversoPopup.close()
        aiGeneratorPopup.close()
        page.clearAiCompletion()
        page.wolframInputSubmitted = false
        wolframInput.text = ""
        page.wolframInputVisible = true
        wolframInput.forceActiveFocus()
    }
    function closeWolframInput() {
        if (page.wolframInputVisible)
            wolframClient.cancel()
        page.wolframInputVisible = false
    }
    function submitWolframInput() {
        if (!page.wolframInputVisible || wolframClient.busy)
            return
        wolframClient.reload()
        page.wolframInputSubmitted = true
        if (wolframClient.error.length)
            wolframErrorNotice.show(wolframClient.error)
        else
            wolframClient.request(wolframInput.text)
    }
    function openReverso() {
        page.closeWolframResult()
        page.closeWolframInput()
        sciHubPopup.visible = false
        aiGeneratorPopup.close()
        page.clearAiCompletion()
        reversoPopup.open()
    }
    function translateReversoWord() {
        if (page.status !== PageStatus.Active || !page.initialized || !editor.enabled
                || !editor._editor.activeFocus || editor._editor.inputMethodComposing)
            return
        var text = reversoPopup.client.plainTextAtCursor(editor.text, editor._editor.cursorPosition,
                                                       editor._editor.selectionStart, editor._editor.selectionEnd)
        if (!text.length)
            return
        page.closeWolframResult()
        page.closeWolframInput()
        sciHubPopup.visible = false
        aiGeneratorPopup.close()
        page.clearAiCompletion()
        reversoPopup.translateText(text)
    }
    onCurrentFileChanged: {
        doiNotice = ""
        clearPythonHighlight()
        pendingPythonHighlightStart = -1
        pendingPythonHighlightLength = 0
        pendingPythonHighlightText = ""
        pendingPythonHighlightFile = ""
        pythonResultVisible = false
        pythonResultPlots = []
        pythonFullScreenSource = ""
        if (pythonWaiting && python)
            python.invalidate()
        pythonWaiting = false
        closeWolframResult()
        aiGeneratorPopup.close()
        if (reversoPopup.showing && reversoPopup.reverseDirection)
            reversoPopup.close()
    }
    function aiCompletionCurrent() {
        return page.aiEnabled && aiClient.authenticated && !page.offline && page.initialized
                && page.status === PageStatus.Active
                && editor.enabled && editor._editor.activeFocus && !editor._editor.inputMethodComposing
                && editor._editor.selectionStart === editor._editor.selectionEnd
                && page.currentFile === page.aiRequestFile && editor.text === page.aiRequestText
                && editor._editor.cursorPosition === page.aiRequestPosition
    }
    function aiDocumentText() { return editor.text }
    function aiSelectionStart() { return editor._editor.selectionStart }
    function aiSelectionEnd() { return editor._editor.selectionEnd }
    function aiCursorPosition() { return editor._editor.cursorPosition }
    function openAiGenerator() {
        if (!page.aiEnabled)
            return
        clearAiCompletion()
        closeWolframResult()
        closeWolframInput()
        sciHubPopup.visible = false
        reversoPopup.close()
        if (!aiGeneratorPopup.showing)
            aiGeneratorClient.reload()
        aiGeneratorPopup.open()
    }
    function openSciHub() {
        closeWolframResult()
        closeWolframInput()
        reversoPopup.close()
        aiGeneratorPopup.close()
        clearAiCompletion()
        sciHubPopup.visible = true
        sciHubInput.forceActiveFocus()
    }
    function openSciHubSearch() {
        var url = overleafClient.sciHubSearchUrl(sciHubInput.text)
        if (!url || !url.toString().length || !Qt.openUrlExternally(url))
            sciHubError.show(qsTr("Could not open the address. Check the Sci-Hub address in Settings."))
        else
            sciHubPopup.visible = false
    }
    function applyAiGeneration(file, original, start, end, result) {
        if (page.offline || page.currentFile !== file || editor.text !== original
                || !editor.enabled || !completionKeys.replace(start, end, result)) {
            page.actionError = qsTr("The document changed or cannot be edited. Generate the text again.")
            return false
        }
        return true
    }
    function clearAiCompletion() {
        page.aiSuggestion = ""
        page.aiCompletionOriginal = ""
        page.aiCompletionError = ""
        page.aiCompletionStart = -1
        page.aiCompletionEnd = -1
        if (page.aiCompletionPending) {
            page.aiCompletionPending = false
            aiClient.cancel()
        }
    }
    function receiveAiCompletion(text) {
        var response
        try {
            var json = text.trim()
            if (/^```(?:json)?\s*[\r\n]/i.test(json) && /```$/.test(json))
                json = json.replace(/^```(?:json)?\s*[\r\n]/i, "").replace(/```\s*$/, "")
            response = JSON.parse(json)
        } catch (e) {
            page.aiCompletionError = qsTr("The AI returned an invalid suggestion. Try again.")
            return
        }
        if (!response || (response.action !== "insert" && response.action !== "replace")
                || typeof response.new_text !== "string" || !response.new_text.trim().length
                || /[\r\n]/.test(response.new_text)) {
            page.aiCompletionError = qsTr("The AI returned an invalid suggestion. Try again.")
            return
        }
        var start = page.aiRequestPosition
        var end = start
        if (response.action === "replace") {
            if (typeof response.old_text !== "string" || !response.old_text.length
                    || /[\r\n]/.test(response.old_text)) {
                page.aiCompletionError = qsTr("The AI returned an invalid suggestion. Try again.")
                return
            }
            var old = response.old_text
            var candidate = page.aiRequestText.indexOf(old, Math.max(0, page.aiRequestPosition - old.length))
            var found = -1
            while (candidate >= 0 && candidate <= page.aiRequestPosition) {
                if (candidate + old.length >= page.aiRequestPosition) {
                    if (found >= 0) {
                        page.aiCompletionError = qsTr("The AI could not uniquely locate text at the cursor. Try again.")
                        return
                    }
                    found = candidate
                }
                candidate = page.aiRequestText.indexOf(old, candidate + 1)
            }
            if (found < 0) {
                page.aiCompletionError = qsTr("The AI could not uniquely locate text at the cursor. Try again.")
                return
            }
            start = found
            end = found + old.length
            page.aiCompletionOriginal = old
        }
        page.aiCompletionStart = start
        page.aiCompletionEnd = end
        page.aiSuggestion = response.new_text
    }
    function aiCompletionContext(text, position) {
        return {
            before: text.substring(Math.max(0, position - 512), position),
            after: text.substring(position, Math.min(text.length, position + 128))
        }
    }
    function requestAiCompletion() {
        if (!page.aiEnabled || page.offline || !page.initialized || !editor.enabled || aiClient.busy
                || page.status !== PageStatus.Active || !editor._editor.activeFocus
                || editor._editor.inputMethodComposing
                || editor._editor.selectionStart !== editor._editor.selectionEnd)
            return
        page.clearAiCompletion()
        page.aiRequestText = editor.text
        page.aiRequestFile = page.currentFile
        page.aiRequestPosition = editor._editor.cursorPosition
        page.aiCompletionPending = true
        var context = page.aiCompletionContext(editor.text, page.aiRequestPosition)
        aiClient.requestCompletion(context.before, context.after)
        if (!aiClient.busy) {
            page.aiCompletionPending = false
            if (aiClient.error.length)
                page.aiCompletionError = aiClient.error
        }
    }
    onCompletionAvailableChanged: completionHintUpdate.restart()
    property var coverPdfSnapshot: null
    property string coverPdfError: ""
    property int coverPdfRevision: 0
    property var pendingSyncSource: null
    property var pendingHistoryNavigation: null
    property string syncRequestFile: ""
    property string syncRequestText: ""
    property string pendingSnapshotFile: ""
    property string pendingSnapshotText: ""
    property string compiledSnapshotFile: ""
    property string compiledSnapshotText: ""
    property bool compileInProgress: documentClient.pdfBusy
                                     || (pendingCompileRoot.length > 0 && documentClient.sourceBusy)
    property bool openingSource: started && documentClient.sourceBusy && !pendingCompileRoot.length
    property bool lightEditorText: editor.color.r * 0.299 + editor.color.g * 0.587
                                   + editor.color.b * 0.114 > 0.5
    property color editorBackground: Theme.colorScheme === Theme.LightOnDark ? "black" : "white"
    property LatexHighlighter highlighter: LatexHighlighter {
        textDocument: page.currentFile.match(/\.(tex|sty|cls|bib|typ|py)$/i)
                      ? editor._editor.textDocument : null
        commandColor: page.lightEditorText ? "#82b1ff" : "#005cc5"
        commentColor: page.lightEditorText ? "#83c98b" : "#216e39"
        mathColor: page.lightEditorText ? "#ffbd72" : "#9a4500"
        argumentColor: page.lightEditorText ? "#d6a5ff" : "#6f42a1"
        bibMode: /\.bib$/i.test(page.currentFile)
        typstMode: /\.typ$/i.test(page.currentFile)
        pythonMode: /\.py$/i.test(page.currentFile)
    }
    backNavigation: !paneDivider.pressed && !mouseSource.contactActive && !dirty && !documentClient.sourceBusy
    forwardNavigation: !paneDivider.pressed && !mouseSource.contactActive && !panes.sideBySide && !!attachedPdfPage && !documentClient.sourceBusy
    _clickablePageIndicators: !utilityPopupOpen

    function updatePdfNavigation() {
        if (typeof pageStack === "undefined")
            return
        if (pageStack.busy) {
            pdfNavigationTimer.restart()
            return
        }
        if (attachedPdfPage && pageStack.currentPage === attachedPdfPage && panes.sideBySide) {
            pageStack.navigateBack(PageStackAction.Immediate)
            pdfNavigationTimer.restart()
            return
        }
        if (page.status !== PageStatus.Active || pageStack.currentPage !== page)
            return
        if (panes.sideBySide && attachedPdfPage) {
            var oldPage = attachedPdfPage
            attachedPdfPage = null
            pageStack.popAttached(oldPage, PageStackAction.Immediate)
        } else if (!panes.sideBySide && !attachedPdfPage) {
            attachedPdfPage = pageStack.pushAttached(pdfPageComponent)
        }
    }

    Timer {
        id: pdfNavigationTimer
        interval: 100
        onTriggered: page.updatePdfNavigation()
    }

    Component {
        id: pdfPageComponent
        Page {
            id: separatePdfPage
            objectName: "separatePdfPage"
            allowedOrientations: Orientation.All
            property alias contentHost: pdfPageHost
            onStatusChanged: {
                if (status === PageStatus.Active) {
                    pdfNavigationTimer.restart()
                    page.scheduleCoverPdfCapture()
                }
            }
            onWidthChanged: if (status === PageStatus.Active) pdfNavigationTimer.restart()
            onHeightChanged: if (status === PageStatus.Active) pdfNavigationTimer.restart()
            Component.onDestruction: if (page.attachedPdfPage === separatePdfPage) page.attachedPdfPage = null
            AppBar {
                id: pdfPageAppBar
                objectName: "pdfPageAppBar"
                width: parent.width
                headerText: overleafClient.twoPaneLayout ? page.projectName : ""
                maximumHeaderWidth: Theme.dp(360)

                AppBarSpacer {
                    fixedWidth: Math.max(0, Theme.iconSizeSmall - pdfPageAppBar._cursorStartX)
                    visible: !overleafClient.twoPaneLayout && separatePdfPage.backNavigation && fixedWidth > 0
                }
                AppBarButton {
                    id: pdfPageCode
                    objectName: "pdfPageCode"
                    text: ""
                    preferredWidth: Theme.dp(104)
                    context: qsTr("Code")
                    Accessible.name: qsTr("Code")
                    visible: !overleafClient.twoPaneLayout
                    onClicked: pageStack.navigateBack()

                    Row {
                        objectName: "pdfPageCodeContent"
                        anchors.centerIn: parent
                        spacing: Theme.paddingSmall
                        Label {
                            objectName: "pdfPageCodeGlyph"
                            text: "</>"
                            font.bold: true
                            font.pixelSize: Theme.fontSizeSmall
                            color: pdfPageCode.down || pdfPageCode.highlighted
                                   || pdfPageCode._highlightedByAppBar
                                   ? pdfPageCode.highlightColor : pdfPageCode.color
                        }
                        Label {
                            objectName: "pdfPageCodeText"
                            text: qsTr("Code")
                            font.pixelSize: Theme.fontSizeSmall
                            color: pdfPageCode.down || pdfPageCode.highlighted
                                   || pdfPageCode._highlightedByAppBar
                                   ? pdfPageCode.highlightColor : pdfPageCode.color
                        }
                    }
                }
                AppBarSpacer {
                    objectName: "pdfPageActionsSpacer"
                    fixedWidth: 0
                }
                AppBarButton {
                    objectName: "pdfPageCompile"
                    context: qsTr("Compile")
                    icon.source: "image://theme/icon-m-play"
                    enabled: !page.offline && !documentClient.sourceBusy && !documentClient.pdfBusy
                    onClicked: page.saveAndCompile()
                }
                AppBarButton {
                    objectName: "pdfPageOpenExternal"
                    context: qsTr("Open PDF in another app")
                    icon.source: "image://theme/icon-m-file-pdf"
                    enabled: !page.localMode && documentClient.pdfPath.length > 0 && !documentClient.pdfBusy
                    onClicked: externalPdf.open()
                }
            }
            Shortcut {
                sequence: StandardKey.Save
                enabled: separatePdfPage.status === PageStatus.Active
                autoRepeat: false
                onActivated: page.saveAndCompile()
            }
            SilicaFlickable {
                id: pdfPageFlick
                anchors {
                    top: pdfPageAppBar.bottom
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                }
                contentHeight: height
                Item {
                    id: pdfPageHost
                    width: parent.width
                    height: parent.height
                }
            }
        }
    }

    function editorBase(text) {
        return localMode ? text.replace(/\r\n/g, "\n").replace(/\r/g, "\n") : text
    }

    function canInsertPythonAtCursor() {
        return initialized && editor.enabled && currentFile.length > 0
                && /\.tex$/i.test(currentFile) && !typstProject && !offline
                && !documentClient.sourceBusy && editor._editor.cursorPosition >= 0
                && editor._editor.cursorPosition <= editor.text.length
    }

    function insertPythonBlock(source) {
        if (!canInsertPythonAtCursor()) {
            actionError = qsTr("Open a TeX document in the current project first.")
            return false
        }
        var result = PythonInsertion.insertBlock(
                    editor.text, editor._editor.cursorPosition, source)
        if (result.error === "contains-closing-tag") {
            actionError = qsTr("This code contains the listing closing tag. Add it as a .py file instead.")
            return false
        }
        editor.text = result.text
        editor._editor.cursorPosition = result.cursorPosition
        actionError = ""
        return true
    }

    function insertPythonListingReference(path) {
        if (!canInsertPythonAtCursor()) {
            actionError = qsTr("Open a TeX document in the current project first.")
            return false
        }
        var result = PythonInsertion.insertListingReference(
                    editor.text, editor._editor.cursorPosition, path)
        if (result.error === "invalid-path") {
            actionError = qsTr("The Python file name cannot be used in a LaTeX listing.")
            return false
        }
        editor.text = result.text
        editor._editor.cursorPosition = result.cursorPosition
        actionError = ""
        return true
    }

    function saveDraft() {
        if (offline)
            return
        if (dirty) {
            var saved = currentFile.length
                ? pageDraftStore.saveFileWithBase(page.draftServer, draftProjectId, currentFile,
                                              editor.text, baseText, baseKnown)
                : pageDraftStore.save(page.draftServer, draftProjectId, editor.text)
            if (saved)
                dirty = false
        }
    }

    function findText(backwards) {
        var needle = searchInput.text
        if (!needle.length)
            return false
        var input = editor._editor
        var haystack = input.text
        var start = backwards ? input.selectionStart - 1 : input.selectionEnd
        var index = backwards ? (start < 0 ? -1 : haystack.lastIndexOf(needle, start))
                              : haystack.indexOf(needle, start)
        if (index < 0)
            index = backwards ? haystack.lastIndexOf(needle) : haystack.indexOf(needle)
        if (index < 0) {
            searchMessage = qsTr("No matches found.")
            return false
        }
        searchMessage = ""
        input.select(index, index + needle.length)
        var rect = input.positionToRectangle(index)
        var point = input.mapToItem(codePane.contentItem, rect.x, rect.y)
        codePane.contentY = Math.max(0, Math.min(codePane.contentHeight - codePane.height,
                                                point.y - (codePane.height + searchPanel.height) / 2))
        return true
    }

    function replaceMatch() {
        if (offline)
            return false
        var input = editor._editor
        var needle = searchInput.text
        if (!needle.length || !replaceInput.text.length || !editor.enabled || input.inputMethodComposing)
            return
        if (input.text.substring(input.selectionStart, input.selectionEnd) !== needle && !findText(false))
            return
        var start = input.selectionStart
        if (!completionKeys.replace(start, input.selectionEnd, replaceInput.text)) {
            searchMessage = ""; wolframErrorNotice.show(qsTr("Could not replace the match."))
            return
        }
        input.cursorPosition = start + replaceInput.text.length
        findText(false)
    }

    function replaceAllMatches() {
        if (offline)
            return false
        var input = editor._editor
        var needle = searchInput.text
        if (!needle.length || !replaceInput.text.length || !editor.enabled || input.inputMethodComposing)
            return
        var parts = input.text.split(needle)
        if (parts.length === 1) {
            searchMessage = qsTr("No matches found.")
            return
        }
        var position = input.cursorPosition
        var replacement = parts.join(replaceInput.text)
        if (!completionKeys.replace(0, input.length, replacement)) {
            searchMessage = ""; wolframErrorNotice.show(qsTr("Could not replace the match."))
            return
        }
        input.cursorPosition = Math.min(position, input.length)
        searchMessage = qsTr("Replaced %1 matches.").arg(parts.length - 1)
    }

    function updateCoverSnippet() {
        var text = editor.text
        var position = Math.max(0, Math.min(editor._editor.cursorPosition, text.length))
        var line = text.substring(0, position).split("\n").length - 1
        var lines = text.split("\n")
        var start = Math.max(0, line - 2)
        coverSnippet = lines.slice(start, start + 30).join("\n")
        coverSnippetFile = currentFile
    }

    function scheduleCoverPdfCapture() {
        ++coverPdfRevision
        if (pdfLoader.item && pdfLoader.item.visible && pdfLoader.item.status === PdfDocument.Ready
                && Qt.application.state === Qt.ApplicationActive)
            coverPdfTimer.restart()
    }

    function captureCoverPdf() {
        var view = pdfLoader.item
        if (!view || !view.visible || Qt.application.state !== Qt.ApplicationActive
                || view.status !== PdfDocument.Ready || view.width <= 0 || view.height <= 0)
            return
        var revision = coverPdfRevision
        var pdfPath = documentClient.pdfPath
        var scale = 256 / Math.max(view.width, view.height)
        var targetWidth = Math.max(1, Math.round(view.width * scale))
        var targetHeight = Math.max(1, Math.round(view.height * scale))
        var started = view.grabToImage(function(result) {
            if (revision !== page.coverPdfRevision || pdfPath !== documentClient.pdfPath
                    || view !== pdfLoader.item || !view.visible
                    || Qt.application.state !== Qt.ApplicationActive)
                return
            page.coverPdfSnapshot = result
            page.coverPdfError = ""
        }, Qt.size(targetWidth, targetHeight))
        if (!started)
            coverPdfError = qsTr("Could not capture the PDF preview.")
    }

    function activateCover() {
        if (started && typeof overleafClient.setCoverEditor === "function") {
            overleafClient.setCoverEditor(page)
            overleafClient.coverShowsProjects = false
            if (!localMode && typeof overleafClient.probeProjectComments === "function")
                overleafClient.probeProjectComments(projectId)
        }
    }

    function saveAndCompile() {
        if (offline)
            return
        if (documentClient.sourceBusy || documentClient.pdfBusy)
            return
        actionError = ""
        if (!currentFile.length) {
            actionError = qsTr("Open a project file before saving.")
            return
        }
        if (!compileRoot.length) {
            actionError = typstProject ? qsTr("Open a .typ file first to select the main document.")
                                       : qsTr("Open a .tex file first to select the main document.")
            return
        }
        saveDraft()
        if (dirty)
            return
        pendingCompileRoot = compileRoot
        documentClient.saveProjectSource(projectId, currentFile, baseText, baseKnown, editor.text)
    }

    function clearPythonHighlight() {
        pythonFormatting = true
        try {
            highlighter.clearPythonHighlight()
        } finally {
            pythonFormatting = false
        }
    }

    function runPythonBlock() {
        var wholeFile = /\.py$/i.test(currentFile)
        var blockFile = /\.(tex|typ)$/i.test(currentFile)
        var result = wholeFile
                     ? { ok: true, source: editor.text, start: 0, end: editor.text.length }
                     : blockFile ? PythonBlocks.extract(editor.text, editor._editor.cursorPosition,
                                                       /\.typ$/i.test(currentFile)) : null
        if (blockFile && !result.ok)
            return
        if (pythonWaiting && python)
            python.invalidate()
        pythonWaiting = false
        clearPythonHighlight()
        pendingPythonHighlightStart = -1
        pendingPythonHighlightLength = 0
        pendingPythonHighlightText = ""
        pendingPythonHighlightFile = ""
        if (/\.tex$/i.test(currentFile)) {
            pythonFormatting = true
            try {
                highlighter.highlightPythonFocus(result.start, result.end - result.start)
            } finally {
                pythonFormatting = false
            }
        }
        pythonResultVisible = true
        pythonResultText = ""
        pythonResultPlots = []
        pythonFullScreenSource = ""
        if (!/\.(tex|typ|py)$/i.test(currentFile)) {
            pythonResultText = qsTr("Open a TeX, Typst or Python document first.")
        } else if (!python) {
            pythonResultText = qsTr("The Python plugin is unavailable.")
        } else if (python.busy) {
            pythonResultText = qsTr("A Python block is already running.")
        } else {
            if (result.ok) {
                pendingPythonHighlightStart = result.start
                pendingPythonHighlightLength = result.end - result.start
                pendingPythonHighlightText = editor.text
                pendingPythonHighlightFile = currentFile
                pythonWaiting = true
                pythonResultText = qsTr("Running PythonвЂ¦")
                python.run(result.source)
            }
        }
        if (!panes.sideBySide && page.status === PageStatus.Active) {
            if (!attachedPdfPage)
                updatePdfNavigation()
            if (attachedPdfPage)
                pageStack.navigateForward()
        }
    }

    onCompileInProgressChanged: {
        if (compileInProgress) {
            clearPythonHighlight()
            pendingPythonHighlightStart = -1
            pendingPythonHighlightLength = 0
            pendingPythonHighlightText = ""
            pendingPythonHighlightFile = ""
            pythonResultPlots = []
            pythonFullScreenSource = ""
            pythonResultVisible = false
            pythonWaiting = false
            if (python)
                python.invalidate()
        }
    }

    Connections {
        target: page.python
        onFinished: {
            if (!page.pythonWaiting)
                return
            page.pythonWaiting = false
            var sections = []
            if (standardOutput.length)
                sections.push(qsTr("Standard output:") + "\n" + standardOutput)
            if (standardError.length)
                sections.push(qsTr("Standard error:") + "\n" + standardError)
            if (error.length)
                sections.push(error)
            page.pythonResultText = sections.length ? sections.join("\n\n") : qsTr("Python finished without output.")
            page.pythonResultPlots = plots || []
            if (executed && /\.typ$/i.test(page.currentFile) && page.pendingPythonHighlightStart >= 0
                    && page.pendingPythonHighlightFile === page.currentFile
                    && page.pendingPythonHighlightText === editor.text) {
                page.pythonFormatting = true
                try {
                    highlighter.highlightPythonRange(page.pendingPythonHighlightStart,
                                                     page.pendingPythonHighlightLength)
                } finally {
                    page.pythonFormatting = false
                }
            }
            page.pendingPythonHighlightStart = -1
            page.pendingPythonHighlightLength = 0
            page.pendingPythonHighlightText = ""
            page.pendingPythonHighlightFile = ""
        }
    }

    function saveLocalFile() {
        if (!localMode || !currentFile.length || documentClient.sourceBusy)
            return false
        saveDraft()
        if (dirty)
            return false
        actionError = ""
        pendingCompileRoot = ""
        documentClient.saveProjectSource(projectId, currentFile, baseText, baseKnown, editor.text)
        return !documentClient.sourceError.length && !dirty && editor.text === editorBase(baseText)
    }

    function saveBeforeFileOperation() {
        if (!currentFile.length || documentClient.sourceBusy)
            return false
        saveDraft()
        if (dirty)
            return false
        documentClient.saveProjectSource(projectId, currentFile, baseText, baseKnown, editor.text)
        return true
    }

    function finishFileOperationSave(path, text) {
        if (path !== currentFile || editor.text !== editorBase(text)) {
            saveDraft()
            return false
        }
        baseText = text
        baseKnown = true
        if (!pageDraftStore.saveFileWithBase(page.draftServer, draftProjectId, path,
                                             editorBase(text), text, true)) {
            dirty = true
            return false
        }
        dirty = false
        return true
    }

    function fileOperationFinished(action, path, type, newPath) {
        if (action !== "rename" && action !== "delete")
            return
        var includes = function(value) {
            return value === path || (type === "folder" && value.indexOf(path + "/") === 0)
        }
        var mapped = function(value) {
            return action === "rename" ? newPath + value.substring(path.length) : ""
        }
        var error = ""
        if (currentFile.length && includes(currentFile)) {
            currentFile = mapped(currentFile)
            if (currentFile.length) {
                if (!pageDraftStore.saveFileWithBase(page.draftServer, draftProjectId, currentFile,
                                                 editor.text, baseText, baseKnown))
                    error = pageDraftStore.error
            } else {
                initialized = false
                editor.text = ""
                showingCachedFile = false
                baseText = ""
                baseKnown = false
                dirty = false
                initialized = true
            }
            if (!pageDraftStore.saveLastFile(page.draftServer, draftProjectId, currentFile) && !error.length)
                error = pageDraftStore.error
            updateCoverSnippet()
        }
        if (compileRoot.length && includes(compileRoot)) {
            compileRoot = mapped(compileRoot)
            if (!pageDraftStore.saveCompileRoot(page.draftServer, draftProjectId, compileRoot) && !error.length)
                error = pageDraftStore.error
        }
        if (error.length)
            actionError = error
    }

    function adjustZoom(direction) {
        if (zoomTarget === "pdf") {
            if (pdfLoader.item)
                pdfLoader.item.zoom = Math.max(0.5, Math.min(6.0,
                                          pdfLoader.item.zoom * (direction > 0 ? 1.1 : 1 / 1.1)))
        } else {
            overleafClient.editorFontScale = Math.max(70, Math.min(160,
                                             overleafClient.editorFontScale + direction * 10))
        }
    }

    function openProjectFile(path) {
        if (offline) {
            documentClient.openProjectSource(projectId, path)
            return true
        }

        if (localMode && currentFile.length && path !== currentFile
                && (!baseKnown || editor.text !== editorBase(baseText)) && !saveLocalFile())
            return false
        saveDraft()
        if (dirty || documentClient.sourceBusy)
            return false
        if (!pageDraftStore.loadFile(page.draftServer, draftProjectId, path)) {
            actionError = pageDraftStore.error
            return false
        }
        if (pageDraftStore.exists) {
            initialized = false
            currentFile = path
            editor.text = pageDraftStore.text
            baseText = pageDraftStore.baseText
            baseKnown = pageDraftStore.baseKnown
            initialized = true
            showingCachedFile = true
        }
        documentClient.openProjectSource(projectId, path)
        return true
    }

    function openHistoryLocation(target) {
        var path = normalizeSyncPath(target.path || "")
        if (!path)
            return false
        pendingHistoryNavigation = { path: path, text: target.text || "" }
        if (path === currentFile && !documentClient.sourceBusy) {
            finishHistoryNavigation()
        } else if (!openProjectFile(path)) {
            pendingHistoryNavigation = null
            return false
        }
        return true
    }

    function finishHistoryNavigation() {
        var target = pendingHistoryNavigation
        if (!target || target.path !== currentFile)
            return
        pendingHistoryNavigation = null
        var fragment = target.text
        var index = fragment.length ? editor.text.indexOf(fragment) : -1
        if (index < 0 || editor.text.indexOf(fragment, index + 1) >= 0)
            return
        editor._editor.cursorPosition = index
        editor._editor.forceActiveFocus()
        var rect = editor._editor.positionToRectangle(index)
        var mapped = editor._editor.mapToItem(codePane.contentItem, rect.x, rect.y)
        codePane.contentY = Math.max(0, Math.min(codePane.contentHeight - codePane.height,
                                                mapped.y - codePane.height / 2))
        if (!localMode && !offline && documentClient.pdfPath.length && !documentClient.pdfBusy
                && !documentClient.sourceBusy && baseKnown && editor.text === baseText
                && (currentFile !== compiledSnapshotFile || editor.text === compiledSnapshotText)) {
            syncRequestFile = currentFile
            syncRequestText = editor.text
            var before = editor.text.substring(0, index).split("\n")
            overleafClient.syncSourceToPdf(projectId, currentFile, before.length, before[before.length - 1].length)
        }
    }

    function syncAllowed() {
        if (typstProject) {
            actionError = qsTr("SyncTeX is not available for Typst projects.")
            return false
        }
        if (offline) {
            actionError = qsTr("SyncTeX is not available offline.")
            return false
        }
        if (!documentClient.pdfPath.length || documentClient.pdfBusy || documentClient.sourceBusy) {
            actionError = qsTr("Compile the project and wait for the file to open before using SyncTeX.")
            return false
        }
        if (!currentFile.length || !baseKnown || editor.text !== editorBase(baseText)
                || (currentFile === compiledSnapshotFile && editor.text !== compiledSnapshotText)) {
            actionError = qsTr("Save and compile local changes before using SyncTeX.")
            return false
        }
        actionError = ""
        if (localMode && !localProjectClient.syncSourceCurrent(projectId, currentFile, editor.text))
            return false
        syncRequestFile = currentFile
        syncRequestText = editor.text
        return true
    }

    function normalizeSyncPath(path) {
        var parts = path.split("/")
        var normalized = []
        for (var i = 0; i < parts.length; ++i) {
            if (parts[i] === ".." || parts[i].indexOf("\\") !== -1)
                return ""
            if (parts[i].length && parts[i] !== ".")
                normalized.push(parts[i])
        }
        return normalized.length ? "/" + normalized.join("/") : ""
    }

    function moveToSource(position) {
        if (!baseKnown || editor.text !== editorBase(baseText)
                || (currentFile === compiledSnapshotFile && editor.text !== compiledSnapshotText)) {
            actionError = qsTr("The target file has local changes. Save and compile before using SyncTeX.")
            return
        }
        if (localMode && !localProjectClient.syncSourceCurrent(projectId, currentFile, editor.text))
            return
        var lines = editor.text.split("\n")
        if (position.line < 1 || position.line > lines.length) {
            actionError = qsTr("The SyncTeX source line is not available in this file.")
            return
        }
        var offset = 0
        for (var i = 0; i < position.line - 1; ++i)
            offset += lines[i].length + 1
        var column = position.column >= 0 ? position.column : 0
        editor._editor.cursorPosition = offset + Math.min(column, lines[position.line - 1].length)
        editor._editor.forceActiveFocus()
        if (attachedPdfPage && pageStack.currentPage === attachedPdfPage)
            pageStack.navigateBack()
        var rect = editor._editor.positionToRectangle(editor._editor.cursorPosition)
        var mapped = editor._editor.mapToItem(codePane.contentItem, rect.x, rect.y)
        codePane.contentY = Math.max(0, Math.min(codePane.contentHeight - codePane.height,
                                                mapped.y - codePane.height / 2))
    }

    function restoreLastFile() {
        if (lastFileRestored)
            return
        lastFileRestored = true
        if (initialFile.length) {
            openProjectFile(initialFile)
            return
        }
        var lastFile = pageDraftStore.loadLastFile(page.draftServer, draftProjectId)
        if (pageDraftStore.error.length) {
            actionError = pageDraftStore.error
            return
        }
        if (lastFile.length)
            openProjectFile(lastFile)
        else if (!hasStandaloneDraft) {
            if (compileRoot.length)
                openProjectFile(compileRoot)
            else
                documentClient.openMainProjectSource(projectId)
        }
    }

    function initializeEditor() {
        if (started)
            return
        draftProjectId = localMode && typeof localProjects !== "undefined"
                && typeof localProjects.projectDraftId === "function"
                ? localProjects.projectDraftId(projectId) : projectId
        if (!draftProjectId.length) {
            actionError = qsTr("Could not read the local project identity.")
            return
        }
        started = true
        if (typeof documentClient.restoreProjectPdf === "function")
            documentClient.restoreProjectPdf(projectId)
        if (offline) {
            initialized = true
            documentClient.openMainProjectSource(projectId)
            return
        }
        compileRoot = pageDraftStore.loadCompileRoot(page.draftServer, draftProjectId)
        if (pageDraftStore.error.length)
            return
        if (pageDraftStore.load(page.draftServer, draftProjectId)) {
            editor.text = pageDraftStore.text
            hasStandaloneDraft = pageDraftStore.exists
            initialized = true
        } else {
            return
        }
        restoreLastFile()
    }
    Component.onCompleted: {
        if (!deferOpen || status === PageStatus.Active)
            initializeEditor()
        if (status === PageStatus.Active)
            activateCover()
    }
    onStatusChanged: {
        if (status === PageStatus.Active) {
            aiClient.reload()
            if (deferOpen)
                initializeEditor()
            if (localMode && started && currentFile.length
                    && documentClient.sourceProject !== undefined
                    && documentClient.sourceProject !== projectId)
                documentClient.openProjectSource(projectId, currentFile)
            activateCover()
            pdfNavigationTimer.restart()
            scheduleCoverPdfCapture()
        } else {
            panes.wheelPointerTarget = ""
            clearAiCompletion()
            closeWolframResult()
            closeWolframInput()
            reversoPopup.close()
            aiGeneratorPopup.close()
            sciHubPopup.visible = false
        }
    }
    Component.onDestruction: {
        if (pythonWaiting && python)
            python.invalidate()
        if (started) {
            if (typeof overleafClient.setCoverEditor === "function" && overleafClient.coverEditor === page)
                overleafClient.setCoverEditor(null)
            saveDraft()
            if (!localMode || documentClient.sourceProject === undefined
                    || documentClient.sourceProject === projectId) {
                documentClient.closeProjectPdf()
                documentClient.closeProjectSource()
            }
        }
    }

    Connections {
        target: Qt.application
        onStateChanged: {
            if (Qt.application.state !== Qt.ApplicationActive) {
                if (coverSnippetTimer.running) {
                    coverSnippetTimer.stop()
                    page.updateCoverSnippet()
                }
                page.saveDraft()
                if (coverPdfTimer.running) {
                    coverPdfTimer.stop()
                }
                ++page.coverPdfRevision
            } else {
                page.scheduleCoverPdfCapture()
            }
        }
    }
    Connections {
        target: documentClient
        ignoreUnknownSignals: true
        onReconnected: {
            if (!page.started)
                return
            if (page.currentFile.length)
                documentClient.openProjectSource(page.projectId, page.currentFile)
            else
                documentClient.openMainProjectSource(page.projectId)
        }
        onSourceErrorChanged: {
            if (documentClient.sourceError.length && !documentClient.sourceBusy) {
                page.pendingCompileRoot = ""
                page.pendingSyncSource = null
                page.pendingHistoryNavigation = null
            }
        }
        onPdfPathChanged: {
            ++page.coverPdfRevision
            page.coverPdfSnapshot = null
            page.coverPdfError = ""
            if (!documentClient.pdfPath.length) {
                compileHintTimer.stop()
            } else {
                page.compiledSnapshotFile = page.pendingSnapshotFile
                page.compiledSnapshotText = page.pendingSnapshotText
                page.pendingSnapshotFile = ""
                page.pendingSnapshotText = ""
                if (!page.compileHintShown) {
                    page.compileHintShown = true
                    compileHintTimer.restart()
                }
            }
        }
        onSourceTextChanged: {
            if (!page.started || !documentClient.sourcePath.length)
                return
            if (page.localMode && documentClient.sourceProject !== undefined
                    && documentClient.sourceProject !== page.projectId)
                return
            if (page.offline) {
                page.initialized = false
                page.currentFile = documentClient.sourcePath
                editor.text = documentClient.sourceText
                page.baseText = editor.text
                page.baseKnown = true
                page.showingCachedFile = true
                page.initialized = true
                return
            }
            if (coverSnippetTimer.running) {
                coverSnippetTimer.stop()
                page.updateCoverSnippet()
            }
            if (!pageDraftStore.loadFile(page.draftServer, page.draftProjectId, documentClient.sourcePath))
                return
            page.initialized = false
            page.currentFile = documentClient.sourcePath
            page.showingCachedFile = false
            var useDraft = pageDraftStore.exists
                           && (!pageDraftStore.baseKnown || pageDraftStore.text !== page.editorBase(pageDraftStore.baseText))
            editor.text = useDraft ? pageDraftStore.text : documentClient.sourceText
            page.baseKnown = useDraft ? pageDraftStore.baseKnown : true
            page.baseText = useDraft ? pageDraftStore.baseText : documentClient.sourceText
            if (editor.text === page.editorBase(documentClient.sourceText)) {
                page.baseKnown = true
                page.baseText = documentClient.sourceText
            }
            page.actionError = page.localMode && useDraft && page.baseKnown
                               && page.baseText !== documentClient.sourceText
                               && editor.text !== page.editorBase(documentClient.sourceText)
                               ? qsTr("The file changed outside Abedul. Your draft was kept; review it before saving.")
                               : ""
            if (!useDraft && !pageDraftStore.saveFileWithBase(page.draftServer, page.draftProjectId,
                    page.currentFile, editor.text, page.baseText, true))
                page.actionError = pageDraftStore.error
            if ((page.typstProject ? /\.typ$/i : /\.tex$/i).test(page.currentFile)
                    && !page.pendingSyncSource && !page.pendingHistoryNavigation) {
                page.compileRoot = page.currentFile
                if (!pageDraftStore.saveCompileRoot(page.draftServer, page.draftProjectId, page.compileRoot))
                    page.actionError = pageDraftStore.error
            }
            if (!pageDraftStore.saveLastFile(page.draftServer, page.draftProjectId, page.currentFile))
                page.actionError = pageDraftStore.error
            page.initialized = true
            if (page.initialCursorPosition >= 0 && page.currentFile === page.initialFile) {
                editor._editor.cursorPosition = Math.min(page.initialCursorPosition, editor.text.length)
                page.initialCursorPosition = -1
            }
            if (!page.coverHasEdits)
                page.updateCoverSnippet()
            if (page.pendingSyncSource && page.pendingSyncSource.path === page.currentFile) {
                var location = page.pendingSyncSource
                page.pendingSyncSource = null
                page.moveToSource(location)
            }
            if (page.pendingHistoryNavigation && page.pendingHistoryNavigation.path === page.currentFile)
                page.finishHistoryNavigation()
        }
        onSourceSaved: {
            if (!page.started || path !== page.currentFile)
                return
            if (page.localMode && documentClient.sourceProject !== undefined
                    && documentClient.sourceProject !== page.projectId)
                return
            if (!page.pendingCompileRoot.length) {
                if (page.localMode)
                    page.finishFileOperationSave(path, text)
                return
            }
            page.baseText = text
            page.baseKnown = true
            if (!pageDraftStore.saveFileWithBase(page.draftServer, page.draftProjectId, path,
                                                 page.editorBase(text), text, true)) {
                page.dirty = true
                page.pendingCompileRoot = ""
                return
            }
            var root = page.pendingCompileRoot
            page.pendingCompileRoot = ""
            page.pendingSnapshotFile = path
            page.pendingSnapshotText = page.editorBase(text)
            documentClient.compileProjectPdf(page.projectId, root)
        }
        onSyncError: page.actionError = message
        onSyncPdfPositions: {
            if (page.syncRequestFile !== page.currentFile || page.syncRequestText !== editor.text) {
                page.actionError = qsTr("The source changed while SyncTeX was running.")
                return
            }
            if (pdfLoader.item && positions.length) {
                pdfLoader.item.showSyncPosition(positions[0])
                if (!panes.sideBySide && page.attachedPdfPage && page.status === PageStatus.Active)
                    pageStack.navigateForward()
            }
        }
        onSyncSourcePositions: {
            if (page.syncRequestFile !== page.currentFile || page.syncRequestText !== editor.text) {
                page.actionError = qsTr("The source changed while SyncTeX was running.")
                return
            }
            if (!positions.length)
                return
            var position = positions[0]
            var path = page.normalizeSyncPath(position.file)
            if (page.localMode && path.length)
                path = path.substring(1)
            if (!path) {
                page.actionError = qsTr("The server returned an invalid source path.")
                return
            }
            position.path = path
            if (path === page.currentFile) {
                page.moveToSource(position)
            } else {
                page.pendingSyncSource = position
                if (!page.openProjectFile(path))
                    page.pendingSyncSource = null
            }
        }
    }

    PdfGeometry {
        id: pdfGeometry
        objectName: "pdfGeometry"
        path: documentClient.pdfPath
    }

    OpenCachedPdf {
        id: externalPdf
    }

    function syncEditorAt(x, y) {
        if (!page.syncAllowed())
            return
        var index = editor._editor.positionAt(x, y)
        if (index < 0)
            return
        var before = editor.text.substring(0, index).split("\n")
        documentClient.syncSourceToPdf(page.projectId, page.currentFile,
                                       before.length, before[before.length - 1].length)
    }

    DoubleTapMonitor {
        target: page.status === PageStatus.Active && page.started && !editorOnboarding.visible
                && !page.utilityPopupOpen ? editor._editor : null
        mouseEnabled: false
        onDoubleTapped: page.syncEditorAt(x, y)
    }

    Shortcut {
        objectName: "pythonRunShortcut"
        sequence: "Ctrl+P"
        enabled: page.status === PageStatus.Active && page.initialized && editor.enabled
                 && !page.compileInProgress && editor._editor.activeFocus && !editor._editor.inputMethodComposing
        autoRepeat: false
        onActivated: page.runPythonBlock()
    }
    Shortcut {
        objectName: "editorRedoShortcut"
        sequence: "Ctrl+Y"
        enabled: page.status === PageStatus.Active && page.initialized && !page.offline
                 && editor.enabled && editor._editor.activeFocus && !editor._editor.inputMethodComposing
        onActivated: editor._editor.redo()
    }
    Shortcut {
        objectName: "wolframAlphaShortcut"
        sequence: "Ctrl+W"
        enabled: page.status === PageStatus.Active && page.initialized && editor.enabled
                 && editor._editor.activeFocus && !editor._editor.inputMethodComposing && !wolframClient.busy
        autoRepeat: false
        onActivated: page.requestWolframResult()
    }
    Shortcut {
        objectName: "reversoShortcut"
        sequence: "Ctrl+R"
        enabled: page.status === PageStatus.Active && page.initialized && editor.enabled
                 && editor._editor.activeFocus && !editor._editor.inputMethodComposing
        autoRepeat: false
        onActivated: page.translateReversoWord()
    }
    Shortcut {
        objectName: "aiCompletionShortcut"
        sequence: "Ctrl+I"
        enabled: page.aiEnabled && page.status === PageStatus.Active && !page.offline
                 && editor.enabled && editor._editor.activeFocus && !aiClient.busy
        autoRepeat: false
        onActivated: page.requestAiCompletion()
    }
    Shortcut {
        objectName: "aiGeneratorShortcut"
        sequence: "Ctrl+Shift+I"
        enabled: page.aiEnabled && page.status === PageStatus.Active
        onActivated: page.openAiGenerator()
    }
    Shortcut {
        objectName: "saveAndCompileShortcut"
        sequence: StandardKey.Save
        enabled: page.status === PageStatus.Active
        autoRepeat: false
        onActivated: page.saveAndCompile()
    }
    Shortcut {
        objectName: "editorSearchShortcut"
        sequence: "Ctrl+F"
        enabled: page.status === PageStatus.Active
        onActivated: {
            page.searchVisible = true
            searchInput.forceActiveFocus()
        }
    }
    Shortcut {
        objectName: "searchCloseShortcut"
        sequence: "Escape"
        enabled: page.status === PageStatus.Active && page.searchVisible && !page.utilityPopupOpen
                 && !searchInput.inputMethodComposing && !replaceInput.inputMethodComposing
                 && !editor.inputMethodComposing
        autoRepeat: false
        onActivated: page.searchVisible = false
    }
    Shortcut {
        objectName: "utilityPopupCloseShortcut"
        sequence: "Escape"
        enabled: page.status === PageStatus.Active && page.utilityPopupOpen
        autoRepeat: false
        onActivated: page.dismissUtilityPopups()
    }
    Shortcut {
        objectName: "searchPreviousShortcut"
        sequence: "Up"
        enabled: page.status === PageStatus.Active && page.searchVisible && editor.enabled
                 && searchInput.text.length > 0
                 && (searchInput._editor.activeFocus || replaceInput._editor.activeFocus)
                 && !searchInput.inputMethodComposing && !replaceInput.inputMethodComposing
        onActivated: page.findText(true)
    }
    Shortcut {
        objectName: "searchNextShortcut"
        sequence: "Down"
        enabled: page.status === PageStatus.Active && page.searchVisible && editor.enabled
                 && searchInput.text.length > 0
                 && (searchInput._editor.activeFocus || replaceInput._editor.activeFocus)
                 && !searchInput.inputMethodComposing && !replaceInput.inputMethodComposing
        onActivated: page.findText(false)
    }
    Shortcut {
        objectName: "searchReplaceShortcut"
        sequence: "Tab"
        enabled: page.status === PageStatus.Active && page.searchVisible && !page.offline && editor.enabled
                 && searchInput.text.length > 0 && replaceInput.text.length > 0
                 && (searchInput._editor.activeFocus || replaceInput._editor.activeFocus)
                 && !searchInput.inputMethodComposing && !replaceInput.inputMethodComposing
                 && !editor.inputMethodComposing
        autoRepeat: false
        onActivated: page.replaceMatch()
    }
    Shortcut {
        sequence: StandardKey.ZoomIn
        enabled: page.status === PageStatus.Active
        onActivated: page.adjustZoom(1)
    }
    Shortcut {
        sequence: StandardKey.ZoomOut
        enabled: page.status === PageStatus.Active
        onActivated: page.adjustZoom(-1)
    }
    Connections {
        target: editor._editor
        onActiveFocusChanged: {
            if (editor._editor.activeFocus && !pdfHover.containsMouse)
                page.zoomTarget = "editor"
            page.clearAiCompletion()
        }
        onCursorPositionChanged: {
            page.clearAiCompletion()
            page.closeWolframResult()
        }
        onSelectionStartChanged: page.clearAiCompletion()
        onSelectionEndChanged: page.clearAiCompletion()
        onInputMethodComposingChanged: page.clearAiCompletion()
    }

    Timer {
        id: saveTimer
        interval: 500
        onTriggered: page.saveDraft()
    }
    Timer {
        id: completionHintUpdate
        interval: 0
        onTriggered: {
            if (page.completionAvailable && !page.completionWasAvailable) {
                page.completionTabHintActive = overleafClient.completionHintCount < 5
                if (page.completionTabHintActive)
                    overleafClient.recordCompletionHintShown()
            } else if (!page.completionAvailable) {
                page.completionTabHintActive = false
            }
            page.completionWasAvailable = page.completionAvailable
        }
    }
    Timer {
        id: coverSnippetTimer
        interval: 0
        onTriggered: page.updateCoverSnippet()
    }
    Timer {
        id: coverPdfTimer
        objectName: "coverPdfTimer"
        interval: 600
        onTriggered: page.captureCoverPdf()
    }

    Timer {
        id: compileHintTimer
        objectName: "compileHintTimer"
        interval: 5000
    }

    Flickable {
        id: editorAppBarScroller
        objectName: "editorAppBarScroller"
        anchors.top: parent.top
        width: parent.width
        height: editorAppBar.height
        z: Theme.ZOrderHeader
        clip: true
        contentWidth: {
            var required = page.editorToolbarMargins
            for (var i = 0; i < editorAppBar.content.length; ++i) {
                var item = editorAppBar.content[i]
                if (item.visible)
                    required += item.hasOwnProperty("fixedWidth") ? item.fixedWidth : item.implicitWidth
            }
            return Math.max(width, required)
        }
        contentHeight: height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentWidth > width
        onWidthChanged: contentX = Math.max(0, Math.min(contentX, contentWidth - width))
        onContentWidthChanged: contentX = Math.max(0, Math.min(contentX, contentWidth - width))

        HorizontalScrollDecorator {}
    }
    MouseArea {
        anchors.top: editorAppBarScroller.top
        width: page.width
        height: editorAppBarScroller.height
        z: Theme.ZOrderHeader + 1
        enabled: page.utilityPopupOpen
        onClicked: page.dismissUtilityPopups()
    }

    Component {
        id: compilationLogPage
        Page {
            id: logPage
            objectName: "localCompilationLogPage"
            property string logText: ""
            property var diagnostics: []
            allowedOrientations: Orientation.All
            AppBar {
                id: logAppBar
                objectName: "localLogAppBar"
                headerText: qsTr("Compilation log")
                AppBarSpacer { fixedWidth: 0 }
                AppBarButton {
                    objectName: "copyCompilationLog"
                    context: qsTr("Copy")
                    Accessible.name: qsTr("Copy")
                    icon.source: "image://theme/icon-splus-copy"
                    enabled: logPage.logText.length > 0
                    onClicked: {
                        clipboardText.selectAll()
                        clipboardText.copy()
                        clipboardText.deselect()
                    }
                }
            }
            TextEdit {
                id: clipboardText
                visible: false
                readOnly: true
                text: logPage.logText
                textFormat: TextEdit.PlainText
            }
            SilicaFlickable {
                objectName: "localLogFlickable"
                anchors.top: logAppBar.bottom
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                contentHeight: logContent.height + 2 * Theme.paddingLarge
                Column {
                    id: logContent
                    y: Theme.paddingLarge
                    width: parent.width
                    Repeater {
                        model: logPage.diagnostics
                        BackgroundItem {
                            objectName: "typstDiagnostic"
                            width: logContent.width
                            height: diagnosticLabel.height + 2 * Theme.paddingMedium
                            onClicked: {
                                if (page.openCompileDiagnostic(modelData))
                                    pageStack.pop(page)
                            }
                            Label {
                                id: diagnosticLabel
                                x: Theme.horizontalPageMargin
                                y: Theme.paddingMedium
                                width: parent.width - 2 * x
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                color: Theme.highlightColor
                                text: modelData.message
                            }
                        }
                    }
                    Label {
                        id: logLabel
                        objectName: "localLogText"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: logPage.logText
                    }
                }
                VerticalScrollDecorator {}
            }
        }
    }

    Binding {
        target: focusedPdfPreviewAction.parent
        property: "anchors.rightMargin"
        value: page.editorToolbarRightMargin
        when: !overleafClient.twoPaneLayout
    }

    AppBar {
        id: editorAppBar
        objectName: "editorAppBar"
        parent: editorAppBarScroller.contentItem
        width: editorAppBarScroller.contentWidth
        headerText: page.projectName
        maximumHeaderWidth: Theme.dp(360)

        AppBarButton {
            id: compileAction
            objectName: "saveAndCompile"
            text: qsTr("Compile")
            context: qsTr("Compile")
            icon.source: "image://theme/icon-m-play"
            layoutDirection: Qt.LeftToRight
            visible: page.editorActionOnToolbar(objectName)
            enabled: !page.offline && !documentClient.sourceBusy && !documentClient.pdfBusy
            onClicked: page.saveAndCompile()
        }
        AppBarButton {
            id: compilationLogAction
            objectName: "editorCompilationLog"
            context: qsTr("Compilation log")
            icon.source: "image://theme/icon-m-file-note"
            visible: page.localMode && page.editorActionOnToolbar(objectName)
            enabled: page.localCompilationLogAvailable
            onClicked: page.openCompilationLog()
        }
        AppBarButton {
            id: filesAction
            objectName: "editorProjectFiles"
            text: page.compactToolbarLabels ? "" : qsTr("Files")
            context: qsTr("Files")
            Accessible.name: qsTr("Files")
            icon.source: "image://theme/icon-m-file-folder"
            layoutDirection: Qt.LeftToRight
            onClicked: pageStack.push(Qt.resolvedUrl(page.localMode
                                                     ? "LocalProjectFilesPage.qml" : "ProjectFilesPage.qml"), {
                "projectId": page.projectId,
                "projectName": page.projectName,
                "editorPage": page
            })
        }
        AppBarButton {
            id: moreAction
            objectName: "editorMoreActions"
            text: page.compactToolbarLabels ? "" : qsTr("More")
            context: qsTr("More")
            Accessible.name: qsTr("More")
            icon.source: "image://theme/icon-m-menu"
            layoutDirection: Qt.LeftToRight
            visible: page.editorToolbarLayout.hasHidden || page.editorToolbarLayout.overflow.length > 0
            onClicked: moreActionsPopup.open()

            PopupMenu {
                id: moreActionsPopup
                objectName: "editorMorePopup"
                preferredWidth: Math.min(page.width - 2 * Theme.horizontalPageMargin, Theme.dp(420))
                headerBackground: PopupMenuHeader.SolidBackground
                headerText: qsTr("More")

                PopupMenuItem {
                    objectName: "moreInsertDoi"
                    text: qsTr("Insert from DOIвЂ¦")
                    visible: page.bibliographyFile && page.editorActionInMore("editorDoi")
                    enabled: page.initialized && editor.enabled
                    onClicked: page.openDoiDialog()
                }
                PopupMenuItem {
                    objectName: "moreSaveAndCompile"
                    text: qsTr("Compile")
                    visible: page.editorActionInMore("saveAndCompile")
                    enabled: !page.offline && !documentClient.sourceBusy && !documentClient.pdfBusy
                    onClicked: page.saveAndCompile()
                }
                PopupMenuItem {
                    objectName: "moreCompilationLog"
                    text: qsTr("Compilation log")
                    visible: page.localMode && page.editorActionInMore("editorCompilationLog")
                    enabled: page.localCompilationLogAvailable
                    onClicked: page.openCompilationLog()
                }
                PopupMenuItem {
                    objectName: "moreDownloadProjectArchive"
                    text: qsTr("Download saved project ZIP")
                    visible: !page.localMode && page.editorActionInMore("downloadProjectArchive")
                    enabled: !page.offline && !overleafClient.archiveBusy
                    onClicked: overleafClient.downloadProjectArchive(page.projectId)
                }

                PopupMenuItem {
                    objectName: "moreOpenCachedPdf"
                    text: qsTr("Open PDF in another app")
                    visible: !page.localMode && page.editorActionInMore("openCachedPdf")
                    enabled: documentClient.pdfPath.length > 0 && !documentClient.pdfBusy
                    onClicked: externalPdf.open()
                }
                PopupMenuItem {
                    objectName: "moreEditorSearch"
                    text: qsTr("Find and replace")
                    visible: page.editorActionInMore("editorSearch")
                    onClicked: {
                        page.searchVisible = true
                        searchInput.forceActiveFocus()
                    }
                }
                PopupMenuItem {
                    objectName: "moreProjectChat"
                    text: qsTr("Chat")
                    visible: !page.localMode && !page.offline && page.editorActionInMore("projectChat")
                    onClicked: pageStack.push(Qt.resolvedUrl("ProjectCollaborationPage.qml"), {
                        "projectId": page.projectId, "mode": "chat"
                    })
                }
                PopupMenuItem {
                    objectName: "moreProjectHistory"
                    text: qsTr("History")
                    visible: !page.localMode && !page.offline && page.editorActionInMore("projectHistory")
                    onClicked: pageStack.push(Qt.resolvedUrl("ProjectCollaborationPage.qml"), {
                        "projectId": page.projectId, "mode": "history", "editorPage": page
                    })
                }
                PopupMenuItem {
                    objectName: "moreProjectSharing"
                    text: qsTr("Access")
                    visible: !page.localMode && !page.offline && page.editorActionInMore("projectSharing")
                    onClicked: pageStack.push(Qt.resolvedUrl("ProjectCollaborationPage.qml"), {
                        "projectId": page.projectId, "mode": "share"
                    })
                }
                PopupMenuItem {
                    objectName: "moreProjectComments"
                    text: qsTr("Comments")
                    visible: !page.localMode && !page.offline && page.editorActionInMore("projectComments")
                    enabled: overleafClient.commentsAvailable
                    onClicked: pageStack.push(Qt.resolvedUrl("ProjectCollaborationPage.qml"), {
                        "projectId": page.projectId, "mode": "comments"
                    })
                }
                PopupMenuItem {
                    objectName: "moreEditorReverso"
                    text: qsTr("Reverso")
                    visible: page.editorActionInMore("editorReverso")
                    enabled: page.status === PageStatus.Active
                    onClicked: page.openReverso()
                }
                PopupMenuItem {
                    objectName: "moreEditorWolframAlpha"
                    text: qsTr("WolframAlpha")
                    visible: page.editorActionInMore("editorWolframAlpha")
                    enabled: page.status === PageStatus.Active
                    onClicked: page.openWolframInput()
                }
                PopupMenuItem {
                    objectName: "moreEditorSciHub"
                    text: qsTr("Sci-Hub")
                    visible: page.editorActionInMore("editorSciHub")
                    enabled: page.status === PageStatus.Active
                    onClicked: page.openSciHub()
                }
                PopupMenuItem {
                    objectName: "moreAiAssistant"
                    text: qsTr("Generate with AI")
                    visible: page.aiEnabled && page.editorActionInMore("editorAiAssistant")
                    onClicked: page.openAiGenerator()
                }
                PopupMenuItem {
                    objectName: "moreKeyboardShortcuts"
                    text: qsTr("Keyboard shortcuts")
                    visible: page.editorActionInMore("editorKeyboardShortcuts")
                    onClicked: moreShortcutsPopup.open()
                }
                PopupMenuItem {
                    objectName: "moreEditorSettings"
                    text: qsTr("Settings")
                    visible: page.editorActionInMore("editorSettings")
                    onClicked: pageStack.push(Qt.resolvedUrl("SettingsPage.qml"))
                }
            }

            PopupMenu {
                id: moreShortcutsPopup
                objectName: "editorMoreShortcutsPopup"
                preferredWidth: Math.min(page.width - 2 * Theme.horizontalPageMargin, Theme.dp(420))
                headerBackground: PopupMenuHeader.SolidBackground
                headerText: qsTr("Keyboard shortcuts")

                Item {
                    width: parent.width
                    height: moreShortcutList.implicitHeight + 2 * Theme.paddingMedium

                    Label {
                        id: moreShortcutList
                        objectName: "editorMoreShortcutList"
                        anchors {
                            top: parent.top
                            left: parent.left
                            right: parent.right
                            margins: Theme.paddingMedium
                        }
                        wrapMode: Text.WordWrap
                        font.pixelSize: Theme.fontSizeSmall
                        text: page.keyboardShortcutHintText
                    }
                }
            }
        }
        AppBarSpacer {
            objectName: "editorRightActionsSpacer"
        }
        AppBarButton {
            id: archiveAction
            objectName: "downloadProjectArchive"
            preferredWidth: Theme.dp(72)
            context: qsTr("Download saved project ZIP")
            icon.source: "image://theme/icon-splus-downloads"
            visible: !page.localMode && page.editorActionOnToolbar(objectName)
            enabled: !page.offline && !overleafClient.archiveBusy
            onClicked: overleafClient.downloadProjectArchive(page.projectId)
        }
        AppBarButton {
            id: externalPdfAction
            objectName: "openCachedPdf"
            preferredWidth: Theme.dp(72)
            context: qsTr("Open PDF in another app")
            icon.source: "image://theme/icon-m-file-pdf"
            visible: !page.localMode && page.editorActionOnToolbar(objectName)
            enabled: documentClient.pdfPath.length > 0 && !documentClient.pdfBusy
            onClicked: externalPdf.open()
        }
        AppBarButton {
            id: searchAction
            objectName: "editorSearch"
            preferredWidth: Theme.dp(72)
            context: qsTr("Find and replace")
            icon.source: "image://theme/icon-m-search"
            visible: page.editorActionOnToolbar(objectName)
            onClicked: {
                page.searchVisible = true
                searchInput.forceActiveFocus()
            }
        }
        AppBarButton {
            id: chatAction
            objectName: "projectChat"
            preferredWidth: Theme.dp(72)
            context: qsTr("Chat")
            icon.source: "image://theme/icon-m-chat"
            layoutDirection: Qt.LeftToRight
            visible: !page.localMode && !page.offline && page.editorActionOnToolbar(objectName)
            onClicked: pageStack.push(Qt.resolvedUrl("ProjectCollaborationPage.qml"), {
                "projectId": page.projectId, "mode": "chat"
            })
        }
        AppBarButton {
            id: historyAction
            objectName: "projectHistory"
            preferredWidth: Theme.dp(72)
            context: qsTr("History")
            icon.source: "image://theme/icon-m-clock"
            layoutDirection: Qt.LeftToRight
            visible: !page.localMode && !page.offline && page.editorActionOnToolbar(objectName)
            onClicked: pageStack.push(Qt.resolvedUrl("ProjectCollaborationPage.qml"), {
                "projectId": page.projectId, "mode": "history", "editorPage": page
            })
        }
        AppBarButton {
            id: sharingAction
            objectName: "projectSharing"
            preferredWidth: Theme.dp(72)
            context: qsTr("Access")
            icon.source: "image://theme/icon-m-share"
            layoutDirection: Qt.LeftToRight
            visible: !page.localMode && !page.offline && page.editorActionOnToolbar(objectName)
            onClicked: pageStack.push(Qt.resolvedUrl("ProjectCollaborationPage.qml"), {
                "projectId": page.projectId, "mode": "share"
            })
        }
        AppBarButton {
            id: commentsAction
            objectName: "projectComments"
            preferredWidth: Theme.dp(72)
            context: overleafClient.commentsAvailable ? qsTr("Comments") : qsTr("Comments unavailable")
            icon.source: Qt.resolvedUrl("../icons/comments.png")
            layoutDirection: Qt.LeftToRight
            visible: !page.localMode && !page.offline && page.editorActionOnToolbar(objectName)
            enabled: overleafClient.commentsAvailable
            onClicked: pageStack.push(Qt.resolvedUrl("ProjectCollaborationPage.qml"), {
                "projectId": page.projectId, "mode": "comments"
            })
        }
        AppBarButton {
            id: reversoAction
            objectName: "editorReverso"
            preferredWidth: Theme.dp(72)
            visible: page.editorActionOnToolbar(objectName)
            Image {
                objectName: "editorReversoIcon"
                anchors.centerIn: parent
                width: Theme.iconSizeSmallPlus
                height: width
                fillMode: Image.PreserveAspectFit
                source: Qt.resolvedUrl("../icons/translate.png")
                opacity: parent.enabled ? 1 : Theme.opacityLow
            }
            context: qsTr("Reverso")
            enabled: page.status === PageStatus.Active
            onClicked: page.openReverso()
        }
        AppBarButton {
            id: doiAction
            objectName: "editorDoi"
            preferredWidth: Theme.dp(72)
            context: qsTr("BibTeX from DOI")
            Accessible.name: context
            visible: page.bibliographyFile && page.editorActionOnToolbar(objectName)
            enabled: page.initialized && editor.enabled
            BibtexIcon {
                objectName: "editorDoiIcon"
                anchors.centerIn: parent
                width: Theme.dp(64)
                height: Theme.dp(32)
                color: doiAction.down || doiAction.highlighted || doiAction._highlightedByAppBar
                       ? doiAction.highlightColor : doiAction.color
                opacity: doiAction.enabled ? 1 : Theme.opacityLow
            }
            onClicked: page.openDoiDialog()
        }
        AppBarButton {
            id: wolframAction
            objectName: "editorWolframAlpha"
            visible: page.editorActionOnToolbar(objectName)
            context: qsTr("WolframAlpha")
            preferredWidth: Theme.dp(72)
            Image {
                objectName: "editorWolframAlphaIcon"
                anchors.centerIn: parent
                width: Theme.iconSizeSmallPlus
                height: width
                fillMode: Image.PreserveAspectFit
                source: Qt.resolvedUrl(Theme.colorScheme === Theme.LightOnDark
                                       ? "../icons/rheniumbeta-dark.png" : "../icons/rheniumbeta-light.png")
                opacity: parent.enabled ? 1 : Theme.opacityLow
            }
            enabled: page.status === PageStatus.Active
            onClicked: page.openWolframInput()
        }
        AppBarButton {
            id: sciHubAction
            objectName: "editorSciHub"
            preferredWidth: Theme.dp(72)
            visible: page.editorActionOnToolbar(objectName)
            context: qsTr("Sci-Hub")
            Image {
                objectName: "editorSciHubIcon"
                anchors.centerIn: parent
                width: Theme.iconSizeSmallPlus
                height: width
                fillMode: Image.PreserveAspectFit
                source: Qt.resolvedUrl(Theme.colorScheme === Theme.LightOnDark
                                       ? "../icons/scihub-light.png" : "../icons/scihub.png")
                opacity: parent.enabled ? 1 : Theme.opacityLow
            }
            enabled: page.status === PageStatus.Active
            onClicked: page.openSciHub()
        }
        AppBarButton {
            id: aiAction
            objectName: "editorAiAssistant"
            preferredWidth: Theme.dp(72)
            context: qsTr("Generate with AI")
            icon.source: Qt.resolvedUrl("../icons/ai.png")
            layoutDirection: Qt.LeftToRight
            visible: page.aiEnabled && page.editorActionOnToolbar(objectName)
            onClicked: page.openAiGenerator()
        }
        AppBarButton {
            id: shortcutsAction
            objectName: "editorKeyboardShortcuts"
            preferredWidth: Theme.dp(72)
            context: qsTr("Keyboard shortcuts")
            icon.source: "image://theme/icon-m-keyboard"
            visible: page.editorActionOnToolbar(objectName)
            onClicked: shortcutsPopup.open()

            PopupMenu {
                id: shortcutsPopup
                objectName: "editorShortcutsPopup"
                preferredWidth: Math.min(page.width - 2 * Theme.horizontalPageMargin, Theme.dp(420))
                headerBackground: PopupMenuHeader.SolidBackground
                headerText: qsTr("Keyboard shortcuts")

                Item {
                    width: parent.width
                    height: shortcutList.implicitHeight + 2 * Theme.paddingMedium

                    Label {
                        id: shortcutList
                        objectName: "editorShortcutList"
                        anchors {
                            top: parent.top
                            left: parent.left
                            right: parent.right
                            margins: Theme.paddingMedium
                        }
                        wrapMode: Text.WordWrap
                        font.pixelSize: Theme.fontSizeSmall
                        text: page.keyboardShortcutHintText
                    }
                }
            }
        }
        AppBarButton {
            id: settingsAction
            objectName: "editorSettings"
            preferredWidth: Theme.dp(72)
            context: qsTr("Settings")
            icon.source: "image://theme/icon-splus-setting"
            visible: page.editorActionOnToolbar(objectName)
            onClicked: pageStack.push(Qt.resolvedUrl("SettingsPage.qml"))
        }
        AppBarButton {
            id: focusedPdfPreviewAction
            objectName: "editorPdfPreviewAction"
            preferredWidth: Theme.dp(72)
            context: qsTr("Open PDF preview")
            Accessible.name: context
            visible: !overleafClient.twoPaneLayout
            enabled: page.forwardNavigation
            onClicked: pageStack.navigateForward()

            Label {
                objectName: "editorPdfPreviewGlyph"
                anchors.centerIn: parent
                text: "PDF"
                font.bold: true
                font.pixelSize: Theme.fontSizeSmall
                color: focusedPdfPreviewAction.down || focusedPdfPreviewAction.highlighted
                       || focusedPdfPreviewAction._highlightedByAppBar
                       ? focusedPdfPreviewAction.highlightColor : focusedPdfPreviewAction.color
            }
        }
    }

    Item {
        id: headerPane
        objectName: "editorContent"
        anchors.top: editorAppBarScroller.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        clip: true
        MouseArea {
            objectName: "utilityPopupDismissArea"
            anchors.fill: parent
            z: 19
            enabled: page.utilityPopupOpen && !page.wolframVisible
            onClicked: page.dismissUtilityPopups()
        }
        Rectangle {
            id: sciHubPopup
            objectName: "sciHubPopup"
            readonly property real hatOverhang: Math.min(parent.width / 4, Theme.itemSizeMedium * 1.15)
            anchors.top: parent.top
            anchors.right: parent.right
            z: 23
            width: Math.max(0, Math.min(parent.width - hatOverhang, Theme.itemSizeLarge * 5))
            height: Math.max(0, Math.min(parent.height, sciHubContent.height + 2 * Theme.paddingLarge))
            visible: false
            color: page.editorBackground
            border.color: editor.color
            radius: Theme.paddingLarge
            MouseArea { anchors.fill: parent }
            Image {
                id: sciHubHat
                objectName: "sciHubHat"
                parent: page
                readonly property real baseX: -Math.min(Math.max(0, width - Theme.paddingLarge - Theme.paddingSmall),
                                                        sciHubPopup.hatOverhang)
                x: headerPane.x + sciHubPopup.x + baseX + sciHubHatMetrics.advanceWidth("Sci")
                y: headerPane.y + sciHubPopup.y - height * 0.62 - sciHubHatMetrics.height / 3
                z: Theme.ZOrderHeader + 2
                visible: sciHubPopup.visible
                width: Math.min(sciHubPopup.width / 3, Theme.itemSizeMedium * 1.5)
                height: width * 178 / 224
                fillMode: Image.PreserveAspectFit
                source: Qt.resolvedUrl("../icons/scihub-hat.png")
                FontMetrics {
                    id: sciHubHatMetrics
                    font: sciHubTitle.font
                }
            }
            SilicaFlickable {
                anchors.fill: parent
                anchors.margins: Theme.paddingLarge
                contentHeight: sciHubContent.height
                clip: true
                Column {
                    id: sciHubContent
                    width: parent.width
                    Row {
                        width: parent.width
                        Label {
                            id: sciHubTitle
                            objectName: "sciHubTitle"
                            width: parent.width
                            height: Theme.itemSizeSmall
                            verticalAlignment: Text.AlignVCenter
                            text: qsTr("Sci-Hub")
                            color: editor.color
                        }
                    }
                    Item {
                        width: parent.width
                        height: Math.max(sciHubInput.y + sciHubInput.height,
                                         sciHubSearch.y + sciHubSearch.height)
                        TextField {
                            id: sciHubInput
                            objectName: "sciHubInput"
                            anchors.left: parent.left
                            anchors.right: sciHubSearch.left
                            anchors.rightMargin: Theme.paddingSmall
                            y: Math.max(0, sciHubSearch.height / 2
                                - sciHubInput._editor.mapToItem(sciHubInput, 0,
                                    sciHubInput._editor.height / 2).y)
                            label: qsTr("DOI or article URL")
                            EnterKey.onClicked: if (sciHubInput.text.trim().length) page.openSciHubSearch()
                        }
                        Rectangle {
                            id: sciHubSearch
                            objectName: "sciHubSearch"
                            anchors.right: parent.right
                            y: Math.max(0, sciHubInput._editor.mapToItem(parent, 0,
                                sciHubInput._editor.height / 2).y - height / 2)
                            width: Math.min(parent.width * 0.3, Theme.itemSizeLarge)
                            height: width
                            radius: width / 2
                            color: "#cd181b"
                            border.color: "white"
                            border.width: Math.max(2, Theme.paddingSmall / 2)
                            enabled: sciHubInput.text.trim().length > 0
                            opacity: enabled ? 1 : Theme.opacityLow
                            activeFocusOnTab: true
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Open")
                            Keys.onReturnPressed: page.openSciHubSearch()
                            Keys.onEnterPressed: page.openSciHubSearch()
                            Text {
                                anchors.centerIn: parent
                                color: "white"
                                text: "РіРѕРї"
                                font.bold: true
                                font.pixelSize: Theme.fontSizeLarge
                            }
                            MouseArea { anchors.fill: parent; onClicked: page.openSciHubSearch() }
                        }
                    }
                    ErrorNotice {
                        id: sciHubError
                    }
                }
            }
        }
        AiAssistantPopup {
            id: aiGeneratorPopup
            anchors.top: parent.top
            anchors.right: parent.right
            z: 22
            client: aiGeneratorClient
            editorPage: page
            textColor: editor.color
            backgroundColor: page.editorBackground
        }
        ReversoPopup {
            id: reversoPopup
            property point editorOrigin: {
                var paneX = panes.x
                var paneY = panes.y
                var codeX = codePane.x
                var codeY = codePane.y
                return codePane.mapToItem(headerPane, 0, 0)
            }
            property point cursorPoint: completionPopup.cursorPoint
            property real cursorTop: Math.max(0, Math.min(codePane.height, cursorPoint.y))
            property real cursorBottom: Math.max(0, Math.min(codePane.height,
                cursorPoint.y + editor._editor.cursorRectangle.height))
            property real spaceAbove: cursorTop
            property real spaceBelow: codePane.height - cursorBottom
            property bool placeBelow: spaceBelow >= preferredHeight || spaceBelow >= spaceAbove
            maximumWidth: reverseDirection ? codePane.width : headerPane.width
            maximumHeight: reverseDirection ? (placeBelow ? spaceBelow : spaceAbove) : headerPane.height
            x: reverseDirection
               ? editorOrigin.x + Math.max(0, Math.min(codePane.width - width, cursorPoint.x))
               : headerPane.width - width
            y: reverseDirection
               ? editorOrigin.y + (placeBelow ? cursorBottom : cursorTop - height)
               : 0
            z: 21
            textColor: editor.color
            backgroundColor: page.editorBackground
        }
        Rectangle {
            id: wolframInputPopup
            objectName: "wolframAlphaInputPopup"
            anchors.top: parent.top
            anchors.right: parent.right
            width: Math.min(parent.width, Theme.itemSizeLarge * 5)
            height: Math.min(parent.height, Theme.itemSizeLarge * 4,
                             wolframInputContents.height + 2 * Theme.paddingLarge)
            visible: page.wolframInputVisible
            z: 20
            color: "#303030"
            radius: Theme.paddingLarge
            MouseArea { anchors.fill: parent }
            SilicaFlickable {
                anchors.fill: parent
                anchors.margins: Theme.paddingLarge
                contentHeight: wolframInputContents.height
                clip: true
                Column {
                    id: wolframInputContents
                    width: parent.width
                    Rectangle {
                        objectName: "wolframAlphaInputFrame"
                        width: parent.width
                        height: Theme.itemSizeLarge
                        color: "#303030"
                        radius: Theme.paddingLarge
                        border.color: "#ffad32"
                        border.width: Math.max(2, Theme.paddingSmall / 2)
                        TextInput {
                            id: wolframInput
                            objectName: "wolframAlphaInput"
                            anchors.left: parent.left
                            anchors.leftMargin: Theme.paddingLarge
                            anchors.right: wolframSubmit.left
                            anchors.rightMargin: Theme.paddingSmall
                            anchors.verticalCenter: parent.verticalCenter
                            color: "white"
                            selectionColor: "#ffad32"
                            selectedTextColor: "#303030"
                            font.pixelSize: Theme.fontSizeMedium
                            clip: true
                            readOnly: wolframClient.busy
                            selectByMouse: true
                            onAccepted: page.submitWolframInput()
                            Text {
                                anchors.fill: parent
                                visible: !wolframInput.text.length
                                text: qsTr("Enter what you want to calculate or know about")
                                color: "#bdbdbd"
                                font.family: wolframInput.font.family
                                font.pixelSize: wolframInput.font.pixelSize
                                font.italic: true
                                elide: Text.ElideRight
                            }
                        }
                        Rectangle {
                            id: wolframSubmit
                            anchors.right: parent.right
                            anchors.rightMargin: Theme.paddingSmall
                            anchors.verticalCenter: parent.verticalCenter
                            width: Theme.itemSizeSmall
                            height: width
                            radius: Theme.paddingMedium
                            color: "#ff9f20"
                            opacity: wolframClient.busy ? Theme.opacityLow : 1
                            Text {
                                anchors.centerIn: parent
                                text: "="
                                color: "#303030"
                                font.bold: true
                                font.pixelSize: Theme.fontSizeLarge
                            }
                            MouseArea {
                                objectName: "wolframAlphaSubmit"
                                anchors.fill: parent
                                enabled: !wolframClient.busy
                                onClicked: page.submitWolframInput()
                            }
                        }
                    }
                    Text {
                        objectName: "wolframAlphaInputResult"
                        width: parent.width
                        visible: page.wolframInputSubmitted
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        color: "white"
                        font.pixelSize: Theme.fontSizeSmall
                        text: wolframClient.error.length ? ""
                              : wolframClient.busy ? qsTr("Waiting for WolframAlphaвЂ¦")
                              : wolframClient.result
                    }
                    ErrorNotice {
                        id: wolframErrorNotice
                        objectName: "wolframAlphaError"
                        text: wolframClient.error
                    }
                }
                VerticalScrollDecorator {}
            }
        }
        Item {
            id: panes
            objectName: "editorPanes"
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            property bool sideBySide: overleafClient.twoPaneLayout && page.width > page.height
            property real splitFraction: 0.5
            readonly property real dividerWidth: Math.min(width, Theme.dp(16))
            readonly property real availableWidth: Math.max(0, width - dividerWidth)
            readonly property real minimumPaneWidth: Math.min(Theme.dp(160), availableWidth / 2)
            readonly property real leftPaneWidth: Math.max(minimumPaneWidth,
                Math.min(availableWidth - minimumPaneWidth, availableWidth * splitFraction))
            property string wheelPointerTarget: ""
            property point wheelPointerScene: Qt.point(0, 0)
            property string wheelPointerSource: ""
            function noteWheelPointer(target, area, x, y) {
                if (!sideBySide || mouseSource.relativePointerActive)
                    return
                wheelPointerTarget = target
                wheelPointerScene = area.mapToItem(null, x, y)
                wheelPointerSource = "hover"
            }
            function leaveWheelPointer(target) {
                if (!mouseSource.relativePointerActive && wheelPointerTarget === target)
                    wheelPointerTarget = ""
            }
            onSideBySideChanged: {
                wheelPointerTarget = ""
                pdfNavigationTimer.restart()
            }

            Item {
                id: editorWheelOverlay
                visible: panes.sideBySide
                x: codePane.x
                y: codePane.y
                width: codePane.width
                height: codePane.height
                z: 3
            }
            Item {
                id: pdfWheelOverlay
                visible: panes.sideBySide
                x: pdfPane.x
                y: pdfPane.y
                width: pdfPane.width
                height: pdfPane.height
                z: 3
            }
            MouseArea {
                id: paneDivider
                objectName: "paneDivider"
                visible: panes.sideBySide
                enabled: page.status === PageStatus.Active && !editorOnboarding.visible
                x: panes.leftPaneWidth
                width: panes.dividerWidth
                height: panes.height
                z: 4
                cursorShape: Qt.SplitHCursor
                hoverEnabled: true
                preventStealing: true
                onPositionChanged: {
                    if (pressed && panes.availableWidth > 0) {
                        var pos = mapToItem(panes, mouse.x, mouse.y).x
                        panes.splitFraction = Math.max(panes.minimumPaneWidth,
                            Math.min(panes.availableWidth - panes.minimumPaneWidth,
                                     pos - panes.dividerWidth / 2)) / panes.availableWidth
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    color: page.editorBackground
                    Rectangle {
                        id: dividerStrip
                        objectName: "paneDividerStrip"
                        anchors.centerIn: parent
                        width: Theme.dp(12)
                        height: parent.height
                        color: paneDivider.pressed || paneDivider.containsMouse ? Theme.highlightColor
                               : Theme.colorScheme === Theme.LightOnDark ? "#666666" : "#888888"
                        function linearChannel(channel) {
                            return channel <= 0.04045 ? channel / 12.92
                                                       : Math.pow((channel + 0.055) / 1.055, 2.4)
                        }
                        readonly property real luminance: 0.2126 * linearChannel(color.r)
                                                           + 0.7152 * linearChannel(color.g)
                                                           + 0.0722 * linearChannel(color.b)
                        Row {
                            objectName: "paneDividerGripRow"
                            anchors.centerIn: parent
                            spacing: Theme.dp(2)
                            Repeater {
                                model: 2
                                Rectangle {
                                    objectName: "paneDividerGrip"
                                    width: Theme.dp(2)
                                    height: Theme.dp(36)
                                    radius: width / 2
                                    color: dividerStrip.luminance > 0.179 ? "black" : "white"
                                }
                            }
                        }
                    }
                }
            }
            MouseArea {
                anchors.fill: parent
                z: 4.5
                enabled: page.wolframVisible
                onClicked: page.dismissUtilityPopups()
            }
            SilicaFlickable {
                id: codePane
                objectName: "editorCodePane"
                x: panes.sideBySide && overleafClient.pdfOnLeft
                   ? panes.leftPaneWidth + panes.dividerWidth : 0
                width: panes.sideBySide
                       ? (overleafClient.pdfOnLeft ? panes.availableWidth - panes.leftPaneWidth
                                                  : panes.leftPaneWidth) : panes.width
                height: panes.height
                contentHeight: codeColumn.height
                flickableDirection: Flickable.VerticalFlick
                clip: true
                Column {
                    id: codeColumn
                    width: parent.width
                    opacity: page.openingSource ? 0.3 : 1
                    Label {
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        color: Theme.secondaryColor
                        visible: page.showingCachedFile
                        text: documentClient.sourceBusy ? qsTr("Showing a local copy while updatingвЂ¦")
                                                       : qsTr("Showing a local copy; it may be out of date.")
                    }
                    Label {
                        objectName: "sourceStatus"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        visible: page.currentFile.length > 0 && (!page.baseKnown || editor.text !== page.editorBase(page.baseText))
                        text: page.localMode ? qsTr("Changes to %1 are not saved to the file.").arg(page.currentFile)
                                             : qsTr("Local changes to %1 are not saved to Overleaf.").arg(page.currentFile)
                    }
                    ErrorNotice {
                        objectName: "editorError"
                        text: pageDraftStore.error.length ? pageDraftStore.error
                              : documentClient.sourceError.length ? documentClient.sourceError
                              : page.offline && overleafClient.error && overleafClient.error.length ? overleafClient.error
                              : page.actionError.length ? page.actionError
                              : page.aiEnabled && page.aiClientOtherError.length ? page.aiClientOtherError
                              : externalPdf.error.length ? externalPdf.error
                              : page.typstProject && page.localCompiler
                                && page.localCompiler.projectName === page.projectId
                                && page.localCompiler.error.length ? page.localCompiler.error
                              : overleafClient.archiveProject === page.projectId ? overleafClient.archiveError : ""
                    }
                    Button {
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: page.typstProject && page.localCompilationLogAvailable
                                 && page.localCompiler.error.length > 0
                        text: qsTr("Compilation log")
                        onClicked: page.openCompilationLog()
                    }
                    Label {
                        objectName: "doiNotice"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        visible: page.doiNotice.length > 0
                        text: page.doiNotice
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: Theme.secondaryColor
                    }
                    Label {
                        objectName: "archiveStatus"
                        x: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                        wrapMode: Text.Wrap
                        color: Theme.secondaryColor
                        visible: overleafClient.archiveProject === page.projectId
                                 && (overleafClient.archiveBusy || overleafClient.archivePath.length > 0)
                        text: overleafClient.archiveBusy ? qsTr("Downloading project ZIPвЂ¦")
                              : qsTr("ZIP saved to %1").arg(overleafClient.archivePath)
                    }
                    Button {
                        anchors.horizontalCenter: parent.horizontalCenter
                        visible: page.dirty && pageDraftStore.error.length > 0
                        text: qsTr("Retry saving")
                        onClicked: page.saveDraft()
                    }
                    TextArea {
                        id: editor
                        objectName: "draftEditor"
                        width: parent.width
                        enabled: page.initialized && !documentClient.sourceBusy
                        label: page.currentFile.length ? page.currentFile : page.typstProject ? qsTr("Typst draft") : qsTr("LaTeX draft")
                        placeholderText: page.typstProject ? qsTr("Write Typst here") : qsTr("Write LaTeX here")
                        font.family: "monospace"
                        font.pixelSize: Math.round(Theme.fontSizeMedium * overleafClient.editorFontScale / 100)
                        color: Theme.colorScheme === Theme.LightOnDark ? "#dedede" : "#262626"
                        Binding { target: editor._editor; property: "persistentSelection"; value: true }
                        Binding { target: editor._editor; property: "readOnly"; value: page.offline }
                        MouseSelectionMonitor {
                            id: mouseSource
                            target: editor._editor
                            selectionArea: editorMouseSelection
                            relativePointerEnabled: panes.sideBySide && page.visible && page.status === PageStatus.Active
                                                    && page.started && editor.enabled && codePane.visible
                                                    && pdfPane.visible && editorCodeWheel.enabled
                                                    && pdfZoomWheel.enabled && !editorOnboarding.visible
                                                    && !page.utilityPopupOpen
                                                    && (!editorMouseSelection.clipboardMenu
                                                        || !editorMouseSelection.clipboardMenu.opened)
                            pointerFrame: page
                            property bool preferQtPointer: false
                            property double relativeDiagnosticLastTime: 0
                            property bool diagnosticTracking: false
                            property bool wheelDiagnosticActive: false
                            property string wheelDiagnosticState: ""
                            property double wheelDiagnosticLastTime: 0
                            property string waylandDiagnosticTarget: ""
                            property double waylandDiagnosticLastTime: 0
                            function within(item, sceneX, sceneY) {
                                var point = item.mapFromItem(null, sceneX, sceneY)
                                return point.x >= 0 && point.y >= 0
                                        && point.x < item.width && point.y < item.height
                            }
                            function pointerGeometry(item) {
                                var point = item.mapFromItem(null, panes.wheelPointerScene.x,
                                                             panes.wheelPointerScene.y)
                                return Math.round(point.x) + "," + Math.round(point.y)
                                        + "/" + Math.round(item.width) + "," + Math.round(item.height)
                            }
                            onInputObserved: {
                                var inPane = within(codePane, x, y)
                                if (kind === "mouse-press" || kind === "mouse-double" || kind === "touch-begin") {
                                    preferQtPointer = false
                                    diagnosticTracking = codePane.visible && inPane
                                }
                                if (!diagnosticTracking && !(codePane.visible && inPane))
                                    return
                                var areaOrigin = editorMouseSelection.mapToItem(null, 0, 0)
                                recordDiagnostic("input=" + kind + " source=" + source + " button=" + button
                                    + " scene=" + Math.round(x) + "," + Math.round(y)
                                    + " area=" + Math.round(areaOrigin.x) + "," + Math.round(areaOrigin.y)
                                    + "," + Math.round(editorMouseSelection.width) + "," + Math.round(editorMouseSelection.height)
                                    + " hitArea=" + within(editorMouseSelection, x, y) + " hitPane=" + inPane
                                    + " nativeMouse=" + nativeMouse + " areaVisible=" + editorMouseSelection.visible
                                    + " areaEnabled=" + editorMouseSelection.enabled + " areaPressed=" + editorMouseSelection.pressed
                                    + " pageStatus=" + page.status + " pageStarted=" + page.started
                                    + " editorEnabled=" + editor.enabled + " onboarding=" + editorOnboarding.visible
                                    + " utilityPopup=" + page.utilityPopupOpen
                                    + " clipboardOpen=" + (!!editorMouseSelection.clipboardMenu && editorMouseSelection.clipboardMenu.opened)
                                    + (kind.indexOf("touch-") === 0 ? " " + touchDiagnostic : ""))
                                if (kind === "mouse-release" || kind === "touch-end")
                                    diagnosticTracking = false
                            }
                            onPressDispatched: {
                                if (diagnosticTracking)
                                    recordDiagnostic("dispatch selectionGrabbed=" + selectionGrabbed
                                                     + " grabberClass=" + grabberClass)
                            }
                            function observePointer(x, y, source) {
                                if (!panes.sideBySide || page.status !== PageStatus.Active
                                        || editorOnboarding.visible || page.utilityPopupOpen
                                        || (editorMouseSelection.clipboardMenu && editorMouseSelection.clipboardMenu.opened)) {
                                    panes.wheelPointerTarget = ""
                                    return
                                }
                                if (codePane.visible && editorCodeWheel.enabled && within(codePane, x, y))
                                    panes.wheelPointerTarget = "editor"
                                else if (pdfPane.visible && pdfZoomWheel.enabled && within(pdfPane, x, y))
                                    panes.wheelPointerTarget = "pdf"
                                else
                                    panes.wheelPointerTarget = ""
                                panes.wheelPointerScene = Qt.point(x, y)
                                panes.wheelPointerSource = source
                            }
                            onPointerObserved: {
                                preferQtPointer = true
                                observePointer(x, y, "qt")
                            }
                            onRelativePointerActiveChanged: {
                                recordDiagnostic("relative-pointer active=" + relativePointerActive)
                                if (!relativePointerActive && panes.wheelPointerSource === "evdev") {
                                    panes.wheelPointerTarget = ""
                                    panes.wheelPointerSource = ""
                                }
                            }
                            onRelativePointerStarted: {
                                observePointer(x, y, "evdev")
                            }
                            onRelativePointerPositionChanged: {
                                var previousTarget = panes.wheelPointerTarget
                                observePointer(x, y, "evdev")
                                var now = Date.now()
                                if (previousTarget !== panes.wheelPointerTarget
                                        && now - relativeDiagnosticLastTime >= 250) {
                                    relativeDiagnosticLastTime = now
                                    recordDiagnostic("relative-pointer target=" + panes.wheelPointerTarget)
                                }
                            }
                            onWaylandPointerObserved: {
                                if (relativePointerActive || preferQtPointer)
                                    return
                                observePointer(x, y, "wayland")
                                var now = Date.now()
                                var elapsed = now - waylandDiagnosticLastTime
                                if (panes.sideBySide && page.status === PageStatus.Active && elapsed >= 250
                                        && (waylandDiagnosticTarget !== panes.wheelPointerTarget || elapsed >= 5000)) {
                                    waylandDiagnosticTarget = panes.wheelPointerTarget
                                    waylandDiagnosticLastTime = now
                                    recordDiagnostic("wayland-pointer scene=" + Math.round(x) + "," + Math.round(y)
                                        + " pointerTarget=" + panes.wheelPointerTarget)
                                }
                            }
                            onPointerLeftWindow: {
                                preferQtPointer = false
                                panes.wheelPointerTarget = ""
                                panes.wheelPointerSource = ""
                            }
                            function processObservedWheel(x, y, cursorX, cursorY, angleDelta, pixelDelta, modifiers, source) {
                                wheelDiagnosticActive = false
                                if (!panes.sideBySide || page.status !== PageStatus.Active)
                                    return
                                if (panes.wheelPointerSource.length)
                                    observePointer(panes.wheelPointerScene.x, panes.wheelPointerScene.y,
                                                   panes.wheelPointerSource)
                                if (!panes.wheelPointerTarget && !relativePointerActive)
                                    observePointer(x, y, source === "evdev" ? "evdev" : "wheel")
                                var editorHit = within(codePane, x, y)
                                var pdfHit = within(pdfPane, x, y)
                                var state = editorHit + "," + pdfHit + ","
                                        + editorCodeWheel.containsMouse + ","
                                        + pdfZoomWheel.containsMouse + "," + editor._editor.activeFocus
                                        + "," + panes.wheelPointerTarget
                                var now = Date.now()
                                var elapsed = now - wheelDiagnosticLastTime
                                if (elapsed >= 250 && (state !== wheelDiagnosticState || elapsed >= 5000)) {
                                    wheelDiagnosticState = state
                                    wheelDiagnosticLastTime = now
                                    wheelDiagnosticActive = true
                                    recordDiagnostic("wheel-window scene=" + Math.round(x) + "," + Math.round(y)
                                        + " inputSource=" + source
                                        + " cursor=" + Math.round(cursorX) + "," + Math.round(cursorY)
                                        + " angleDelta=" + angleDelta + " pixelDelta=" + pixelDelta
                                        + " editorHit=" + editorHit + " pdfHit=" + pdfHit
                                        + " editorHover=" + editorCodeWheel.containsMouse
                                        + " pdfHover=" + pdfZoomWheel.containsMouse
                                        + " editorFocus=" + editor._editor.activeFocus
                                        + " pointerTarget=" + panes.wheelPointerTarget
                                        + " pointerSource=" + panes.wheelPointerSource
                                        + " pointerScene=" + Math.round(panes.wheelPointerScene.x)
                                        + "," + Math.round(panes.wheelPointerScene.y)
                                        + " orientation=" + page.orientation + " rotation=" + page.rotation
                                        + " pageSize=" + Math.round(page.width) + "," + Math.round(page.height)
                                        + " editorPointerLocal/size=" + pointerGeometry(codePane)
                                        + " pdfPointerLocal/size=" + pointerGeometry(pdfPane))
                                }
                                if (editorOnboarding.visible || page.utilityPopupOpen
                                        || (editorMouseSelection.clipboardMenu && editorMouseSelection.clipboardMenu.opened))
                                    return
                                var target = panes.wheelPointerTarget === "editor" ? editorCodeWheel
                                           : panes.wheelPointerTarget === "pdf" ? pdfZoomWheel : null
                                if (target && target.processWheel(angleDelta, pixelDelta, modifiers))
                                    acceptWheel()
                                else if (!target && wheelDiagnosticActive)
                                    recordDiagnostic("wheel-unrouted relativeActive=" + relativePointerActive)
                            }
                            onWheelObserved: processObservedWheel(x, y, cursorX, cursorY, angleDelta, pixelDelta, modifiers, "qt")
                            onRawWheelObserved: {
                                var position = panes.wheelPointerSource.length
                                             ? panes.wheelPointerScene : Qt.point(cursorX, cursorY)
                                processObservedWheel(position.x, position.y, cursorX, cursorY, angleDelta, 0, modifiers, "evdev")
                            }
                        }
                        Connections {
                            target: page
                            onOrientationChanged: {
                                mouseSource.stopRelativePointer()
                                mouseSource.cancelContact()
                                editorMouseSelection.resetGesture()
                                panes.wheelPointerTarget = ""
                            }
                        }
                        MouseArea {
                            id: editorMouseSelection
                            objectName: "editorMouseSelection"
                            parent: editor
                            property point origin: {
                                var editorX = editor._editor.x
                                var editorY = editor._editor.y
                                return editor._editor.mapToItem(editor, 0, 0)
                            }
                            x: origin.x
                            y: origin.y
                            width: editor._editor.width
                            height: editor._editor.height
                            z: 1
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            preventStealing: mouseSource.dragDirection === "select"
                            enabled: page.status === PageStatus.Active
                                     && page.started && editor.enabled && !editorOnboarding.visible
                                     && !page.utilityPopupOpen && (!clipboardMenu || !clipboardMenu.opened)
                            readonly property var clipboardMenu: editor.menu.length
                                ? editor.menu[editor.menu.length - 1]._parentPopup : null
                            property int anchorPosition: 0
                            property bool extendingSelection: false
                            property bool directTouchCoordinates: false
                            property string gesture: ""
                            function resetGesture() {
                                gesture = ""
                                directTouchCoordinates = false
                            }
                            function positionAt(x, y) {
                                var point = directTouchCoordinates ? mouseSource.touchPositionInEditor()
                                            : editorMouseSelection.mapToItem(editor._editor, x, y)
                                return editor._editor.positionAt(
                                            Math.max(0, Math.min(editor._editor.width - 1, point.x)),
                                            Math.max(0, Math.min(editor._editor.height - 1, point.y)))
                            }
                            function openClipboard(x, y) {
                                var point = mapToItem(editor, x, y)
                                editorMenuAnchor.x = point.x
                                editorMenuAnchor.y = point.y
                                if (clipboardMenu)
                                    clipboardMenu.open(editorMenuAnchor)
                            }
                            onPressed: {
                                mouseSource.recordDiagnostic("area-pressed button=" + mouse.button
                                                             + " accepted=" + mouse.accepted)
                                if (mouse.button !== Qt.LeftButton)
                                    return
                                directTouchCoordinates = mouseSource.useTouchCoordinates()
                                var position = positionAt(mouse.x, mouse.y)
                                mouseSource.recordDiagnostic("area-position-valid=" + (position >= 0)
                                                             + " coordinates="
                                                             + (directTouchCoordinates ? "touch" : "mapped"))
                                if (position < 0)
                                    return
                                extendingSelection = !!(mouse.modifiers & Qt.ShiftModifier)
                                anchorPosition = extendingSelection
                                                 ? editor._editor.cursorPosition : position
                                gesture = "pending"
                            }
                            onDoubleClicked: {
                                if (mouse.button === Qt.LeftButton)
                                    page.syncEditorAt(mouse.x, mouse.y)
                            }
                            onPressAndHold: {
                                if (mouse.button !== Qt.LeftButton || gesture !== "pending")
                                    return
                                gesture = "menu"
                                editor._editor.cursorPosition = anchorPosition
                                editor._editor.forceActiveFocus()
                                editor._editor.selectWord()
                                openClipboard(mouse.x, mouse.y)
                            }
                            onPositionChanged: {
                                if (!(mouse.buttons & Qt.LeftButton))
                                    return
                                if (gesture === "pending") {
                                    if (mouseSource.dragDirection === "pending")
                                        return
                                    gesture = mouseSource.dragDirection
                                    if (gesture === "select") {
                                        codePane.cancelFlick()
                                        editor._editor.cursorPosition = anchorPosition
                                        editor._editor.forceActiveFocus()
                                    }
                                }
                                if (gesture !== "select")
                                    return
                                var position = positionAt(mouse.x, mouse.y)
                                if (position >= 0)
                                    editor._editor.moveCursorSelection(position, TextInput.SelectCharacters)
                            }
                            onWheel: wheel.accepted = false
                            onEnabledChanged: {
                                if (!enabled) {
                                    resetGesture()
                                    mouseSource.cancelContact()
                                }
                            }
                            onCanceled: {
                                mouseSource.recordDiagnostic("area-canceled")
                                resetGesture()
                            }
                            onReleased: {
                                mouseSource.recordDiagnostic("area-released button=" + mouse.button
                                                             + " accepted=" + mouse.accepted)
                                if (mouse.button === Qt.LeftButton && gesture === "pending") {
                                    // A tap keeps the hit from touch-down even if the editor moves before release.
                                    var cursor = directTouchCoordinates && !extendingSelection
                                                 ? anchorPosition : positionAt(mouse.x, mouse.y)
                                    if (cursor >= 0) {
                                        editor._editor.cursorPosition = extendingSelection ? anchorPosition : cursor
                                        editor._editor.forceActiveFocus()
                                        if (extendingSelection)
                                            editor._editor.moveCursorSelection(cursor, TextInput.SelectCharacters)
                                        if (directTouchCoordinates) {
                                            var caret = editor._editor.cursorRectangle
                                            var caretScene = editor._editor.mapToItem(null, caret.x, caret.y + caret.height / 2)
                                            mouseSource.recordDiagnostic("touch-caret requested=" + cursor
                                                + " applied=" + editor._editor.cursorPosition
                                                + " scene=" + Math.round(caretScene.x) + "," + Math.round(caretScene.y))
                                        }
                                    }
                                }
                                resetGesture()
                                if (mouse.button !== Qt.RightButton || mouse.x < 0 || mouse.y < 0
                                        || mouse.x >= width || mouse.y >= height)
                                    return
                                var position = positionAt(mouse.x, mouse.y)
                                if (position < 0)
                                    return
                                editor._editor.forceActiveFocus()
                                if (position < editor.selectionStart || position > editor.selectionEnd)
                                    editor._editor.cursorPosition = position
                                openClipboard(mouse.x, mouse.y)
                            }
                        }
                        Item {
                            id: editorMenuAnchor
                            parent: editor
                            width: 1
                            height: 1
                        }
                        onTextChanged: {
                            page.doiNotice = ""
                            if (page.pythonFormatting)
                                return
                            page.closeWolframResult()
                            if (reversoPopup.showing && reversoPopup.reverseDirection)
                                reversoPopup.close()
                            if (page.initialized) {
                                page.clearAiCompletion()
                                page.dirty = true
                                page.coverHasEdits = true
                                coverSnippetTimer.restart()
                                saveTimer.restart()
                            }
                        }
                        Text {
                            id: completionHint
                            objectName: "latexCompletionHint"
                            parent: editor._editor
                            x: editor._editor.cursorRectangle.x
                            y: editor._editor.cursorRectangle.y
                            width: Math.max(0, parent.width - x)
                            clip: true
                            visible: editor._editor.activeFocus && (!!page.latexSuggestion || page.aiSuggestion.length > 0)
                                     && !page.aiCompletionOriginal.length
                                     && (page.latexSuggestion && page.latexSuggestion.doi
                                         || editor._editor.cursorPosition === editor._editor.length
                                         || editor._editor.text.charAt(editor._editor.cursorPosition) === "\n")
                            text: page.latexSuggestion
                                  ? page.latexSuggestion.display
                                    + (page.completionTabHintActive && page.completionAvailable
                                       ? "  <- " + qsTr("Press Tab to accept") : "")
                                  : page.aiSuggestion
                            textFormat: Text.PlainText
                            font: editor._editor.font
                            color: editor.color
                            opacity: 0.65
                            z: 1
                        }
                        Rectangle {
                            id: completionPopup
                            objectName: "latexCompletionPopup"
                            parent: codePane
                            property point cursorPoint: {
                                var scroll = codePane.contentY
                                var editorX = editor.x
                                var editorY = editor.y
                                var inputX = editor._editor.x
                                var inputY = editor._editor.y
                                var cursor = editor._editor.cursorRectangle
                                return editor._editor.mapToItem(codePane, cursor.x, cursor.y)
                            }
                            x: Math.max(0, Math.min(codePane.width - width, cursorPoint.x))
                            y: cursorPoint.y + editor._editor.cursorRectangle.height + height <= codePane.height
                               ? Math.max(0, cursorPoint.y + editor._editor.cursorRectangle.height)
                               : Math.max(0, cursorPoint.y - height)
                            width: Math.min(codePane.width, popupText.implicitWidth + Theme.paddingMedium * 2)
                            height: popupText.height + Theme.paddingSmall * 2
                            z: 3
                            color: page.editorBackground
                            border.color: editor.color
                            radius: Theme.paddingLarge
                            visible: !page.wolframVisible && editor._editor.activeFocus
                                     && (!page.latexSuggestion || !page.latexSuggestion.doi)
                                     && (!!page.latexSuggestion || page.aiSuggestion.length > 0)
                                     && !completionHint.visible
                            Text {
                                id: popupText
                                objectName: "latexCompletionPopupText"
                                anchors.centerIn: parent
                                width: Math.min(implicitWidth, parent.width - Theme.paddingMedium * 2)
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: page.latexSuggestion
                                      ? page.latexSuggestion.display
                                        + (page.completionTabHintActive && page.completionAvailable
                                           ? "  <- " + qsTr("Press Tab to accept") : "")
                                      : page.aiCompletionOriginal.length
                                        ? qsTr("Replace:") + " " + page.aiCompletionOriginal
                                          + "\n" + qsTr("With:") + " " + page.aiSuggestion
                                        : page.aiSuggestion
                                font: editor._editor.font
                                color: editor.color
                            }
                        }
                        ErrorNotice {
                            objectName: "aiCompletionErrorNotice"
                            text: page.aiCompletionError
                        }
                        CompletionKeyFilter {
                            id: completionKeys
                            objectName: "latexCompletionKeyFilter"
                            target: editor._editor
                            enabled: !editor._editor.readOnly && ((!!page.latexSuggestion
                                     && (page.latexSuggestion.doi ? page.latexSuggestion.ready
                                         : page.latexSuggestion.snippet || page.latexCompletion.length > 0))
                                     || page.aiSuggestion.length > 0)
                            onAccepted: {
                                if (page.latexSuggestion && page.latexSuggestion.doi) {
                                    page.acceptDoiCompletion()
                                    return
                                }
                                if (!page.latexSuggestion && page.aiSuggestion.length) {
                                    var aiText = page.aiSuggestion
                                    var aiStart = page.aiCompletionStart
                                    var aiEnd = page.aiCompletionEnd
                                    if (page.currentFile !== page.aiRequestFile || editor.text !== page.aiRequestText
                                            || editor._editor.cursorPosition !== page.aiRequestPosition
                                            || !completionKeys.replace(aiStart, aiEnd, aiText)) {
                                        page.clearAiCompletion()
                                        page.aiCompletionError = qsTr("The document changed or cannot be edited. Request the suggestion again.")
                                        return
                                    }
                                    page.clearAiCompletion()
                                    editor._editor.cursorPosition = aiStart + aiText.length
                                    return
                                }
                                var text = page.latexCompletion
                                var position = editor._editor.cursorPosition
                                if (page.latexSuggestion.pythonSnippet) {
                                    var pythonSuggestion = page.latexSuggestion
                                    var pythonStart = position - pythonSuggestion.prefixLength
                                    if (completionKeys.replace(pythonStart, position, pythonSuggestion.text))
                                        editor._editor.cursorPosition = pythonStart + pythonSuggestion.cursorOffset
                                    else
                                        page.actionError = qsTr("Could not insert the Python completion.")
                                    return
                                }
                                if (/\.py$/i.test(page.currentFile)) {
                                    editor._editor.insert(position, text)
                                    editor._editor.cursorPosition = position + text.length
                                    return
                                }
                                if (page.latexSuggestion.snippet) {
                                    var suggestion = page.latexSuggestion
                                    var lineStart = editor._editor.text.lastIndexOf("\n", position - 1) + 1
                                    var start = position - suggestion.prefixLength
                                    var indent = editor._editor.text.substring(lineStart, start)
                                    var opening = "\\begin{" + suggestion.environment + "}"
                                            + (suggestion.environmentOptions || "")
                                            + (suggestion.environment === "tabular" ? "{c}" : "")
                                            + "\n" + indent + "    "
                                    if (completionKeys.replace(start, position,
                                                               opening + "\n" + indent
                                                               + "\\end{" + suggestion.environment + "}"))
                                        editor._editor.cursorPosition = start + opening.length
                                    else
                                        page.actionError = qsTr("Could not insert the LaTeX completion.")
                                    return
                                }
                                editor._editor.insert(position, text)
                                var brace = text.indexOf("{")
                                editor._editor.cursorPosition = brace >= 0
                                        ? position + brace + 1
                                        : position + text.length
                                          + (editor._editor.text.charAt(position + text.length) === "}" ? 1 : 0)
                            }
                        }
                    }
                }
                VerticalScrollDecorator {}
                WheelScroll {
                    id: editorCodeWheel
                    objectName: "editorCodeWheel"
                    parent: panes.sideBySide ? editorWheelOverlay : codePane
                    flickable: codePane
                    controlWheelZoom: true
                    trackPointer: true
                    onPointerEntered: {
                        page.zoomTarget = "editor"
                    }
                    onPointerMoved: panes.noteWheelPointer("editor", editorCodeWheel, x, y)
                    onPointerLeft: panes.leaveWheelPointer("editor")
                    onEnabledChanged: if (!enabled) panes.leaveWheelPointer("editor")
                    onVisibleChanged: if (!visible) panes.leaveWheelPointer("editor")
                    onZoomRequested: {
                        page.zoomTarget = "editor"
                        page.adjustZoom(direction)
                    }
                    onWheelProcessed: {
                        if (mouseSource.wheelDiagnosticActive)
                            mouseSource.recordDiagnostic("wheel-handled target=editor delta=" + delta
                                + " zoom=" + zoom + " before=" + before + " after=" + after)
                    }
                }
                ProgressBar {
                    objectName: "aiCompletionProgress"
                    parent: panes
                    property point cursorPoint: completionPopup.cursorPoint
                    x: codePane.x + Math.max(0, Math.min(codePane.width - width, cursorPoint.x))
                    y: codePane.y + (cursorPoint.y + editor._editor.cursorRectangle.height + height <= codePane.height
                       ? Math.max(0, cursorPoint.y + editor._editor.cursorRectangle.height)
                       : Math.max(0, cursorPoint.y - height))
                    width: Math.min(codePane.width / 3, Theme.itemSizeLarge * 2)
                    height: Theme.paddingLarge
                    leftMargin: 0
                    rightMargin: 0
                    visible: page.aiCompletionPending
                             && cursorPoint.y + editor._editor.cursorRectangle.height > 0
                             && cursorPoint.y < codePane.height
                    indeterminate: true
                    z: 4
                }
                Rectangle {
                    id: wolframPopup
                    objectName: "wolframAlphaPopup"
                    parent: panes
                    property point cursorPoint: completionPopup.cursorPoint
                    x: codePane.x + Math.max(0, Math.min(codePane.width - width, cursorPoint.x))
                    y: codePane.y + Math.max(0, Math.min(codePane.height - height,
                        cursorPoint.y + editor._editor.cursorRectangle.height + height <= codePane.height
                        ? cursorPoint.y + editor._editor.cursorRectangle.height : cursorPoint.y - height))
                    width: Math.min(codePane.width, Theme.itemSizeLarge * 4)
                    height: Math.min(codePane.height, wolframText.implicitHeight + 2 * Theme.paddingLarge)
                    visible: page.wolframVisible
                    z: 5
                    color: page.editorBackground
                    border.color: editor.color
                    radius: Theme.paddingLarge
                    MouseArea { anchors.fill: parent }
                    Column {
                        anchors.fill: parent
                        anchors.margins: Theme.paddingLarge
                        SilicaFlickable {
                            width: parent.width
                            height: parent.height
                            contentHeight: wolframText.height
                            clip: true
                            Text {
                                id: wolframText
                                objectName: "wolframAlphaPopupText"
                                width: parent.width
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                color: editor.color
                                font.pixelSize: Theme.fontSizeSmall
                                text: wolframClient.error.length ? ""
                                      : wolframClient.busy ? qsTr("Waiting for WolframAlphaвЂ¦")
                                      : wolframClient.result
                            }
                            VerticalScrollDecorator {}
                        }
                    }
                }
                Rectangle {
                    objectName: "sourceLoadingIndicator"
                    parent: codePane
                    anchors.centerIn: parent
                    width: Math.min(parent.width, sourceLoadingContents.implicitWidth + 4 * Theme.paddingLarge)
                    height: sourceLoadingContents.implicitHeight + 4 * Theme.paddingLarge
                    radius: Theme.paddingMedium
                    color: page.editorBackground
                    visible: page.openingSource
                    z: 1
                    Column {
                        id: sourceLoadingContents
                        anchors.centerIn: parent
                        spacing: Theme.paddingMedium
                        BusyIndicator {
                            anchors.horizontalCenter: parent.horizontalCenter
                            size: BusyIndicatorSize.Large
                            running: page.openingSource
                        }
                        Label {
                            text: qsTr("Opening fileвЂ¦")
                            color: Theme.highlightColor
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }
            }

            Rectangle {
                id: searchPanel
                objectName: "editorSearchPanel"
                x: codePane.x
                width: codePane.width
                height: visible ? Math.min(searchContents.height, codePane.height * 0.7) : 0
                color: page.editorBackground
                border.color: Theme.secondaryColor
                visible: page.searchVisible
                z: 4
                SilicaFlickable {
                    anchors.fill: parent
                    contentHeight: searchContents.height
                    clip: true
                    Column {
                        id: searchContents
                        width: parent.width
                        TextField {
                            id: searchInput
                            objectName: "searchInput"
                            width: parent.width
                            label: qsTr("Find")
                            placeholderText: qsTr("Find")
                            onTextChanged: page.searchMessage = ""
                            EnterKey.onClicked: page.findText(false)
                        }
                        TextField {
                            id: replaceInput
                            objectName: "replaceInput"
                            width: parent.width
                            label: qsTr("Replace with")
                            placeholderText: qsTr("Replace with")
                        }
                        Label {
                            x: Theme.horizontalPageMargin
                            width: parent.width - 2 * x
                            wrapMode: Text.Wrap
                            color: Theme.secondaryColor
                            text: page.searchMessage.length ? page.searchMessage
                                  : qsTr("Search is case-sensitive and applies to the current file.")
                        }
                        SilicaFlickable {
                            id: searchActions
                            objectName: "searchActions"
                            width: parent.width
                            height: Theme.itemSizeSmall
                            contentWidth: searchActionsRow.width
                            contentHeight: height
                            flickableDirection: Flickable.HorizontalFlick
                            clip: true
                            Row {
                                id: searchActionsRow
                                objectName: "searchActionsRow"
                                spacing: Theme.paddingSmall
                                readonly property real minimumWidth: searchPrevious.width + searchNext.width
                                                                     + replaceButton.implicitWidth
                                                                     + replaceAllButton.implicitWidth
                                                                     + searchClose.width
                                                                     + 4 * spacing
                                width: Math.max(searchActions.width, minimumWidth)
                                height: searchActions.height
                                Button {
                                    id: searchPrevious
                                    objectName: "searchPrevious"
                                    anchors.verticalCenter: parent.verticalCenter
                                    preferredWidth: Theme.buttonWidthTiny
                                    width: implicitHeight
                                    icon.source: "image://theme/icon-m-up-alt"
                                    Accessible.name: qsTr("Previous")
                                    Accessible.role: Accessible.Button
                                    enabled: editor.enabled && searchInput.text.length > 0
                                    onClicked: page.findText(true)
                                }
                                Button {
                                    id: searchNext
                                    objectName: "searchNext"
                                    anchors.verticalCenter: parent.verticalCenter
                                    preferredWidth: Theme.buttonWidthTiny
                                    width: implicitHeight
                                    icon.source: "image://theme/icon-m-down-alt"
                                    Accessible.name: qsTr("Next")
                                    Accessible.role: Accessible.Button
                                    enabled: editor.enabled && searchInput.text.length > 0
                                    onClicked: page.findText(false)
                                }
                                Button {
                                    id: replaceButton
                                    objectName: "searchReplace"
                                    anchors.verticalCenter: parent.verticalCenter
                                    preferredWidth: Theme.buttonWidthExtraSmall
                                    width: implicitWidth + (searchActionsRow.width - searchActionsRow.minimumWidth) / 2
                                    text: qsTr("Replace")
                                    enabled: !page.offline && editor.enabled && searchInput.text.length > 0 && replaceInput.text.length > 0
                                    onClicked: page.replaceMatch()
                                }
                                Button {
                                    id: replaceAllButton
                                    objectName: "searchReplaceAll"
                                    anchors.verticalCenter: parent.verticalCenter
                                    preferredWidth: Theme.buttonWidthExtraSmall
                                    width: implicitWidth + (searchActionsRow.width - searchActionsRow.minimumWidth) / 2
                                    text: qsTr("Replace all")
                                    enabled: !page.offline && editor.enabled && searchInput.text.length > 0 && replaceInput.text.length > 0
                                    onClicked: page.replaceAllMatches()
                                }
                                Button {
                                    id: searchClose
                                    objectName: "searchClose"
                                    anchors.verticalCenter: parent.verticalCenter
                                    preferredWidth: Theme.buttonWidthTiny
                                    width: implicitHeight
                                    icon.source: "image://theme/icon-m-cancel"
                                    Accessible.name: qsTr("Close")
                                    Accessible.role: Accessible.Button
                                    onClicked: page.searchVisible = false
                                }
                            }
                            HorizontalScrollDecorator {}
                        }
                    }
                    VerticalScrollDecorator {}
                }
            }

            Item {
                id: pdfPane
                objectName: "editorPdfPane"
                parent: !panes.sideBySide && page.attachedPdfPage ? page.attachedPdfPage.contentHost : panes
                visible: panes.sideBySide || !!page.attachedPdfPage
                x: panes.sideBySide && !overleafClient.pdfOnLeft
                   ? panes.leftPaneWidth + panes.dividerWidth : 0
                y: 0
                width: panes.sideBySide
                       ? (overleafClient.pdfOnLeft ? panes.leftPaneWidth
                                                  : panes.availableWidth - panes.leftPaneWidth) : parent.width
                height: parent.height
                Column {
                    id: pdfHeader
                    width: parent.width
                    Label {
                        objectName: "pdfCompileHint"
                        width: parent.width - 2 * Theme.horizontalPageMargin
                        anchors.horizontalCenter: parent.horizontalCenter
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: Theme.secondaryColor
                        font.pixelSize: Theme.fontSizeSmall
                        text: qsTr("Pull down from the top or press Ctrl+S to save and compile again.")
                        opacity: compileHintTimer.running && documentClient.pdfPath.length ? 1 : 0
                        visible: opacity > 0
                        Behavior on opacity { NumberAnimation { duration: 250 } }
                    }
                    ErrorNotice {
                        objectName: "pdfErrorNotice"
                        text: documentClient.pdfError
                    }
                }
                MouseArea {
                    id: pdfHover
                    anchors.fill: parent
                    acceptedButtons: Qt.NoButton
                    hoverEnabled: true
                    onEntered: page.zoomTarget = "pdf"
                    Loader {
                        id: pdfLoader
                        objectName: "pdfLoader"
                        anchors.fill: parent
                        anchors.topMargin: pdfHeader.height
                        active: documentClient.pdfPath.length > 0
                        visible: !page.pythonResultVisible
                        clip: true
                        sourceComponent: SyncPdfView {
                            objectName: "pdfPreview"
                            documentProvider: pdfDocument
                            pdfPath: documentClient.pdfPath
                            fitToPage: true
                            geometry: pdfGeometry
                            onContentXChanged: page.scheduleCoverPdfCapture()
                            onContentYChanged: page.scheduleCoverPdfCapture()
                            onZoomChanged: page.scheduleCoverPdfCapture()
                            onWidthChanged: page.scheduleCoverPdfCapture()
                            onHeightChanged: page.scheduleCoverPdfCapture()
                            onVisibleChanged: page.scheduleCoverPdfCapture()
                            onStatusChanged: page.scheduleCoverPdfCapture()
                            onContentChanged: page.scheduleCoverPdfCapture()
                            onClicked: page.zoomTarget = "pdf"
                            onSyncFailure: page.actionError = message
                            onSyncToSource: {
                                if (page.syncAllowed())
                                    documentClient.syncPdfToSource(page.projectId, pageNumber, h, v)
                            }
                            PdfDocument { id: pdfDocument }
                        }
                    }
                    WheelScroll {
                        id: pdfZoomWheel
                        objectName: "pdfZoomWheel"
                        parent: panes.sideBySide ? pdfWheelOverlay : pdfHover
                        anchors.fill: parent
                        z: 2
                        enabled: !!pdfLoader.item && !page.pythonResultVisible
                        flickable: pdfLoader.item ? pdfLoader.item.wheelFlickable : null
                        controlWheelZoom: true
                        trackPointer: true
                        onPointerEntered: {
                            page.zoomTarget = "pdf"
                        }
                        onPointerMoved: panes.noteWheelPointer("pdf", pdfZoomWheel, x, y)
                        onPointerLeft: panes.leaveWheelPointer("pdf")
                        onEnabledChanged: if (!enabled) panes.leaveWheelPointer("pdf")
                        onVisibleChanged: if (!visible) panes.leaveWheelPointer("pdf")
                        onZoomRequested: {
                            page.zoomTarget = "pdf"
                            page.adjustZoom(direction)
                        }
                        onWheelProcessed: {
                            if (mouseSource.wheelDiagnosticActive)
                                mouseSource.recordDiagnostic("wheel-handled target=pdf delta=" + delta
                                    + " zoom=" + zoom + " before=" + before + " after=" + after)
                        }
                    }
                }
                Button {
                    objectName: "pdfCompileButton"
                    anchors.centerIn: parent
                    text: qsTr("Save and compile")
                    enabled: !page.offline && !documentClient.sourceBusy && !documentClient.pdfBusy
                    visible: documentClient.pdfPath.length === 0 && !page.compileInProgress
                             && page.wideTablet && !page.pythonResultVisible
                    onClicked: page.saveAndCompile()
                }
                CompileProgress {
                    objectName: "compileProgress"
                    source: page.localMode ? page.localCompiler : null
                    projectId: page.projectId
                    typstPackages: page.typstProject
                    compiling: documentClient.pdfBusy
                    saving: page.compileInProgress && !documentClient.pdfBusy
                    color: page.editorBackground
                }
                ErrorNotice {
                    id: pdfLoadError
                    text: pdfLoader.item !== null && pdfLoader.item.status === PdfDocument.Error
                          ? qsTr("Unable to display the PDF.") : ""
                }
                SilicaFlickable {
                    objectName: "pythonResult"
                    anchors.fill: parent
                    anchors.topMargin: pdfHeader.height
                    visible: page.pythonResultVisible
                    clip: true
                        contentHeight: pythonResultColumn.implicitHeight + 2 * Theme.horizontalPageMargin
                        Column {
                            id: pythonResultColumn
                        x: Theme.horizontalPageMargin
                        y: Theme.horizontalPageMargin
                        width: parent.width - 2 * x
                            spacing: Theme.paddingMedium
                            Label {
                                id: pythonResultLabel
                                width: parent.width
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                                text: page.pythonResultText
                            }
                            Repeater {
                                model: page.pythonResultPlots
                                delegate: Image {
                                    objectName: "pythonResultPlot"
                                    width: pythonResultColumn.width
                                    height: sourceSize.width > 0
                                            ? width * sourceSize.height / sourceSize.width : 0
                                    source: modelData
                                    fillMode: Image.PreserveAspectFit
                                    asynchronous: true
                                    cache: false
                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: page.pythonFullScreenSource = parent.source
                                    }
                                }
                            }
                    }
                    VerticalScrollDecorator {}
                }
                    Rectangle {
                        objectName: "pythonPlotFullscreen"
                        anchors.fill: parent
                        z: 20
                        visible: page.pythonFullScreenSource.length > 0
                        color: "#e6000000"
                        clip: true
                        Image {
                            id: pythonFullScreenImage
                            objectName: "pythonFullscreenImage"
                            anchors.fill: parent
                            source: page.pythonFullScreenSource
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            cache: false
                            onSourceChanged: scale = 1
                        }
                        PinchArea {
                            anchors.fill: parent
                            pinch.target: pythonFullScreenImage
                            pinch.minimumScale: 1
                            pinch.maximumScale: 5
                        }
                        IconButton {
                            objectName: "closePythonFullscreen"
                            anchors.top: parent.top
                            anchors.right: parent.right
                            z: 1
                            icon.source: "image://theme/icon-m-close"
                            onClicked: page.pythonFullScreenSource = ""
                        }
                    }
                }
            }
    }
}
