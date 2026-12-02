#include "latexhighlighter.h"

#include <QFont>
#include <QSet>
#include <QTextBlock>
#include <QTextCharFormat>

namespace {
const int pythonStateMarker = 100000;
const QSet<QString> pythonKeywords = {
    QStringLiteral("False"), QStringLiteral("None"), QStringLiteral("True"),
    QStringLiteral("and"), QStringLiteral("as"), QStringLiteral("assert"),
    QStringLiteral("async"), QStringLiteral("await"), QStringLiteral("break"),
    QStringLiteral("class"), QStringLiteral("continue"), QStringLiteral("def"),
    QStringLiteral("del"), QStringLiteral("elif"), QStringLiteral("else"),
    QStringLiteral("except"), QStringLiteral("finally"), QStringLiteral("for"),
    QStringLiteral("from"), QStringLiteral("global"), QStringLiteral("if"),
    QStringLiteral("import"), QStringLiteral("in"), QStringLiteral("is"),
    QStringLiteral("lambda"), QStringLiteral("nonlocal"), QStringLiteral("not"),
    QStringLiteral("or"), QStringLiteral("pass"), QStringLiteral("raise"),
    QStringLiteral("return"), QStringLiteral("try"), QStringLiteral("while"),
    QStringLiteral("with"), QStringLiteral("yield")
};
const QSet<QString> pythonBuiltins = {
    QStringLiteral("abs"), QStringLiteral("all"), QStringLiteral("any"),
    QStringLiteral("ascii"), QStringLiteral("bin"), QStringLiteral("bool"),
    QStringLiteral("breakpoint"), QStringLiteral("bytearray"), QStringLiteral("bytes"),
    QStringLiteral("callable"), QStringLiteral("chr"), QStringLiteral("classmethod"),
    QStringLiteral("compile"), QStringLiteral("complex"), QStringLiteral("delattr"),
    QStringLiteral("dict"), QStringLiteral("dir"), QStringLiteral("divmod"),
    QStringLiteral("enumerate"), QStringLiteral("eval"), QStringLiteral("exec"),
    QStringLiteral("filter"), QStringLiteral("float"), QStringLiteral("format"),
    QStringLiteral("frozenset"), QStringLiteral("getattr"), QStringLiteral("globals"),
    QStringLiteral("hasattr"), QStringLiteral("hash"), QStringLiteral("help"),
    QStringLiteral("hex"), QStringLiteral("id"), QStringLiteral("input"),
    QStringLiteral("int"), QStringLiteral("isinstance"), QStringLiteral("issubclass"),
    QStringLiteral("iter"), QStringLiteral("len"), QStringLiteral("list"),
    QStringLiteral("locals"), QStringLiteral("map"), QStringLiteral("max"),
    QStringLiteral("memoryview"), QStringLiteral("min"), QStringLiteral("next"),
    QStringLiteral("object"), QStringLiteral("oct"), QStringLiteral("open"),
    QStringLiteral("ord"), QStringLiteral("pow"), QStringLiteral("print"),
    QStringLiteral("property"), QStringLiteral("range"), QStringLiteral("repr"),
    QStringLiteral("reversed"), QStringLiteral("round"), QStringLiteral("set"),
    QStringLiteral("setattr"), QStringLiteral("slice"), QStringLiteral("sorted"),
    QStringLiteral("staticmethod"), QStringLiteral("str"), QStringLiteral("sum"),
    QStringLiteral("super"), QStringLiteral("tuple"), QStringLiteral("type"),
    QStringLiteral("vars"), QStringLiteral("zip")
};
const QSet<QString> pythonStringPrefixes = {
    QStringLiteral("r"), QStringLiteral("u"), QStringLiteral("b"), QStringLiteral("f"),
    QStringLiteral("br"), QStringLiteral("rb"), QStringLiteral("fr"), QStringLiteral("rf")
};
const QStringList mathEnvironments = {
    QStringLiteral("math"), QStringLiteral("displaymath"), QStringLiteral("equation"),
    QStringLiteral("equation*"), QStringLiteral("align"), QStringLiteral("align*"),
    QStringLiteral("alignat"), QStringLiteral("alignat*"), QStringLiteral("gather"),
    QStringLiteral("gather*"), QStringLiteral("multline"), QStringLiteral("multline*")
};
const QStringList verbatimEnvironments = {
    QStringLiteral("verbatim"), QStringLiteral("verbatim*"), QStringLiteral("lstlisting"),
    QStringLiteral("minted")
};
}

LatexSyntaxHighlighter::LatexSyntaxHighlighter(QTextDocument *document) : QSyntaxHighlighter(document) {}
LatexHighlighter::LatexHighlighter(QObject *parent) : QObject(parent) {}
LatexHighlighter::~LatexHighlighter() { delete m_highlighter; }
QQuickTextDocument *LatexHighlighter::textDocument() const { return m_document; }
QColor LatexHighlighter::commandColor() const { return m_commandColor; }
QColor LatexHighlighter::commentColor() const { return m_commentColor; }
QColor LatexHighlighter::mathColor() const { return m_mathColor; }
QColor LatexHighlighter::argumentColor() const { return m_argumentColor; }
bool LatexHighlighter::bibMode() const { return m_bibMode; }
bool LatexHighlighter::typstMode() const { return m_typstMode; }
bool LatexHighlighter::pythonMode() const { return m_pythonMode; }

void LatexHighlighter::setTextDocument(QQuickTextDocument *document)
{
    if (m_document == document)
        return;
    delete m_highlighter;
    m_document = document;
    if (document && document->textDocument()) {
        m_highlighter = new LatexSyntaxHighlighter(document->textDocument());
        m_highlighter->commandColor = m_commandColor;
        m_highlighter->commentColor = m_commentColor;
        m_highlighter->mathColor = m_mathColor;
        m_highlighter->argumentColor = m_argumentColor;
        m_highlighter->bibMode = m_bibMode;
        m_highlighter->typstMode = m_typstMode;
        m_highlighter->pythonMode = m_pythonMode;
        m_highlighter->rehighlight();
    }
    emit textDocumentChanged();
}

void LatexHighlighter::setTypstMode(bool typstMode)
{
    if (m_typstMode == typstMode)
        return;
    m_typstMode = typstMode;
    if (m_highlighter) {
        m_highlighter->typstMode = typstMode;
        m_highlighter->rehighlight();
    }
    emit typstModeChanged();
}

void LatexHighlighter::setPythonMode(bool pythonMode)
{
    if (m_pythonMode == pythonMode)
        return;
    m_pythonMode = pythonMode;
    if (m_highlighter) {
        m_highlighter->pythonMode = pythonMode;
        m_highlighter->clearPythonHighlight();
        m_highlighter->rehighlight();
    }
    emit pythonModeChanged();
}

void LatexHighlighter::highlightPythonRange(int start, int length)
{
    if (m_highlighter)
        m_highlighter->highlightPythonRange(start, length);
}

void LatexHighlighter::highlightPythonFocus(int start, int length)
{
    if (m_highlighter)
        m_highlighter->highlightPythonFocus(start, length);
}

void LatexHighlighter::clearPythonHighlight()
{
    if (m_highlighter)
        m_highlighter->clearPythonHighlight();
}

void LatexHighlighter::setBibMode(bool bibMode)
{
    if (m_bibMode == bibMode)
        return;
    m_bibMode = bibMode;
    if (m_highlighter) {
        m_highlighter->bibMode = bibMode;
        m_highlighter->rehighlight();
    }
    emit bibModeChanged();
}

void LatexHighlighter::setCommandColor(const QColor &color)
{
    if (m_commandColor == color)
        return;
    m_commandColor = color;
    if (m_highlighter) {
        m_highlighter->commandColor = color;
        m_highlighter->rehighlight();
    }
    emit colorsChanged();
}

void LatexHighlighter::setCommentColor(const QColor &color)
{
    if (m_commentColor == color)
        return;
    m_commentColor = color;
    if (m_highlighter) {
        m_highlighter->commentColor = color;
        m_highlighter->rehighlight();
    }
    emit colorsChanged();
}

void LatexHighlighter::setMathColor(const QColor &color)
{
    if (m_mathColor == color)
        return;
    m_mathColor = color;
    if (m_highlighter) {
        m_highlighter->mathColor = color;
        m_highlighter->rehighlight();
    }
    emit colorsChanged();
}

void LatexHighlighter::setArgumentColor(const QColor &color)
{
    if (m_argumentColor == color)
        return;
    m_argumentColor = color;
    if (m_highlighter) {
        m_highlighter->argumentColor = color;
        m_highlighter->rehighlight();
    }
    emit colorsChanged();
}

void LatexSyntaxHighlighter::rehighlightPythonRange(int start, int length)
{
    if (pythonMode) {
        rehighlight();
        return;
    }
    QTextDocument *doc = document();
    if (!doc || start < 0 || length <= 0 || doc->characterCount() <= 0)
        return;
    const int lastPosition = qMin(doc->characterCount() - 1, start + length - 1);
    QTextBlock block = doc->findBlock(qBound(0, start, doc->characterCount() - 1));
    QTextBlock last = doc->findBlock(lastPosition);
    if (!block.isValid() || !last.isValid())
        return;
    last = last.next();
    while (block.isValid()) {
        const bool finished = block == last;
        rehighlightBlock(block);
        if (finished)
            break;
        block = block.next();
    }
}

void LatexSyntaxHighlighter::highlightPythonRange(int start, int length)
{
    if (m_pythonFocus)
        clearPythonHighlight();
    if (start < 0 || length <= 0) {
        clearPythonHighlight();
        return;
    }
    if (m_pythonStart == start && m_pythonLength == length)
        return;
    m_pythonStart = start;
    m_pythonLength = length;
    rehighlightPythonRange(start, length);
}

void LatexSyntaxHighlighter::highlightPythonFocus(int start, int length)
{
    QTextDocument *doc = document();
    if (!doc || start < 0 || length < 0 || start > doc->characterCount() - 1
            || length > doc->characterCount() - 1 - start)
        return;
    m_pythonStart = -1;
    m_pythonLength = 0;
    m_pythonFocusStart = QTextCursor(doc);
    m_pythonFocusStart.setPosition(start);
    m_pythonFocusStart.setKeepPositionOnInsert(true);
    m_pythonFocusEnd = QTextCursor(doc);
    m_pythonFocusEnd.setPosition(start + length);
    m_pythonFocus = true;
    rehighlight();
}

void LatexSyntaxHighlighter::clearPythonHighlight()
{
    if (m_pythonFocus) {
        m_pythonFocus = false;
        m_pythonFocusStart = QTextCursor();
        m_pythonFocusEnd = QTextCursor();
        rehighlight();
        return;
    }
    if (m_pythonStart < 0)
        return;
    const int start = m_pythonStart;
    const int length = m_pythonLength;
    m_pythonStart = -1;
    m_pythonLength = 0;
    rehighlightPythonRange(start, length);
}

void LatexSyntaxHighlighter::highlightBlock(const QString &text)
{
    QTextCharFormat math;
    math.setForeground(mathColor);
    math.setFontItalic(true);
    QTextCharFormat command;
    command.setForeground(commandColor);
    command.setFontWeight(QFont::DemiBold);
    QTextCharFormat comment;
    comment.setForeground(commentColor);
    comment.setFontItalic(true);
    QTextCharFormat argument;
    argument.setForeground(argumentColor);
    QTextCharFormat literal = argument;
    literal.setFontItalic(true);
    int state = previousBlockState();
    int pythonStringState = 0;
    if (state >= pythonStateMarker) {
        const int encoded = state - pythonStateMarker;
        pythonStringState = encoded % 10;
        state = encoded / 10 - 100;
    }
    auto encodedState = [](int baseState, int stringState) {
        return stringState > 0
                ? pythonStateMarker + (baseState + 100) * 10 + stringState
                : baseState;
    };
    if (m_pythonFocus && !pythonMode) {
        const int blockStart = currentBlock().position();
        const int start = qMax(0, m_pythonFocusStart.position() - blockStart);
        const int end = qMin(text.size(), m_pythonFocusEnd.position() - blockStart);
        if (end > start) {
            highlightPython(text, start, end, pythonStringState);
            if (blockStart + end >= m_pythonFocusEnd.position())
                pythonStringState = 0;
        } else {
            pythonStringState = 0;
        }
        setCurrentBlockState(encodedState(0, pythonStringState));
        return;
    }
    auto applyPythonOverlay = [this, &text, &pythonStringState]() {
        if (m_pythonStart < 0 || m_pythonLength <= 0)
            return;
        const int blockStart = currentBlock().position();
        const int start = qMax(0, m_pythonStart - blockStart);
        const int end = qMin(text.size(), m_pythonStart + m_pythonLength - blockStart);
        if (end <= start)
            return;
        setFormat(start, end - start, QTextCharFormat());
        highlightPython(text, start, end, pythonStringState);
        if (blockStart + end >= m_pythonStart + m_pythonLength)
            pythonStringState = 0;
    };
    if (pythonMode) {
        highlightPython(text, 0, text.size(), pythonStringState);
        setCurrentBlockState(encodedState(0, pythonStringState));
        return;
    }
    if (typstMode) {
        // Positive states track nested block comments; negative states track raw and math blocks.
        if (state < -3)
            state = 0;
        int i = 0;
        while (i < text.size()) {
            if (state > 0) {
                const int start = i;
                while (i < text.size() && state > 0) {
                    if (text.midRef(i, 2) == QLatin1String("/*")) {
                        ++state;
                        i += 2;
                    } else if (text.midRef(i, 2) == QLatin1String("*/")) {
                        --state;
                        i += 2;
                    } else {
                        ++i;
                    }
                }
                setFormat(start, i - start, comment);
            } else if (state == -2) {
                const int end = text.indexOf(QStringLiteral("```"), i);
                if (end < 0) {
                    setFormat(i, text.size() - i, literal);
                    i = text.size();
                } else {
                    setFormat(i, end + 3 - i, literal);
                    i = end + 3;
                    state = 0;
                }
            } else if (state == -3) {
                const int start = i;
                while (i < text.size()) {
                    if (text.at(i) == QLatin1Char('\\') && i + 1 < text.size()) {
                        i += 2;
                    } else if (text.at(i++) == QLatin1Char('$')) {
                        state = 0;
                        break;
                    }
                }
                setFormat(start, i - start, math);
            } else if (text.midRef(i, 2) == QLatin1String("//")) {
                setFormat(i, text.size() - i, comment);
                break;
            } else if (text.midRef(i, 2) == QLatin1String("/*")) {
                const int start = i;
                i += 2;
                state = 1;
                setFormat(start, 2, comment);
            } else if (text.midRef(i, 3) == QLatin1String("```")) {
                setFormat(i, 3, literal);
                i += 3;
                state = -2;
            } else if (text.at(i) == QLatin1Char('`') || text.at(i) == QLatin1Char('"')) {
                const QChar delimiter = text.at(i);
                const int start = i++;
                while (i < text.size()) {
                    if (text.at(i) == QLatin1Char('\\') && i + 1 < text.size())
                        i += 2;
                    else if (text.at(i++) == delimiter)
                        break;
                }
                setFormat(start, i - start, literal);
            } else if (text.at(i) == QLatin1Char('#')) {
                const int start = i++;
                while (i < text.size() && (text.at(i).isLetterOrNumber()
                                            || text.at(i) == QLatin1Char('-')
                                            || text.at(i) == QLatin1Char('_')))
                    ++i;
                setFormat(start, i - start, command);
            } else if (text.at(i) == QLatin1Char('$')) {
                setFormat(i++, 1, math);
                state = -3;
            } else if (text.at(i) == QLatin1Char('\\') && i + 1 < text.size()) {
                i += 2;
            } else {
                ++i;
            }
        }
        const int baseState = state == -2 || state == -3 || state > 0 ? state : 0;
        applyPythonOverlay();
        setCurrentBlockState(encodedState(baseState, pythonStringState));
        return;
    }
    if (bibMode) {
        bool quoted = state == 1;
        int i = 0;
        while (i < text.size()) {
            if (quoted || text.at(i) == QLatin1Char('"')) {
                const int start = i;
                if (!quoted) ++i;
                quoted = true;
                while (i < text.size()) {
                    if (text.at(i) == QLatin1Char('\\') && i + 1 < text.size()) {
                        i += 2;
                    } else if (text.at(i++) == QLatin1Char('"')) {
                        quoted = false;
                        break;
                    }
                }
                setFormat(start, i - start, math);
            } else if (text.at(i) == QLatin1Char('%')) {
                setFormat(i, text.size() - i, comment);
                break;
            } else if (text.at(i) == QLatin1Char('@')) {
                const int start = i++;
                while (i < text.size() && text.at(i).isLetter()) ++i;
                setFormat(start, i - start, command);
                while (i < text.size() && text.at(i).isSpace()) ++i;
                if (i < text.size() && (text.at(i) == QLatin1Char('{') || text.at(i) == QLatin1Char('('))) {
                    const int keyStart = ++i;
                    while (i < text.size() && text.at(i) != QLatin1Char(',')
                           && text.at(i) != QLatin1Char('}') && text.at(i) != QLatin1Char(')')
                           && text.at(i) != QLatin1Char('%')) ++i;
                    setFormat(keyStart, i - keyStart, argument);
                }
            } else if (text.at(i).isLetter()) {
                const int start = i++;
                while (i < text.size() && (text.at(i).isLetterOrNumber()
                                            || text.at(i) == QLatin1Char('_')
                                            || text.at(i) == QLatin1Char('-'))) ++i;
                int next = i;
                while (next < text.size() && text.at(next).isSpace()) ++next;
                if (next < text.size() && text.at(next) == QLatin1Char('='))
                    setFormat(start, i - start, command);
            } else {
                if (text.at(i) == QLatin1Char('{') || text.at(i) == QLatin1Char('}'))
                    setFormat(i, 1, argument);
                ++i;
            }
        }
        const int baseState = quoted ? 1 : 0;
        applyPythonOverlay();
        setCurrentBlockState(encodedState(baseState, pythonStringState));
        return;
    }
    static const QStringList namedArguments = {
        QStringLiteral("label"), QStringLiteral("ref"), QStringLiteral("eqref"),
        QStringLiteral("pageref"), QStringLiteral("autoref"), QStringLiteral("cref"),
        QStringLiteral("Cref"), QStringLiteral("cite"), QStringLiteral("citep"),
        QStringLiteral("citet"), QStringLiteral("parencite"), QStringLiteral("textcite"),
        QStringLiteral("input"), QStringLiteral("include"), QStringLiteral("includegraphics"),
        QStringLiteral("usepackage"), QStringLiteral("documentclass"),
        QStringLiteral("bibliography"), QStringLiteral("addbibresource")
    };
    int mode = state > 0 ? state : 0;
    int i = 0;
    while (i < text.size()) {
        if (mode >= 100) {
            const int index = mode - 100;
            const QString end = QStringLiteral("\\end{") + verbatimEnvironments.at(index) + QLatin1Char('}');
            const int endAt = text.indexOf(end, i);
            if (endAt < 0) {
                setFormat(i, text.size() - i, literal);
                break;
            }
            setFormat(i, endAt - i, literal);
            i = endAt;
            mode = 0;
        }
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('%')) {
            setFormat(i, text.size() - i, comment);
            break;
        }
        if (ch == QLatin1Char('\\')) {
            const int start = i++;
            if (i < text.size() && (text.at(i).isLetter() || text.at(i) == QLatin1Char('@'))) {
                while (i < text.size() && (text.at(i).isLetter() || text.at(i) == QLatin1Char('@')))
                    ++i;
            } else if (i < text.size()) {
                ++i;
            }
            const QString name = text.mid(start + 1, i - start - 1);
            setFormat(start, i - start, command);
            if (name == QStringLiteral("verb")) {
                if (i < text.size() && text.at(i) == QLatin1Char('*'))
                    ++i;
                if (i < text.size() && !text.at(i).isSpace()) {
                    const QChar delimiter = text.at(i);
                    const int end = text.indexOf(delimiter, i + 1);
                    const int length = (end < 0 ? text.size() : end + 1) - i;
                    setFormat(i, length, literal);
                    i += length;
                }
                continue;
            }
            if ((name == QStringLiteral("begin") || name == QStringLiteral("end"))
                    && i < text.size() && text.at(i) == QLatin1Char('{')) {
                const int close = text.indexOf(QLatin1Char('}'), i + 1);
                if (close >= 0) {
                    const QString env = text.mid(i + 1, close - i - 1);
                    setFormat(i, close - i + 1, argument);
                    const int mathIndex = mathEnvironments.indexOf(env);
                    const int verbIndex = verbatimEnvironments.indexOf(env);
                    if (name == QStringLiteral("begin") && mode == 0) {
                        if (mathIndex >= 0) mode = 10 + mathIndex;
                        if (verbIndex >= 0) mode = 100 + verbIndex;
                    } else if (name == QStringLiteral("end") && mathIndex >= 0 && mode == 10 + mathIndex) {
                        mode = 0;
                    }
                    i = close + 1;
                }
                continue;
            }
            if (name == QStringLiteral("(") && mode == 0) mode = 3;
            else if (name == QStringLiteral("[") && mode == 0) mode = 4;
            else if ((name == QStringLiteral(")") && mode == 3)
                     || (name == QStringLiteral("]") && mode == 4)) mode = 0;
            if (namedArguments.contains(name)) {
                int next = i;
                if (next < text.size() && text.at(next) == QLatin1Char('*')) ++next;
                while (next < text.size() && text.at(next).isSpace()) ++next;
                if (next < text.size() && text.at(next) == QLatin1Char('[')) {
                    const int end = text.indexOf(QLatin1Char(']'), next + 1);
                    if (end >= 0 && !text.mid(next, end - next).contains(QLatin1Char('%'))) {
                        setFormat(next, end - next + 1, argument);
                        next = end + 1;
                        while (next < text.size() && text.at(next).isSpace()) ++next;
                    }
                }
                if (next < text.size() && text.at(next) == QLatin1Char('{')) {
                    const int end = text.indexOf(QLatin1Char('}'), next + 1);
                    const QString contents = text.mid(next + 1, end - next - 1);
                    if (end >= 0 && !contents.contains(QLatin1Char('%'))
                            && !contents.contains(QLatin1Char('\\')) && !contents.contains(QLatin1Char('{'))) {
                        setFormat(next, end - next + 1, argument);
                        i = end + 1;
                    }
                }
            }
            continue;
        }
        if (ch == QLatin1Char('$')) {
            const bool doubled = i + 1 < text.size() && text.at(i + 1) == QLatin1Char('$');
            const int length = doubled ? 2 : 1;
            if (mode == 0) mode = doubled ? 2 : 1;
            else if (mode == (doubled ? 2 : 1)) mode = 0;
            setFormat(i, length, math);
            i += length;
            continue;
        }
        if (ch == QLatin1Char('{') || ch == QLatin1Char('}')
                || ch == QLatin1Char('[') || ch == QLatin1Char(']')) {
            setFormat(i, 1, argument);
        } else if (mode > 0) {
            setFormat(i, 1, math);
        }
        ++i;
    }
    applyPythonOverlay();
    setCurrentBlockState(encodedState(mode, pythonStringState));
}

void LatexSyntaxHighlighter::highlightPython(const QString &text, int start, int end,
                                             int &stringState)
{
    QTextCharFormat keyword;
    keyword.setForeground(commandColor);
    keyword.setFontWeight(QFont::DemiBold);
    QTextCharFormat builtin;
    builtin.setForeground(argumentColor);
    builtin.setFontWeight(QFont::DemiBold);
    QTextCharFormat string;
    string.setForeground(mathColor);
    string.setFontItalic(true);
    QTextCharFormat comment;
    comment.setForeground(commentColor);
    comment.setFontItalic(true);
    QTextCharFormat number;
    number.setForeground(argumentColor);
    QTextCharFormat decorator = keyword;
    QTextCharFormat definition = keyword;
    definition.setFontWeight(QFont::Bold);

    auto isEscaped = [&text, start](int position) {
        int slashes = 0;
        for (int i = position - 1; i >= start && text.at(i) == QLatin1Char('\\'); --i)
            ++slashes;
        return (slashes % 2) != 0;
    };
    auto identifierStart = [](QChar ch) {
        return ch == QLatin1Char('_') || ch.isLetter();
    };
    auto identifierPart = [&identifierStart](QChar ch) {
        return identifierStart(ch) || ch.isNumber();
    };

    int i = start;
    bool expectsDefinition = false;
    int firstNonSpace = start;
    while (firstNonSpace < end && text.at(firstNonSpace).isSpace())
        ++firstNonSpace;

    while (i < end) {
        if (stringState != 0) {
            const QChar quote = stringState == 1 ? QLatin1Char('\'') : QLatin1Char('"');
            int closing = -1;
            for (int j = i; j + 2 < end; ++j) {
                if (text.at(j) == quote && text.at(j + 1) == quote && text.at(j + 2) == quote
                        && !isEscaped(j)) {
                    closing = j;
                    break;
                }
            }
            if (closing < 0) {
                setFormat(i, end - i, string);
                return;
            }
            setFormat(i, closing + 3 - i, string);
            i = closing + 3;
            stringState = 0;
            continue;
        }

        if (text.at(i) == QLatin1Char('#')) {
            setFormat(i, end - i, comment);
            break;
        }

        if (i == firstNonSpace && text.at(i) == QLatin1Char('@')) {
            int decoratorEnd = i + 1;
            while (decoratorEnd < end
                   && (identifierPart(text.at(decoratorEnd))
                       || text.at(decoratorEnd) == QLatin1Char('.')))
                ++decoratorEnd;
            setFormat(i, decoratorEnd - i, decorator);
            i = decoratorEnd;
            continue;
        }

        int quoteIndex = i;
        QString prefix;
        if (identifierStart(text.at(i))) {
            while (quoteIndex < end && quoteIndex - i < 3) {
                const QChar ch = text.at(quoteIndex);
                if (ch != QLatin1Char('r') && ch != QLatin1Char('R')
                        && ch != QLatin1Char('u') && ch != QLatin1Char('U')
                        && ch != QLatin1Char('b') && ch != QLatin1Char('B')
                        && ch != QLatin1Char('f') && ch != QLatin1Char('F'))
                    break;
                prefix.append(ch);
                ++quoteIndex;
            }
            if (!pythonStringPrefixes.contains(prefix.toLower()))
                quoteIndex = i;
        }
        if (quoteIndex < end
                && (text.at(quoteIndex) == QLatin1Char('\'')
                    || text.at(quoteIndex) == QLatin1Char('"'))) {
            const QChar quote = text.at(quoteIndex);
            const bool triple = quoteIndex + 2 < end
                    && text.at(quoteIndex + 1) == quote && text.at(quoteIndex + 2) == quote;
            const int contentStart = quoteIndex + (triple ? 3 : 1);
            if (triple) {
                int closing = -1;
                for (int j = contentStart; j + 2 < end; ++j) {
                    if (text.at(j) == quote && text.at(j + 1) == quote
                            && text.at(j + 2) == quote && !isEscaped(j)) {
                        closing = j;
                        break;
                    }
                }
                if (closing < 0) {
                    setFormat(i, end - i, string);
                    stringState = quote == QLatin1Char('\'') ? 1 : 2;
                    return;
                }
                setFormat(i, closing + 3 - i, string);
                i = closing + 3;
            } else {
                int closing = contentStart;
                while (closing < end) {
                    if (text.at(closing) == QLatin1Char('\\') && closing + 1 < end) {
                        closing += 2;
                    } else if (text.at(closing++) == quote) {
                        break;
                    }
                }
                setFormat(i, closing - i, string);
                i = closing;
            }
            expectsDefinition = false;
            continue;
        }

        if (identifierStart(text.at(i))) {
            const int tokenStart = i++;
            while (i < end && identifierPart(text.at(i)))
                ++i;
            const QString word = text.mid(tokenStart, i - tokenStart);
            if (expectsDefinition) {
                setFormat(tokenStart, i - tokenStart, definition);
                expectsDefinition = false;
            } else if (pythonKeywords.contains(word)) {
                setFormat(tokenStart, i - tokenStart, keyword);
                expectsDefinition = word == QLatin1String("def")
                        || word == QLatin1String("class");
            } else if (pythonBuiltins.contains(word)) {
                setFormat(tokenStart, i - tokenStart, builtin);
            } else {
                expectsDefinition = false;
            }
            continue;
        }

        const QChar ch = text.at(i);
        if (ch.isDigit() || (ch == QLatin1Char('.') && i + 1 < end
                             && text.at(i + 1).isDigit())) {
            const int tokenStart = i;
            if (ch == QLatin1Char('0') && i + 1 < end
                    && (text.at(i + 1) == QLatin1Char('x') || text.at(i + 1) == QLatin1Char('X')
                        || text.at(i + 1) == QLatin1Char('o') || text.at(i + 1) == QLatin1Char('O')
                        || text.at(i + 1) == QLatin1Char('b') || text.at(i + 1) == QLatin1Char('B'))) {
                i += 2;
                while (i < end && (text.at(i).isLetterOrNumber()
                                   || text.at(i) == QLatin1Char('_')))
                    ++i;
            } else {
                while (i < end && (text.at(i).isDigit() || text.at(i) == QLatin1Char('_')))
                    ++i;
                if (i < end && text.at(i) == QLatin1Char('.')
                        && !(i + 1 < end && text.at(i + 1) == QLatin1Char('.'))) {
                    ++i;
                    while (i < end && (text.at(i).isDigit() || text.at(i) == QLatin1Char('_')))
                        ++i;
                }
                if (i < end && (text.at(i) == QLatin1Char('e') || text.at(i) == QLatin1Char('E'))) {
                    ++i;
                    if (i < end && (text.at(i) == QLatin1Char('+') || text.at(i) == QLatin1Char('-')))
                        ++i;
                    while (i < end && (text.at(i).isDigit() || text.at(i) == QLatin1Char('_')))
                        ++i;
                }
                if (i < end && (text.at(i) == QLatin1Char('j') || text.at(i) == QLatin1Char('J')))
                    ++i;
            }
            setFormat(tokenStart, i - tokenStart, number);
            expectsDefinition = false;
            continue;
        }

        if (!text.at(i).isSpace())
            expectsDefinition = false;
        ++i;
    }
}
