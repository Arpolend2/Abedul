#pragma once

#include <QObject>
#include <QVariantList>

class LocalProjects;
class TinyTeXClient;
class TypstClient;

class LocalProjectClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool sourceBusy READ sourceBusy CONSTANT)
    Q_PROPERTY(QString sourcePath READ sourcePath NOTIFY sourceTextChanged)
    Q_PROPERTY(QString sourceProject READ sourceProject NOTIFY sourceTextChanged)
    Q_PROPERTY(QString sourceText READ sourceText NOTIFY sourceTextChanged)
    Q_PROPERTY(QString sourceError READ sourceError NOTIFY sourceErrorChanged)
    Q_PROPERTY(bool pdfBusy READ pdfBusy NOTIFY pdfChanged)
    Q_PROPERTY(QString pdfPath READ pdfPath NOTIFY pdfPathChanged)
    Q_PROPERTY(QString pdfError READ pdfError NOTIFY pdfChanged)
public:
    LocalProjectClient(LocalProjects *projects, TinyTeXClient *tinyTeX, QObject *parent = nullptr);
    void setTypstClient(TypstClient *typst);
    bool sourceBusy() const;
    QString sourcePath() const;
    QString sourceProject() const;
    QString sourceText() const;
    QString sourceError() const;
    bool pdfBusy() const;
    QString pdfPath() const;
    QString pdfError() const;

    Q_INVOKABLE void openMainProjectSource(const QString &project);
    Q_INVOKABLE void openProjectSource(const QString &project, const QString &path);
    Q_INVOKABLE void saveProjectSource(const QString &project, const QString &path,
                                       const QString &base, bool baseKnown, const QString &text);
    Q_INVOKABLE void compileProjectPdf(const QString &project, const QString &root);
    Q_INVOKABLE void closeProjectSource();
    Q_INVOKABLE void closeProjectPdf();
    Q_INVOKABLE bool syncSourceCurrent(const QString &project, const QString &path, const QString &text);
    Q_INVOKABLE void syncSourceToPdf(const QString &project, const QString &path, int line, int column);
    Q_INVOKABLE void syncPdfToSource(const QString &project, int page, double h, double v);

signals:
    void sourceTextChanged();
    void sourceErrorChanged();
    void sourceSaved(const QString &path, const QString &text);
    void pdfChanged();
    void pdfPathChanged();
    void syncError(const QString &message);
    void syncPdfPositions(const QVariantList &positions);
    void syncSourcePositions(const QVariantList &positions);

private:
    void setSourceError(const QString &error);
    bool syncSnapshotCurrent(const QString &project);
    LocalProjects *m_projects;
    TinyTeXClient *m_tinyTeX;
    TypstClient *m_typst = nullptr;
    QString m_project;
    QString m_sourceProject;
    QString m_sourcePath;
    QString m_sourceText;
    QString m_sourceError;
};
