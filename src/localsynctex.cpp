#include "localsynctex.h"

#include "synctex_parser.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QScopedPointer>
#include <QSet>
#include <QTemporaryDir>
#include <QtMath>

namespace {
QString text(const char *message)
{
    return QCoreApplication::translate("LocalSyncTeX", message);
}

QString inputPath(const char *name, const QString &source, const LocalSyncTeX::Files &files)
{
    if (!name)
        return QString();
    const QByteArray bytes(name);
    const QString input = QString::fromUtf8(bytes);
    if (input.isEmpty() || input.toUtf8() != bytes || input.contains(QLatin1Char('\\')))
        return QString();
    const QString absolute = QDir::cleanPath(input.startsWith(QLatin1Char('/'))
                                             ? input : source + QLatin1Char('/') + input);
    const QString prefix = source + QLatin1Char('/');
    if (!absolute.startsWith(prefix))
        return QString();
    const QString relative = absolute.mid(prefix.size());
    return files.contains(relative) ? relative : QString();
}

int sourceLineCount(const QByteArray &bytes)
{
    QString source = QString::fromUtf8(bytes);
    source.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    source.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return source.count(QLatin1Char('\n')) + 1;
}

struct ScannerDeleter
{
    static inline void cleanup(synctex_scanner_s *scanner)
    {
        if (scanner)
            synctex_scanner_free(scanner);
    }
};

class Query
{
public:
    Query(const QByteArray &gzip, const QString &source, const LocalSyncTeX::Files &files)
        : m_files(files)
    {
        if (!source.startsWith(QLatin1Char('/')) || source.endsWith(QLatin1Char('/'))
                || source.contains(QChar::Null) || source.contains(QLatin1Char('\\'))
                || QDir::cleanPath(source) != source || source.toUtf8().size() > 4096
                || gzip.isEmpty() || gzip.size() > 8 * 1024 * 1024) {
            m_error = text("The SyncTeX snapshot is invalid.");
            return;
        }
        if (!m_directory.isValid()) {
            m_error = text("Could not create a temporary SyncTeX directory.");
            return;
        }
        const QString path = QDir(m_directory.path()).filePath(QStringLiteral("output.synctex.gz"));
        QFile output(path);
        if (!output.open(QIODevice::WriteOnly) || output.write(gzip) != gzip.size()
                || !output.flush()) {
            m_error = text("Could not save temporary SyncTeX data.");
            return;
        }
        output.close();
        const QByteArray pdf = QFile::encodeName(QDir(m_directory.path()).filePath(QStringLiteral("output.pdf")));
        m_scanner.reset(synctex_scanner_new_with_output_file(pdf.constData(), nullptr, 1));
        if (!m_scanner) {
            m_error = text("Could not parse the SyncTeX data.");
            return;
        }
        QSet<int> invalidTags;
        QSet<int> seenTags;
        for (synctex_node_p node = synctex_scanner_input(m_scanner.data()); node;
             node = synctex_node_sibling(node)) {
            const int tag = synctex_node_tag(node);
            const char *name = synctex_node_get_name(node);
            const QString pathInSnapshot = inputPath(name, source, files);
            if (tag <= 0)
                continue;
            if (seenTags.contains(tag))
                invalidTags.insert(tag);
            else
                seenTags.insert(tag);
            if (!pathInSnapshot.isEmpty()) {
                m_paths.insert(tag, pathInSnapshot);
                m_names.insert(tag, QByteArray(name));
            }
        }
        for (int tag : invalidTags) {
            m_paths.remove(tag);
            m_names.remove(tag);
        }
    }

    bool sourceToPdf(const QString &file, int line, int column, QVariantList *positions)
    {
        if (!m_error.isEmpty())
            return false;
        if (!m_files.contains(file) || line < 1 || column < 0
                || line > sourceLineCount(m_files.value(file))) {
            m_error = text("The SyncTeX source location is invalid.");
            return false;
        }
        for (auto it = m_paths.constBegin(); it != m_paths.constEnd(); ++it) {
            if (it.value() != file)
                continue;
            const int tag = it.key();
            const QByteArray name = m_names.value(tag);
            if (synctex_scanner_get_tag(m_scanner.data(), name.constData()) != tag)
                continue;
            if (synctex_display_query(m_scanner.data(), name.constData(), line, column, 0) <= 0)
                continue;
            for (synctex_node_p node; (node = synctex_scanner_next_result(m_scanner.data())); ) {
                if (synctex_node_tag(node) != tag)
                    continue;
                const int page = synctex_node_page(node);
                const double h = synctex_node_visible_h(node);
                const double v = synctex_node_visible_v(node);
                if (page > 0 && qIsFinite(h) && qIsFinite(v))
                    positions->append(QVariantMap{{QStringLiteral("page"), page},
                                                  {QStringLiteral("h"), h},
                                                  {QStringLiteral("v"), v}});
            }
        }
        if (positions->isEmpty()) {
            m_error = text("SyncTeX did not find a matching location in the PDF.");
            return false;
        }
        return true;
    }

    bool pdfToSource(int page, double h, double v, QVariantList *positions)
    {
        if (!m_error.isEmpty())
            return false;
        if (page < 1 || !qIsFinite(h) || !qIsFinite(v)
                || !qIsFinite(float(h)) || !qIsFinite(float(v))) {
            m_error = text("The SyncTeX PDF location is invalid.");
            return false;
        }
        if (synctex_edit_query(m_scanner.data(), page, float(h), float(v)) > 0) {
            for (synctex_node_p node; (node = synctex_scanner_next_result(m_scanner.data())); ) {
                const QString file = m_paths.value(synctex_node_tag(node));
                const int line = synctex_node_line(node);
                if (!file.isEmpty() && line > 0 && line <= sourceLineCount(m_files.value(file)))
                    positions->append(QVariantMap{{QStringLiteral("file"), file},
                                                  {QStringLiteral("line"), line},
                                                  {QStringLiteral("column"), -1}});
            }
        }
        if (positions->isEmpty()) {
            m_error = text("SyncTeX did not find a matching project source location.");
            return false;
        }
        return true;
    }

    QString error() const { return m_error; }

private:
    QTemporaryDir m_directory;
    QScopedPointer<synctex_scanner_s, ScannerDeleter> m_scanner;
    LocalSyncTeX::Files m_files;
    QMap<int, QString> m_paths;
    QMap<int, QByteArray> m_names;
    QString m_error;
};
}

bool LocalSyncTeX::sourceToPdf(const QByteArray &gzip, const QString &snapshotSource,
                               const Files &files, const QString &file, int line, int column,
                               QVariantList *positions, QString *error)
{
    positions->clear();
    Query query(gzip, snapshotSource, files);
    const bool ok = query.sourceToPdf(file, line, column, positions);
    *error = query.error();
    return ok;
}

bool LocalSyncTeX::pdfToSource(const QByteArray &gzip, const QString &snapshotSource,
                               const Files &files, int page, double h, double v,
                               QVariantList *positions, QString *error)
{
    positions->clear();
    Query query(gzip, snapshotSource, files);
    const bool ok = query.pdfToSource(page, h, v, positions);
    *error = query.error();
    return ok;
}
