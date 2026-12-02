#include "doiclient.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QCache>
#include <QMap>
#include <QRegularExpression>
#include <QSet>

namespace {
const int MaxResponse = 1024 * 1024;
QCache<QString, QString> responseCache(64);

void skipSpace(const QString &text, int *position)
{
    while (*position < text.size() && text.at(*position).isSpace())
        ++*position;
}

bool literal(const QString &text, int *position, QChar opener)
{
    const bool quoted = opener == QLatin1Char('"');
    int braces = quoted ? 0 : 1;
    ++*position;
    while (*position < text.size()) {
        const QChar c = text.at((*position)++);
        if (c == QLatin1Char('\\')) {
            if (*position >= text.size())
                return false;
            ++*position;
        } else if (c == QLatin1Char('{')) {
            ++braces;
        } else if (c == QLatin1Char('}')) {
            if (braces == 0)
                return false;
            if (--braces == 0 && !quoted)
                return true;
        } else if (quoted && braces == 0 && c == QLatin1Char('"')) {
            return true;
        }
    }
    return false;
}

struct Entry {
    QString type;
    QString key;
    QStringList fields;
    QMap<QString, QString> values;
    QString formatted(const QString &newKey) const {
        return QLatin1Char('@') + type + QLatin1Char('{') + newKey + QStringLiteral(",\n")
                + fields.join(QStringLiteral(",\n")) + QStringLiteral("\n}");
    }
};

bool parseEntry(const QString &input, Entry *entry)
{
    QString text = input.trimmed();
    if (text.startsWith(QChar(0xfeff)))
        text.remove(0, 1);
    const QRegularExpression header(QStringLiteral("^@([a-zA-Z]+)\\s*([({])\\s*([^\\s,{}()]+)\\s*,"));
    const auto match = header.match(text);
    if (!match.hasMatch() || text.contains(QChar::Null))
        return false;
    entry->type = match.captured(1);
    entry->key = match.captured(3);
    const QString type = entry->type.toLower();
    if (type == QStringLiteral("comment") || type == QStringLiteral("string") || type == QStringLiteral("preamble"))
        return false;
    const QChar closing = match.captured(2) == QStringLiteral("{") ? QLatin1Char('}') : QLatin1Char(')');
    const QRegularExpression field(QStringLiteral("[a-zA-Z][a-zA-Z0-9_-]*\\s*="));
    const QRegularExpression bare(QStringLiteral("(?:[0-9]+|[a-zA-Z][a-zA-Z0-9_:.-]*)"));
    QSet<QString> fields;
    int position = match.capturedEnd();
    for (;;) {
        skipSpace(text, &position);
        if (position >= text.size())
            return false;
        if (text.at(position) == closing) {
            ++position;
            skipSpace(text, &position);
            return !entry->fields.isEmpty() && position == text.size();
        }
        const auto assignment = field.match(text, position, QRegularExpression::NormalMatch,
                                            QRegularExpression::AnchoredMatchOption);
        if (!assignment.hasMatch())
            return false;
        const QString name = assignment.captured().section(QLatin1Char('='), 0, 0).trimmed();
        if (fields.contains(name.toLower()))
            return false;
        fields.insert(name.toLower());
        position = assignment.capturedEnd();
        skipSpace(text, &position);
        const int start = position;
        for (;;) {
            if (position >= text.size())
                return false;
            const QChar c = text.at(position);
            if (c == QLatin1Char('{') || c == QLatin1Char('"')) {
                if (!literal(text, &position, c))
                    return false;
            } else {
                const auto token = bare.match(text, position, QRegularExpression::NormalMatch,
                                              QRegularExpression::AnchoredMatchOption);
                if (!token.hasMatch())
                    return false;
                position = token.capturedEnd();
            }
            skipSpace(text, &position);
            if (position >= text.size())
                return false;
            if (text.at(position) != QLatin1Char('#'))
                break;
            ++position;
            skipSpace(text, &position);
        }
        QString value = text.mid(start, position - start).trimmed();
        value.replace(QRegularExpression(QStringLiteral("[\\r\\n]+\\s*")), QStringLiteral(" "));
        entry->fields.append(QStringLiteral("  ") + name + QStringLiteral(" = ") + value);
        entry->values.insert(name.toLower(), value);
        if (text.at(position) == QLatin1Char(','))
            ++position;
        else if (text.at(position) != closing)
            return false;
    }
}

QSet<QString> citationKeys(const QString &text)
{
    const QRegularExpression header(QStringLiteral("@\\s*([a-zA-Z]+)\\s*([({])"));
    const QRegularExpression key(QStringLiteral("\\s*([^\\s,{}()]+)\\s*,"));
    QSet<QString> result;
    QChar closing;
    int depth = 0;
    bool quoted = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('\\')) {
            ++i;
        } else if (c == QLatin1Char('%') && !quoted && depth == 0) {
            const int newline = text.indexOf(QLatin1Char('\n'), i);
            if (newline < 0)
                break;
            i = newline;
        } else if (closing.isNull()) {
            if (c != QLatin1Char('@'))
                continue;
            const auto match = header.match(text, i, QRegularExpression::NormalMatch,
                                           QRegularExpression::AnchoredMatchOption);
            if (!match.hasMatch())
                continue;
            const QString type = match.captured(1).toLower();
            const auto citation = key.match(text, match.capturedEnd(), QRegularExpression::NormalMatch,
                                             QRegularExpression::AnchoredMatchOption);
            if (citation.hasMatch() && type != QStringLiteral("comment")
                    && type != QStringLiteral("string") && type != QStringLiteral("preamble"))
                result.insert(citation.captured(1).toCaseFolded());
            closing = match.captured(2) == QStringLiteral("{") ? QLatin1Char('}') : QLatin1Char(')');
            i = match.capturedEnd() - 1;
        } else if (c == QLatin1Char('{')) {
            ++depth;
        } else if (c == QLatin1Char('}') && depth > 0) {
            --depth;
        } else if (c == QLatin1Char('"') && depth == 0) {
            quoted = !quoted;
        } else if (c == closing && depth == 0 && !quoted) {
            closing = QChar();
        }
    }
    return result;
}
}

DoiClient::DoiClient(QObject *parent, QNetworkAccessManager *network)
    : QObject(parent), m_network(network ? network : &m_ownedNetwork)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(15000);
    connect(&m_timer, &QTimer::timeout, this, [this]() { finish(tr("The DOI request timed out. Try again.")); });
}

DoiClient::~DoiClient()
{
    if (m_reply) {
        disconnect(m_reply, nullptr, this, nullptr);
        m_reply->abort();
        m_reply->deleteLater();
    }
}

QString DoiClient::normalizedDoi(const QString &input) const
{
    QString doi = input.trimmed();
    if (doi.size() > 2048)
        return QString();
    if (doi.startsWith(QStringLiteral("doi:"), Qt::CaseInsensitive))
        doi = doi.mid(4).trimmed();
    if (doi.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)) {
        const QUrl url(doi, QUrl::StrictMode);
        if (!url.isValid() || (url.host().compare(QStringLiteral("doi.org"), Qt::CaseInsensitive) != 0
                && url.host().compare(QStringLiteral("dx.doi.org"), Qt::CaseInsensitive) != 0)
                || !url.userInfo().isEmpty() || url.port() != -1 || url.hasQuery() || url.hasFragment())
            return QString();
        doi = url.path(QUrl::FullyDecoded).mid(1);
    }
    if (!QRegularExpression(QStringLiteral("^10\\.[0-9]{4,9}/\\S+$")).match(doi).hasMatch())
        return QString();
    for (const QChar c : doi) {
        if (c.isSpace() || c.category() == QChar::Other_Control)
            return QString();
    }
    return doi;
}

QVariantMap DoiClient::doiAtCursor(const QString &text, int cursor) const
{
    if (cursor < 0 || cursor > text.size())
        return QVariantMap();
    const int start = cursor == 0 ? 0 : text.lastIndexOf(QLatin1Char('\n'), cursor - 1) + 1;
    int end = text.indexOf(QLatin1Char('\n'), cursor);
    if (end < 0)
        end = text.size();
    const QString line = text.mid(start, cursor - start);
    if (line.isEmpty() || line.at(line.size() - 1).isSpace()
            || !text.mid(cursor, end - cursor).trimmed().isEmpty())
        return QVariantMap();
    const QString doi = normalizedDoi(line.trimmed());
    if (doi.isEmpty())
        return QVariantMap();
    int braces = 0, parentheses = 0;
    bool quoted = false, comment = false;
    for (int i = 0; i < start; ++i) {
        const QChar c = text.at(i);
        if (comment) {
            if (c == QLatin1Char('\n'))
                comment = false;
        } else if (c == QLatin1Char('\\')) {
            ++i;
        } else if (c == QLatin1Char('%') && braces == 0 && !quoted) {
            comment = true;
        } else if (c == QLatin1Char('{')) {
            ++braces;
        } else if (c == QLatin1Char('}')) {
            --braces;
        } else if (braces == 0 && c == QLatin1Char('"')) {
            quoted = !quoted;
        } else if (braces == 0 && !quoted && c == QLatin1Char('(')) {
            ++parentheses;
        } else if (braces == 0 && !quoted && c == QLatin1Char(')')) {
            --parentheses;
        }
    }
    if (braces || parentheses || quoted)
        return QVariantMap();
    return QVariantMap{{QStringLiteral("doi"), doi}, {QStringLiteral("start"), start},
        {QStringLiteral("end"), cursor}};
}

QString DoiClient::preview(const QString &text) const
{
    Entry entry;
    if (!parseEntry(text, &entry))
        return QString();
    QStringList parts;
    for (const QString &field : {QStringLiteral("author"), QStringLiteral("year"), QStringLiteral("title")}) {
        QString value = entry.values.value(field);
        if (field == QStringLiteral("year") && value.isEmpty())
            value = entry.values.value(QStringLiteral("date"));
        value.remove(QRegularExpression(QStringLiteral("[{}\"]")));
        value = value.simplified();
        const int limit = field == QStringLiteral("title") ? 120 : field == QStringLiteral("author") ? 60 : 10;
        if (value.size() > limit)
            value = value.left(limit) + QChar(0x2026);
        if (!value.isEmpty())
            parts.append(value);
    }
    return parts.isEmpty() ? entry.key : parts.join(QStringLiteral(" - "));
}

QVariantMap DoiClient::prepareInsertion(const QString &text, const QString &document, int cursor) const
{
    Entry entry;
    if (cursor < 0 || cursor > document.size() || text.toUtf8().size() > MaxResponse || !parseEntry(text, &entry))
        return QVariantMap();
    const QSet<QString> keys = citationKeys(document);
    QString key = entry.key;
    for (int suffix = 2; keys.contains(key.toCaseFolded()); ++suffix)
        key = entry.key + QLatin1Char('_') + QString::number(suffix);
    QString insertion = entry.formatted(key);
    int before = 0, after = 0;
    while (before < 2 && cursor - before > 0 && document.at(cursor - before - 1) == QLatin1Char('\n'))
        ++before;
    while (after < 2 && cursor + after < document.size() && document.at(cursor + after) == QLatin1Char('\n'))
        ++after;
    if (cursor > 0)
        insertion.prepend(QString(2 - before, QLatin1Char('\n')));
    insertion.append(QString(cursor == document.size() ? 1 : 2 - after, QLatin1Char('\n')));
    return QVariantMap{{QStringLiteral("text"), insertion}, {QStringLiteral("key"), key},
        {QStringLiteral("renamed"), key != entry.key}};
}

void DoiClient::request(const QString &input)
{
    cancel();
    const QString doi = normalizedDoi(input);
    if (doi.isEmpty()) {
        finish(tr("Enter a valid DOI or a doi.org URL."));
        return;
    }
    m_doi = doi.toCaseFolded();
    if (QString *cached = responseCache.object(m_doi)) {
        finish(QString(), *cached);
        return;
    }
    m_busy = true;
    m_redirects = 0;
    m_timer.start();
    emit changed();
    get(QUrl::fromEncoded(QByteArray("https://doi.org/") + QUrl::toPercentEncoding(doi, "/")));
}

void DoiClient::cancel()
{
    finish(QString());
}

void DoiClient::finish(const QString &error, const QString &entry)
{
    m_timer.stop();
    if (m_reply) {
        QNetworkReply *reply = m_reply.data();
        m_reply.clear();
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
    m_busy = false;
    m_error = error;
    m_bibtex = entry;
    emit changed();
}

void DoiClient::get(const QUrl &url)
{
    m_body.clear();
    QNetworkRequest request(url);
    request.setRawHeader("Accept", "application/x-bibtex; charset=utf-8");
    request.setRawHeader("User-Agent", "Abedul DOI lookup");
    request.setAttribute(QNetworkRequest::FollowRedirectsAttribute, false);
    QNetworkReply *reply = m_network->get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply]() {
        if (m_reply != reply)
            return;
        m_body += reply->read(MaxResponse + 1 - m_body.size());
        if (m_body.size() > MaxResponse || reply->bytesAvailable() > 0)
            finish(tr("The DOI response is too large."));
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (m_reply != reply)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QUrl redirect = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        const QString networkError = reply->errorString();
        const bool ok = reply->error() == QNetworkReply::NoError;
        m_body += reply->read(MaxResponse + 1 - m_body.size());
        m_reply.clear();
        reply->deleteLater();
        if (!redirect.isEmpty() && status >= 300 && status < 400) {
            const QUrl next = reply->url().resolved(redirect);
            if (++m_redirects > 5 || !next.isValid() || next.scheme() != QStringLiteral("https")
                    || next.host().isEmpty() || !next.userInfo().isEmpty()) {
                finish(tr("The DOI service returned an unsupported redirect."));
                return;
            }
            get(next);
            return;
        }
        if (status == 404) {
            finish(tr("DOI not found."));
            return;
        }
        if (!ok || status < 200 || status >= 300) {
            finish(status ? tr("Could not retrieve BibTeX (HTTP %1): %2").arg(status).arg(networkError)
                          : tr("Could not connect to the DOI service: %1").arg(networkError));
            return;
        }
        const QString text = QString::fromUtf8(m_body);
        Entry entry;
        if (m_body.size() > MaxResponse || text.toUtf8() != m_body || !parseEntry(text, &entry)) {
            finish(tr("The DOI service did not return a valid BibTeX entry."));
            return;
        }
        const QString formatted = entry.formatted(entry.key);
        responseCache.insert(m_doi, new QString(formatted));
        finish(QString(), formatted);
    });
}
