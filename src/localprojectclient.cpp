#include "localprojectclient.h"
#include "localprojects.h"
#include "localsynctex.h"
#include "tinytexclient.h"
#include "typstclient.h"

LocalProjectClient::LocalProjectClient(LocalProjects *projects, TinyTeXClient *tinyTeX, QObject *parent)
    : QObject(parent), m_projects(projects), m_tinyTeX(tinyTeX)
{
    connect(m_projects, &LocalProjects::projectDeleted, this, [this](const QString &name) {
        if (m_project == name) {
            m_project.clear();
            emit pdfChanged();
            emit pdfPathChanged();
        }
        if (m_sourceProject == name)
            closeProjectSource();
    });
    connect(m_tinyTeX, &TinyTeXClient::statusChanged, this, [this]() {
        emit pdfChanged();
        emit pdfPathChanged();
    });
}

void LocalProjectClient::setTypstClient(TypstClient *typst)
{
    if (m_typst)
        disconnect(m_typst, nullptr, this, nullptr);
    m_typst = typst;
    if (m_typst)
        connect(m_typst, &TypstClient::statusChanged, this, [this]() {
            emit pdfChanged();
            emit pdfPathChanged();
        });
}

bool LocalProjectClient::sourceBusy() const { return false; }
QString LocalProjectClient::sourcePath() const { return m_sourcePath; }
QString LocalProjectClient::sourceProject() const { return m_sourceProject; }
QString LocalProjectClient::sourceText() const { return m_sourceText; }
QString LocalProjectClient::sourceError() const { return m_sourceError; }
bool LocalProjectClient::pdfBusy() const {
    return m_projects->projectType(m_project) == QStringLiteral("typst")
            ? m_typst && m_typst->busy() : m_tinyTeX->busy();
}
QString LocalProjectClient::pdfPath() const
{
    if (m_projects->projectType(m_project) == QStringLiteral("typst"))
        return m_typst && m_typst->projectName() == m_project ? m_typst->pdfPath() : QString();
    return m_tinyTeX->projectName() == m_project ? m_tinyTeX->pdfPath() : QString();
}
QString LocalProjectClient::pdfError() const
{
    if (m_projects->projectType(m_project) == QStringLiteral("typst"))
        return m_typst ? m_typst->error() : tr("The Typst plugin is unavailable.");
    return m_tinyTeX->error().isEmpty() ? m_tinyTeX->syncError() : m_tinyTeX->error();
}

void LocalProjectClient::setSourceError(const QString &error)
{
    if (m_sourceError != error) {
        m_sourceError = error;
        emit sourceErrorChanged();
    }
}

void LocalProjectClient::openMainProjectSource(const QString &project)
{
    const QVariantList files = m_projects->localFiles(project);
    if (!m_projects->error().isEmpty()) {
        setSourceError(m_projects->error());
        return;
    }
    const QString type = m_projects->projectType(project);
    if (type.isEmpty()) {
        setSourceError(tr("The local project type is invalid or unavailable."));
        return;
    }
    const QString extension = type == QStringLiteral("typst") ? QStringLiteral(".typ") : QStringLiteral(".tex");
    const QString main = QStringLiteral("main") + extension;
    QString root;
    int texCount = 0;
    for (const QVariant &entry : files) {
        const QString path = entry.toMap().value(QStringLiteral("path")).toString();
        if (path == main) {
            root = path;
            break;
        }
        if (path.endsWith(extension, Qt::CaseInsensitive)) {
            root = path;
            ++texCount;
        }
    }
    if (root.isEmpty() || (root != main && texCount != 1)) {
        setSourceError(type == QStringLiteral("typst") ? tr("Choose a local .typ file to open.")
                                                       : tr("Choose a local .tex file to open."));
        return;
    }
    openProjectSource(project, root);
}

void LocalProjectClient::openProjectSource(const QString &project, const QString &path)
{
    QString text;
    if (!m_projects->readLocalText(project, path, &text)) {
        setSourceError(m_projects->error());
        return;
    }
    m_project = project;
    m_sourceProject = project;
    m_sourcePath = path;
    m_sourceText = text;
    setSourceError(QString());
    emit sourceTextChanged();
    emit pdfPathChanged();
}

void LocalProjectClient::saveProjectSource(const QString &project, const QString &path,
                                           const QString &base, bool baseKnown, const QString &text)
{
    if (!baseKnown) {
        setSourceError(tr("The original file is unknown. Your draft was kept."));
        return;
    }
    if (!m_projects->saveLocalText(project, path, base, text)) {
        setSourceError(m_projects->error());
        return;
    }
    QString saved;
    if (!m_projects->readLocalText(project, path, &saved)) {
        setSourceError(m_projects->error());
        return;
    }
    QString normalized = saved;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (normalized != text) {
        setSourceError(tr("The file changed outside Abedul. Your draft was kept; review it before saving."));
        return;
    }
    setSourceError(QString());
    emit sourceSaved(path, saved);
}

void LocalProjectClient::compileProjectPdf(const QString &project, const QString &root)
{
    m_project = project;
    const QString type = m_projects->projectType(project);
    if (type == QStringLiteral("typst")) {
        if (m_typst)
            m_typst->compileProject(project, root);
        else
            setSourceError(tr("The Typst plugin is unavailable."));
    } else if (type == QStringLiteral("tex")) {
        m_tinyTeX->compileProject(project, root);
    } else {
        setSourceError(tr("The local project type is invalid or unavailable."));
    }
}

void LocalProjectClient::closeProjectSource()
{
    m_sourceProject.clear();
    m_sourcePath.clear();
    m_sourceText.clear();
    setSourceError(QString());
    emit sourceTextChanged();
}

void LocalProjectClient::closeProjectPdf() {}

bool LocalProjectClient::syncSnapshotCurrent(const QString &project)
{
    if (m_projects->projectType(project) != QStringLiteral("tex")) {
        emit syncError(tr("SyncTeX is not available for Typst projects."));
        return false;
    }
    if (m_tinyTeX->projectName() != project || m_tinyTeX->pdfPath().isEmpty()
            || m_tinyTeX->busy()) {
        emit syncError(tr("Compile the project before using SyncTeX."));
        return false;
    }
    if (m_tinyTeX->syncData().isEmpty()) {
        emit syncError(m_tinyTeX->syncError().isEmpty()
                       ? tr("SyncTeX data is unavailable.") : m_tinyTeX->syncError());
        return false;
    }
    TinyTeXClient::Files current;
    if (!m_projects->readCompilationSnapshot(project, &current)) {
        emit syncError(m_projects->error());
        return false;
    }
    if (current != m_tinyTeX->snapshotFiles()) {
        emit syncError(tr("The project changed after compilation. Compile it again before using SyncTeX."));
        return false;
    }
    return true;
}

bool LocalProjectClient::syncSourceCurrent(const QString &project, const QString &path, const QString &text)
{
    if (!syncSnapshotCurrent(project))
        return false;
    const TinyTeXClient::Files files = m_tinyTeX->snapshotFiles();
    if (!files.contains(path)) {
        emit syncError(tr("The source file was not part of the compiled snapshot."));
        return false;
    }
    const QByteArray bytes = files.value(path);
    QString source = QString::fromUtf8(bytes);
    if (bytes.startsWith("\xef\xbb\xbf"))
        source.prepend(QChar(0xfeff));
    source.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    source.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (source != text) {
        emit syncError(tr("The source changed after compilation. Compile it again before using SyncTeX."));
        return false;
    }
    return true;
}

void LocalProjectClient::syncSourceToPdf(const QString &project, const QString &path, int line, int column)
{
    if (!syncSnapshotCurrent(project))
        return;
    QVariantList positions;
    QString error;
    if (!LocalSyncTeX::sourceToPdf(m_tinyTeX->syncData(), m_tinyTeX->snapshotSource(),
                                   m_tinyTeX->snapshotFiles(), path, line, column, &positions, &error)) {
        emit syncError(error);
        return;
    }
    if (syncSnapshotCurrent(project))
        emit syncPdfPositions(positions);
}

void LocalProjectClient::syncPdfToSource(const QString &project, int page, double h, double v)
{
    if (!syncSnapshotCurrent(project))
        return;
    QVariantList positions;
    QString error;
    if (!LocalSyncTeX::pdfToSource(m_tinyTeX->syncData(), m_tinyTeX->snapshotSource(),
                                   m_tinyTeX->snapshotFiles(), page, h, v, &positions, &error)) {
        emit syncError(error);
        return;
    }
    if (syncSnapshotCurrent(project))
        emit syncSourcePositions(positions);
}
