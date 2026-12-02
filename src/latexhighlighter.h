#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>
#include <QTextCursor>

class LatexSyntaxHighlighter : public QSyntaxHighlighter
{
public:
    explicit LatexSyntaxHighlighter(QTextDocument *document);
    QColor commandColor;
    QColor commentColor;
    QColor mathColor;
    QColor argumentColor;
    bool bibMode = false;
    bool typstMode = false;
    bool pythonMode = false;
    void highlightPythonRange(int start, int length);
    void highlightPythonFocus(int start, int length);
    void clearPythonHighlight();

protected:
    void highlightBlock(const QString &text) override;

private:
    void rehighlightPythonRange(int start, int length);
    void highlightPython(const QString &text, int start, int end, int &stringState);
    int m_pythonStart = -1;
    int m_pythonLength = 0;
    bool m_pythonFocus = false;
    QTextCursor m_pythonFocusStart;
    QTextCursor m_pythonFocusEnd;
};

class LatexHighlighter : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QQuickTextDocument *textDocument READ textDocument WRITE setTextDocument NOTIFY textDocumentChanged)
    Q_PROPERTY(QColor commandColor READ commandColor WRITE setCommandColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor commentColor READ commentColor WRITE setCommentColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor mathColor READ mathColor WRITE setMathColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor argumentColor READ argumentColor WRITE setArgumentColor NOTIFY colorsChanged)
    Q_PROPERTY(bool bibMode READ bibMode WRITE setBibMode NOTIFY bibModeChanged)
    Q_PROPERTY(bool typstMode READ typstMode WRITE setTypstMode NOTIFY typstModeChanged)
    Q_PROPERTY(bool pythonMode READ pythonMode WRITE setPythonMode NOTIFY pythonModeChanged)
public:
    explicit LatexHighlighter(QObject *parent = nullptr);
    ~LatexHighlighter() override;
    QQuickTextDocument *textDocument() const;
    void setTextDocument(QQuickTextDocument *document);
    QColor commandColor() const;
    QColor commentColor() const;
    QColor mathColor() const;
    QColor argumentColor() const;
    bool bibMode() const;
    bool typstMode() const;
    bool pythonMode() const;
    void setCommandColor(const QColor &color);
    void setCommentColor(const QColor &color);
    void setMathColor(const QColor &color);
    void setArgumentColor(const QColor &color);
    void setBibMode(bool bibMode);
    void setTypstMode(bool typstMode);
    void setPythonMode(bool pythonMode);
    Q_INVOKABLE void highlightPythonRange(int start, int length);
    Q_INVOKABLE void highlightPythonFocus(int start, int length);
    Q_INVOKABLE void clearPythonHighlight();

signals:
    void textDocumentChanged();
    void colorsChanged();
    void bibModeChanged();
    void typstModeChanged();
    void pythonModeChanged();

private:
    QPointer<QQuickTextDocument> m_document;
    QPointer<LatexSyntaxHighlighter> m_highlighter;
    QColor m_commandColor;
    QColor m_commentColor;
    QColor m_mathColor;
    QColor m_argumentColor;
    bool m_bibMode = false;
    bool m_typstMode = false;
    bool m_pythonMode = false;
};
