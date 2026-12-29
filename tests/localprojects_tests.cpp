#include <QtTest>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QQmlEngine>
#include <QUrl>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtGui/private/qzipwriter_p.h>

#include "localprojects.h"
#include "draftstore.h"

class LocalProjectsTests : public QObject
{
    Q_OBJECT
private slots:
    void detectsInstalledPlugin();
    void createsAndListsProjects();
    void importsServerProjectSafely();
    void snapshotsLocalProjectForCompilation();
    void snapshotsLinkedCopiesWithoutFollowingChanges();
    void editsLocalFilesWithoutOverwritingExternalChanges();
    void browsesAndMutatesLocalFilesSafely();
    void importsLocalFilesWithExplicitReplacement();
    void preservesLocalTextEncodingAndLineEndings();
    void typstProjects();
    void importsExternalDocuments();
    void createsProjectEntities();
    void deletesProjectsSafely();
    void findsLinkedServerProject();
    void editsBibliographyAsDocument();
    void recreatedProjectDoesNotReuseDrafts();
    void editorRestoresOnlyCurrentProjectDraft();
};

void LocalProjectsTests::editorRestoresOnlyCurrentProjectDraft()
{
    QFile source(QStringLiteral(EDITOR_QML_PATH));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const QString qml = QString::fromUtf8(source.readAll());
    const auto function = [&qml](const QString &name) {
        const int start = qml.indexOf(QStringLiteral("function ") + name + QStringLiteral("()"));
        if (start < 0)
            return QString();
        const int open = qml.indexOf(QLatin1Char('{'), start);
        int depth = 1;
        int end = open + 1;
        while (end < qml.size() && depth) {
            if (qml.at(end) == QLatin1Char('{'))
                ++depth;
            else if (qml.at(end) == QLatin1Char('}'))
                --depth;
            ++end;
        }
        return depth == 0 ? qml.mid(start, end - start) : QString();
    };
    const QString initialize = function(QStringLiteral("initializeEditor"));
    const QString restore = function(QStringLiteral("restoreLastFile"));
    QVERIFY(!initialize.isEmpty() && !restore.isEmpty());
    QTemporaryDir directory;
    LocalProjects projects(QString(), directory.path());
    DraftStore drafts(QDir(directory.path()).filePath(QStringLiteral("drafts")));
    const QString server = QStringLiteral("abedul-local");
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    const QString oldId = projects.projectDraftId(QStringLiteral("Paper"));
    QVERIFY(drafts.save(server, oldId, QStringLiteral("old unsaved")));
    QVERIFY(drafts.saveCompileRoot(server, oldId, QStringLiteral("old.tex")));
    QVERIFY(projects.deleteProject(QStringLiteral("Paper")));
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    QQmlEngine::setObjectOwnership(&projects, QQmlEngine::CppOwnership);
    QQmlEngine::setObjectOwnership(&drafts, QQmlEngine::CppOwnership);
    QJSEngine engine;
    engine.globalObject().setProperty(QStringLiteral("localProjects"), engine.newQObject(&projects));
    engine.globalObject().setProperty(QStringLiteral("pageDraftStore"), engine.newQObject(&drafts));
    const QJSValue setup = engine.evaluate(QStringLiteral(
        "var page=this, localMode=true, projectId='Paper', draftProjectId='', draftServer='abedul-local';"
        "var started=false, offline=false, initialized=false, compileRoot='', hasStandaloneDraft=false;"
        "var lastFileRestored=false, initialFile='', actionError='', opened='';"
        "var editor={text:''};"
        "var documentClient={openMainProjectSource:function(id){opened=id;}};"
        "function openProjectFile(path){opened=path;}"
        "function qsTr(text){return text;}") + initialize + restore);
    QVERIFY2(!setup.isError(), qPrintable(setup.toString()));
    const QJSValue result = engine.evaluate(QStringLiteral("initializeEditor()"));
    QVERIFY2(!result.isError(), qPrintable(result.toString()));
    QCOMPARE(engine.globalObject().property(QStringLiteral("draftProjectId")).toString(),
             projects.projectDraftId(QStringLiteral("Paper")));
    QCOMPARE(engine.globalObject().property(QStringLiteral("compileRoot")).toString(), QString());
    QCOMPARE(engine.globalObject().property(QStringLiteral("editor")).property(QStringLiteral("text")).toString(), QString());
    QCOMPARE(engine.globalObject().property(QStringLiteral("opened")).toString(), QStringLiteral("Paper"));
    QVERIFY(drafts.load(server, oldId));
    QCOMPARE(drafts.text(), QStringLiteral("old unsaved"));
}

void LocalProjectsTests::recreatedProjectDoesNotReuseDrafts()
{
    QTemporaryDir directory;
    LocalProjects projects(QString(), directory.path());
    DraftStore drafts(QDir(directory.path()).filePath(QStringLiteral("drafts")));
    const QString server = QStringLiteral("abedul-local");
    const QString paper = QStringLiteral("Paper");
    const QString keep = QStringLiteral("Keep");
    QVERIFY(projects.createProject(paper));
    QVERIFY(projects.createProject(keep));
    const QString oldId = projects.projectDraftId(paper);
    const QString keepId = projects.projectDraftId(keep);
    QVERIFY(oldId != paper && !oldId.isEmpty());
    QVERIFY(oldId != keepId);
    QVERIFY(drafts.saveFileWithBase(server, oldId, QStringLiteral("main.tex"),
                                   QStringLiteral("old changes"), QStringLiteral("old base"), true));
    QVERIFY(drafts.saveFile(server, oldId, QStringLiteral("deleted.tex"), QStringLiteral("unsaved")));
    QVERIFY(drafts.save(server, oldId, QStringLiteral("standalone")));
    QVERIFY(drafts.saveLastFile(server, oldId, QStringLiteral("deleted.tex")));
    QVERIFY(drafts.saveCompileRoot(server, oldId, QStringLiteral("deleted.tex")));
    QVERIFY(drafts.saveFile(server, keepId, QStringLiteral("main.tex"), QStringLiteral("keep changes")));
    QVERIFY(projects.deleteProject(paper));
    QVERIFY(projects.createProject(paper));
    const QString newId = projects.projectDraftId(paper);
    QVERIFY(newId != oldId);
    QVERIFY(drafts.loadFile(server, newId, QStringLiteral("main.tex")));
    QVERIFY(!drafts.exists());
    QVERIFY(drafts.loadFile(server, newId, QStringLiteral("deleted.tex")));
    QVERIFY(!drafts.exists());
    QVERIFY(drafts.load(server, newId));
    QVERIFY(!drafts.exists());
    QVERIFY(drafts.loadLastFile(server, newId).isEmpty());
    QVERIFY(drafts.loadCompileRoot(server, newId).isEmpty());
    QVERIFY(drafts.loadFile(server, keepId, QStringLiteral("main.tex")));
    QCOMPARE(drafts.text(), QStringLiteral("keep changes"));
    QVERIFY(drafts.loadFile(server, oldId, QStringLiteral("main.tex")));
    QCOMPARE(drafts.text(), QStringLiteral("old changes"));
    LocalProjects restarted(QString(), directory.path());
    QCOMPARE(restarted.projectDraftId(paper), newId);
    QCOMPARE(restarted.projectDraftId(keep), keepId);

    const QString marker = QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper/.abedul-source.json"));
    QFile invalidMarker(marker);
    QVERIFY(invalidMarker.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QVERIFY(invalidMarker.write("{\"instanceId\":\"invalid\"}") > 0);
    invalidMarker.close();
    QVERIFY(restarted.projectDraftId(paper).isEmpty());
    QVERIFY(QFile::remove(marker));
    QCOMPARE(restarted.projectDraftId(paper), paper);
    QVERIFY(drafts.saveFile(server, paper, QStringLiteral("main.tex"), QStringLiteral("legacy draft")));
    QCOMPARE(restarted.projectDraftId(paper), paper);
    QVERIFY(!restarted.deleteProject(QStringLiteral("../Paper")));
    QCOMPARE(restarted.projectDraftId(paper), paper);
    QVERIFY(restarted.deleteProject(paper));
    QVERIFY(restarted.createTypedProject(paper, QStringLiteral("typst")));
    QVERIFY(restarted.projectDraftId(paper) != paper);
    QVERIFY(drafts.loadFile(server, restarted.projectDraftId(paper), QStringLiteral("main.tex")));
    QVERIFY(!drafts.exists());
    QVERIFY(drafts.loadFile(server, paper, QStringLiteral("main.tex")));
    QCOMPARE(drafts.text(), QStringLiteral("legacy draft"));
}

void LocalProjectsTests::editsBibliographyAsDocument()
{
    QTemporaryDir directory;
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    QVERIFY(projects.createLocalEntity(QStringLiteral("Paper"), QString(),
                                      QStringLiteral("refs.BIB"), QStringLiteral("doc")));
    const QString original = QStringLiteral("@book{old,title={Existing}}\n");
    QVERIFY(projects.saveLocalText(QStringLiteral("Paper"), QStringLiteral("refs.BIB"), QString(), original));
    bool found = false;
    for (const QVariant &entry : projects.localFileEntries(QStringLiteral("Paper"), QString())) {
        const QVariantMap file = entry.toMap();
        if (file.value(QStringLiteral("path")).toString() == QStringLiteral("refs.BIB")) {
            QCOMPARE(file.value(QStringLiteral("type")).toString(), QStringLiteral("doc"));
            found = true;
        }
    }
    QVERIFY(found);
    QString text;
    QVERIFY(projects.readLocalText(QStringLiteral("Paper"), QStringLiteral("refs.BIB"), &text));
    QCOMPARE(text, original);
    const QString updated = original + QStringLiteral("\n@article{new,title={From DOI}}\n");
    QVERIFY(projects.saveLocalText(QStringLiteral("Paper"), QStringLiteral("refs.BIB"), text, updated));
    QMap<QString, QByteArray> snapshot;
    QVERIFY(projects.readCompilationSnapshot(QStringLiteral("Paper"), &snapshot));
    QCOMPARE(snapshot.value(QStringLiteral("refs.BIB")), updated.toUtf8());
    QVERIFY(!projects.saveLocalText(QStringLiteral("Paper"), QStringLiteral("refs.BIB"), original,
                                   QStringLiteral("stale draft")));
    QVERIFY(projects.readLocalText(QStringLiteral("Paper"), QStringLiteral("refs.BIB"), &text));
    QCOMPARE(text, updated);
}

void LocalProjectsTests::deletesProjectsSafely()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.path());
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    QVERIFY(projects.createProject(QStringLiteral("Keep")));
    QVERIFY(projects.createLocalEntity(QStringLiteral("Paper"), QString(),
                                       QStringLiteral("chapters"), QStringLiteral("folder")));
    QVERIFY(projects.createLocalEntity(QStringLiteral("Paper"), QStringLiteral("chapters"),
                                       QStringLiteral("chapter.tex"), QStringLiteral("doc")));
    const QString outside = root.filePath(QStringLiteral("outside"));
    QVERIFY(QDir().mkpath(outside));
    QFile marker(QDir(outside).filePath(QStringLiteral("keep")));
    QVERIFY(marker.open(QIODevice::WriteOnly));
    marker.write("keep");
    marker.close();
    QVERIFY(!projects.deleteProject(QStringLiteral("../outside")));
    QVERIFY(!projects.deleteProject(QStringLiteral(".")));
    QVERIFY(!projects.deleteProject(QStringLiteral("missing")));
    const QString link = root.filePath(QStringLiteral("Abedul/Paper/link"));
    QVERIFY(QFile::link(outside, link));
    QVERIFY(!projects.deleteProject(QStringLiteral("Paper")));
    QVERIFY(QFileInfo::exists(marker.fileName()));
    QVERIFY(QFile::remove(link));
    const QString projectLink = root.filePath(QStringLiteral("Abedul/Outside"));
    QVERIFY(QFile::link(outside, projectLink));
    QVERIFY(!projects.deleteProject(QStringLiteral("Outside")));
    QVERIFY(QFileInfo::exists(marker.fileName()));
    QVERIFY(projects.deleteProject(QStringLiteral("Paper")));
    QVERIFY(!QFileInfo::exists(root.filePath(QStringLiteral("Abedul/Paper"))));
    QVERIFY(QFileInfo::exists(root.filePath(QStringLiteral("Abedul/Keep/main.tex"))));
    QCOMPARE(projects.projects().size(), 1);
    QCOMPARE(projects.projects().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Keep"));
}

void LocalProjectsTests::findsLinkedServerProject()
{
    QTemporaryDir directory;
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    QFile marker(QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper/.abedul-source.json")));
    QVERIFY(marker.open(QIODevice::WriteOnly));
    marker.write("{\"server\":\"https://example.test\",\"userId\":\"user\",\"projectId\":\"id\"}");
    marker.close();
    QCOMPARE(projects.linkedServerProjectId(QStringLiteral("Paper"), QStringLiteral("https://example.test"),
                                            QStringLiteral("user")), QStringLiteral("id"));
    QVERIFY(projects.linkedServerProjectId(QStringLiteral("Paper"), QStringLiteral("https://other.test"),
                                           QStringLiteral("user")).isEmpty());
    QVERIFY(projects.linkedServerProjectId(QStringLiteral("Paper"), QStringLiteral("https://example.test"),
                                           QStringLiteral("other")).isEmpty());
    QVERIFY(projects.linkedServerProjectId(QStringLiteral("../Paper"), QStringLiteral("https://example.test"),
                                           QStringLiteral("user")).isEmpty());
}

void LocalProjectsTests::createsProjectEntities()
{
    QTemporaryDir directory;
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Project")));
    QVERIFY(projects.createLocalEntity("Project", "", "chapters", "folder"));
    QVERIFY(projects.createLocalEntity("Project", "chapters", "new.tex", "doc"));
    QVERIFY(projects.createLocalEntity("Project", "chapters", "new.typ", "doc"));
    QCOMPARE(projects.localFileEntries("Project", "chapters").size(), 2);
    QFile file(QDir(directory.path()).filePath("Abedul/Project/chapters/new.tex"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("retained"), qint64(8));
    file.close();
    QVERIFY(!projects.createLocalEntity("Project", "chapters", "new.tex", "doc"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("retained"));
    QVERIFY(!projects.createLocalEntity("Project", "", "chapters", "doc"));
    QVERIFY(!projects.createLocalEntity("Project", "chapters", "new.typ", "folder"));
    QVERIFY(!projects.createLocalEntity("Project", "", ".abedul-source.json", "doc"));
    QVERIFY(!projects.createLocalEntity("Project", "../", "escape.tex", "doc"));
    QVERIFY(!projects.createLocalEntity("Project", "", "../escape.tex", "doc"));
    QVERIFY(QFile::link(directory.path(), QDir(directory.path()).filePath("Abedul/Project/link")));
    QVERIFY(!projects.createLocalEntity("Project", "link", "escape.tex", "doc"));
}

void LocalProjectsTests::importsExternalDocuments()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QDir root(directory.path());
    QVERIFY(root.mkpath(QStringLiteral("tinytex")));
    QVERIFY(root.mkpath(QStringLiteral("typst")));
    QVERIFY(root.mkpath(QStringLiteral("python")));
    const QStringList plugins = {QStringLiteral("tinytex"), QStringLiteral("typst"), QStringLiteral("python")};
    for (const QString &plugin : plugins) {
        QFile manifest(root.filePath(plugin + QStringLiteral("/manifest.json")));
        QVERIFY(manifest.open(QIODevice::WriteOnly));
        manifest.write(QByteArray("{\"id\":\"ru.abedul.") + plugin.toUtf8() + "\",\"protocol\":1}");
    }
    LocalProjects projects(root.filePath(QStringLiteral("tinytex/manifest.json")), directory.path());
    QVERIFY(projects.pythonInstalled());
    const QByteArray original = QByteArray::fromHex("efbbbf") + "line 1\r\nline 2\r\n";
    for (const QString &extension : {QStringLiteral("tex"), QStringLiteral("typ")}) {
        const QString path = root.filePath(QStringLiteral("example.") + extension);
        QFile source(path);
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write(original), qint64(original.size()));
        source.close();
        const QVariantMap imported = projects.importExternalDocument(QUrl::fromLocalFile(path).toString());
        QVERIFY2(!imported.isEmpty(), qPrintable(projects.error()));
        const QString project = imported.value(QStringLiteral("project")).toString();
        QVERIFY(!projects.projectDraftId(project).isEmpty());
        QVERIFY(projects.projectDraftId(project) != project);
        QCOMPARE(imported.value(QStringLiteral("file")).toString(), source.fileName().section('/', -1));
        QCOMPARE(projects.projectType(project), extension == QStringLiteral("typ")
                 ? QStringLiteral("typst") : QStringLiteral("tex"));
        const QVariantList entries = projects.localFileEntries(project, QString());
        QCOMPARE(entries.size(), 1);
        QCOMPARE(entries.first().toMap().value(QStringLiteral("type")).toString(), QStringLiteral("doc"));
        QFile copy(root.filePath(QStringLiteral("Abedul/") + project + QLatin1Char('/') + QFileInfo(path).fileName()));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), original);
        QVERIFY(source.open(QIODevice::ReadOnly));
        QCOMPARE(source.readAll(), original);
    }
    const QByteArray pythonSource = QByteArray::fromHex("efbbbf")
            + QByteArray("def greet():\r\n\treturn '") + QString::fromUtf8("Привет").toUtf8()
            + QByteArray("'");
    const QString pythonPath = root.filePath(QStringLiteral("example.py"));
    QFile pythonFile(pythonPath);
    QVERIFY(pythonFile.open(QIODevice::WriteOnly));
    QCOMPARE(pythonFile.write(pythonSource), qint64(pythonSource.size()));
    pythonFile.close();
    const QVariantMap pythonDocument = projects.externalDocumentInfo(
                QUrl::fromLocalFile(pythonPath).toString());
    QVERIFY2(!pythonDocument.isEmpty(), qPrintable(projects.error()));
    QCOMPARE(pythonDocument.value(QStringLiteral("name")).toString(), QStringLiteral("example.py"));
    QVERIFY(pythonDocument.value(QStringLiteral("text")).toString()
            .contains(QStringLiteral("def greet():")));
    const QVariantMap pythonImport = projects.importExternalDocument(QUrl::fromLocalFile(pythonPath).toString());
    QVERIFY2(!pythonImport.isEmpty(), qPrintable(projects.error()));
    QCOMPARE(pythonImport.value(QStringLiteral("file")).toString(), QStringLiteral("main.tex"));
    const QString pythonProject = pythonImport.value(QStringLiteral("project")).toString();
    QVERIFY(projects.projectDraftId(pythonProject) != pythonProject);
    QCOMPARE(projects.projectType(pythonProject), QStringLiteral("tex"));
    const QString pythonProjectPath = root.filePath(QStringLiteral("Abedul/") + pythonProject);
    QFile generatedTex(QDir(pythonProjectPath).filePath(QStringLiteral("main.tex")));
    QVERIFY(generatedTex.open(QIODevice::ReadOnly));
    const QByteArray generated = generatedTex.readAll();
    QVERIFY(generated.contains("\\usepackage{listings}"));
    QVERIFY(generated.contains("\\begin{lstlisting}[language=Python]"));
    const QByteArray finalPythonLine = QByteArray("\treturn '") + QString::fromUtf8("Привет").toUtf8()
            + QByteArray("'\n\\end{lstlisting}\n");
    QVERIFY(generated.contains(finalPythonLine));
    QVERIFY(!QFileInfo::exists(QDir(pythonProjectPath).filePath(QStringLiteral("main.py"))));
    const QByteArray listingPrefix("\\begin{lstlisting}[language=Python]\n");
    QCOMPARE(pythonImport.value(QStringLiteral("cursorPosition")).toInt(),
             generated.indexOf(listingPrefix) + listingPrefix.size());
    QVERIFY(pythonFile.open(QIODevice::ReadOnly));
    QCOMPARE(pythonFile.readAll(), pythonSource);

    const QByteArray conflictingPython = QByteArrayLiteral("print('\\end{lstlisting}')\n");
    const QString conflictingPath = root.filePath(QStringLiteral("conflict.py"));
    QFile conflictingFile(conflictingPath);
    QVERIFY(conflictingFile.open(QIODevice::WriteOnly));
    QCOMPARE(conflictingFile.write(conflictingPython), qint64(conflictingPython.size()));
    conflictingFile.close();
    const QVariantMap fallbackImport = projects.importExternalDocument(
                QUrl::fromLocalFile(conflictingPath).toString());
    QVERIFY2(!fallbackImport.isEmpty(), qPrintable(projects.error()));
    QCOMPARE(fallbackImport.value(QStringLiteral("file")).toString(), QStringLiteral("main.py"));
    const QString fallbackProjectPath = root.filePath(
                QStringLiteral("Abedul/") + fallbackImport.value(QStringLiteral("project")).toString());
    QFile fallbackTex(QDir(fallbackProjectPath).filePath(QStringLiteral("main.tex")));
    QVERIFY(fallbackTex.open(QIODevice::ReadOnly));
    QVERIFY(fallbackTex.readAll().contains("\\lstinputlisting[language=Python]{main.py}"));
    QFile fallbackPy(QDir(fallbackProjectPath).filePath(QStringLiteral("main.py")));
    QVERIFY(fallbackPy.open(QIODevice::ReadOnly));
    QCOMPARE(fallbackPy.readAll(), conflictingPython);
    QVERIFY(conflictingFile.open(QIODevice::ReadOnly));
    QCOMPARE(conflictingFile.readAll(), conflictingPython);
    QCOMPARE(projects.projects().size(), 4);
    QVERIFY(QFile::remove(root.filePath(QStringLiteral("tinytex/manifest.json"))));
    QVERIFY(QFile::remove(root.filePath(QStringLiteral("typst/manifest.json"))));
    projects.refresh();
    QVERIFY(projects.pluginInstalled());
    QVERIFY(projects.pythonInstalled());
    QVERIFY(!projects.tinyTeXInstalled());
    QVERIFY(!projects.typstInstalled());
    QVERIFY(!projects.importExternalDocument(root.filePath(QStringLiteral("example.py"))).isEmpty());
    QVERIFY(projects.importExternalDocument(root.filePath(QStringLiteral("example.tex"))).isEmpty());
    QVERIFY(projects.importExternalDocument(root.filePath(QStringLiteral("example.typ"))).isEmpty());
    QVERIFY(QFile::remove(root.filePath(QStringLiteral("python/manifest.json"))));
    QVERIFY(projects.importExternalDocument(root.filePath(QStringLiteral("example.py"))).isEmpty());
    QVERIFY(projects.error().contains(QStringLiteral("plugin")));
    QVERIFY(projects.importExternalDocument(QStringLiteral("https://example.invalid/example.typ")).isEmpty());
    QFile invalid(root.filePath(QStringLiteral("invalid.typ")));
    QVERIFY(invalid.open(QIODevice::WriteOnly));
    invalid.write(QByteArray::fromHex("ff"));
    invalid.close();
    QVERIFY(projects.importExternalDocument(invalid.fileName()).isEmpty());
    QVERIFY(!QFileInfo::exists(root.filePath(QStringLiteral("Abedul/invalid"))));
    QVERIFY(projects.importExternalDocument(root.filePath(QStringLiteral("missing.typ"))).isEmpty());
    QCOMPARE(projects.projects().size(), 5);
}

void LocalProjectsTests::typstProjects()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.path());
    QVERIFY(root.mkpath(QStringLiteral("tinytex")));
    QVERIFY(root.mkpath(QStringLiteral("typst")));
    QFile tiny(root.filePath(QStringLiteral("tinytex/manifest.json")));
    QVERIFY(tiny.open(QIODevice::WriteOnly));
    tiny.write("{\"id\":\"ru.abedul.tinytex\",\"protocol\":1}");
    tiny.close();
    QFile typst(root.filePath(QStringLiteral("typst/manifest.json")));
    QVERIFY(typst.open(QIODevice::WriteOnly));
    typst.write("{\"id\":\"ru.abedul.typst\",\"protocol\":1}");
    typst.close();
    LocalProjects projects(tiny.fileName(), directory.path());
    QVERIFY(projects.tinyTeXInstalled());
    QVERIFY(projects.typstInstalled());
    QVERIFY(projects.pluginInstalled());
    QVERIFY(projects.createProject(QStringLiteral("Old")));
    QVERIFY(projects.createTypedProject(QStringLiteral("New"), QStringLiteral("typst")));
    QCOMPARE(projects.projectType(QStringLiteral("Old")), QStringLiteral("tex"));
    QCOMPARE(projects.projectType(QStringLiteral("New")), QStringLiteral("typst"));
    QVERIFY(!projects.createTypedProject(QStringLiteral("Bad"), QStringLiteral("other")));
    const QVariantList entries = projects.localFileEntries(QStringLiteral("New"), QString());
    QCOMPARE(entries.size(), 1);
    QCOMPARE(entries.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("main.typ"));
    QCOMPARE(entries.first().toMap().value(QStringLiteral("type")).toString(), QStringLiteral("doc"));
    QMap<QString, QByteArray> files;
    QVERIFY(projects.readCompilationSnapshot(QStringLiteral("New"), &files));
    QCOMPARE(files.size(), 1);
    QVERIFY(files.contains(QStringLiteral("main.typ")));
    QVERIFY(!projects.deleteLocalEntity(QStringLiteral("New"), QStringLiteral(".abedul-source.json")));
    LocalProjects reopened(tiny.fileName(), directory.path());
    QCOMPARE(reopened.projectType(QStringLiteral("New")), QStringLiteral("typst"));
    QVERIFY(tiny.remove());
    reopened.refresh();
    QVERIFY(!reopened.tinyTeXInstalled());
    QVERIFY(reopened.typstInstalled());
    QVERIFY(reopened.pluginInstalled());
    QVERIFY(typst.remove());
    reopened.refresh();
    QVERIFY(!reopened.pluginInstalled());
    QVERIFY(!reopened.typstInstalled());
    QCOMPARE(reopened.projectType(QStringLiteral("New")), QStringLiteral("typst"));
}

void LocalProjectsTests::browsesAndMutatesLocalFilesSafely()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LocalProjects projects(QDir(directory.path()).filePath(QStringLiteral("missing-manifest")),
                           directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    const QDir root(QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper")));
    QVERIFY(root.mkdir(QStringLiteral("figures")));
    QFile image(root.filePath(QStringLiteral("figures/image.png")));
    QVERIFY(image.open(QIODevice::WriteOnly));
    QCOMPARE(image.write("image", 5), qint64(5));
    image.close();

    const QVariantList entries = projects.localFileEntries(QStringLiteral("Paper"), QString());
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries.at(0).toMap().value(QStringLiteral("type")).toString(), QStringLiteral("folder"));
    QCOMPARE(entries.at(0).toMap().value(QStringLiteral("path")).toString(), QStringLiteral("figures"));
    QCOMPARE(entries.at(1).toMap().value(QStringLiteral("type")).toString(), QStringLiteral("doc"));
    const QVariantList nested = projects.localFileEntries(QStringLiteral("Paper"), QStringLiteral("figures"));
    QCOMPARE(nested.size(), 1);
    QCOMPARE(nested.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("image.png"));
    QVERIFY(!projects.localFileEntries(QStringLiteral("Paper"), QStringLiteral("../")).size());
    QVERIFY(!projects.renameLocalEntity(QStringLiteral("Paper"), QStringLiteral("figures"),
                                        QStringLiteral("../outside")));
    QVERIFY(!projects.deleteLocalEntity(QStringLiteral("Paper"), QStringLiteral("../outside")));
    QVERIFY(QFileInfo::exists(root.filePath(QStringLiteral("figures/image.png"))));

    QVERIFY(projects.renameLocalEntity(QStringLiteral("Paper"), QStringLiteral("figures"),
                                       QStringLiteral("assets")));
    QVERIFY(QFileInfo::exists(root.filePath(QStringLiteral("assets/image.png"))));
    QVERIFY(!projects.renameLocalEntity(QStringLiteral("Paper"), QStringLiteral("main.tex"),
                                        QStringLiteral("assets")));
    QVERIFY(projects.deleteLocalEntity(QStringLiteral("Paper"), QStringLiteral("assets")));
    QVERIFY(!QFileInfo::exists(root.filePath(QStringLiteral("assets"))));
    QVERIFY(!projects.localFileUrl(QStringLiteral("Paper"), QStringLiteral("../main.tex")).size());
}

void LocalProjectsTests::importsLocalFilesWithExplicitReplacement()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LocalProjects projects(QDir(directory.path()).filePath(QStringLiteral("missing-manifest")),
                           directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    const QDir root(QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper")));
    QVERIFY(root.mkdir(QStringLiteral("figures")));
    const QString sourcePath = QDir(directory.path()).filePath(QStringLiteral("image.png"));
    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write("new image", 9), qint64(9));
    source.close();
    const QString sourceUrl = QUrl::fromLocalFile(sourcePath).toString();
    QUrl remoteUrl = QUrl::fromLocalFile(sourcePath);
    remoteUrl.setHost(QStringLiteral("example.invalid"));

    QVERIFY(!projects.importLocalFile(QStringLiteral("Paper"), QStringLiteral("../"),
                                      sourceUrl, QStringLiteral("image.png"), false));
    QVERIFY(!projects.importLocalFile(QStringLiteral("Paper"), QStringLiteral("figures"),
                                      remoteUrl.toString(), QStringLiteral("image.png"), false));
    QVERIFY(!projects.importLocalFile(QStringLiteral("Paper"), QStringLiteral("figures"),
                                      sourceUrl, QStringLiteral("../outside.png"), false));
    QVERIFY(projects.importLocalFile(QStringLiteral("Paper"), QStringLiteral("figures"),
                                     sourceUrl, QStringLiteral("image.png"), false));
    QFile imported(root.filePath(QStringLiteral("figures/image.png")));
    QVERIFY(imported.open(QIODevice::ReadOnly));
    QCOMPARE(imported.readAll(), QByteArray("new image"));
    imported.close();

    QVERIFY(!projects.importLocalFile(QStringLiteral("Paper"), QStringLiteral("figures"),
                                      sourceUrl, QStringLiteral("image.png"), false));
    QVERIFY(projects.error().contains(QStringLiteral("Confirm replacement")));
    QVERIFY(imported.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(imported.write("old", 3), qint64(3));
    imported.close();
    QVERIFY(projects.importLocalFile(QStringLiteral("Paper"), QStringLiteral("figures"),
                                     sourceUrl, QStringLiteral("image.png"), true));
    QVERIFY(imported.open(QIODevice::ReadOnly));
    QCOMPARE(imported.readAll(), QByteArray("new image"));

    const QString link = root.filePath(QStringLiteral("linked.png"));
    QVERIFY(QFile::link(sourcePath, link));
    QVERIFY(!projects.deleteLocalEntity(QStringLiteral("Paper"), QStringLiteral("linked.png")));
    QVERIFY(root.mkdir(QStringLiteral("unsafe")));
    const QString nestedLink = root.filePath(QStringLiteral("unsafe/linked.png"));
    QVERIFY(QFile::link(sourcePath, nestedLink));
    QVERIFY(!projects.deleteLocalEntity(QStringLiteral("Paper"), QStringLiteral("unsafe")));
    QVERIFY(QFileInfo::exists(nestedLink));
    QVERIFY(QFileInfo::exists(sourcePath));
}

void LocalProjectsTests::preservesLocalTextEncodingAndLineEndings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LocalProjects projects(QStringLiteral("missing"), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    QFile file(QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper/main.tex")));
    const QByteArray original = QByteArray::fromHex("efbbbf") + "one\r\ntwo\r\n";
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write(original), qint64(original.size()));
    file.close();
    QString base;
    QVERIFY(projects.readLocalText(QStringLiteral("Paper"), QStringLiteral("main.tex"), &base));
    QCOMPARE(base.toUtf8(), original);
    QString edited = base;
    edited.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    QVERIFY(projects.saveLocalText(QStringLiteral("Paper"), QStringLiteral("main.tex"), base, edited));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), original);
    file.close();
    edited.replace(QStringLiteral("two"), QStringLiteral("changed"));
    QVERIFY(projects.saveLocalText(QStringLiteral("Paper"), QStringLiteral("main.tex"), base, edited));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray::fromHex("efbbbf") + "one\r\nchanged\r\n");
    file.close();
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write("one\r\ntwo\n", 9), qint64(9));
    file.close();
    QVERIFY(projects.readLocalText(QStringLiteral("Paper"), QStringLiteral("main.tex"), &base));
    QVERIFY(!projects.saveLocalText(QStringLiteral("Paper"), QStringLiteral("main.tex"),
                                    base, QStringLiteral("changed\n")));
    QVERIFY(projects.error().contains(QStringLiteral("mixed line endings")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("one\r\ntwo\n"));
}

void LocalProjectsTests::editsLocalFilesWithoutOverwritingExternalChanges()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    const QDir root(QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper")));
    const QVariantList files = projects.localFiles(QStringLiteral("Paper"));
    QCOMPARE(files.size(), 1);
    QCOMPARE(files.first().toMap().value(QStringLiteral("path")).toString(), QStringLiteral("main.tex"));

    QString original;
    QVERIFY(projects.readLocalText(QStringLiteral("Paper"), QStringLiteral("main.tex"), &original));
    QVERIFY(!projects.readLocalText(QStringLiteral("Paper"), QStringLiteral("../main.tex"), &original));
    QVERIFY(!projects.readLocalText(QStringLiteral("../Paper"), QStringLiteral("main.tex"), &original));
    QVERIFY(projects.readLocalText(QStringLiteral("Paper"), QStringLiteral("main.tex"), &original));
    QVERIFY(projects.saveLocalText(QStringLiteral("Paper"), QStringLiteral("main.tex"),
                                   original, QStringLiteral("edited")));
    QFile file(root.filePath(QStringLiteral("main.tex")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("edited"));
    file.close();
    QVERIFY(!projects.saveLocalText(QStringLiteral("Paper"), QStringLiteral("main.tex"),
                                    original, QStringLiteral("draft")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("edited"));
    file.close();
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write("\xff", 1), qint64(1));
    file.close();
    QVERIFY(!projects.readLocalText(QStringLiteral("Paper"), QStringLiteral("main.tex"), &original));
    QVERIFY(!projects.saveLocalText(QStringLiteral("Paper"), QStringLiteral("main.tex"),
                                    QString(), QStringLiteral("draft")));
    const QString link = root.filePath(QStringLiteral("link.tex"));
    QVERIFY(QFile::link(root.filePath(QStringLiteral("main.tex")), link));
    QVERIFY(!projects.readLocalText(QStringLiteral("Paper"), QStringLiteral("link.tex"), &original));
    QVERIFY(!projects.saveLocalText(QStringLiteral("Paper"), QStringLiteral("link.tex"),
                                    QString(), QStringLiteral("draft")));
}

void LocalProjectsTests::detectsInstalledPlugin()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString manifestPath = QDir(directory.path()).filePath(QStringLiteral("manifest.json"));
    LocalProjects projects(manifestPath, directory.path());
    QVERIFY(!projects.pluginInstalled());

    QFile manifest(manifestPath);
    QVERIFY(manifest.open(QIODevice::WriteOnly));
    const QByteArray data("{\"id\":\"ru.abedul.tinytex\",\"protocol\":1}");
    QCOMPARE(manifest.write(data), qint64(data.size()));
    manifest.close();
    projects.refresh();
    QVERIFY(projects.pluginInstalled());
    QVERIFY(manifest.remove());
    projects.refresh();
    QVERIFY(!projects.pluginInstalled());
}

void LocalProjectsTests::createsAndListsProjects()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LocalProjects projects(QDir(directory.path()).filePath(QStringLiteral("missing.json")), directory.path());
    QVERIFY(projects.projects().isEmpty());
    QVERIFY(!projects.createProject(QStringLiteral("../outside")));
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    QCOMPARE(projects.projects().size(), 1);
    QCOMPARE(projects.projects().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Paper"));
    QFile main(QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper/main.tex")));
    QVERIFY(main.open(QIODevice::ReadOnly));
    QVERIFY(main.readAll().contains("\\begin{document}"));
    QVERIFY(!projects.createProject(QStringLiteral("Paper")));
    QVERIFY(!projects.error().isEmpty());
}

void LocalProjectsTests::importsServerProjectSafely()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QDir root(directory.path());
    LocalProjects projects(root.filePath(QStringLiteral("missing.json")), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    const QString archivePath = root.filePath(QStringLiteral("project.zip"));
    {
        QZipWriter zip(archivePath);
        zip.addFile(QStringLiteral("main.tex"), QByteArray("server text"));
        zip.addFile(QStringLiteral("figures/image.png"), QByteArray("image bytes"));
        zip.close();
        QCOMPARE(zip.status(), QZipWriter::NoError);
    }
    const QString server = QStringLiteral("https://example.org");
    const QString user = QStringLiteral("user");
    const QString id = QStringLiteral("project");
    QVERIFY(!projects.hasServerCopy(server, user, id));
    QVERIFY2(projects.importServerArchive(server, user, id, QStringLiteral("Paper"),
                                          archivePath, false), qPrintable(projects.error()));
    QVERIFY(projects.hasServerCopy(server, user, id));
    QCOMPARE(projects.projects().size(), 2);
    const QString importedId = projects.projectDraftId(QStringLiteral("Paper (2)"));
    QVERIFY(!importedId.isEmpty() && importedId != QStringLiteral("Paper (2)"));
    QFile original(root.filePath(QStringLiteral("Abedul/Paper/main.tex")));
    QVERIFY(original.open(QIODevice::ReadOnly));
    QVERIFY(original.readAll().contains("\\begin{document}"));
    QFile saved(root.filePath(QStringLiteral("Abedul/Paper (2)/main.tex")));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), QByteArray("server text"));
    saved.close();
    QVERIFY(!projects.importServerArchive(server, user, id, QStringLiteral("Paper"),
                                          archivePath, false));
    {
        QZipWriter unsafe(archivePath);
        unsafe.addFile(QStringLiteral("../outside.tex"), QByteArray("unsafe"));
        unsafe.close();
    }
    QVERIFY(!projects.importServerArchive(server, user, id, QStringLiteral("Paper"),
                                          archivePath, true));
    QVERIFY(!QFile::exists(root.filePath(QStringLiteral("outside.tex"))));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), QByteArray("server text"));
    saved.close();
    {
        QFile bad(archivePath);
        QVERIFY(bad.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(bad.write("PK\003\004broken", 10), qint64(10));
    }
    QVERIFY(!projects.importServerArchive(server, user, id, QStringLiteral("Paper"),
                                          archivePath, true));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), QByteArray("server text"));
    saved.close();
    {
        QZipWriter zip(archivePath);
        zip.addFile(QStringLiteral("main.tex"), QByteArray("updated"));
        zip.close();
    }
    QVERIFY2(projects.importServerArchive(server, user, id, QStringLiteral("Renamed"),
                                          archivePath, true), qPrintable(projects.error()));
    QCOMPARE(projects.projectDraftId(QStringLiteral("Paper (2)")), importedId);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), QByteArray("updated"));
    saved.close();
    {
        QZipWriter zip(archivePath);
        zip.addFile(QStringLiteral("main.tex"), QByteArray("corrupt"));
        zip.close();
        QCOMPARE(zip.status(), QZipWriter::NoError);
    }
    QFile corruptArchive(archivePath);
    QVERIFY(corruptArchive.open(QIODevice::ReadOnly));
    QByteArray bytes = corruptArchive.readAll();
    corruptArchive.close();
    const int localHeaderOffset = bytes.indexOf(QByteArray("PK\003\004", 4));
    QVERIFY(localHeaderOffset >= 0 && localHeaderOffset + 30 <= bytes.size());
    const uchar *localHeader = reinterpret_cast<const uchar *>(bytes.constData() + localHeaderOffset);
    const quint16 nameLength = qFromLittleEndian<quint16>(localHeader + 26);
    const quint16 extraLength = qFromLittleEndian<quint16>(localHeader + 28);
    const int dataOffset = localHeaderOffset + 30 + nameLength + extraLength;
    QVERIFY(dataOffset < bytes.size());
    bytes[dataOffset] = char(bytes.at(dataOffset) ^ 0x01);
    QVERIFY(corruptArchive.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(corruptArchive.write(bytes), qint64(bytes.size()));
    QVERIFY(corruptArchive.flush());
    corruptArchive.close();
    QVERIFY(!projects.importServerArchive(server, user, id, QStringLiteral("Renamed"),
                                          archivePath, true));
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), QByteArray("updated"));
    saved.close();
}

void LocalProjectsTests::snapshotsLinkedCopiesWithoutFollowingChanges()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QDir root(directory.path());
    LocalProjects projects(root.filePath(QStringLiteral("missing.json")), directory.path());
    const QString archivePath = root.filePath(QStringLiteral("project.zip"));
    {
        QZipWriter zip(archivePath);
        zip.addFile(QStringLiteral("main.tex"), QByteArray("server text"));
        zip.addFile(QStringLiteral("figures/image.png"), QByteArray("image bytes"));
        zip.close();
        QCOMPARE(zip.status(), QZipWriter::NoError);
    }
    const QString server = QStringLiteral("https://example.org");
    const QString user = QStringLiteral("user");
    const QString id = QStringLiteral("project");
    QVERIFY2(projects.importServerArchive(server, user, id, QStringLiteral("Paper"),
                                          archivePath, false), qPrintable(projects.error()));
    const QString fingerprint = projects.serverCopyFingerprint(server, user, id);
    QVERIFY2(!fingerprint.isEmpty(), qPrintable(projects.error()));

    const QVariantList entries = projects.snapshotServerCopy(server, user, id, fingerprint);
    QVERIFY2(projects.error().isEmpty(), qPrintable(projects.error()));
    QCOMPARE(entries.size(), 3);
    QString stagedFile;
    for (const QVariant &value : entries) {
        const QVariantMap entry = value.toMap();
        if (entry.value(QStringLiteral("path")).toString() == QStringLiteral("main.tex"))
            stagedFile = entry.value(QStringLiteral("localPath")).toString();
    }
    QVERIFY(!stagedFile.isEmpty());
    QFile staged(stagedFile);
    QVERIFY(staged.open(QIODevice::ReadOnly));
    QCOMPARE(staged.readAll(), QByteArray("server text"));
    staged.close();
    projects.releaseUploadSnapshot();
    QVERIFY(!QFileInfo::exists(stagedFile));

    QFile local(root.filePath(QStringLiteral("Abedul/Paper/main.tex")));
    QVERIFY(local.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(local.write("changed", 7), qint64(7));
    local.close();
    QVERIFY(projects.snapshotServerCopy(server, user, id, fingerprint).isEmpty());
    QVERIFY(projects.error().contains(QStringLiteral("changed")));

    QVERIFY(local.remove());
    QFile::remove(root.filePath(QStringLiteral("Abedul/Paper/.abedul-source.json")));
    QVERIFY(projects.snapshotServerCopy(server, user, id, fingerprint).isEmpty());
    QVERIFY(projects.error().contains(QStringLiteral("no longer exists")));
}

void LocalProjectsTests::snapshotsLocalProjectForCompilation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    LocalProjects projects(QString(), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    const QDir root(QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper")));
    QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("figures"))));
    QFile image(root.filePath(QStringLiteral("figures/image.png")));
    QVERIFY(image.open(QIODevice::WriteOnly));
    QCOMPARE(image.write("image", 5), qint64(5));
    image.close();
    QFile marker(root.filePath(QStringLiteral(".abedul-source.json")));
    QVERIFY(marker.open(QIODevice::WriteOnly));
    QVERIFY(marker.write("private") > 0);
    marker.close();

    QMap<QString, QByteArray> files;
    QVERIFY2(projects.readCompilationSnapshot(QStringLiteral("Paper"), &files), qPrintable(projects.error()));
    QCOMPARE(files.size(), 2);
    QVERIFY(files.value(QStringLiteral("main.tex")).contains("\\begin{document}"));
    QCOMPARE(files.value(QStringLiteral("figures/image.png")), QByteArray("image"));
    QVERIFY(!files.contains(QStringLiteral(".abedul-source.json")));
    QVERIFY(!projects.readCompilationSnapshot(QStringLiteral("../Paper"), &files));
    QVERIFY(files.isEmpty());

    QFile large(root.filePath(QStringLiteral("large.bin")));
    QVERIFY(large.open(QIODevice::WriteOnly));
    QVERIFY(large.resize(8 * 1024 * 1024 + 1));
    large.close();
    QVERIFY(!projects.readCompilationSnapshot(QStringLiteral("Paper"), &files));
    QVERIFY(!projects.error().isEmpty());
    QVERIFY(files.isEmpty());
}

QTEST_GUILESS_MAIN(LocalProjectsTests)
#include "localprojects_tests.moc"
