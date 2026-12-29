#include <QtTest>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlProperty>
#include <QQmlListReference>
#include <QJSValue>
#include <QScopedPointer>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QFontMetricsF>
#include <QPainter>
#include <QPdfWriter>
#include <QQuickItem>
#include <QQuickImageProvider>
#include <QQuickView>
#include <QQuickWindow>
#include <QQuickRenderControl>
#include <QQuickTextDocument>
#include <QTouchDevice>
#include <qpa/qwindowsysteminterface.h>
#include <QWheelEvent>
#include <QSettings>
#include <QStandardPaths>
#include <QNetworkProxy>
#include <QTranslator>
#include <QClipboard>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <cmath>
#include "draftstore.h"
#include "overleafclient.h"
#include "latexhighlighter.h"
#include "pdfgeometry.h"
#include "doubletapmonitor.h"
#include "relativepointertracker.h"
#include "completionkeyfilter.h"
#include "openrouterclient.h"
#include "wolframalphaclient.h"
#include "reversoclient.h"
#include "doiclient.h"
#include "compileoutput.h"
#include "projectcollaboration.h"
#include "localprojects.h"
#include "localprojectclient.h"
#include "tinytexclient.h"

static QQuickItem *findVisualItem(QQuickItem *parent, const QString &name)
{
    if (parent->objectName() == name)
        return parent;
    for (QQuickItem *child : parent->childItems()) {
        if (QQuickItem *result = findVisualItem(child, name))
            return result;
    }
    return nullptr;
}

class SingleImageProvider : public QQuickImageProvider
{
public:
    SingleImageProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &, QSize *size, const QSize &) override
    {
        if (++requests > 1)
            return QImage();
        QImage image(40, 20, QImage::Format_ARGB32);
        image.fill(Qt::black);
        if (size)
            *size = image.size();
        return image;
    }
    int requests = 0;
};

class FakePythonClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy MEMBER busy)
public:
    bool busy = false;
    QString source;
    int runs = 0;
    int invalidations = 0;
    Q_INVOKABLE void run(const QString &text) { source = text; ++runs; }
    Q_INVOKABLE void invalidate() { ++invalidations; }
signals:
    void finished(const QString &standardOutput, const QString &standardError,
                  const QString &error, const QStringList &plots, bool executed);
};

class FakeCollaboration : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* entriesModel READ entriesModel CONSTANT)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    QAbstractItemModel *entriesModel() { return &model; }
    QVariantList entries() const { return model.entries(); }
    bool busy() const { return busyValue; }
    QString error() const { return errorValue; }
    QString errorValue;
    bool busyValue = false;
    int refreshCount = 0;
    Q_INVOKABLE void refresh() { ++refreshCount; busyValue = true; emit changed(); }
    void finishRefresh() { busyValue = false; emit changed(); }
    Q_INVOKABLE void open(const QString &, const QString &) {}
    Q_INVOKABLE void close() {}
    CollaborationEntriesModel model;
signals:
    void changed();
    void submitted();
};

class FakeCollaborationHost : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject* collaboration READ collaboration CONSTANT)
public:
    QObject *collaboration() { return &client; }
    FakeCollaboration client;
};

class FakeProjectClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList projects READ projects NOTIFY projectsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error CONSTANT)
    Q_PROPERTY(QString server READ server CONSTANT)
    Q_PROPERTY(bool coverShowsProjects MEMBER coverShowsProjects)
    Q_PROPERTY(bool authenticated MEMBER authenticated)
    Q_PROPERTY(bool projectCreationBusy MEMBER projectCreationBusy NOTIFY projectCreationChanged)
    Q_PROPERTY(QString projectCreationError MEMBER projectCreationError NOTIFY projectCreationChanged)
    Q_PROPERTY(QString projectActionError MEMBER projectActionError NOTIFY projectActionChanged)
    Q_PROPERTY(QObject *coverEditor MEMBER coverEditor)
    Q_PROPERTY(bool projectsCached MEMBER projectsCached)
    Q_PROPERTY(bool offline MEMBER offline NOTIFY offlineChanged)
    Q_PROPERTY(bool backgroundCookiePending MEMBER backgroundCookiePending NOTIFY backgroundCookiePendingChanged)
    Q_PROPERTY(QString userId MEMBER userId)
    Q_PROPERTY(bool archiveBusy MEMBER archiveBusy NOTIFY archiveBusyChanged)
    Q_PROPERTY(QString archiveError MEMBER archiveError NOTIFY archiveStatusChanged)
    Q_PROPERTY(bool localUploadBusy MEMBER localUploadBusy NOTIFY localUploadStatusChanged)
    Q_PROPERTY(QString localUploadError MEMBER localUploadError NOTIFY localUploadStatusChanged)
public:
    bool coverShowsProjects = true;
    bool authenticated = true;
    bool projectCreationBusy = false;
    QString projectsError;
    QString projectCreationError;
    QString projectActionError;
    QObject *coverEditor = nullptr;
    bool projectsCached = false;
    bool offline = false;
    bool backgroundCookiePending = false;
    QString userId = QStringLiteral("user");
    bool archiveBusy = false;
    QString archiveError;
    bool localUploadBusy = false;
    QString localUploadError;
    QString localArchiveProject;
    bool localArchiveOverwrite = false;
    QString localUploadProject;
    QVariantList localUploadEntries;
    QString createdName;
    QString actionProject;
    QString actionName;
    int refreshCount = 0;
    Q_INVOKABLE void createProject(const QString &name) { createdName = name; }
    Q_INVOKABLE void changeProjectTrash(const QString &project, const QString &action)
    { actionProject = project; actionName = action; }
    Q_INVOKABLE void refreshProjects() { ++refreshCount; }
    Q_INVOKABLE void downloadProjectForLocal(const QString &project, bool overwrite)
    {
        localArchiveProject = project;
        localArchiveOverwrite = overwrite;
        archiveBusy = true;
        emit archiveBusyChanged();
    }
    Q_INVOKABLE bool uploadLocalProject(const QString &project, const QVariantList &entries)
    {
        localUploadProject = project;
        localUploadEntries = entries;
        localUploadBusy = true;
        emit localUploadStatusChanged();
        return true;
    }
    Q_INVOKABLE void openMainProjectSource(const QString &) {}
    Q_INVOKABLE void setCoverEditor(QObject *editor) { coverEditor = editor; }
    QVariantList projects() const
    {
        return {
            QVariantMap{{QStringLiteral("name"), QStringLiteral("Active")},
                        {QStringLiteral("id"), QStringLiteral("one")},
                        {QStringLiteral("archived"), false}},
            QVariantMap{{QStringLiteral("name"), QStringLiteral("Archived")},
                        {QStringLiteral("id"), QStringLiteral("two")},
                        {QStringLiteral("archived"), true}},
            QVariantMap{{QStringLiteral("name"), QStringLiteral("Trashed")},
                        {QStringLiteral("id"), QStringLiteral("three")},
                        {QStringLiteral("archived"), false},
                        {QStringLiteral("trashed"), true}},
            QVariantMap{{QStringLiteral("name"), QStringLiteral("Archived and trashed")},
                        {QStringLiteral("id"), QStringLiteral("four")},
                        {QStringLiteral("archived"), true},
                        {QStringLiteral("trashed"), true}}
        };
    }
    bool busy() const { return m_busy; }
    void setBusy(bool busy) { m_busy = busy; emit busyChanged(); }
    QString error() const { return projectsError; }
    QString server() const { return QStringLiteral("https://example.org"); }
signals:
    void projectsChanged();
    void busyChanged();
    void offlineChanged();
    void backgroundCookiePendingChanged();
    void projectCreationChanged();
    void projectActionChanged();
    void projectTrashChanged(const QString &projectId, const QString &action);
    void archiveBusyChanged();
    void archiveStatusChanged();
    void localUploadStatusChanged();
private:
    bool m_busy = false;
};

class FakeFileClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList projectFiles READ projectFiles CONSTANT)
    Q_PROPERTY(QString server READ server CONSTANT)
    Q_PROPERTY(QString filesError READ filesError NOTIFY filesErrorChanged)
    Q_PROPERTY(bool filesBusy READ filesBusy NOTIFY filesBusyChanged)
    Q_PROPERTY(bool sourceBusy MEMBER sourceBusy NOTIFY sourceBusyChanged)
    Q_PROPERTY(bool offline MEMBER offline NOTIFY offlineChanged)
    Q_PROPERTY(QString sourceError MEMBER sourceError NOTIFY sourceErrorChanged)
public:
    QVariantList projectFiles() const { return files; }
    QString server() const { return QStringLiteral("https://example.org"); }
    QVariantList files;
    QString filesError() const { return filesErrorValue; }
    QString filesErrorValue;
    bool filesBusy() const { return filesBusyValue; }
    bool filesBusyValue = false;
    bool asyncLoad = false;
    bool offline = false;
    int loadCount = 0;
    bool sourceBusy = false;
    QString sourceError;
    QString openedPath;
    QString openedProject;
    QString operation;
    QString operationPath;
    QList<QUrl> uploads;
    QString overwriteId;
    QString overwriteType;
    Q_INVOKABLE void loadProjectFiles(const QString &)
    {
        ++loadCount;
        if (asyncLoad) {
            filesBusyValue = false;
            emit filesBusyChanged();
            filesBusyValue = true;
            emit filesBusyChanged();
        }
    }
    void finishFileLoad() { filesBusyValue = false; emit filesBusyChanged(); }
    Q_INVOKABLE void closeProjectFiles() {}
    Q_INVOKABLE void loadProjectFileTree(const QString &) {}
    Q_INVOKABLE void openProjectFileExternally(const QString &project, const QString &path)
    { openedProject = project; openedPath = path; }
    Q_INVOKABLE void renameProjectEntity(const QString &, const QString &path, const QString &, const QString &)
    { operation = QStringLiteral("rename"); operationPath = path; }
    Q_INVOKABLE void deleteProjectEntity(const QString &, const QString &path, const QString &)
    { operation = QStringLiteral("delete"); operationPath = path; }
    Q_INVOKABLE void uploadProjectFile(const QString &, const QString &path, const QUrl &url)
    { operation = QStringLiteral("upload"); operationPath = path; uploads.append(url); }
    Q_INVOKABLE void overwriteProjectFile(const QString &, const QString &path, const QUrl &url,
                                           const QString &id, const QString &type)
    { operation = QStringLiteral("overwrite"); operationPath = path; uploads.append(url); overwriteId = id; overwriteType = type; }
signals:
    void offlineChanged();
    void sourceBusyChanged();
    void sourceErrorChanged();
    void sourceSaved(const QString &path, const QString &text);
    void projectFileOperationFinished(const QString &action, const QString &path,
                                      const QString &type, const QString &newPath);
    void filesBusyChanged();
    void filesErrorChanged();
    void projectFileOverwriteRequested(const QString &path, const QString &type, const QString &entityId);
    void externalFileReady(const QUrl &url);
};

class FakeFileEditor : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool dirty MEMBER dirty)
    Q_PROPERTY(QString currentFile MEMBER currentFile)
    Q_PROPERTY(QString projectId MEMBER projectId)
public:
    bool dirty = false;
    QString currentFile;
    QString projectId;
    QString openedPath;
    int saves = 0;
    bool saveSuccess = true;
    bool finishSuccess = true;
    QString changedTo;
    Q_INVOKABLE void saveDraft() {}
    Q_INVOKABLE bool openProjectFile(const QString &path) { openedPath = path; return true; }
    Q_INVOKABLE bool saveBeforeFileOperation() { ++saves; return saveSuccess; }
    Q_INVOKABLE bool finishFileOperationSave(const QString &, const QString &) { return finishSuccess; }
    Q_INVOKABLE void fileOperationFinished(const QString &, const QString &, const QString &, const QString &newPath)
    { changedTo = newPath; }
};

class FakePageStack : public QObject
{
    Q_OBJECT
public:
    int pops = 0;
    int pushes = 0;
    int backwards = 0;
    int forwards = 0;
    QUrl lastUrl;
    QVariantMap attachedProperties;
    QVariantMap pushProperties;
    QObject *pushedComponent = nullptr;
    Q_PROPERTY(bool busy MEMBER busy)
    Q_PROPERTY(bool backNavigation MEMBER backNavigation)
    Q_PROPERTY(bool forwardNavigation MEMBER forwardNavigation)
    bool busy = false;
    bool backNavigation = true;
    bool forwardNavigation = true;
    Q_INVOKABLE void pop() { ++pops; }
    Q_INVOKABLE void pop(QObject *) { ++pops; }
    Q_INVOKABLE void navigateBack() { ++backwards; }
    Q_INVOKABLE void navigateForward() { ++forwards; }
    Q_INVOKABLE QObject *nextPage(QObject *) { return nullptr; }
    Q_INVOKABLE void push(const QUrl &url) { ++pushes; lastUrl = url; }
    Q_INVOKABLE void push(QObject *component) { ++pushes; pushedComponent = component; }
    Q_INVOKABLE void push(QObject *component, const QVariantMap &properties)
    { ++pushes; pushedComponent = component; pushProperties = properties; }
    Q_INVOKABLE void push(const QUrl &url, const QVariantMap &properties)
    { ++pushes; lastUrl = url; pushProperties = properties; }
    Q_INVOKABLE void pushAttached(const QUrl &url, const QVariantMap &properties)
    { lastUrl = url; attachedProperties = properties; }
};

class FakeAiProvider : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool authenticated MEMBER authenticated NOTIFY changed)
    Q_PROPERTY(bool busy MEMBER busy NOTIFY changed)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
    Q_PROPERTY(QString authorizationUrl MEMBER authorizationUrl NOTIFY changed)
public:
    bool authenticated = true;
    bool busy = false;
    QString error;
    QString prompt;
    QString context;
    QString authorizationUrl = QStringLiteral("https://openrouter.ai/auth");
    QUrl callback;
    Q_INVOKABLE void requestEdit(const QString &instruction, const QString &source)
    { prompt = instruction; context = source; }
    int cancellations = 0;
    Q_INVOKABLE void cancel() { ++cancellations; busy = false; emit changed(); }
    Q_INVOKABLE bool handleAuthorizationUrl(const QUrl &url)
    { callback = url; return url.path() == QStringLiteral("/abedul-openrouter"); }
signals:
    void changed();
    void resultReady(const QString &text);
};

class IsolatedAiSettings
{
public:
    IsolatedAiSettings()
        : oldOrganization(QCoreApplication::organizationName()),
          oldApplication(QCoreApplication::applicationName()),
          oldFormat(QSettings::defaultFormat())
    {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
        QCoreApplication::setOrganizationName(QStringLiteral("AbedulAiTest"));
        QCoreApplication::setApplicationName(QStringLiteral("AiSettings"));
    }
    ~IsolatedAiSettings()
    {
        QCoreApplication::setOrganizationName(oldOrganization);
        QCoreApplication::setApplicationName(oldApplication);
        QSettings::setDefaultFormat(oldFormat);
    }
private:
    QTemporaryDir directory;
    QString oldOrganization;
    QString oldApplication;
    QSettings::Format oldFormat;
};

class IsolatedAiData
{
public:
    IsolatedAiData() : previous(qgetenv("XDG_DATA_HOME"))
    {
        qputenv("XDG_DATA_HOME", directory.path().toUtf8());
    }
    ~IsolatedAiData()
    {
        if (previous.isNull())
            qunsetenv("XDG_DATA_HOME");
        else
            qputenv("XDG_DATA_HOME", previous);
    }
    bool saveKey()
    {
        const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                .filePath(QStringLiteral("openrouter"));
        if (!QDir().mkpath(path)
                || !QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
            return false;
        QFile file(QDir(path).filePath(QStringLiteral("session")));
        if (!file.open(QIODevice::WriteOnly)
                || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner))
            return false;
        return file.write("sk-or-test-key") == 14;
    }
private:
    QTemporaryDir directory;
    QByteArray previous;
};

class LocalOnlyProxy
{
public:
    LocalOnlyProxy() : previous(QNetworkProxy::applicationProxy())
    {
        QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), 9));
    }
    ~LocalOnlyProxy() { QNetworkProxy::setApplicationProxy(previous); }
private:
    QNetworkProxy previous;
};

class FakeAiEditor : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString currentFile MEMBER currentFile)
public:
    QString currentFile = QStringLiteral("main.tex");
    QString text = QStringLiteral("Before selection after");
    QString inserted;
    int start = -1;
    int end = -1;
    int applications = 0;
    Q_INVOKABLE QString aiDocumentText() const { return text; }
    Q_INVOKABLE int aiCursorPosition() const { return 2; }
    Q_INVOKABLE bool applyAiGeneration(const QString &file, const QString &original,
                                       int from, int to, const QString &result)
    {
        if (file != currentFile || original != text || from < 0 || to < from || to > text.length())
            return false;
        start = from;
        end = to;
        ++applications;
        inserted = result;
        return true;
    }
};

class FakeLocalProjects : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool pluginInstalled MEMBER pluginInstalled NOTIFY changed)
    Q_PROPERTY(QVariantList projects MEMBER projects NOTIFY changed)
    Q_PROPERTY(QString error MEMBER error NOTIFY changed)
public:
    bool pluginInstalled = false;
    bool serverCopy = false;
    QVariantList projects{QVariantMap{{QStringLiteral("name"), QStringLiteral("Paper")}}};
    QString error;
    QString fingerprint = QStringLiteral("copy-fingerprint");
    QString snapshotError;
    QVariantList snapshotEntries;
    int snapshots = 0;
    int releases = 0;
    Q_INVOKABLE void refresh() {}
    Q_INVOKABLE QVariantList localFiles(const QString &) { return {}; }
    Q_INVOKABLE bool hasServerCopy(const QString &, const QString &, const QString &)
    { return serverCopy; }
    Q_INVOKABLE QString serverCopyFingerprint(const QString &, const QString &, const QString &)
    { return serverCopy ? fingerprint : QString(); }
    Q_INVOKABLE QVariantList snapshotServerCopy(const QString &, const QString &, const QString &,
                                                const QString &)
    {
        ++snapshots;
        error = snapshotError;
        return snapshotError.isEmpty() ? snapshotEntries : QVariantList();
    }
    Q_INVOKABLE void releaseUploadSnapshot() { ++releases; }
signals:
    void changed();
    void serverCopySaved(const QString &projectId, const QString &path);
};

class FakeCompilationLog : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString projectName MEMBER projectName NOTIFY changed)
    Q_PROPERTY(QString log MEMBER log NOTIFY changed)
    Q_PROPERTY(bool busy MEMBER busy NOTIFY changed)
public:
    QString projectName;
    QString log;
    bool busy = false;
signals:
    void changed();
};

class FakeLoginClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString rememberedServer READ rememberedServer CONSTANT)
    Q_PROPERTY(QStringList rememberedServers READ rememberedServers CONSTANT)
    Q_PROPERTY(QString error READ error CONSTANT)
    Q_PROPERTY(QVariantList cachedAccounts MEMBER cachedAccounts)
    Q_PROPERTY(bool autoRestoreServer MEMBER autoRestoreServer)
    Q_PROPERTY(bool lastSectionLocal MEMBER lastSectionLocal)
public:
    QString rememberedServer() const { return remembered; }
    QStringList rememberedServers() const { return {QStringLiteral("https://example.org"),
                                                   QStringLiteral("https://other.example")}; }
    QString error() const { return QString(); }
    QString selected;
    QString remembered = QStringLiteral("https://example.org");
    QVariantList cachedAccounts;
    bool autoRestoreServer = true;
    bool lastSectionLocal = false;
    QString cachedUser;
    QString removedAccount;
    QString requestedServer;
    bool acceptServer = true;
    Q_INVOKABLE bool setServer(const QString &address) { selected = address; return acceptServer; }
    Q_INVOKABLE bool openOfflineAccount(const QString &server, const QString &user)
    { selected = server; cachedUser = user; return true; }
    Q_INVOKABLE bool removeCachedAccount(const QString &server, const QString &user)
    { selected = server; removedAccount = user; return true; }
    Q_INVOKABLE void requestServerRemoval(const QString &server) { requestedServer = server; }
    Q_INVOKABLE void setLastSectionLocal(bool value) { lastSectionLocal = value; }
};

class FakeBackgroundClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool offline MEMBER offline NOTIFY offlineChanged)
    Q_PROPERTY(bool busy MEMBER busy NOTIFY busyChanged)
    Q_PROPERTY(bool interactiveCookiePending MEMBER interactiveCookiePending NOTIFY interactiveCookiePendingChanged)
    Q_PROPERTY(bool serverRemovalPending MEMBER serverRemovalPending NOTIFY serverRemovalPendingChanged)
public:
    bool offline = false;
    bool busy = false;
    bool interactiveCookiePending = false;
    bool serverRemovalPending = false;
    int attempts = 0;
    Q_INVOKABLE void resumeSavedSession() { ++attempts; }
signals:
    void offlineChanged();
    void busyChanged();
    void interactiveCookiePendingChanged();
    void serverRemovalPendingChanged();
    void reconnectRequested();
};

class FakeRemovalClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool interactiveCookiePending MEMBER pending NOTIFY interactiveCookiePendingChanged)
public:
    bool pending = false;
    QString error;
    QString removed;
    Q_INVOKABLE void setInteractiveCookiePending(bool value)
    { pending = value; emit interactiveCookiePendingChanged(); }
    Q_INVOKABLE void reportAccountRemovalError(const QString &value) { error = value; }
    Q_INVOKABLE void setServerRemovalPending(bool) {}
    Q_INVOKABLE QString cookieRemovalUrl(const QString &server, const QString &domain, const QString &path)
    { return domain == QStringLiteral("example.org") ? server + path : QString(); }
    Q_INVOKABLE bool removeSavedServer(const QString &server) { removed = server; return true; }
signals:
    void interactiveCookiePendingChanged();
};

class FakeRemovalCookies : public QObject
{
    Q_OBJECT
public:
    bool allowRead = true;
    bool allowDelete = true;
    int reads = 0;
    int managersCreated = 0;
    bool managerCreatedReady = false;
    QStringList deleted;
    Q_INVOKABLE void managerCreated(bool ready) { ++managersCreated; managerCreatedReady = ready; }
    Q_INVOKABLE bool retrieveAllCookies() { ++reads; return allowRead; }
    Q_INVOKABLE bool deleteCookies(const QString &url, const QString &name)
    { deleted.append(url + QLatin1Char(' ') + name); return allowDelete; }
signals:
    void allCookiesAvailable(const QVariantList &cookies);
    void cookiesDeleted(int count);
};

class FakeSiteDataManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool ready MEMBER ready NOTIFY readyChanged)
public:
    bool ready = true;
    bool allowUpdate = true;
    bool allowQuery = true;
    bool deferQuery = false;
    quint64 cookieCount = 1;
    int updates = 0;
    int queries = 0;
    Q_INVOKABLE bool updateBrowsingDataInfo()
    {
        ++updates;
        if (allowUpdate)
            emit browsingDataInfoUpdated();
        return allowUpdate;
    }
    Q_INVOKABLE bool getSiteDataInfo(const QString &url)
    {
        ++queries;
        if (allowQuery && !deferQuery)
            emit siteDataInfoAvailable(url, cookieCount, 0, 0, 0);
        return allowQuery;
    }
signals:
    void readyChanged();
    void browsingDataInfoUpdated();
    void siteDataInfoAvailable(const QString &url, quint64 allCookiesCount,
                              quint64 partitionedCookiesCount, quint64 totalStorageSize,
                              quint64 partitionedStorageSize);
};

class FakeWebLoginClient : public FakeRemovalClient
{
    Q_OBJECT
    Q_PROPERTY(QString server READ server CONSTANT)
    Q_PROPERTY(bool busy MEMBER busy NOTIFY busyChanged)
    Q_PROPERTY(bool authenticated MEMBER authenticated NOTIFY authenticatedChanged)
    Q_PROPERTY(bool backgroundCookiePending MEMBER backgroundCookiePending NOTIFY backgroundCookiePendingChanged)
    Q_PROPERTY(bool serverRemovalPending MEMBER serverRemovalPending NOTIFY serverRemovalPendingChanged)
    Q_PROPERTY(QString error READ currentError NOTIFY errorChanged)
public:
    QString server() const { return QStringLiteral("https://example.org"); }
    QString currentError() const { return error; }
    bool busy = false;
    bool authenticated = false;
    bool backgroundCookiePending = false;
    bool serverRemovalPending = false;
    int browserLogins = 0;
    Q_INVOKABLE bool isProjectListUrl(const QUrl &url) const
    { return url == QUrl(QStringLiteral("https://example.org/project")); }
    Q_INVOKABLE void finishBrowserLogin(const QVariantList &) { ++browserLogins; }
    Q_INVOKABLE void setServerRemovalPending(bool value)
    { serverRemovalPending = value; emit serverRemovalPendingChanged(); }
signals:
    void busyChanged();
    void authenticatedChanged();
    void backgroundCookiePendingChanged();
    void serverRemovalPendingChanged();
    void errorChanged();
};

class FakePdfClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool offline MEMBER offline NOTIFY offlineChanged)
    Q_PROPERTY(QString error MEMBER error NOTIFY errorChanged)
    Q_PROPERTY(QVariantList projects READ projects NOTIFY projectsChanged)
    Q_PROPERTY(QObject *coverEditor READ coverEditor NOTIFY coverEditorChanged)
    Q_PROPERTY(bool coverShowsProjects MEMBER coverShowsProjects NOTIFY coverShowsProjectsChanged)
    Q_PROPERTY(bool archiveBusy MEMBER archiveBusy NOTIFY archiveBusyChanged)
    Q_PROPERTY(bool busy MEMBER busy)
    Q_PROPERTY(bool commentsAvailable MEMBER commentsAvailable)
    Q_PROPERTY(QString archiveError MEMBER archiveError NOTIFY archiveStatusChanged)
    Q_PROPERTY(QString archivePath MEMBER archivePath NOTIFY archiveStatusChanged)
    Q_PROPERTY(QString archiveProject MEMBER archiveProject NOTIFY archiveStatusChanged)
    Q_PROPERTY(QString server READ server CONSTANT)
    Q_PROPERTY(QString pdfPath READ pdfPath NOTIFY pdfPathChanged)
    Q_PROPERTY(QString pdfError READ pdfError CONSTANT)
    Q_PROPERTY(bool pdfBusy READ pdfBusy NOTIFY pdfBusyChanged)
    Q_PROPERTY(QString sourcePath READ sourcePath NOTIFY sourceTextChanged)
    Q_PROPERTY(QString sourceText READ sourceText NOTIFY sourceTextChanged)
    Q_PROPERTY(QString sourceError READ sourceError NOTIFY sourceErrorChanged)
    Q_PROPERTY(bool sourceBusy READ sourceBusy NOTIFY sourceBusyChanged)
    Q_PROPERTY(bool twoPaneLayout MEMBER twoPaneLayout NOTIFY twoPaneLayoutChanged)
    Q_PROPERTY(QStringList hiddenEditorActions MEMBER hiddenEditorActions NOTIFY hiddenEditorActionsChanged)
    Q_PROPERTY(QStringList editorActionPriority MEMBER editorActionPriority NOTIFY editorActionPriorityChanged)
    Q_PROPERTY(bool pdfOnLeft MEMBER pdfOnLeft NOTIFY pdfOnLeftChanged)
    Q_PROPERTY(int editorFontScale MEMBER editorFontScale NOTIFY editorFontScaleChanged)
    Q_PROPERTY(int completionHintCount MEMBER completionHintCount NOTIFY completionHintCountChanged)
public:
    bool offline = false;
    QString error;
    QVariantList projects() const
    {
        return {QVariantMap{{QStringLiteral("id"), QStringLiteral("one")},
                            {QStringLiteral("name"), QStringLiteral("First")}},
                QVariantMap{{QStringLiteral("id"), QStringLiteral("two")},
                            {QStringLiteral("name"), QStringLiteral("Deleted")},
                            {QStringLiteral("trashed"), true}},
                QVariantMap{{QStringLiteral("id"), QStringLiteral("three")},
                            {QStringLiteral("name"), QStringLiteral("Other")}}};
    }
    QObject *coverEditor() const { return m_coverEditor; }
    Q_INVOKABLE void setCoverEditor(QObject *editor) { m_coverEditor = editor; emit coverEditorChanged(); }
    Q_INVOKABLE QUrl cachedPdfForExternalOpen() { return QUrl(); }
    Q_INVOKABLE void downloadProjectArchive(const QString &project) { archiveRequested = project; }
    bool archiveBusy = false;
    bool busy = false;
    bool commentsAvailable = true;
    bool coverShowsProjects = true;
    QString archiveError;
    QString archivePath;
    QString archiveProject;
    QString archiveRequested;
    QString server() const { return QStringLiteral("https://example.org"); }
    QString pdfPath() const { return m_path; }
    QString pdfError() const { return QString(); }
    bool pdfBusy() const { return m_pdfBusy; }
    QString sourcePath() const { return m_sourcePath; }
    QString sourceText() const { return m_sourceText; }
    QString sourceError() const { return m_sourceError; }
    bool sourceBusy() const { return m_sourceBusy; }
    int saves = 0;
    bool twoPaneLayout = false;
    QStringList hiddenEditorActions;
    QStringList editorActionPriority;
    bool pdfOnLeft = false;
    int editorFontScale = 100;
    int completionHintCount = 0;
    Q_INVOKABLE void recordCompletionHintShown() { ++completionHintCount; emit completionHintCountChanged(); }
    int compiles = 0;
    int sourceCloses = 0;
    int mainOpens = 0;
    int pdfCloses = 0;
    int syncLine = 0;
    int syncColumn = 0;
    QString syncFile;
    QString openedPath;
    QString root;
    void setPdfPath(const QString &path) { m_path = path; emit pdfPathChanged(); }
    void setSource(const QString &path, const QString &text) { m_sourcePath = path; m_sourceText = text; emit sourceTextChanged(); }
    void setPdfBusy(bool busy) { m_pdfBusy = busy; emit pdfBusyChanged(); }
    void setSourceBusy(bool busy) { m_sourceBusy = busy; emit sourceBusyChanged(); }
    void setSourceError(const QString &error) { m_sourceError = error; emit sourceErrorChanged(); }
    Q_INVOKABLE void closeProjectPdf() { ++pdfCloses; }
    Q_INVOKABLE void closeProjectSource() { ++sourceCloses; }
    Q_INVOKABLE void openProjectSource(const QString &, const QString &path) { openedPath = path; }
    Q_INVOKABLE void openMainProjectSource(const QString &) { ++mainOpens; }
    Q_INVOKABLE void saveProjectSource(const QString &, const QString &, const QString &, bool, const QString &) { ++saves; }
    Q_INVOKABLE void compileProjectPdf(const QString &, const QString &path) { ++compiles; root = path; }
    Q_INVOKABLE void syncSourceToPdf(const QString &, const QString &path, int line, int column)
    { syncFile = path; syncLine = line; syncColumn = column; }
signals:
    void offlineChanged();
    void errorChanged();
    void reconnected();
    void projectsChanged();
    void coverEditorChanged();
    void coverShowsProjectsChanged();
    void archiveBusyChanged();
    void archiveStatusChanged();
    void pdfPathChanged();
    void pdfBusyChanged();
    void sourceBusyChanged();
    void sourceErrorChanged();
    void twoPaneLayoutChanged();
    void hiddenEditorActionsChanged();
    void editorActionPriorityChanged();
    void pdfOnLeftChanged();
    void editorFontScaleChanged();
    void completionHintCountChanged();
    void sourceTextChanged();
    void sourceSaved(const QString &path, const QString &text);
    void syncError(const QString &message);
    void syncPdfPositions(const QVariantList &positions);
    void syncSourcePositions(const QVariantList &positions);
private:
    QObject *m_coverEditor = nullptr;
    QString m_path;
    QString m_sourcePath;
    QString m_sourceText;
    QString m_sourceError;
    bool m_pdfBusy = false;
    bool m_sourceBusy = false;
};

class FakeLocalSyncClient : public FakePdfClient
{
    Q_OBJECT
public:
    bool snapshotCurrent = true;
    int inverseRequests = 0;
    Q_INVOKABLE bool syncSourceCurrent(const QString &, const QString &, const QString &)
    {
        if (!snapshotCurrent)
            emit syncError(QStringLiteral("outdated snapshot"));
        return snapshotCurrent;
    }
    Q_INVOKABLE void syncPdfToSource(const QString &, int, double, double)
    {
        ++inverseRequests;
    }
};

class FakeWebView : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QUrl url READ url NOTIFY urlChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
public:
    QUrl url() const { return m_url; }
    bool loading() const { return m_loading; }

    void start(const QUrl &url)
    {
        emit loadStart();
        m_loading = true;
        emit loadingChanged(true);
        m_url = url;
        emit urlChanged();
    }

    void finish(int status, bool loadingFirst = false)
    {
        if (loadingFirst) {
            m_loading = false;
            emit loadingChanged(false);
        }
        emit loadFinished(status);
        if (!loadingFirst) {
            m_loading = false;
            emit loadingChanged(false);
        }
    }

signals:
    void urlChanged();
    void loadingChanged(bool status);
    void loadStart();
    void loadFinished(int httpStatusCode);

private:
    QUrl m_url;
    bool m_loading = false;
};

class AutoLoginTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void doubleTapRespectsClipping();
    void mouseSourceDistinguishesSynthesizedEvents();
    void editorMouseSelectionAndContextMenu();
    void editorPaneDividerMouseDrag();
    void editorDirectionalGestureFollowsPageRotation();
    void loadsPdfGeometry();
    void automaticLoginOnlyAfterSuccessfulProjectLoad();
    void interfaceComponentsLoad();
    void aiGenerationSupportsLandscapeAndPreview();
    void sciHubAddressAndSearch();
    void aiLoginLandscapeAndCallback();
    void aiModeControlsSettingsAndEditor();
    void pagesAndPickersAllowLandscape();
    void russianTranslations();
    void coverShowsProjectsAndRecentEdits();
    void localCoverShowsProjectsAndEditor();
    void coverDoesNotCaptureHiddenPdf();
    void opensProjectFilesByType();
    void folderBackNavigation();
    void protectsDraftsDuringFileChanges();
    void savesOpenFileBeforeFileOperations();
    void uploadsMultipleFiles();
    void updatesEditorAfterFileOperations();
    void editorPersistsDraft();
    void editorRedoShortcut();
    void relativePointerGainFollowsCompositorAcceleration();
    void relativeWheelPrefersHighResolution();
    void editorAndPdfWheelAfterEditing_data();
    void editorAndPdfWheelAfterEditing();
    void completesLatexCommands();
    void completesPythonInLocalEditor();
    void completionTabHint();
    void findsAndReplacesText();
    void editorScrollsLongDocuments();
    void importsPythonWithRealEditor_data();
    void importsPythonWithRealEditor();
    void projectViewFiltersArchived();
    void savesProjectOnDevice();
    void uploadsLocalProjectFromProjectPage();
    void offlineEditorDoesNotUseLegacyDraft();
    void createsProjectFromToolbar();
    void managesProjectTrash();
    void opensCollaborationPage();
    void pullRefreshPages();
    void historyNavigatesToCurrentFile();
    void historyListUpdatesVisibleEntries();
    void pdfPaneLoadsDocument();
    void pdfPaneReplacesRenderedPage();
    void sourcePreservesLocalEdits();
    void latexHighlightingPreservesText();
    void highlightsLatexContexts();
    void highlightsBibliography();
    void highlightsPythonDocumentsAndExecutedBlocks();
    void highlightsPythonThroughEditor();
    void compileWaitsForSave();
    void saveShortcutOnlyOnActiveEditor();
    void reopensLastFile();
    void opensMainForNewProject();
    void attachedEditorDefersInitialization();
    void restoresServerAtStartup();
    void opensCachedAccountAtStartup();
    void restoresLocalProjectsAtStartup();
    void reconnectsInBackground();
    void removesServerCookies();
    void handlesEmptyCookieStore();
    void serverSignInStartsWithoutAccountCookies();
    void serverInputAndSignInLayout();
    void showsServerSelectionWhenRestoreUnavailable();
    void localProjectsNavigationAndLandscape();
    void localEditorUsesExistingEditorAndPreservesConflicts();
    void localEditorSyncTeX();
    void editorAppBarActions();
    void editorAppBarMouseClicks();
    void editorSettingsMouseClick();
    void portraitAppBarNavigation();
    void pdfAppBarMouseClick();
    void mouseButtonsFollowNavigationRules();
    void editorSettingsAndZoom();
    void portraitPdfNavigation();
    void settingsPersistAcrossClients();
    void changesServerFromProjects_data();
    void changesServerFromProjects();
    void restoresLastProjectNavigation();
    void projectForwardNavigationRequiresAttachedEditor();
    void attachedEditorSurvivesNavigation();
};

void AutoLoginTests::initTestCase()
{
    qmlRegisterType<LatexHighlighter>("Abedul", 1, 0, "LatexHighlighter");
    qmlRegisterType<PdfGeometry>("Abedul", 1, 0, "PdfGeometry");
    qmlRegisterType<DoubleTapMonitor>("Abedul", 1, 0, "DoubleTapMonitor");
    qmlRegisterType<MouseSelectionMonitor>("Abedul", 1, 0, "MouseSelectionMonitor");
    qmlRegisterType<CompletionKeyFilter>("Abedul", 1, 0, "CompletionKeyFilter");
    qmlRegisterType<OpenRouterClient>("Abedul", 1, 0, "OpenRouterClient");
    qmlRegisterType<WolframAlphaClient>("Abedul", 1, 0, "WolframAlphaClient");
    qmlRegisterType<ReversoClient>("Abedul", 1, 0, "ReversoClient");
    qmlRegisterType<DoiClient>("Abedul", 1, 0, "DoiClient");
}

void AutoLoginTests::doubleTapRespectsClipping()
{
    QQuickWindow window;
    QQuickItem clip(window.contentItem());
    clip.setSize(QSizeF(50, 50));
    clip.setClip(true);
    QQuickItem target(&clip);
    target.setSize(QSizeF(100, 100));
    DoubleTapMonitor monitor;
    monitor.setTarget(&target);
    QSignalSpy spy(&monitor, SIGNAL(doubleTapped(qreal,qreal)));

    QMouseEvent inside(QEvent::MouseButtonDblClick, QPointF(20, 20),
                       Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &inside);
    QCOMPARE(spy.count(), 1);
    QMouseEvent clipped(QEvent::MouseButtonDblClick, QPointF(75, 20),
                        Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &clipped);
    QCOMPARE(spy.count(), 1);
    monitor.setMouseEnabled(false);
    QCoreApplication::sendEvent(&window, &inside);
    QCOMPARE(spy.count(), 1);
}

void AutoLoginTests::mouseSourceDistinguishesSynthesizedEvents()
{
    QQuickWindow window;
    QQuickItem target(window.contentItem());
    target.setSize(QSizeF(100, 100));
    MouseSelectionMonitor monitor;
    monitor.setTarget(&target);
    QSignalSpy observed(&monitor, SIGNAL(inputObserved(QString,int,int,qreal,qreal)));
    const QPointF point(20, 20);
    QMouseEvent touch(QEvent::MouseButtonPress, point, point, point,
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier,
                      Qt::MouseEventSynthesizedByQt);
    QCoreApplication::sendEvent(&window, &touch);
    QVERIFY(!monitor.nativeMouse());
    QMouseEvent press(QEvent::MouseButtonPress, point,
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &press);
    QVERIFY(monitor.nativeMouse());
    QCoreApplication::sendEvent(&window, &touch);
    QVERIFY(!monitor.nativeMouse());
    QCOMPARE(observed.count(), 3);
    QCOMPARE(observed.at(0).at(0).toString(), QStringLiteral("mouse-press"));
    QCOMPARE(observed.at(0).at(1).toInt(), int(Qt::MouseEventSynthesizedByQt));
    QCOMPARE(observed.at(1).at(1).toInt(), int(Qt::MouseEventNotSynthesized));
}

void AutoLoginTests::editorMouseSelectionAndContextMenu()
{
    QTemporaryDir logName;
    QVERIFY(logName.isValid());
    struct DiagnosticDataGuard {
        QString oldOrg = QCoreApplication::organizationName();
        QString oldApp = QCoreApplication::applicationName();
        bool oldTestMode = QStandardPaths::isTestModeEnabled();
        QString path;
        ~DiagnosticDataGuard() {
            if (!path.isEmpty()) {
                QFile::remove(QDir(path).filePath(QStringLiteral("editor-input-diagnostic.log")));
                QFile::remove(QDir(path).filePath(QStringLiteral("editor-input-diagnostic.log.1")));
                QDir().rmdir(path);
            }
            QCoreApplication::setOrganizationName(oldOrg);
            QCoreApplication::setApplicationName(oldApp);
            QStandardPaths::setTestModeEnabled(oldTestMode);
        }
    } diagnosticData;
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName(QStringLiteral("AbedulTest"));
    QCoreApplication::setApplicationName(QFileInfo(logName.path()).fileName());
    diagnosticData.path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    property var editorPage
    readonly property bool editorIsCurrent: pageStack.currentPage === editorPage
    initialPage: Component { Page {} }
    function openEditor() {
        editorPage = pageStack.push(Qt.resolvedUrl("EditorPage.qml"),
                                    { projectId: "test" }, PageStackAction.Immediate)
    }
}
)QML", base);
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(600, 800);
    window.contentItem()->setSize(window.size());
    window.show();
    window.requestActivate();
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    QQuickItem *rootItem = qobject_cast<QQuickItem *>(root.data());
    QVERIFY(rootItem);
    rootItem->setParentItem(window.contentItem());
    rootItem->setSize(window.size());
    QVERIFY(QMetaObject::invokeMethod(root.data(), "openEditor"));
    QObject *page = root->property("editorPage").value<QObject *>();
    QVERIFY(page);
    page->setProperty("initialized", true);
    page->setProperty("started", true);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QObject *monitor = page->findChild<QObject *>(QStringLiteral("editorMouseSelection"));
    QVERIFY(editor && monitor);
    editor->setProperty("text", QStringLiteral("alpha beta gamma"));
    page->setProperty("dirty", false);
    QQuickItem *input = qobject_cast<QQuickItem *>(editor->property("_editor").value<QObject *>());
    QVERIFY(input);
    renderControl.polishItems();
    QTRY_VERIFY(input->height() > 0);
    const QPointF start = input->mapToScene(QPointF(1, input->height() / 2));
    const QPointF end = input->mapToScene(QPointF(qMin(input->width() - 1, qreal(100)),
                                                  input->height() / 2));
    QQmlComponent overlayComponent(&engine);
    overlayComponent.setData("import QtQuick 2.0\n"
                             "Item { property int presses: 0; MouseArea { anchors.fill: parent; "
                             "onPressed: parent.presses++ } }", QUrl());
    QScopedPointer<QObject> overlay(overlayComponent.create());
    QQuickItem *overlayItem = qobject_cast<QQuickItem *>(overlay.data());
    QVERIFY(overlayItem);
    overlayItem->setParentItem(window.contentItem());
    overlayItem->setZ(10000);
    overlayItem->setPosition(start - QPointF(5, 5));
    overlayItem->setSize(QSizeF(30, 30));
    QMouseEvent overlayPress(QEvent::MouseButtonPress, start,
                             Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent overlayRelease(QEvent::MouseButtonRelease, start,
                               Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &overlayPress);
    QCoreApplication::sendEvent(&window, &overlayRelease);
    QCOMPARE(overlay->property("presses").toInt(), 1);
    QVERIFY(editor->property("selectedText").toString().isEmpty());
    overlayItem->setVisible(false);
    QTouchDevice touchDevice;
    touchDevice.setType(QTouchDevice::TouchScreen);
    touchDevice.setCapabilities(QTouchDevice::Position);
    QWindowSystemInterface::registerTouchDevice(&touchDevice);
    QTest::touchEvent(&window, &touchDevice).press(0, start.toPoint(), &window);
    QTest::touchEvent(&window, &touchDevice).move(0, start.toPoint() + QPoint(0, 30), &window);
    QTest::touchEvent(&window, &touchDevice).move(0, start.toPoint() + QPoint(0, 60), &window);
    QTest::touchEvent(&window, &touchDevice).release(0, start.toPoint() + QPoint(0, 60), &window);
    QWindowSystemInterface::unregisterTouchDevice(&touchDevice);
    QVERIFY(monitor->property("enabled").toBool());
    QVERIFY(editor->property("selectedText").toString().isEmpty());
    QTRY_VERIFY(page->property("forwardNavigation").toBool());
    QMouseEvent press(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent move(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &press);
    QVERIFY(monitor->property("enabled").toBool());
    QVERIFY(monitor->property("pressed").toBool());
    QVERIFY(!page->property("backNavigation").toBool());
    QVERIFY(!page->property("forwardNavigation").toBool());
    QCoreApplication::sendEvent(&window, &move);
    QCOMPARE(monitor->property("gesture").toString(), QStringLiteral("select"));
    QCoreApplication::sendEvent(&window, &release);
    QVERIFY(page->property("backNavigation").toBool());
    QVERIFY(page->property("forwardNavigation").toBool());
    QVERIFY(!editor->property("selectedText").toString().isEmpty());
    const QString selected = editor->property("selectedText").toString();
    QMouseEvent rightPress(QEvent::MouseButtonPress, start, Qt::RightButton, Qt::RightButton, Qt::NoModifier);
    QMouseEvent rightRelease(QEvent::MouseButtonRelease, start, Qt::RightButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &rightPress);
    QCoreApplication::sendEvent(&window, &rightRelease);
    QObject *menu = monitor->property("clipboardMenu").value<QObject *>();
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("opened").toBool());
    QCOMPARE(editor->property("selectedText").toString(), selected);
    QQmlListReference menuItems(editor, "menu", &engine);
    QVERIFY(menuItems.isValid());
    QVERIFY(menuItems.count() > 0);
    QVERIFY(QMetaObject::invokeMethod(menuItems.at(0), "clicked"));
    QCOMPARE(QGuiApplication::clipboard()->text(), selected);
    QVERIFY(QMetaObject::invokeMethod(menu, "close"));
    QTRY_VERIFY(!menu->property("opened").toBool());
    QWindowSystemInterface::registerTouchDevice(&touchDevice);
    QTest::touchEvent(&window, &touchDevice).press(0, start.toPoint(), &window);
    QTRY_VERIFY(menu->property("opened").toBool());
    QCOMPARE(editor->property("selectedText").toString(), QStringLiteral("alpha"));
    QTest::touchEvent(&window, &touchDevice).release(0, start.toPoint(), &window);
    QWindowSystemInterface::unregisterTouchDevice(&touchDevice);
    QVERIFY(QMetaObject::invokeMethod(menu, "close"));
    QTRY_VERIFY(!menu->property("opened").toBool());

    QObject *codePane = page->findChild<QObject *>(QStringLiteral("editorCodePane"));
    QVERIFY(codePane);
    editor->setProperty("text", QStringLiteral("alpha beta gamma delta\n").repeated(100));
    page->setProperty("dirty", false);
    editor->setProperty("cursorPosition", 0);
    renderControl.polishItems();
    QCoreApplication::processEvents();
    renderControl.polishItems();
    QVERIFY(codePane->property("contentHeight").toReal() > codePane->property("height").toReal());
    const QPointF touchStart = input->mapToScene(QPointF(1, 15));
    const QPointF touchHorizontal = touchStart + QPointF(100, 0);
    const QPointF touchMultiline = touchHorizontal + QPointF(0, 70);
    const qreal selectionScroll = codePane->property("contentY").toReal();
    QWindowSystemInterface::registerTouchDevice(&touchDevice);
    QTest::touchEvent(&window, &touchDevice).press(0, touchStart.toPoint(), &window);
    QVERIFY(!page->property("backNavigation").toBool());
    QTest::touchEvent(&window, &touchDevice).move(0, touchHorizontal.toPoint(), &window);
    renderControl.polishItems();
    QCOMPARE(monitor->property("gesture").toString(), QStringLiteral("select"));
    QTest::touchEvent(&window, &touchDevice).move(0, touchMultiline.toPoint(), &window);
    renderControl.polishItems();
    QCOMPARE(monitor->property("gesture").toString(), QStringLiteral("select"));
    QVERIFY(editor->property("selectedText").toString().contains(QLatin1Char('\n')));
    QCOMPARE(codePane->property("contentY").toReal(), selectionScroll);
    QVERIFY(root->property("editorIsCurrent").toBool());
    QTest::touchEvent(&window, &touchDevice).release(0, touchMultiline.toPoint(), &window);
    QVERIFY(page->property("backNavigation").toBool());
    QVERIFY(monitor->property("gesture").toString().isEmpty());
    QWindowSystemInterface::unregisterTouchDevice(&touchDevice);

    editor->setProperty("cursorPosition", 0);
    const QPointF scrollStart = input->mapToScene(QPointF(1, 120));
    const qreal scrollBefore = codePane->property("contentY").toReal();
    QMouseEvent scrollPress(QEvent::MouseButtonPress, scrollStart,
                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &scrollPress);
    for (int dy = 20; dy <= 100; dy += 20) {
        QMouseEvent scrollMove(QEvent::MouseMove, scrollStart - QPointF(0, dy),
                               Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &scrollMove);
        QTest::qWait(20);
    }
    QVERIFY(editor->property("selectedText").toString().isEmpty());
    QVERIFY(!page->property("backNavigation").toBool());
    QVERIFY(codePane->property("contentY").toReal() > scrollBefore);
    QMouseEvent scrollHorizontal(QEvent::MouseMove, scrollStart + QPointF(100, -100),
                                 Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &scrollHorizontal);
    QVERIFY(editor->property("selectedText").toString().isEmpty());
    QVERIFY(root->property("editorIsCurrent").toBool());
    QMouseEvent scrollRelease(QEvent::MouseButtonRelease, scrollStart - QPointF(0, 100),
                              Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &scrollRelease);
    QVERIFY(page->property("backNavigation").toBool());
    QVERIFY(QMetaObject::invokeMethod(codePane, "cancelFlick"));
    codePane->setProperty("contentY", 0);
    renderControl.polishItems();

    const QPointF fingerScrollStart = input->mapToScene(QPointF(1, 120));
    QWindowSystemInterface::registerTouchDevice(&touchDevice);
    QTest::touchEvent(&window, &touchDevice).press(0, fingerScrollStart.toPoint(), &window);
    for (int dy = 20; dy <= 100; dy += 20) {
        QTest::touchEvent(&window, &touchDevice).move(
                    0, (fingerScrollStart - QPointF(0, dy)).toPoint(), &window);
        renderControl.polishItems();
        QTest::qWait(20);
    }
    QVERIFY(editor->property("selectedText").toString().isEmpty());
    QVERIFY(codePane->property("contentY").toReal() > 0);
    QVERIFY(!page->property("backNavigation").toBool());
    QTest::touchEvent(&window, &touchDevice).move(
                0, (fingerScrollStart + QPointF(100, -100)).toPoint(), &window);
    renderControl.polishItems();
    QVERIFY(editor->property("selectedText").toString().isEmpty());
    QVERIFY(root->property("editorIsCurrent").toBool());
    QTest::touchEvent(&window, &touchDevice).release(
                0, (fingerScrollStart - QPointF(0, 100)).toPoint(), &window);
    QWindowSystemInterface::unregisterTouchDevice(&touchDevice);
    QVERIFY(page->property("backNavigation").toBool());
    QVERIFY(QMetaObject::invokeMethod(codePane, "cancelFlick"));
    codePane->setProperty("contentY", 0);
    renderControl.polishItems();

    const QPointF diagonalStart = input->mapToScene(QPointF(1, 15));
    QMouseEvent diagonalPress(QEvent::MouseButtonPress, diagonalStart,
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent diagonalMove(QEvent::MouseMove, diagonalStart + QPointF(100, 20),
                             Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent multilineMove(QEvent::MouseMove, diagonalStart + QPointF(100, 70),
                              Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &diagonalPress);
    QCoreApplication::sendEvent(&window, &diagonalMove);
    QCOMPARE(monitor->property("gesture").toString(), QStringLiteral("select"));
    QCoreApplication::sendEvent(&window, &multilineMove);
    QVERIFY(editor->property("selectedText").toString().contains(QLatin1Char('\n')));
    QCOMPARE(codePane->property("contentY").toReal(), qreal(0));
    const QString wheelSelection = editor->property("selectedText").toString();
    QWheelEvent wheel(diagonalStart + QPointF(100, 70), -120, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &wheel);
    QTRY_VERIFY(codePane->property("contentY").toReal() > 0);
    QCOMPARE(editor->property("selectedText").toString(), wheelSelection);
    QCOMPARE(monitor->property("gesture").toString(), QStringLiteral("select"));
    MouseSelectionMonitor *source = editor->findChild<MouseSelectionMonitor *>();
    QVERIFY(source);
    source->cancelContact();
    QVERIFY(!monitor->property("pressed").toBool());
    QVERIFY(monitor->property("gesture").toString().isEmpty());
    QVERIFY(page->property("backNavigation").toBool());
    QVERIFY(page->property("forwardNavigation").toBool());
    QMouseEvent diagonalRelease(QEvent::MouseButtonRelease, diagonalStart + QPointF(100, 70),
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &diagonalRelease);
    QVERIFY(QMetaObject::invokeMethod(codePane, "cancelFlick"));
    codePane->setProperty("contentY", 0);
    renderControl.polishItems();
    QWindowSystemInterface::registerTouchDevice(&touchDevice);
    QTest::touchEvent(&window, &touchDevice).press(0, diagonalStart.toPoint(), &window);
    QTest::touchEvent(&window, &touchDevice).move(
                0, (diagonalStart + QPointF(100, 20)).toPoint(), &window);
    renderControl.polishItems();
    QVERIFY(monitor->property("pressed").toBool());
    QWindowSystemInterface::handleTouchCancelEvent(&window, &touchDevice);
    QCoreApplication::processEvents();
    QWindowSystemInterface::unregisterTouchDevice(&touchDevice);
    QVERIFY(!monitor->property("pressed").toBool());
    QVERIFY(page->property("backNavigation").toBool());
    QVERIFY(page->property("forwardNavigation").toBool());
    QCoreApplication::sendEvent(&window, &diagonalPress);
    QCoreApplication::sendEvent(&window, &diagonalMove);
    QVERIFY(monitor->property("pressed").toBool());
    QVERIFY(!page->property("backNavigation").toBool());
    page->setProperty("orientation", Qt::LandscapeOrientation);
    QVERIFY(!monitor->property("pressed").toBool());
    QVERIFY(page->property("backNavigation").toBool());
    QVERIFY(page->property("forwardNavigation").toBool());
    QQuickItem *selectionItem = qobject_cast<QQuickItem *>(monitor);
    QVERIFY(selectionItem);
    renderControl.polishItems();
    QRectF touchCaret;
    QRectF mouseCaret;
    const int tapIndex = 5;
    QVERIFY(QMetaObject::invokeMethod(input, "positionToRectangle", Q_RETURN_ARG(QRectF, touchCaret),
                                      Q_ARG(int, 1)));
    QVERIFY(QMetaObject::invokeMethod(input, "positionToRectangle", Q_RETURN_ARG(QRectF, mouseCaret),
                                      Q_ARG(int, tapIndex)));
    QVERIFY(mouseCaret.x() > touchCaret.x());
    const QPointF textPoint = mouseCaret.center();
    QPointF selectionPoint = input->mapToItem(selectionItem, textPoint);
    QVariant originalPosition;
    QVERIFY(QMetaObject::invokeMethod(monitor, "positionAt", Q_RETURN_ARG(QVariant, originalPosition),
                                      Q_ARG(QVariant, selectionPoint.x()), Q_ARG(QVariant, selectionPoint.y())));
    selectionItem->setX(selectionItem->x() + mouseCaret.x() - touchCaret.x());
    selectionPoint = input->mapToItem(selectionItem, textPoint);
    QVariant shiftedPosition;
    QVERIFY(QMetaObject::invokeMethod(monitor, "positionAt", Q_RETURN_ARG(QVariant, shiftedPosition),
                                      Q_ARG(QVariant, selectionPoint.x()), Q_ARG(QVariant, selectionPoint.y())));
    QCOMPARE(shiftedPosition, originalPosition);

    const auto positionAtEditorPoint = [&](const QPointF &point) {
        int position = -1;
        const qreal x = qBound(qreal(0), point.x(), input->width() - 1);
        const qreal y = qBound(qreal(0), point.y(), input->height() - 1);
        QMetaObject::invokeMethod(input, "positionAt", Q_RETURN_ARG(int, position),
                                  Q_ARG(qreal, x), Q_ARG(qreal, y));
        return position;
    };
    const auto areaPointer = [&]() {
        return QPointF(monitor->property("mouseX").toReal(), monitor->property("mouseY").toReal());
    };
    const auto positionAtMouse = [&]() {
        return positionAtEditorPoint(selectionItem->mapToItem(input, areaPointer()));
    };
    RelativePointerTracker *tracker = source->findChild<RelativePointerTracker *>();
    QVERIFY(tracker);
    QWindowSystemInterface::registerTouchDevice(&touchDevice);
    const auto tapThroughTouch = [&](bool fromMouse) {
        editor->setProperty("cursorPosition", 0);
        renderControl.polishItems();
        const QPoint tap = input->mapToScene(textPoint).toPoint();
        QTest::touchEvent(&window, &touchDevice).press(0, tap, &window);
        const bool usesTouchCoordinates = monitor->property("directTouchCoordinates").toBool();
        const int anchorPosition = monitor->property("anchorPosition").toInt();
        const int expected = fromMouse ? positionAtMouse() : tapIndex;
        const int unmappedPosition = positionAtEditorPoint(areaPointer());
        QTest::touchEvent(&window, &touchDevice).release(0, tap, &window);
        QCOMPARE(usesTouchCoordinates, !fromMouse);
        QVERIFY(expected >= 0 && expected != unmappedPosition);
        QCOMPARE(anchorPosition, expected);
        QCOMPARE(editor->property("cursorPosition").toInt(), fromMouse ? positionAtMouse() : tapIndex);
    };
    tapThroughTouch(false);

    QElapsedTimer clock;
    clock.start();
    tracker->leftPressed(clock.msecsSinceReference());
    tapThroughTouch(true);
    tapThroughTouch(false);

    clock.start();
    tracker->leftPressed(clock.msecsSinceReference() - 1000);
    tapThroughTouch(false);
    QWindowSystemInterface::unregisterTouchDevice(&touchDevice);

    const QPoint tap = input->mapToScene(textPoint).toPoint();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, tap);
    QVERIFY(!monitor->property("directTouchCoordinates").toBool());
    const int mousePosition = positionAtMouse();
    QVERIFY(mousePosition >= 0);
    QCOMPARE(monitor->property("anchorPosition").toInt(), mousePosition);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, tap);
    QCOMPARE(editor->property("cursorPosition").toInt(), positionAtMouse());

    QFile log(QDir(diagnosticData.path).filePath(QStringLiteral("editor-input-diagnostic.log")));
    QVERIFY(log.open(QIODevice::ReadOnly));
    const QByteArray records = log.readAll();
    log.close();
    QVERIFY(records.contains("input=touch-begin"));
    QVERIFY(records.contains("deviceNameHash="));
    QVERIFY(records.contains("pointFlags="));
    QVERIFY(records.contains("pressure="));
    QVERIFY(records.contains("input=mouse-press source=0"));
    QVERIFY(records.contains("area-pressed button=1 accepted=true"));
    QVERIFY(records.contains("pageStarted=true"));
    QVERIFY(!records.contains("alpha beta gamma"));
    for (int i = 0; i < 200; ++i)
        source->recordDiagnostic(QString(400, QLatin1Char('x')));
    source->recordDiagnostic(QStringLiteral("last-record"));
    QVERIFY(log.open(QIODevice::ReadOnly));
    QVERIFY(log.size() <= 64 * 1024);
    QVERIFY(log.readAll().contains("last-record"));
    QFile previousLog(log.fileName() + QStringLiteral(".1"));
    QVERIFY(previousLog.open(QIODevice::ReadOnly));
    QVERIFY(previousLog.size() <= 64 * 1024);
}

void AutoLoginTests::editorDirectionalGestureFollowsPageRotation()
{
    struct TestModeGuard {
        bool old = QStandardPaths::isTestModeEnabled();
        ~TestModeGuard() { QStandardPaths::setTestModeEnabled(old); }
    } testMode;
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    property var editorPage
    initialPage: Component { Page {} }
    function openEditor() {
        editorPage = pageStack.push(Qt.resolvedUrl("EditorPage.qml"),
                                    { projectId: "test" }, PageStackAction.Immediate)
    }
}
)QML", QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH)));
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(800, 800);
    window.contentItem()->setSize(window.size());
    window.show();
    window.requestActivate();
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    QQuickItem *rootItem = qobject_cast<QQuickItem *>(root.data());
    QVERIFY(rootItem);
    rootItem->setParentItem(window.contentItem());
    rootItem->setSize(window.size());
    QVERIFY(QMetaObject::invokeMethod(root.data(), "openEditor"));
    QQuickItem *page = qobject_cast<QQuickItem *>(root->property("editorPage").value<QObject *>());
    QVERIFY(page);
    page->setProperty("initialized", true);
    page->setProperty("started", true);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QObject *area = page->findChild<QObject *>(QStringLiteral("editorMouseSelection"));
    QObject *codePane = page->findChild<QObject *>(QStringLiteral("editorCodePane"));
    QVERIFY(editor && area && codePane);
    MouseSelectionMonitor *monitor = editor->findChild<MouseSelectionMonitor *>();
    QVERIFY(monitor);
    QQuickItem *input = qobject_cast<QQuickItem *>(editor->property("_editor").value<QObject *>());
    QVERIFY(input);
    const QString line = QStringLiteral("alpha beta gamma delta\n");
    editor->setProperty("text", line.repeated(100));
    page->setProperty("dirty", false);
    QTouchDevice touchDevice;
    touchDevice.setType(QTouchDevice::TouchScreen);
    touchDevice.setCapabilities(QTouchDevice::Position);
    QWindowSystemInterface::registerTouchDevice(&touchDevice);

    const auto reset = [&]() {
        QVERIFY(QMetaObject::invokeMethod(codePane, "cancelFlick"));
        QTest::qWait(500);
        QVERIFY(QMetaObject::invokeMethod(codePane, "cancelFlick"));
        codePane->setProperty("contentY", 0);
        editor->setProperty("cursorPosition", 0);
        renderControl.polishItems();
        QTest::qWait(100);
        renderControl.polishItems();
        QTRY_COMPARE(codePane->property("contentY").toReal(), 0.0);
    };
    const auto scene = [&](const QPointF &local) { return input->mapToScene(local).toPoint(); };

    // Reproduce Silica Page's final orientation state (Page.qml 'Transposed' + orientationState):
    // the centred page gets Screen.angleBetween() rotation and swapped dimensions, while
    // QWindow, QTouchEvent and QMouseEvent coordinates stay unrotated (as in the device log).
    // Setting ApplicationWindow.deviceOrientation itself crashes on the headless minimal QPA.
    const qreal portraitWidth = page->width();
    const qreal portraitHeight = page->height();
    const auto orientPage = [&](int orientation, int rotation) {
        page->setProperty("orientation", orientation);
        page->setRotation(rotation);
        page->setWidth(rotation % 180 ? portraitHeight : portraitWidth);
        page->setHeight(rotation % 180 ? portraitWidth : portraitHeight);
        renderControl.polishItems();
        QCOMPARE(int(qRound(page->rotation())) % 360, rotation);
    };
    const struct { int orientation; int rotation; } orientations[] = {
        { Qt::PortraitOrientation, 0 },
        { Qt::LandscapeOrientation, 90 },
        { Qt::InvertedLandscapeOrientation, 270 },
        { Qt::InvertedPortraitOrientation, 180 },
        { Qt::PortraitOrientation, 0 }
    };
    for (const auto &entry : orientations) {
        const int rotation = entry.rotation;
        orientPage(entry.orientation, rotation);
        reset();
        const QString context = QStringLiteral("orientation %1 rotation %2")
                .arg(entry.orientation).arg(rotation);

        // Visually horizontal with a small vertical component: must select, then extend across lines.
        const QPointF start(1, 15);
        const QPoint sceneStart = scene(start);
        const QPoint sceneDiagonal = scene(start + QPointF(100, 20));
        if (rotation % 180)
            QVERIFY2(qAbs(sceneDiagonal.y() - sceneStart.y()) > qAbs(sceneDiagonal.x() - sceneStart.x()),
                     qPrintable(context));
        const qreal selectionScroll = codePane->property("contentY").toReal();
        QTest::touchEvent(&window, &touchDevice).press(0, sceneStart, &window);
        QVERIFY2(monitor->contactActive(), qPrintable(context));
        QVERIFY2(!page->property("backNavigation").toBool(), qPrintable(context));
        QTest::touchEvent(&window, &touchDevice).move(0, sceneDiagonal, &window);
        renderControl.polishItems();
        QCOMPARE(monitor->dragDirection(), QStringLiteral("select"));
        QCOMPARE(area->property("gesture").toString(), QStringLiteral("select"));
        QTest::touchEvent(&window, &touchDevice).move(0, scene(start + QPointF(100, 70)), &window);
        renderControl.polishItems();
        QVERIFY2(editor->property("selectedText").toString().contains(QLatin1Char('\n')),
                 qPrintable(context));
        QCOMPARE(codePane->property("contentY").toReal(), selectionScroll);
        QTest::touchEvent(&window, &touchDevice).release(0, scene(start + QPointF(100, 70)), &window);
        QVERIFY2(page->property("backNavigation").toBool(), qPrintable(context));
        reset();

        // Visually vertical with a small horizontal component: must scroll, never select.
        const QPointF scrollStart(10, 200);
        QTest::touchEvent(&window, &touchDevice).press(0, scene(scrollStart), &window);
        QTest::touchEvent(&window, &touchDevice).move(0, scene(scrollStart + QPointF(15, -40)), &window);
        renderControl.polishItems();
        QCOMPARE(monitor->dragDirection(), QStringLiteral("scroll"));
        for (int dy = 60; dy <= 120; dy += 20) {
            QTest::touchEvent(&window, &touchDevice).move(
                        0, scene(scrollStart + QPointF(15, -dy)), &window);
            renderControl.polishItems();
        }
        QVERIFY2(editor->property("selectedText").toString().isEmpty(), qPrintable(context));
        QTest::touchEvent(&window, &touchDevice).release(0, scene(scrollStart + QPointF(15, -120)),
                                                         &window);
        QVERIFY2(!monitor->contactActive(), qPrintable(context));
        reset();
    }
    orientPage(Qt::LandscapeOrientation, 90);
    reset();
    const int tapIndex = 10 * line.size() + 5;
    QRectF caret;
    QVERIFY(QMetaObject::invokeMethod(input, "positionToRectangle", Q_RETURN_ARG(QRectF, caret),
                                      Q_ARG(int, tapIndex)));
    auto *viewport = qobject_cast<QQuickItem *>(codePane);
    QVERIFY(viewport);
    codePane->setProperty("contentY", caret.y() - caret.height() * 4);
    renderControl.polishItems();
    QVERIFY(codePane->property("contentY").toReal() > 0);
    const QPoint tap = scene(caret.center());
    QVERIFY(viewport->contains(viewport->mapFromScene(tap)));
    QTest::touchEvent(&window, &touchDevice).press(0, tap, &window);
    const int anchorPosition = area->property("anchorPosition").toInt();
    codePane->setProperty("contentY", codePane->property("contentY").toReal() + caret.height() * 2);
    renderControl.polishItems();
    const bool textMoved = scene(caret.center()) != tap;
    QTest::touchEvent(&window, &touchDevice).release(0, tap, &window);
    QWindowSystemInterface::unregisterTouchDevice(&touchDevice);
    QCOMPARE(anchorPosition, tapIndex);
    QVERIFY(textMoved);
    QCOMPARE(editor->property("cursorPosition").toInt(), tapIndex);

    // Native mouse events use the same unrotated window coordinates.
    reset();
    const QPointF mouseStart = input->mapToScene(QPointF(1, 15));
    QMouseEvent press(QEvent::MouseButtonPress, mouseStart, Qt::LeftButton, Qt::LeftButton,
                      Qt::NoModifier);
    QMouseEvent move(QEvent::MouseMove, input->mapToScene(QPointF(100, 20)), Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, input->mapToScene(QPointF(100, 20)),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &press);
    QCoreApplication::sendEvent(&window, &move);
    QCOMPARE(monitor->dragDirection(), QStringLiteral("select"));
    QCoreApplication::sendEvent(&window, &release);
    QVERIFY(!editor->property("selectedText").toString().isEmpty());
}

void AutoLoginTests::editorPaneDividerMouseDrag()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    client.twoPaneLayout = true;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    property var editorPage
    property var stack: pageStack
    property color accentColor: Theme.highlightColor
    initialPage: Component { Page {} }
    Component { id: otherPage; Page {} }
    function openEditor() {
        editorPage = pageStack.push(Qt.resolvedUrl("EditorPage.qml"),
                                    { projectId: "test" }, PageStackAction.Immediate)
    }
    function pushOther() { pageStack.push(otherPage, {}, PageStackAction.Immediate) }
    function back() { pageStack.navigateBack(PageStackAction.Immediate) }
}
)QML", base);
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(1000, 600);
    window.contentItem()->setSize(window.size());
    window.show();
    window.requestActivate();
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    QQuickItem *rootItem = qobject_cast<QQuickItem *>(root.data());
    QVERIFY(rootItem);
    rootItem->setParentItem(window.contentItem());
    rootItem->setSize(window.size());
    QVERIFY(QMetaObject::invokeMethod(root.data(), "openEditor"));
    QObject *page = root->property("editorPage").value<QObject *>();
    QObject *stack = root->property("stack").value<QObject *>();
    QVERIFY(page && stack);
    page->setProperty("initialized", true);
    page->setProperty("started", true);
    QQuickItem *panes = page->findChild<QQuickItem *>(QStringLiteral("editorPanes"));
    QQuickItem *divider = page->findChild<QQuickItem *>(QStringLiteral("paneDivider"));
    QQuickItem *strip = page->findChild<QQuickItem *>(QStringLiteral("paneDividerStrip"));
    QQuickItem *editorPane = page->findChild<QQuickItem *>(QStringLiteral("editorCodePane"));
    QQuickItem *pdfPane = page->findChild<QQuickItem *>(QStringLiteral("editorPdfPane"));
    QVERIFY(panes && divider && strip && editorPane && pdfPane);
    renderControl.polishItems();
    QTRY_VERIFY(page->property("backNavigation").toBool());
    QCOMPARE(stack->property("currentPage").value<QObject *>(), page);
    QCOMPARE(strip->width(), divider->width() * 0.75);
    const QColor normalColor = strip->property("color").value<QColor>();
    QQuickItem *gripRow = findVisualItem(strip, QStringLiteral("paneDividerGripRow"));
    QVERIFY(gripRow);
    QList<QQuickItem *> grips;
    for (QQuickItem *child : gripRow->childItems()) {
        if (child->objectName() == QStringLiteral("paneDividerGrip"))
            grips.append(child);
    }
    QCOMPARE(grips.size(), 2);
    for (QQuickItem *grip : grips)
        QCOMPARE(grip->property("radius").toReal(), grip->width() / 2);
    QCOMPARE(gripRow->x() + gripRow->width() / 2, strip->width() / 2);
    auto contrast = [](const QColor &first, const QColor &second) {
        auto luminance = [](const QColor &color) {
            auto channel = [](qreal value) {
                return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
            };
            return 0.2126 * channel(color.redF()) + 0.7152 * channel(color.greenF())
                    + 0.0722 * channel(color.blueF());
        };
        const qreal a = luminance(first), b = luminance(second);
        return (qMax(a, b) + 0.05) / (qMin(a, b) + 0.05);
    };
    for (QQuickItem *grip : grips)
        QVERIFY(contrast(normalColor, grip->property("color").value<QColor>()) >= 4.5);
    for (bool pdfOnLeft : {false, true}) {
        client.pdfOnLeft = pdfOnLeft;
        emit client.pdfOnLeftChanged();
        panes->setProperty("splitFraction", 0.5);
        QCoreApplication::processEvents();
        QVERIFY(divider->isVisible());
        const qreal editorWidth = editorPane->width();
        const qreal pdfWidth = pdfPane->width();
        const QPointF start = divider->mapToScene(QPointF(divider->width() / 2, divider->height() / 2));
        const QPointF end = start + QPointF(100, 0);
        QMouseEvent press(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent move(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &press);
        QVERIFY(divider->property("pressed").toBool());
        QCOMPARE(strip->property("color").value<QColor>(), root->property("accentColor").value<QColor>());
        for (QQuickItem *grip : grips)
            QVERIFY(contrast(strip->property("color").value<QColor>(), grip->property("color").value<QColor>()) >= 4.5);
        QVERIFY(!page->property("backNavigation").toBool());
        QVERIFY(!stack->property("backNavigation").toBool());
        QVERIFY(!stack->property("forwardNavigation").toBool());
        QCoreApplication::sendEvent(&window, &move);
        QCOMPARE(stack->property("currentPage").value<QObject *>(), page);
        QCoreApplication::sendEvent(&window, &release);
        QCOMPARE(strip->property("color").value<QColor>(), normalColor);
        QVERIFY(page->property("backNavigation").toBool());
        QVERIFY(stack->property("backNavigation").toBool());
        QVERIFY(panes->property("splitFraction").toReal() > 0.5);
        if (pdfOnLeft) {
            QVERIFY(pdfPane->width() > pdfWidth);
            QVERIFY(editorPane->width() < editorWidth);
        } else {
            QVERIFY(editorPane->width() > editorWidth);
            QVERIFY(pdfPane->width() < pdfWidth);
        }
        const QPointF boundStart = divider->mapToScene(QPointF(divider->width() / 2, divider->height() / 2));
        const QPointF boundEnd = boundStart - QPointF(2000, 0);
        QMouseEvent boundPress(QEvent::MouseButtonPress, boundStart, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent boundMove(QEvent::MouseMove, boundEnd, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent boundRelease(QEvent::MouseButtonRelease, boundEnd, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &boundPress);
        QCoreApplication::sendEvent(&window, &boundMove);
        QCoreApplication::sendEvent(&window, &boundRelease);
        QVERIFY(editorPane->width() >= panes->property("minimumPaneWidth").toReal());
        QVERIFY(pdfPane->width() >= panes->property("minimumPaneWidth").toReal());
    }
    panes->setProperty("splitFraction", 0.5);
    QTouchDevice touchDevice;
    touchDevice.setType(QTouchDevice::TouchScreen);
    touchDevice.setCapabilities(QTouchDevice::Position);
    QWindowSystemInterface::registerTouchDevice(&touchDevice);
    const QPoint touchStart = divider->mapToScene(QPointF(divider->width() / 2, divider->height() / 2)).toPoint();
    const QPoint touchEnd = touchStart + QPoint(100, 0);
    const qreal touchEditorWidth = editorPane->width();
    const qreal touchPdfWidth = pdfPane->width();
    QTest::touchEvent(&window, &touchDevice).press(0, touchStart, &window);
    QVERIFY(divider->property("pressed").toBool());
    QVERIFY(!stack->property("backNavigation").toBool());
    QTest::touchEvent(&window, &touchDevice).move(0, touchEnd, &window);
    QCOMPARE(stack->property("currentPage").value<QObject *>(), page);
    QTest::touchEvent(&window, &touchDevice).release(0, touchEnd, &window);
    QWindowSystemInterface::unregisterTouchDevice(&touchDevice);
    QVERIFY(stack->property("backNavigation").toBool());
    QVERIFY(editorPane->width() < touchEditorWidth);
    QVERIFY(pdfPane->width() > touchPdfWidth);

    QPointF start = divider->mapToScene(QPointF(divider->width() / 2, divider->height() / 2));
    QMouseEvent press(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &press);
    QVERIFY(divider->property("pressed").toBool());
    divider->ungrabMouse();
    QVERIFY(!divider->property("pressed").toBool());
    QCOMPARE(strip->property("color").value<QColor>(), normalColor);
    QVERIFY(stack->property("backNavigation").toBool());

    QCoreApplication::sendEvent(&window, &press);
    QVERIFY(divider->property("pressed").toBool());
    rootItem->setSize(QSizeF(600, 1000));
    QTRY_VERIFY(!divider->isVisible());
    QVERIFY(!divider->property("pressed").toBool());
    QVERIFY(stack->property("backNavigation").toBool());
    rootItem->setSize(QSizeF(1000, 600));
    QTRY_VERIFY(divider->isVisible());

    start = divider->mapToScene(QPointF(divider->width() / 2, divider->height() / 2));
    QMouseEvent lastPress(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &lastPress);
    QVERIFY(divider->property("pressed").toBool());
    QVERIFY(QMetaObject::invokeMethod(root.data(), "pushOther"));
    QTRY_VERIFY(!divider->property("pressed").toBool());
    QVERIFY(page->property("backNavigation").toBool());
    QVERIFY(QMetaObject::invokeMethod(root.data(), "back"));
    QTRY_COMPARE(stack->property("currentPage").value<QObject *>(), page);
    QVERIFY(stack->property("backNavigation").toBool());
}

void AutoLoginTests::loadsPdfGeometry()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = QDir(directory.path()).filePath(QStringLiteral("geometry.pdf"));
    {
        QPdfWriter writer(path);
        QPainter painter(&writer);
        QVERIFY(painter.isActive());
        painter.drawText(100, 100, QStringLiteral("Geometry"));
    }
    PdfGeometry geometry;
    geometry.setPath(path);
    QTRY_VERIFY(geometry.ready() || !geometry.error().isEmpty());
    QVERIFY2(geometry.ready(), qPrintable(geometry.error()));
    const QVariantMap page = geometry.page(0);
    QVERIFY(page.value(QStringLiteral("width")).toDouble() > 0);
    QVERIFY(page.value(QStringLiteral("height")).toDouble() > 0);
    QCOMPARE(page.value(QStringLiteral("rotation")).toInt(), 0);
    QVERIFY(page.value(QStringLiteral("supported")).toBool());
}

void AutoLoginTests::automaticLoginOnlyAfterSuccessfulProjectLoad()
{
    QTemporaryDir settingsDirectory;
    QVERIFY(settingsDirectory.isValid());
    const QSettings::Format originalFormat = QSettings::defaultFormat();
    const QString originalOrganization = QCoreApplication::organizationName();
    const QString originalApplication = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("AbedulTest"));
    QCoreApplication::setApplicationName(QStringLiteral("AutoLogin"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDirectory.path());
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH)));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> controller(component.create());
    QVERIFY2(controller, qPrintable(component.errorString()));

    OverleafClient client;
    QVERIFY(client.setServer(QStringLiteral("https://www.overleaf.com")));
    FakeWebView browser;
    controller->setProperty("client", QVariant::fromValue(static_cast<QObject *>(&client)));
    controller->setProperty("webView", QVariant::fromValue(static_cast<QObject *>(&browser)));
    QSignalSpy requests(controller.data(), SIGNAL(loginRequested()));
    QSignalSpy signIn(controller.data(), SIGNAL(signInRequired()));
    QSignalSpy failures(controller.data(), SIGNAL(loadFailed(int)));
    QCoreApplication::processEvents();

    browser.start(QUrl(QStringLiteral("https://www.overleaf.com/login")));
    browser.finish(500);
    QVERIFY(client.rememberedServer().isEmpty());
    browser.start(QUrl(QStringLiteral("https://www.overleaf.com.example.org/login")));
    browser.finish(200);
    QVERIFY(client.rememberedServer().isEmpty());
    browser.start(QUrl(QStringLiteral("https://www.overleaf.com/login")));
    browser.finish(200);
    QVERIFY(client.rememberedServer().isEmpty());
    QTest::qWait(350);
    QCOMPARE(requests.count(), 0);
    QCOMPARE(signIn.count(), 1);

    browser.start(QUrl(QStringLiteral("https://www.overleaf.com/project")));
    browser.finish(500);
    QTest::qWait(350);
    QCOMPARE(requests.count(), 0);
    QCOMPARE(failures.count(), 2);
    QCOMPARE(failures.at(1).at(0).toInt(), 500);

    browser.start(QUrl(QStringLiteral("https://www.overleaf.com.example.org/project")));
    browser.finish(200);
    QTest::qWait(350);
    QCOMPARE(requests.count(), 0);

    browser.start(QUrl(QStringLiteral("https://www.overleaf.com/project")));
    browser.finish(200);
    QTRY_COMPARE(requests.count(), 1);
    emit browser.loadFinished(200);
    QTest::qWait(350);
    QCOMPARE(requests.count(), 1);

    browser.start(QUrl(QStringLiteral("https://www.overleaf.com/login")));
    browser.finish(200);
    browser.start(QUrl(QStringLiteral("https://www.overleaf.com/project")));
    browser.finish(200, true);
    QTRY_COMPARE(requests.count(), 2);
    QSettings::setDefaultFormat(originalFormat);
    QCoreApplication::setOrganizationName(originalOrganization);
    QCoreApplication::setApplicationName(originalApplication);
}

void AutoLoginTests::interfaceComponentsLoad()
{
    QQmlEngine engine;
    const QUrl autoLoginUrl = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    const QStringList pages = {QStringLiteral("EditorPage.qml"), QStringLiteral("ProjectsPage.qml"),
                               QStringLiteral("CoverPage.qml"), QStringLiteral("OpenCachedPdf.qml"),
                               QStringLiteral("LoginPage.qml"), QStringLiteral("SettingsPage.qml"),
                               QStringLiteral("ProjectFilesPage.qml"), QStringLiteral("ProjectCollaborationPage.qml"),
                               QStringLiteral("CompileRootPage.qml"), QStringLiteral("AiAssistantPopup.qml"),
                               QStringLiteral("OpenRouterLoginPage.qml")};
    for (const QString &page : pages) {
        QQmlComponent component(&engine, autoLoginUrl.resolved(QUrl(page)));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    }
    QQmlComponent window(&engine, autoLoginUrl.resolved(QUrl(QStringLiteral("../OverleafClient.qml"))));
    QVERIFY2(window.isReady(), qPrintable(window.errorString()));
}

void AutoLoginTests::aiGenerationSupportsLandscapeAndPreview()
{
    FakeAiProvider provider;
    FakeAiEditor editor;
    FakePageStack stack;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("fakeAi"), &provider);
    engine.rootContext()->setContextProperty(QStringLiteral("fakeEditor"), &editor);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick 2.0
        import "." as Pages
        Item {
            width: 1024; height: 600
            Pages.AiAssistantPopup { client: fakeAi; editorPage: fakeEditor }
        }
    )", base.resolved(QUrl(QStringLiteral("AiPageTest.qml"))));
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem *host = qobject_cast<QQuickItem *>(object.data());
    QQuickItem *page = object->findChild<QQuickItem *>(QStringLiteral("aiGeneratorPopup"));
    QVERIFY(host && page);
    QVERIFY(QMetaObject::invokeMethod(page, "open"));
    auto *prompt = page->findChild<QQuickItem *>(QStringLiteral("aiPrompt"));
    auto *generate = page->findChild<QQuickItem *>(QStringLiteral("aiGenerate"));
    auto *preview = page->findChild<QQuickItem *>(QStringLiteral("aiGeneratedText"));
    auto *original = page->findChild<QQuickItem *>(QStringLiteral("aiOriginalText"));
    auto *insert = page->findChild<QQuickItem *>(QStringLiteral("aiInsert"));
    auto *scroll = page->findChild<QQuickItem *>(QStringLiteral("aiGeneratorFlickable"));
    QVERIFY(prompt && generate && original && preview && insert && scroll);
    for (const QSizeF size : {QSizeF(1024, 600), QSizeF(600, 1024)}) {
        host->setSize(size);
        QCoreApplication::processEvents();
        QVERIFY(page->width() <= size.width() && page->height() <= size.height());
        QVERIFY(scroll->width() <= page->width());
        QTRY_COMPARE(prompt->width(), scroll->width());
        QVERIFY(generate->width() <= scroll->width());
    }
    prompt->setProperty("text", QStringLiteral("Make a table"));
    void *mouseEvent = nullptr;
    QVERIFY(QMetaObject::invokeMethod(generate, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(provider.prompt, QStringLiteral("Make a table"));
    QCOMPARE(provider.context, editor.text);
    emit provider.resultReady(QStringLiteral(
        "{\"action\":\"replace\",\"old_text\":\"selection\",\"new_text\":\"\\\\begin{tabular}{c}\"}"));
    QTRY_COMPARE(original->property("text").toString(), QStringLiteral("selection"));
    QTRY_COMPARE(preview->property("text").toString(), QStringLiteral("\\begin{tabular}{c}"));
    for (const QSizeF size : {QSizeF(1024, 600), QSizeF(600, 1024)}) {
        host->setSize(size);
        QCoreApplication::processEvents();
        QVERIFY(page->width() <= size.width() && page->height() <= size.height());
        QVERIFY(original->x() >= 0 && original->x() + original->width() <= scroll->width());
        QVERIFY(preview->x() >= 0 && preview->x() + preview->width() <= scroll->width());
        QVERIFY(insert->width() <= scroll->width());
    }
    QVERIFY(editor.inserted.isEmpty());
    editor.text.append(QStringLiteral(" changed"));
    QVERIFY(QMetaObject::invokeMethod(insert, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(editor.inserted.isEmpty());
    QCOMPARE(stack.pops, 0);
    QVERIFY(!page->property("insertError").toString().isEmpty());
    editor.text = QStringLiteral("Before selection after");
    QVERIFY(QMetaObject::invokeMethod(insert, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(editor.inserted, QStringLiteral("\\begin{tabular}{c}"));
    QCOMPARE(editor.start, 7);
    QCOMPARE(editor.end, 16);
    QCOMPARE(stack.pops, 0);
    QVERIFY(!page->isVisible());

    editor.text = QStringLiteral("same text and same text");
    QVERIFY(QMetaObject::invokeMethod(page, "open"));
    prompt->setProperty("text", QStringLiteral("Make a table"));
    QVERIFY(QMetaObject::invokeMethod(generate, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    emit provider.resultReady(QStringLiteral("{\"action\":\"replace\",\"old_text\":\"same\",\"new_text\":\"other\"}"));
    QVERIFY(!page->property("proposalReady").toBool());
    QVERIFY(!page->property("insertError").toString().isEmpty());
    emit provider.resultReady(QStringLiteral("{\"action\":\"replace\",\"old_text\":\"missing\",\"new_text\":\"other\"}"));
    QVERIFY(!page->property("proposalReady").toBool());
    emit provider.resultReady(QStringLiteral("not JSON"));
    QVERIFY(!page->property("proposalReady").toBool());

    editor.text = QStringLiteral("Before selection after");
    QVERIFY(QMetaObject::invokeMethod(generate, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    emit provider.resultReady(QStringLiteral("```json\n{\"action\":\"replace\",\"old_text\":\"selection\",\"new_text\":\"\"}\n```"));
    QVERIFY(page->property("proposalReady").toBool());
    QVERIFY(QMetaObject::invokeMethod(insert, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(editor.applications, 2);
    QCOMPARE(editor.start, 7);
    QCOMPARE(editor.end, 16);
    QVERIFY(editor.inserted.isEmpty());

    QVERIFY(QMetaObject::invokeMethod(page, "open"));
    prompt->setProperty("text", QStringLiteral("Make a table"));
    QVERIFY(QMetaObject::invokeMethod(generate, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    emit provider.resultReady(QStringLiteral("{\"action\":\"insert\",\"new_text\":\"new code\"}"));
    QVERIFY(page->property("proposalReady").toBool());
    QVERIFY(QMetaObject::invokeMethod(insert, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(editor.start, 2);
    QCOMPARE(editor.end, 2);
    QCOMPARE(editor.inserted, QStringLiteral("new code"));
    QVERIFY(QMetaObject::invokeMethod(page, "open"));
    prompt->setProperty("text", QStringLiteral("Another request"));
    provider.busy = true;
    emit provider.changed();
    QVERIFY(QMetaObject::invokeMethod(page, "close"));
    QCOMPARE(provider.cancellations, 1);
    emit provider.resultReady(QStringLiteral("{\"action\":\"insert\",\"new_text\":\"late\"}"));
    QVERIFY(QMetaObject::invokeMethod(page, "open"));
    QVERIFY(prompt->property("text").toString().isEmpty());
    QVERIFY(!page->property("proposalReady").toBool());
}

void AutoLoginTests::sciHubAddressAndSearch()
{
    IsolatedAiSettings settings;
    OverleafClient client;
    QCOMPARE(client.sciHubAddress(), QStringLiteral("https://sci-hub.ru"));
    QVERIFY(client.setSciHubAddress(QStringLiteral("https://example.test/mirror/")));
    QCOMPARE(client.sciHubAddress(), QStringLiteral("https://example.test/mirror"));
    QCOMPARE(client.sciHubSearchUrl(QStringLiteral("10.1234/abc?x=1")).toEncoded(),
             QByteArray("https://example.test/mirror/10.1234%2Fabc%3Fx%3D1"));
    QVERIFY(!client.setSciHubAddress(QStringLiteral("http://example.test")));
    QVERIFY(!client.setSciHubAddress(QStringLiteral("https://user@example.test")));
    QVERIFY(!client.setSciHubAddress(QStringLiteral("https://example.test/?x=1")));
    QCOMPARE(client.sciHubAddress(), QStringLiteral("https://example.test/mirror"));
    QVERIFY(client.sciHubSearchUrl(QStringLiteral("  ")).isEmpty());
    OverleafClient restored;
    QCOMPARE(restored.sciHubAddress(), client.sciHubAddress());
}

void AutoLoginTests::aiModeControlsSettingsAndEditor()
{
    IsolatedAiSettings settings;
    IsolatedAiData isolatedData;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    engine.rootContext()->setContextProperty(QStringLiteral("appVersion"), QStringLiteral(ABEDUL_VERSION));
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent containerComponent(&engine);
    containerComponent.setData(
        "import QtQuick 2.5\nimport Sailfish.Silica 1.0\n"
        "Item { property int status: PageStatus.Active; property int activeStatus: PageStatus.Active; "
        "property int inactiveStatus: PageStatus.Inactive; property int navigation: 0; "
        "property int navigationPending: 0; property int direction: 0 }", QUrl());
    QScopedPointer<QObject> container(containerComponent.create());
    QVERIFY2(container, qPrintable(containerComponent.errorString()));
    QQmlComponent editorComponent(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QScopedPointer<QObject> editorPage(editorComponent.beginCreate(engine.rootContext()));
    QVERIFY2(editorPage, qPrintable(editorComponent.errorString()));
    editorPage->setProperty("__stack_container", QVariant::fromValue(qobject_cast<QQuickItem *>(container.data())));
    editorComponent.completeCreate();
    editorPage->setProperty("visible", true);
    QObject *editor = editorPage->findChild<QObject *>(QStringLiteral("draftEditor"));
    QObject *shortcut = editorPage->findChild<QObject *>(QStringLiteral("aiGeneratorShortcut"));
    QObject *aiButton = editorPage->findChild<QObject *>(QStringLiteral("editorAiAssistant"));
    QObject *appBar = editorPage->findChild<QObject *>(QStringLiteral("editorAppBar"));
    QVERIFY(editor && shortcut && aiButton && appBar);
    QObject *aiIcon = aiButton->property("icon").value<QObject *>();
    QVERIFY(aiIcon);
    QTRY_COMPARE(aiIcon->property("status").toInt(), 1);
    editorPage->setProperty("currentFile", QStringLiteral("/main.tex"));
    editorPage->setProperty("initialized", true);
    editor->setProperty("text", QStringLiteral("\\beg"));
    QObject *input = editor->property("_editor").value<QObject *>();
    QVERIFY(input);
    input->setProperty("cursorPosition", 4);
    QCOMPARE(editorPage->property("latexCompletion").toString(), QStringLiteral("in{}"));
    QVERIFY(!editorPage->property("aiEnabled").toBool());
    QVERIFY(!shortcut->property("enabled").toBool());
    QVERIFY(!aiButton->property("visible").toBool());

    QQmlComponent settingsComponent(&engine, base.resolved(QUrl(QStringLiteral("SettingsPage.qml"))));
    QScopedPointer<QObject> settingsPage(settingsComponent.create());
    QVERIFY2(settingsPage, qPrintable(settingsComponent.errorString()));
    settingsPage->setProperty("visible", true);
    QObject *appIdField = settingsPage->findChild<QObject *>(QStringLiteral("wolframAlphaAppIdSetting"));
    QObject *settingsAppBar = settingsPage->findChild<QObject *>(QStringLiteral("settingsAppBar"));
    QObject *settingsFlickable = settingsPage->findChild<QObject *>(QStringLiteral("settingsFlickable"));
    QQuickItem *settingsAppBarItem = qobject_cast<QQuickItem *>(settingsAppBar);
    WolframAlphaClient *wolfram = editorPage->findChild<WolframAlphaClient *>(QStringLiteral("editorWolframAlphaClient"));
    QVERIFY(appIdField && settingsAppBar && settingsFlickable && settingsAppBarItem && wolfram);
    QCOMPARE(settingsAppBar->property("headerText").toString(), QStringLiteral("Settings"));
    QObject *appIdInput = appIdField->property("_editor").value<QObject *>();
    QVERIFY(appIdInput);
    appIdField->setProperty("text", QStringLiteral("TEST-APP-ID"));
    QVERIFY(QMetaObject::invokeMethod(appIdInput, "editingFinished"));
    wolfram->reload();
    QCOMPARE(wolfram->appId(), QStringLiteral("TEST-APP-ID"));
    QObject *toggle = settingsPage->findChild<QObject *>(QStringLiteral("aiEnabledSetting"));
    QObject *signIn = settingsPage->findChild<QObject *>(QStringLiteral("aiSignIn"));
    OpenRouterClient *settingsClient = settingsPage->findChild<OpenRouterClient *>(QStringLiteral("settingsAiClient"));
    QVERIFY(toggle && signIn && settingsClient);
    QQuickItem *settingsItem = qobject_cast<QQuickItem *>(settingsPage.data());
    QQuickItem *toggleItem = qobject_cast<QQuickItem *>(toggle);
    QQuickItem *signInItem = qobject_cast<QQuickItem *>(signIn);
    QVERIFY(settingsItem && toggleItem && signInItem);
    settingsItem->setSize(QSizeF(1024, 600));
    QTRY_COMPARE(toggleItem->width(), settingsItem->width());
    QTRY_COMPARE(settingsFlickable->property("y").toReal(),
                 settingsAppBarItem->height());
    QVERIFY(signInItem->width() <= settingsItem->width());
    QVERIFY(!toggle->property("checked").toBool());
    QVERIFY(!signIn->property("visible").toBool());

    container->setProperty("status", container->property("inactiveStatus"));
    void *mouseEvent = nullptr;
    QVERIFY(QMetaObject::invokeMethod(toggle, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY2(settingsClient->aiEnabled(), qPrintable(settingsClient->error()));
    QVERIFY(!settingsClient->authenticated());
    QVERIFY(signIn->property("visible").toBool());
    OpenRouterClient restored;
    QVERIFY(restored.aiEnabled());
    container->setProperty("status", container->property("activeStatus"));
    QVERIFY(editorPage->property("aiEnabled").toBool());
    QVERIFY(shortcut->property("enabled").toBool());
    QVERIFY(editorPage->property("aiEnabled").toBool());
    QCOMPARE(editorPage->property("latexCompletion").toString(), QStringLiteral("in{}"));

    container->setProperty("status", container->property("inactiveStatus"));
    QVERIFY(QMetaObject::invokeMethod(toggle, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(!signIn->property("visible").toBool());
    restored.reload();
    QVERIFY(!restored.aiEnabled());
    container->setProperty("status", container->property("activeStatus"));
    QVERIFY(!editorPage->property("aiEnabled").toBool());
    QVERIFY(!shortcut->property("enabled").toBool());
    QVERIFY(!editorPage->property("aiEnabled").toBool());
    QCOMPARE(editorPage->property("latexCompletion").toString(), QStringLiteral("in{}"));
}

void AutoLoginTests::aiLoginLandscapeAndCallback()
{
    QTemporaryDir modules;
    QVERIFY(modules.isValid());
    const QString path = modules.path() + QStringLiteral("/ru/auroraos/WebView");
    QVERIFY(QDir().mkpath(path));
    const QList<QPair<QString, QByteArray>> files = {
        {QStringLiteral("qmldir"), QByteArray("module ru.auroraos.WebView\nWebView 1.0 WebView.qml\n"
                                             "TouchInput 1.0 TouchInput.qml\nKeyboardInput 1.0 KeyboardInput.qml\n"
                                             "LoadRequestExtension 1.0 LoadRequestExtension.qml\n")},
        {QStringLiteral("WebView.qml"), QByteArray("import QtQuick 2.0\nItem { property url url }\n")},
        {QStringLiteral("TouchInput.qml"), QByteArray("import QtQuick 2.0\nItem {}\n")},
        {QStringLiteral("KeyboardInput.qml"), QByteArray("import QtQuick 2.0\nItem {}\n")},
        {QStringLiteral("LoadRequestExtension.qml"), QByteArray("import QtQuick 2.0\nItem {}\n")}
    };
    for (const auto &entry : files) {
        QFile file(path + QLatin1Char('/') + entry.first);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(entry.second), qint64(entry.second.size()));
    }
    FakeAiProvider provider;
    FakePageStack stack;
    QQmlEngine engine;
    engine.addImportPath(modules.path());
    engine.rootContext()->setContextProperty(QStringLiteral("fakeAi"), &provider);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick 2.0
        import "." as Pages
        Pages.OpenRouterLoginPage { client: fakeAi }
    )", base.resolved(QUrl(QStringLiteral("AiLoginTest.qml"))));
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem *page = qobject_cast<QQuickItem *>(object.data());
    QQuickItem *browser = page ? page->findChild<QQuickItem *>(QStringLiteral("openRouterBrowser")) : nullptr;
    QObject *navigation = page ? page->findChild<QObject *>(QStringLiteral("openRouterNavigation")) : nullptr;
    QVERIFY(page && browser && navigation);
    for (const QSizeF size : {QSizeF(1024, 600), QSizeF(600, 1024)}) {
        page->setSize(size);
        QTRY_COMPARE(browser->width(), size.width());
        QVERIFY(browser->height() > size.height() / 2);
        QVERIFY(browser->y() >= 0);
        QVERIFY(browser->y() + browser->height() <= size.height());
    }
    QVariant allowed;
    QVariantMap request;
    request.insert(QStringLiteral("url"), QStringLiteral("http://localhost:49152/abedul-openrouter?code=test"));
    QVERIFY(QMetaObject::invokeMethod(navigation, "beforeUrlLoad", Q_RETURN_ARG(QVariant, allowed),
                                     Q_ARG(QVariant, QVariant(request)), Q_ARG(QVariant, QVariant(false)),
                                     Q_ARG(QVariant, QVariant(true))));
    QVERIFY(!allowed.toBool());
    QCOMPARE(provider.callback.path(), QStringLiteral("/abedul-openrouter"));
    request.insert(QStringLiteral("url"), QStringLiteral("https://openrouter.ai/auth"));
    QVERIFY(QMetaObject::invokeMethod(navigation, "beforeUrlLoad", Q_RETURN_ARG(QVariant, allowed),
                                     Q_ARG(QVariant, QVariant(request)), Q_ARG(QVariant, QVariant(false)),
                                     Q_ARG(QVariant, QVariant(false))));
    QVERIFY(allowed.toBool());
}

void AutoLoginTests::pagesAndPickersAllowLandscape()
{
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(
        "import QtQuick 2.0\n"
        "import Sailfish.Silica 1.0\n"
        "import Sailfish.Pickers 1.0\n"
        "import \"..\" as App\n"
        "App.OverleafClient {\n"
        "  initialPage: Page {}\n"
        "  property var pageProbe: Page {}\n"
        "  property var dialogProbe: Dialog {}\n"
        "  property var pickerProbe: ContentPickerPage {}\n"
        "  property var pickerChildProbe: FilePickerPage {}\n"
        "}\n", base.resolved(QUrl(QStringLiteral("OrientationTest.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> window(component.create());
    QVERIFY2(window, qPrintable(component.errorString()));
    const int orientations = window->property("allowedOrientations").toInt();
    QCOMPARE(window->property("_defaultPageOrientations").toInt(), orientations);
    for (const char *name : {"pageProbe", "dialogProbe", "pickerProbe", "pickerChildProbe"}) {
        QObject *probe = window->property(name).value<QObject *>();
        QVERIFY(probe);
        QCOMPARE(probe->property("allowedOrientations").toInt(), orientations);
    }
}

void AutoLoginTests::russianTranslations()
{
    QTranslator translator;
    QVERIFY(translator.load(QLocale(QStringLiteral("ru_RU")), QStringLiteral("Abedul"),
                            QStringLiteral("_"), QStringLiteral(ABEDUL_TRANSLATION_DIR)));
    QVERIFY(QCoreApplication::installTranslator(&translator));
    {
        QTemporaryDir directory;
        DraftStore drafts(directory.path());
        FakePdfClient client;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
        engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
        const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
        QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
        QScopedPointer<QObject> page(component.create());
        QVERIFY2(page, qPrintable(component.errorString()));
        QObject *compile = page->findChild<QObject *>(QStringLiteral("saveAndCompile"));
        QVERIFY(compile);
        QCOMPARE(compile->property("text").toString(), QString::fromUtf8("Компилировать"));
        QObject *files = page->findChild<QObject *>(QStringLiteral("editorProjectFiles"));
        QObject *access = page->findChild<QObject *>(QStringLiteral("projectSharing"));
        QObject *ai = page->findChild<QObject *>(QStringLiteral("editorAiAssistant"));
        QVERIFY(files && access && ai);
        QCOMPARE(files->property("text").toString(), QString::fromUtf8("Файлы"));
        QCOMPARE(access->property("context").toString(), QString::fromUtf8("Доступ"));
        QCOMPARE(ai->property("text").toString(), QString());
        QByteArray payload;
        QString error;
        QVERIFY(!compileRequestBody(QString(), &payload, &error));
        QCOMPARE(error, QString::fromUtf8("Выберите корректный главный документ."));
        OverleafClient realClient;
        QVERIFY(!realClient.setServer(QStringLiteral("http://example.org")));
        QCOMPARE(realClient.error(), QString::fromUtf8("Введите HTTPS-адрес сервера без пути."));
        QCOMPARE(QCoreApplication::translate("OverleafClient", "Project ZIP downloaded"),
                 QString::fromUtf8("ZIP-архив проекта загружен"));
        QCOMPARE(QCoreApplication::translate("EditorPage", "Press Tab to accept"),
                 QString::fromUtf8("Нажмите Tab, чтобы принять подсказку"));
        QCOMPARE(QCoreApplication::translate("SettingsPage", "Press Ctrl+S to save and compile."),
                 QString::fromUtf8("Нажмите Ctrl+S, чтобы сохранить и скомпилировать."));
        QVERIFY(QCoreApplication::translate("SettingsPage",
                "To zoom the editor or PDF, point at the desired area and use Ctrl++ / Ctrl+- or Ctrl + mouse wheel.")
                .contains(QString::fromUtf8("колесо мыши")));
    }
    QVERIFY(QCoreApplication::removeTranslator(&translator));
    QCOMPARE(QCoreApplication::translate("EditorPage", "Save and compile"),
             QStringLiteral("Save and compile"));
}

void AutoLoginTests::coverShowsProjectsAndRecentEdits()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    SingleImageProvider *provider = new SingleImageProvider;
    engine.addImageProvider(QStringLiteral("cover-test"), provider);
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    QQmlComponent stackComponent(&engine);
    stackComponent.setData(R"(
        import QtQuick 2.0
        QtObject {
            property var currentPage
            property var projectsPage
            property var attachedPage
            property bool editorInStack: false
            property bool busy: false
            function find(test) {
                if (editorInStack && test(attachedPage)) return attachedPage
                return projectsPage && test(projectsPage) ? projectsPage : null
            }
            function nextPage(page) { return page === projectsPage ? attachedPage : null }
            function pop(page, operation) { currentPage = page }
            function navigateForward(operation) { currentPage = attachedPage }
        }
    )", QUrl());
    QScopedPointer<QObject> stack(stackComponent.create());
    QVERIFY2(stack, qPrintable(stackComponent.errorString()));
    QObject projectsPage;
    projectsPage.setObjectName(QStringLiteral("projectsPage"));
    stack->setProperty("projectsPage", QVariant::fromValue(&projectsPage));
    stack->setProperty("currentPage", QVariant::fromValue(&projectsPage));
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), stack.data());
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent coverComponent(&engine, base.resolved(QUrl(QStringLiteral("CoverPage.qml"))));
    QVERIFY2(coverComponent.isReady(), qPrintable(coverComponent.errorString()));
    QScopedPointer<QObject> cover(coverComponent.create());
    QVERIFY2(cover, qPrintable(coverComponent.errorString()));
    cover->setProperty("navigationStack", QVariant::fromValue(stack.data()));
    cover->setProperty("width", 240);
    cover->setProperty("height", 320);
    QCOMPARE(cover->property("visibleProjects").toList().size(), 2);
    QVERIFY(cover->property("showProjectList").toBool());

    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("one"));
    page->setProperty("projectName", QStringLiteral("First"));
    component.completeCreate();
    client.setProperty("coverShowsProjects", false);
    client.setCoverEditor(page.data());
    QQuickItem *coverItem = qobject_cast<QQuickItem *>(cover.data());
    QQuickItem *content = cover->findChild<QQuickItem *>(QStringLiteral("coverContent"));
    QQuickItem *actionArea = cover->property("coverActionArea").value<QQuickItem *>();
    QVERIFY(coverItem && content && actionArea);
    const qreal bottomMargin = QQmlProperty(content, QStringLiteral("anchors.bottomMargin")).read().toReal();
    QTRY_VERIFY(qAbs(content->y() + content->height() + bottomMargin
                     - actionArea->mapToItem(coverItem, QPointF(0, 0)).y()) < 0.1);
    stack->setProperty("attachedPage", QVariant::fromValue(page.data()));
    QVERIFY(QMetaObject::invokeMethod(cover.data(), "openCoverPage", Q_ARG(QVariant, false)));
    QCOMPARE(stack->property("currentPage").value<QObject *>(), page.data());
    QVERIFY(!cover->property("showProjectList").toBool());
    client.setSource(QStringLiteral("/main.tex"), QStringLiteral("one\ntwo\nthree\nfour\nfive\nsix\nseven"));
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    editor->setProperty("text", QStringLiteral("one\ntwo\nthree\nchanged\nfive\nsix\nseven"));
    QObject *textEdit = editor->property("_editor").value<QObject *>();
    QVERIFY(textEdit);
    textEdit->setProperty("cursorPosition", 21);
    QTRY_VERIFY(page->property("coverSnippet").toString().contains(QStringLiteral("changed")));
    QCOMPARE(page->property("coverSnippetFile").toString(), QStringLiteral("/main.tex"));
    QObject *snippet = cover->findChild<QObject *>(QStringLiteral("coverSnippet"));
    QVERIFY(snippet);
    QCOMPARE(snippet->property("text").toString(), page->property("coverSnippet").toString());
    QStringList longLines;
    for (int i = 0; i < 40; ++i)
        longLines.append(QStringLiteral("line %1").arg(i));
    const QString longText = longLines.join(QLatin1Char('\n'));
    editor->setProperty("text", longText);
    textEdit->setProperty("cursorPosition", longText.indexOf(QStringLiteral("line 10")));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "updateCoverSnippet"));
    QStringList coverLines = page->property("coverSnippet").toString().split(QLatin1Char('\n'));
    QCOMPARE(coverLines.first(), QStringLiteral("line 8"));
    QCOMPARE(coverLines.size(), 30);
    QVERIFY(coverLines.contains(QStringLiteral("line 10")));
    textEdit->setProperty("cursorPosition", longText.indexOf(QStringLiteral("line 39")));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "updateCoverSnippet"));
    coverLines = page->property("coverSnippet").toString().split(QLatin1Char('\n'));
    QCOMPARE(coverLines.first(), QStringLiteral("line 37"));
    QCOMPARE(coverLines.last(), QStringLiteral("line 39"));
    QQuickItem *snippetItem = qobject_cast<QQuickItem *>(snippet);
    QVERIFY(snippetItem);
    QTRY_VERIFY(qAbs(snippetItem->mapToItem(content, QPointF(0, 0)).y()) < 0.1);
    QQmlComponent cachedImageComponent(&engine);
    cachedImageComponent.setData("import QtQuick 2.0\nImage { source: \"image://cover-test/preview\" }", QUrl());
    QScopedPointer<QObject> cachedImage(cachedImageComponent.create());
    QVERIFY2(cachedImage, qPrintable(cachedImageComponent.errorString()));
    QTRY_COMPARE(cachedImage->property("status").toInt(), 1);
    QQmlComponent snapshotComponent(&engine);
    snapshotComponent.setData("import QtQuick 2.0\nQtObject { property url url: \"image://cover-test/preview\" }", QUrl());
    QScopedPointer<QObject> snapshot(snapshotComponent.create());
    QVERIFY(snapshot);
    QObject *panes = page->findChild<QObject *>(QStringLiteral("editorPanes"));
    QVERIFY(panes);
    panes->setProperty("sideBySide", true);
    page->setProperty("coverPdfSnapshot", QVariant::fromValue(snapshot.data()));
    QObject *pdfPeek = cover->findChild<QObject *>(QStringLiteral("coverPdfPeek"));
    QVERIFY(pdfPeek);
    QVERIFY(pdfPeek->property("visible").toBool());
    QTRY_COMPARE(pdfPeek->property("status").toInt(), 1);
    QCOMPARE(provider->requests, 1);
    QQuickItem *pdfItem = qobject_cast<QQuickItem *>(pdfPeek);
    QVERIFY(pdfItem);
    QTRY_VERIFY(qAbs(pdfItem->mapToItem(content, QPointF(0, pdfItem->height())).y()
                     - content->height()) < 0.1);
    QVERIFY(pdfItem->clip());
    QVERIFY(pdfPeek->property("paintedWidth").toReal() >= pdfItem->width());
    QVERIFY(pdfPeek->property("paintedHeight").toReal() >= pdfItem->height());
    QTest::qWait(100);
    QVERIFY2(snippet->property("x").toReal() < pdfPeek->property("x").toReal(),
             qPrintable(QStringLiteral("cover width=%1 text width=%2 x=%3 preview width=%4 x=%5")
                        .arg(cover->property("width").toReal()).arg(snippet->property("width").toReal())
                        .arg(snippet->property("x").toReal()).arg(pdfPeek->property("width").toReal())
                        .arg(pdfPeek->property("x").toReal())));
    client.setProperty("pdfOnLeft", true);
    QTRY_VERIFY(pdfPeek->property("x").toReal() < snippet->property("x").toReal());
    client.setProperty("pdfOnLeft", false);
    panes->setProperty("sideBySide", false);
    QTRY_VERIFY(snippet->property("visible").toBool());
    QTRY_VERIFY(!pdfPeek->property("visible").toBool());
    QCOMPARE(snippet->property("width").toReal(), content->width());
    QQmlComponent pdfPageComponent(&engine);
    pdfPageComponent.setData("import QtQuick 2.0\nItem { property Item contentHost: Item {} }", QUrl());
    QScopedPointer<QObject> pdfPage(pdfPageComponent.create());
    QVERIFY2(pdfPage, qPrintable(pdfPageComponent.errorString()));
    page->setProperty("attachedPdfPage", QVariant::fromValue(pdfPage.data()));
    stack->setProperty("currentPage", QVariant::fromValue(pdfPage.data()));
    QTRY_VERIFY(pdfPeek->property("visible").toBool());
    QVERIFY(!snippet->property("visible").toBool());
    QCOMPARE(pdfPeek->property("width").toReal(), content->width());
    QTRY_VERIFY(qAbs(pdfItem->mapToItem(content, QPointF(0, pdfItem->height())).y()
                     - content->height()) < 0.1);
    QVERIFY(pdfPeek->property("paintedWidth").toReal() >= pdfItem->width());
    QVERIFY(pdfPeek->property("paintedHeight").toReal() >= pdfItem->height());
    QVERIFY(QMetaObject::invokeMethod(cover.data(), "openCoverPage", Q_ARG(QVariant, false)));
    QCOMPARE(stack->property("currentPage").value<QObject *>(), pdfPage.data());
    stack->setProperty("currentPage", QVariant::fromValue(page.data()));
    page->setProperty("attachedPdfPage", QVariant::fromValue(static_cast<QObject *>(nullptr)));
    panes->setProperty("sideBySide", true);
    QObject *zip = cover->findChild<QObject *>(QStringLiteral("coverDownloadZipWithoutPdf"));
    QVERIFY(zip);
    QVERIFY(QMetaObject::invokeMethod(zip, "triggered"));
    QCOMPARE(client.archiveRequested, QStringLiteral("one"));
    QObject *back = cover->findChild<QObject *>(QStringLiteral("coverShowProjectsWithoutPdf"));
    QVERIFY(back);
    stack->setProperty("editorInStack", true);
    stack->setProperty("busy", true);
    QVERIFY(QMetaObject::invokeMethod(back, "triggered"));
    QCOMPARE(stack->property("currentPage").value<QObject *>(), page.data());
    QVERIFY(!cover->property("showProjectList").toBool());
    QVERIFY(!cover->property("navigationError").toString().isEmpty());
    stack->setProperty("busy", false);
    QVERIFY(QMetaObject::invokeMethod(back, "triggered"));
    QVERIFY(cover->property("showProjectList").toBool());
    QVERIFY(!pdfPeek->property("visible").toBool());
    QCOMPARE(stack->property("currentPage").value<QObject *>(), &projectsPage);
    QObject *repeater = cover->findChild<QObject *>(QStringLiteral("coverProjects"));
    QVERIFY(repeater);
    QQuickItem *lastProject = nullptr;
    QQuickItem *otherProject = nullptr;
    QVERIFY(QMetaObject::invokeMethod(repeater, "itemAt", Q_RETURN_ARG(QQuickItem *, lastProject), Q_ARG(int, 0)));
    QVERIFY(QMetaObject::invokeMethod(repeater, "itemAt", Q_RETURN_ARG(QQuickItem *, otherProject), Q_ARG(int, 1)));
    QVERIFY(lastProject);
    QVERIFY(otherProject);
    QVERIFY(lastProject->property("color") != otherProject->property("color"));
    QObject *forward = cover->findChild<QObject *>(QStringLiteral("coverShowEditor"));
    QVERIFY(forward);
    stack->setProperty("editorInStack", false);
    QVERIFY(QMetaObject::invokeMethod(forward, "triggered"));
    QVERIFY(!cover->property("showProjectList").toBool());
    QCOMPARE(stack->property("currentPage").value<QObject *>(), page.data());
    client.setCoverEditor(nullptr);
    QVERIFY(cover->property("showProjectList").toBool());
}

void AutoLoginTests::coverDoesNotCaptureHiddenPdf()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    client.twoPaneLayout = true;
    const QString pdfPath = QDir(directory.path()).filePath(QStringLiteral("cover.pdf"));
    {
        QPdfWriter writer(pdfPath);
        QPainter painter(&writer);
        QVERIFY(painter.isActive());
        painter.fillRect(QRect(100, 100, 3000, 4000), Qt::black);
    }
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(800, 600);
    QQuickItem *pageItem = qobject_cast<QQuickItem *>(page.data());
    QVERIFY(pageItem);
    pageItem->setParentItem(window.contentItem());
    pageItem->setSize(QSizeF(800, 600));
    page->setProperty("largeScreen", true);
    page->setProperty("visible", true);
    client.setPdfPath(pdfPath);
    QObject *loader = page->findChild<QObject *>(QStringLiteral("pdfLoader"));
    QVERIFY(loader);
    QTRY_VERIFY(loader->property("item").value<QObject *>());
    QObject *preview = loader->property("item").value<QObject *>();
    QTRY_COMPARE(preview->property("status").toInt(), 2);
    pageItem->setVisible(false);
    QVERIFY(!preview->property("visible").toBool());
    QObject snapshot;
    page->setProperty("coverPdfSnapshot", QVariant::fromValue(&snapshot));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "captureCoverPdf"));
    QCOMPARE(page->property("coverPdfSnapshot").value<QObject *>(), &snapshot);
    QVERIFY(page->property("coverPdfError").toString().isEmpty());
    QWindow foreground;
    foreground.show();
    foreground.requestActivate();
    QTRY_COMPARE(QGuiApplication::applicationState(), Qt::ApplicationActive);
    QObject *timer = page->findChild<QObject *>(QStringLiteral("coverPdfTimer"));
    QVERIFY(timer);
    pageItem->setVisible(true);
    QTRY_VERIFY(preview->property("visible").toBool());
    QTRY_VERIFY(timer->property("running").toBool());
    pageItem->setVisible(false);
}

void AutoLoginTests::localCoverShowsProjectsAndEditor()
{
    QTemporaryDir directory;
    LocalProjects projects(QStringLiteral("missing"), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    DraftStore drafts(QDir(directory.path()).filePath(QStringLiteral("cloud")));
    DraftStore localDrafts(QDir(directory.path()).filePath(QStringLiteral("local")));
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    engine.rootContext()->setContextProperty(QStringLiteral("localDraftStore"), &localDrafts);
    engine.rootContext()->setContextProperty(QStringLiteral("localProjects"), &projects);
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick 2.0
        import Sailfish.Silica 1.0
        import "." as Pages
        ApplicationWindow {
            property var projectsPage
            property var editorPage
            property var activePage: pageStack.currentPage
            initialPage: Component { Page { objectName: "localProjectsPage" } }
            Component {
                id: editor
                Page {
                    property bool localMode: true
                    property string projectId: "Paper"
                    property string projectName: "Paper"
                    property string coverSnippet: "local edit"
                    property bool coverSideBySide: false
                    property var coverPdfSnapshot: null
                    property var attachedPdfPage: null
                    property bool dirty: true
                    property bool allowSave: true
                    function saveDraft() { if (allowSave) dirty = false }
                }
            }
            Pages.CoverPage { objectName: "testCover"; navigationStack: pageStack }
            function openEditor() {
                projectsPage = pageStack.currentPage
                editorPage = pageStack.pushAttached(editor)
                pageStack.navigateForward(PageStackAction.Immediate)
                overleafClient.setCoverEditor(editorPage)
                overleafClient.coverShowsProjects = false
            }
        }
    )", QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH)));
    QScopedPointer<QObject> window(component.create());
    QVERIFY2(window, qPrintable(component.errorString()));
    QObject *cover = window->findChild<QObject *>(QStringLiteral("testCover"));
    QVERIFY(cover);
    QTRY_VERIFY(cover->property("showLocalProjects").toBool());
    const QVariantList visible = cover->property("visibleProjects").toList();
    QCOMPARE(visible.size(), 1);
    QCOMPARE(visible.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Paper"));
    QVERIFY(QMetaObject::invokeMethod(window.data(), "openEditor"));
    QObject *editor = window->property("editorPage").value<QObject *>();
    QVERIFY(editor);
    QTRY_VERIFY(!cover->property("showProjectList").toBool());
    QCOMPARE(cover->findChild<QObject *>(QStringLiteral("coverSnippet"))->property("text").toString(),
             QStringLiteral("local edit"));
    QVERIFY(!cover->findChild<QObject *>(QStringLiteral("coverCloudActionsWithPdf"))->property("enabled").toBool());
    QVERIFY(!cover->findChild<QObject *>(QStringLiteral("coverCloudActionsWithoutPdf"))->property("enabled").toBool());
    QObject *back = cover->findChild<QObject *>(QStringLiteral("coverShowLocalProjects"));
    QVERIFY(back);
    editor->setProperty("allowSave", false);
    QVERIFY(QMetaObject::invokeMethod(back, "triggered"));
    QCOMPARE(window->property("activePage").value<QObject *>(), editor);
    QVERIFY(!cover->property("showProjectList").toBool());
    editor->setProperty("allowSave", true);
    QVERIFY(QMetaObject::invokeMethod(back, "triggered"));
    QCOMPARE(window->property("activePage").value<QObject *>(), window->property("projectsPage").value<QObject *>());
    QVERIFY(!editor->property("dirty").toBool());
    QVERIFY(cover->property("showProjectList").toBool());
    QObject *forward = cover->findChild<QObject *>(QStringLiteral("coverShowEditor"));
    QVERIFY(forward);
    QVERIFY(QMetaObject::invokeMethod(forward, "triggered"));
    QCOMPARE(window->property("activePage").value<QObject *>(), editor);
}

void AutoLoginTests::attachedEditorSurvivesNavigation()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick 2.0
        import Sailfish.Silica 1.0
        import "." as Pages
        ApplicationWindow {
            property var projectsPage
            property var editorPage
            property bool editorRetained: false
            property var activePage: pageStack.currentPage
            initialPage: Component { Page { objectName: "projectsPage" } }
            Component {
                id: editor
                Page {
                    property string projectId: "one"
                    property string projectName: "First"
                    property string coverSnippet: ""
                    property string coverSnippetFile: ""
                    property bool dirty: false
                }
            }
            Pages.CoverPage { objectName: "testCover"; navigationStack: pageStack }
            function openEditor() {
                projectsPage = pageStack.currentPage
                editorPage = pageStack.pushAttached(editor)
                pageStack.navigateForward(PageStackAction.Immediate)
                overleafClient.setCoverEditor(editorPage)
                overleafClient.coverShowsProjects = false
            }
            function returnToProjects() {
                pageStack.pop(projectsPage, PageStackAction.Immediate)
                editorRetained = pageStack.nextPage(projectsPage) === editorPage
            }
        }
    )", QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH)));
    QScopedPointer<QObject> window(component.create());
    QVERIFY2(window, qPrintable(component.errorString()));
    QVERIFY(QMetaObject::invokeMethod(window.data(), "openEditor"));
    QVERIFY(window->property("editorPage").value<QObject *>());
    QVERIFY(QMetaObject::invokeMethod(window.data(), "returnToProjects"));
    QVERIFY(window->property("editorRetained").toBool());
    QObject *cover = window->findChild<QObject *>(QStringLiteral("testCover"));
    QVERIFY(cover);
    client.setProperty("coverShowsProjects", true);
    QObject *forward = cover->findChild<QObject *>(QStringLiteral("coverShowEditor"));
    QVERIFY(forward);
    QVERIFY(QMetaObject::invokeMethod(forward, "triggered"));
    QCOMPARE(window->property("activePage").value<QObject *>(), window->property("editorPage").value<QObject *>());
    QObject *back = cover->findChild<QObject *>(QStringLiteral("coverShowProjectsWithoutPdf"));
    QVERIFY(back);
    QVERIFY(QMetaObject::invokeMethod(back, "triggered"));
    QCOMPARE(window->property("activePage").value<QObject *>(), window->property("projectsPage").value<QObject *>());
}

void AutoLoginTests::editorPersistsDraft()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    OverleafClient client;
    QVERIFY(client.setServer(QStringLiteral("https://www.overleaf.com")));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("projectId", QStringLiteral("test"));
    page->setProperty("projectName", QStringLiteral("Test"));
    component.completeCreate();
    QQuickItem *pageItem = qobject_cast<QQuickItem *>(page.data());
    QVERIFY(pageItem);
    pageItem->setSize(QSizeF(600, 800));
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    QObject *content = page->findChild<QObject *>(QStringLiteral("editorContent"));
    QQuickItem *appBar = page->findChild<QQuickItem *>(QStringLiteral("editorAppBar"));
    QObject *codePane = page->findChild<QObject *>(QStringLiteral("editorCodePane"));
    QObject *pdfLoader = page->findChild<QObject *>(QStringLiteral("pdfLoader"));
    QQuickItem *settings = page->findChild<QQuickItem *>(QStringLiteral("editorSettings"));
    QQuickItem *openPdf = page->findChild<QQuickItem *>(QStringLiteral("openCachedPdf"));
    QQuickItem *downloadZip = page->findChild<QQuickItem *>(QStringLiteral("downloadProjectArchive"));
    QQuickItem *projectFiles = page->findChild<QQuickItem *>(QStringLiteral("editorProjectFiles"));
    QObject *saveMenuItem = page->findChild<QObject *>(QStringLiteral("saveAndCompile"));
    QVERIFY(content);
    QVERIFY(appBar);
    QVERIFY(codePane);
    QVERIFY(pdfLoader);
    QVERIFY(!page->findChild<QObject *>(QStringLiteral("editorPulleyWheel")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("projectSharing")));
    QVERIFY(page->findChild<QObject *>(QStringLiteral("projectHistory")));
    QObject *comments = page->findChild<QObject *>(QStringLiteral("projectComments"));
    QVERIFY(comments);
    QObject *commentsIcon = comments->property("icon").value<QObject *>();
    QVERIFY(commentsIcon);
    QVERIFY(commentsIcon->property("source").toUrl().toString().endsWith(QStringLiteral("/icons/comments.png")));
    QTRY_COMPARE(commentsIcon->property("status").toInt(), 1);
    QVERIFY(page->findChild<QObject *>(QStringLiteral("projectChat")));
    QVERIFY(settings);
    QVERIFY(openPdf);
    QVERIFY(downloadZip);
    QVERIFY(projectFiles);
    QVERIFY(saveMenuItem);
    const QList<QQuickItem *> menuItems = settings->parentItem()->childItems();
    const QList<QQuickItem *> expectedOrder = {
        qobject_cast<QQuickItem *>(saveMenuItem), projectFiles, downloadZip, openPdf,
        page->findChild<QQuickItem *>(QStringLiteral("editorSearch")),
        page->findChild<QQuickItem *>(QStringLiteral("projectChat")),
        page->findChild<QQuickItem *>(QStringLiteral("projectHistory")),
        page->findChild<QQuickItem *>(QStringLiteral("projectSharing")),
        page->findChild<QQuickItem *>(QStringLiteral("projectComments")),
        page->findChild<QQuickItem *>(QStringLiteral("editorAiAssistant")), settings
    };
    for (int i = 0; i + 1 < expectedOrder.size(); ++i) {
        const int position = menuItems.indexOf(expectedOrder.at(i));
        QVERIFY(position >= 0);
        QVERIFY(position < menuItems.indexOf(expectedOrder.at(i + 1)));
    }
    QCOMPARE(appBar->property("headerText").toString(), QStringLiteral("Test"));
    page->setProperty("projectName", QStringLiteral("Renamed"));
    QCOMPARE(appBar->property("headerText").toString(), QStringLiteral("Renamed"));
    QVERIFY(codePane->property("clip").toBool());
    QVERIFY(pdfLoader->property("clip").toBool());
    QVERIFY(content->property("height").toReal() > 0);
    QVERIFY(appBar->height() > 0);
    QQuickItem *panes = page->findChild<QQuickItem *>(QStringLiteral("editorPanes"));
    QQuickItem *pdfPane = page->findChild<QQuickItem *>(QStringLiteral("editorPdfPane"));
    QQuickItem *compileButton = page->findChild<QQuickItem *>(QStringLiteral("pdfCompileButton"));
    QVERIFY(panes);
    QVERIFY(pdfPane);
    QVERIFY(compileButton);
    QCOMPARE(pdfPane->parentItem(), panes);
    QCOMPARE(compileButton->parentItem(), pdfPane);
    QCOMPARE(compileButton->x() + compileButton->width() / 2, pdfPane->width() / 2);
    QCOMPARE(compileButton->y() + compileButton->height() / 2, pdfPane->height() / 2);
    QCOMPARE(qobject_cast<QQuickItem *>(codePane)->parentItem(), panes);
    QCOMPARE(panes->mapToItem(pageItem, QPointF()).y(),
             appBar->mapToItem(pageItem, QPointF(0, appBar->height())).y());
    QVERIFY(page->property("initialized").toBool());
    editor->setProperty("text", QStringLiteral("\\section{Test}"));
    QTRY_VERIFY(!page->property("dirty").toBool());
    QVERIFY(drafts.load(client.server(), QStringLiteral("test")));
    QCOMPARE(drafts.text(), QStringLiteral("\\section{Test}"));
}

void AutoLoginTests::editorRedoShortcut()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QQmlComponent containerComponent(&engine);
    containerComponent.setData(
        "import QtQuick 2.5\nimport Sailfish.Silica 1.0\n"
        "Item { property int status: PageStatus.Active; property int navigation: 0; "
        "property int navigationPending: 0; property int direction: 0 }", QUrl());
    QScopedPointer<QObject> container(containerComponent.create());
    QVERIFY(container);
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(600, 800);
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("__stack_container", QVariant::fromValue(qobject_cast<QQuickItem *>(container.data())));
    component.completeCreate();
    QQuickItem *pageItem = qobject_cast<QQuickItem *>(page.data());
    QVERIFY(pageItem);
    pageItem->setParentItem(window.contentItem());
    pageItem->setSize(QSizeF(600, 800));
    pageItem->setVisible(true);
    page->setProperty("initialized", true);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QObject *redo = page->findChild<QObject *>(QStringLiteral("editorRedoShortcut"));
    QVERIFY(editor && redo);
    QQuickItem *input = qobject_cast<QQuickItem *>(editor->property("_editor").value<QObject *>());
    QVERIFY(input);
    window.show();
    window.requestActivate();
    input->forceActiveFocus();
    QTRY_VERIFY(input->hasActiveFocus());
    editor->setProperty("text", QStringLiteral("abc"));
    input->setProperty("cursorPosition", 3);
    QTest::keyClick(&window, Qt::Key_D);
    QCOMPARE(input->property("text").toString(), QStringLiteral("abcd"));
    QTest::keyClick(&window, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(input->property("text").toString(), QStringLiteral("abc"));
    QTest::keyClick(&window, Qt::Key_Y, Qt::ControlModifier);
    QCOMPARE(input->property("text").toString(), QStringLiteral("abcd"));

    QTest::keyClick(&window, Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(input->property("text").toString(), QStringLiteral("abc"));
    page->setProperty("searchVisible", true);
    QObject *search = page->findChild<QObject *>(QStringLiteral("searchInput"));
    QVERIFY(search);
    QQuickItem *searchInput = qobject_cast<QQuickItem *>(search->property("_editor").value<QObject *>());
    QVERIFY(searchInput);
    searchInput->forceActiveFocus();
    QTRY_VERIFY(searchInput->hasActiveFocus());
    QVERIFY(!redo->property("enabled").toBool());
    QTest::keyClick(&window, Qt::Key_Y, Qt::ControlModifier);
    QCOMPARE(input->property("text").toString(), QStringLiteral("abc"));
    input->forceActiveFocus();
    QTRY_VERIFY(input->hasActiveFocus());
    QTest::keyClick(&window, Qt::Key_Y, Qt::ControlModifier);
    QCOMPARE(input->property("text").toString(), QStringLiteral("abcd"));
}

void AutoLoginTests::relativePointerGainFollowsCompositorAcceleration()
{
    RelativePointerGain gain;
    QCOMPARE(gain.gain(1.0), qreal(1));
    for (int i = 0; i < 20; ++i) {
        gain.addSample(0.3, 10, 10);
        gain.addSample(4.5, 10, 25);
    }
    QCOMPARE(qRound(gain.gain(0.3) * 100), 100);
    QCOMPARE(qRound(gain.gain(4.5) * 100), 250);
    const qreal between = gain.gain(1.2);
    QVERIFY(between > 1.0 && between < 2.5);
    QCOMPARE(qRound(gain.gain(0.01) * 100), 100);
    QCOMPARE(qRound(gain.gain(100) * 100), 250);
    RelativePointerGain restored;
    restored.fromVariant(gain.toVariant());
    QCOMPARE(restored.gain(4.5), gain.gain(4.5));
    QCOMPARE(restored.gain(1.2), between);
}

void AutoLoginTests::editorAndPdfWheelAfterEditing_data()
{
    QTest::addColumn<int>("sceneRotation");
    QTest::newRow("unrotated") << 0;
    QTest::newRow("landscape") << 90;
    QTest::newRow("inverted-landscape") << 270;
    QTest::newRow("upside-down") << 180;
}

void AutoLoginTests::relativeWheelPrefersHighResolution()
{
    RelativeWheelDelta wheel;
    wheel.add(0x08, -1);
    QCOMPARE(wheel.take(), -120);
    QCOMPARE(wheel.take(), 0);
    wheel.add(0x08, 1);
    wheel.add(0x0b, 120);
    QCOMPARE(wheel.take(), 120);
    wheel.add(0x08, 1);
    wheel.add(0x0b, 15);
    wheel.add(0x0b, 15);
    QCOMPARE(wheel.take(), 30);
    wheel.add(0x08, -2);
    wheel.add(0x00, 50);
    QCOMPARE(wheel.take(), -240);
}

void AutoLoginTests::editorAndPdfWheelAfterEditing()
{
    QFETCH(int, sceneRotation);
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    client.twoPaneLayout = true;
    const QString pdfPath = QDir(directory.path()).filePath(QStringLiteral("wheel.pdf"));
    {
        QPdfWriter writer(pdfPath);
        QPainter painter(&writer);
        QVERIFY(painter.isActive());
        for (int i = 0; i < 4; ++i) {
            painter.drawText(100, 100, QStringLiteral("PDF page"));
            if (i < 3)
                QVERIFY(writer.newPage());
        }
    }
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QQmlComponent containerComponent(&engine);
    containerComponent.setData(
        "import QtQuick 2.5\nimport Sailfish.Silica 1.0\n"
        "Item { property int status: PageStatus.Active; property int navigation: 0; "
        "property int navigationPending: 0; property int direction: 0 }", QUrl());
    QScopedPointer<QObject> container(containerComponent.create());
    QVERIFY(container);
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(sceneRotation % 180 ? 600 : 1000, sceneRotation % 180 ? 1000 : 600);
    window.contentItem()->setSize(window.size());
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("__stack_container", QVariant::fromValue(qobject_cast<QQuickItem *>(container.data())));
    component.completeCreate();
    QQuickItem *pageItem = qobject_cast<QQuickItem *>(page.data());
    QVERIFY(pageItem);
    pageItem->setParentItem(window.contentItem());
    pageItem->setSize(QSizeF(1000, 600));
    pageItem->setVisible(true);
    page->setProperty("largeScreen", true);
    page->setProperty("initialized", true);
    QQuickItem *pane = page->findChild<QQuickItem *>(QStringLiteral("editorCodePane"));
    QQuickItem *pdfPane = page->findChild<QQuickItem *>(QStringLiteral("editorPdfPane"));
    QObject *panes = page->findChild<QObject *>(QStringLiteral("editorPanes"));
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QObject *loader = page->findChild<QObject *>(QStringLiteral("pdfLoader"));
    QVERIFY(pane && pdfPane && panes && editor && loader);
    editor->setProperty("text", QStringLiteral("Editor line\n").repeated(100));
    client.setPdfPath(pdfPath);
    QObject *pdf = loader->property("item").value<QObject *>();
    QVERIFY(pdf);
    QTRY_COMPARE(pdf->property("status").toInt(), 2);
    QQuickItem *pdfFlick = pdf->findChild<QQuickItem *>(QStringLiteral("pdfContentFlickable"));
    QVERIFY(pdfFlick);
    QQuickItem *input = qobject_cast<QQuickItem *>(editor->property("_editor").value<QObject *>());
    QVERIFY(input);
    MouseSelectionMonitor *mouseSource = editor->findChild<MouseSelectionMonitor *>();
    QVERIFY(mouseSource);
    auto sendQtWheel = [&window](const QPointF &point, int delta, Qt::KeyboardModifiers modifiers) {
        QWheelEvent wheel(point, point, QPoint(), QPoint(0, delta), delta, Qt::Vertical,
                          Qt::NoButton, modifiers, Qt::NoScrollPhase, Qt::MouseEventSynthesizedByApplication);
        QCoreApplication::sendEvent(&window, &wheel);
    };
    window.show();
    window.requestActivate();
    pageItem->setRotation(sceneRotation);
    renderControl.polishItems();
    QCOMPARE(qRound(pageItem->rotation()), sceneRotation);
    input->forceActiveFocus();
    QTRY_VERIFY(input->hasActiveFocus());
    input->setProperty("cursorPosition", 0);
    QTest::keyClick(&window, Qt::Key_A);
    QVERIFY(input->property("text").toString().startsWith(QLatin1Char('a')));
    renderControl.polishItems();
    QVERIFY(pane->property("contentHeight").toReal() > pane->height());
    QTRY_VERIFY(pdfFlick->property("contentHeight").toReal() > pdfFlick->height());
    for (bool pdfOnLeft : {false, true}) {
        client.pdfOnLeft = pdfOnLeft;
        emit client.pdfOnLeftChanged();
        renderControl.polishItems();
        pane->setProperty("contentY", 0);
        pdf->setProperty("contentY", 0);
        const QPointF anchorScene = pane->mapToScene(QPointF(pane->width() / 2, pane->height() / 2));
        for (QQuickItem *targetPane : {pane, pdfPane}) {
            const QString expected = targetPane == pane ? QStringLiteral("editor") : QStringLiteral("pdf");
            for (qreal xFraction : {0.05, 0.5, 0.95}) {
                for (qreal yFraction : {0.05, 0.5, 0.95}) {
                    const QPointF point = targetPane->mapToScene(
                                QPointF(targetPane->width() * xFraction, targetPane->height() * yFraction));
                    mouseSource->pointerObserved(point.x(), point.y());
                    QCOMPARE(panes->property("wheelPointerTarget").toString(), expected);
                    mouseSource->relativePointerStarted(anchorScene.x(), anchorScene.y());
                    mouseSource->relativePointerPositionChanged(point.x(), point.y());
                    QCOMPARE(panes->property("wheelPointerTarget").toString(), expected);
                }
            }
        }
        const QPointF editorPoint = pane->mapToScene(QPointF(pane->width() / 2, pane->height() / 2));
        const QPointF pdfPoint = pdfPane->mapToScene(QPointF(pdfPane->width() / 2, pdfPane->height() / 2));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, editorPoint.toPoint());
        QTRY_VERIFY(input->hasActiveFocus());
        QTest::mouseMove(&window, editorPoint.toPoint());
        QTRY_COMPARE(page->property("zoomTarget").toString(), QStringLiteral("editor"));
        QTRY_COMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("editor"));
        sendQtWheel(editorPoint, -120, Qt::NoModifier);
        QVERIFY(pane->property("contentY").toReal() > 0);
        const qreal editorY = pane->property("contentY").toReal();
        QTest::mouseMove(&window, pdfPoint.toPoint());
        QTRY_COMPARE(page->property("zoomTarget").toString(), QStringLiteral("pdf"));
        QTRY_COMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("pdf"));
        sendQtWheel(editorPoint, -120, Qt::NoModifier);
        QTRY_VERIFY(pdf->property("contentY").toReal() > 0);
        QCOMPARE(pane->property("contentY").toReal(), editorY);
        QVERIFY(input->hasActiveFocus());
        const qreal pdfZoom = pdf->property("zoom").toReal();
        sendQtWheel(editorPoint, 120, Qt::ControlModifier);
        QVERIFY(pdf->property("zoom").toReal() > pdfZoom);
        const qreal pdfY = pdf->property("contentY").toReal();
        QTest::mouseMove(&window, editorPoint.toPoint());
        QTRY_COMPARE(page->property("zoomTarget").toString(), QStringLiteral("editor"));
        QTRY_COMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("editor"));
        sendQtWheel(pdfPoint, -120, Qt::NoModifier);
        QVERIFY(pane->property("contentY").toReal() > editorY);
        QCOMPARE(pdf->property("contentY").toReal(), pdfY);

        QTest::mouseMove(&window, pdfPoint.toPoint());
        QTRY_COMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("pdf"));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, pdfPoint.toPoint());
        QSignalSpy pointerMoves(mouseSource, SIGNAL(pointerObserved(qreal,qreal)));
        QMouseEvent moveToEditor(QEvent::MouseMove, editorPoint, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &moveToEditor);
        QCOMPARE(pointerMoves.count(), 1);
        QTest::mouseMove(&window, pdfPoint.toPoint());
        QTRY_COMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("pdf"));
        mouseSource->pointerObserved(editorPoint.x(), editorPoint.y());
        QCOMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("editor"));
        mouseSource->waylandPointerObserved(pdfPoint.x(), pdfPoint.y());
        QCOMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("editor"));
        mouseSource->setProperty("preferQtPointer", false);
        mouseSource->waylandPointerObserved(pdfPoint.x(), pdfPoint.y());
        QCOMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("pdf"));
        QCOMPARE(panes->property("wheelPointerSource").toString(), QStringLiteral("wayland"));
        const qreal pdfBeforeWaylandWheel = pdf->property("contentY").toReal();
        const qreal editorBeforeWaylandWheel = pane->property("contentY").toReal();
        sendQtWheel(editorPoint, -120, Qt::NoModifier);
        QVERIFY(pdf->property("contentY").toReal() > pdfBeforeWaylandWheel);
        QCOMPARE(pane->property("contentY").toReal(), editorBeforeWaylandWheel);
        mouseSource->relativePointerStarted(editorPoint.x(), editorPoint.y());
        QCOMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("editor"));
        QCOMPARE(panes->property("wheelPointerSource").toString(), QStringLiteral("evdev"));
        mouseSource->relativePointerPositionChanged(pdfPoint.x(), pdfPoint.y());
        QCOMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("pdf"));
        QCOMPARE(panes->property("wheelPointerSource").toString(), QStringLiteral("evdev"));
        const qreal pdfBeforeRelativeWheel = pdf->property("contentY").toReal();
        sendQtWheel(editorPoint, -120, Qt::NoModifier);
        QVERIFY(pdf->property("contentY").toReal() > pdfBeforeRelativeWheel);
        QCOMPARE(pane->property("contentY").toReal(), editorBeforeWaylandWheel);
        mouseSource->pointerObserved(editorPoint.x(), editorPoint.y());
        QCOMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("editor"));
        QCOMPARE(panes->property("wheelPointerSource").toString(), QStringLiteral("qt"));
        const qreal editorBeforeMove = pane->property("contentY").toReal();
        const qreal pdfBeforeMove = pdf->property("contentY").toReal();
        sendQtWheel(pdfPoint, -120, Qt::NoModifier);
        QVERIFY(pane->property("contentY").toReal() > editorBeforeMove);
        QCOMPARE(pdf->property("contentY").toReal(), pdfBeforeMove);

        mouseSource->pointerObserved(pdfPoint.x(), pdfPoint.y());
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, editorPoint.toPoint());
        mouseSource->pointerObserved(editorPoint.x(), editorPoint.y());
        const qreal editorAfterClick = pane->property("contentY").toReal();
        const qreal pdfAfterClick = pdf->property("contentY").toReal();
        sendQtWheel(pdfPoint, -120, Qt::NoModifier);
        QVERIFY(pane->property("contentY").toReal() > editorAfterClick);
        QCOMPARE(pdf->property("contentY").toReal(), pdfAfterClick);

        mouseSource->setRelativePointerEnabled(true);
        QTRY_VERIFY(window.isActive());
        mouseSource->stopRelativePointer();
        QMouseEvent rawAnchor(QEvent::MouseMove, editorPoint, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &rawAnchor);
        const qreal editorBeforeRaw = pane->property("contentY").toReal();
        mouseSource->processRawWheel(QStringLiteral("test-mouse"), -120);
        QVERIFY(pane->property("contentY").toReal() > editorBeforeRaw);
        QCOMPARE(pdf->property("contentY").toReal(), pdfAfterClick);

        QEvent pointerLeave(QEvent::Leave);
        QCoreApplication::sendEvent(&window, &pointerLeave);
        const QPointF rawDisplacement = pageItem->mapFromScene(pdfPoint) - pageItem->mapFromScene(editorPoint);
        mouseSource->processRelativeMotion(QStringLiteral("test-mouse"),
                                          qRound(rawDisplacement.x()), qRound(rawDisplacement.y()), 1000000);
        QTRY_VERIFY(mouseSource->relativePointerActive());
        QCOMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("pdf"));
        const qreal editorBeforeRawPdf = pane->property("contentY").toReal();
        mouseSource->processRawWheel(QStringLiteral("test-mouse"), -30);
        QVERIFY(pdf->property("contentY").toReal() > pdfAfterClick);
        QCOMPARE(pane->property("contentY").toReal(), editorBeforeRawPdf);
        const QPointF restoredPoint = pane->mapToScene(QPointF(pane->width() / 2 + 5, pane->height() / 2));
        QMouseEvent restoredQtMove(QEvent::MouseMove, restoredPoint, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&window, &restoredQtMove);
        QVERIFY(!mouseSource->relativePointerActive());
        const qreal pdfAfterRaw = pdf->property("contentY").toReal();
        mouseSource->processRawWheel(QStringLiteral("test-mouse"), -120);
        QVERIFY(pane->property("contentY").toReal() > editorBeforeRawPdf);
        QCOMPARE(pdf->property("contentY").toReal(), pdfAfterRaw);

        mouseSource->pointerLeftWindow();
        pane->setProperty("contentY", 0);
        sendQtWheel(editorPoint, -120, Qt::NoModifier);
        QCOMPARE(panes->property("wheelPointerTarget").toString(), QStringLiteral("editor"));
        QCOMPARE(panes->property("wheelPointerSource").toString(), QStringLiteral("wheel"));
        QVERIFY(pane->property("contentY").toReal() > 0);

        const qreal originalSplit = panes->property("splitFraction").toReal();
        for (qreal newSplit : {0.25, 0.75}) {
            const bool shrinkingPdf = (newSplit < 0.5) == pdfOnLeft;
            QQuickItem *shrinkingPane = shrinkingPdf ? pdfPane : pane;
            const QPointF resizingPoint = shrinkingPane->mapToScene(
                        QPointF(shrinkingPane->width() * (newSplit < 0.5 ? 0.9 : 0.1),
                                shrinkingPane->height() / 2));
            mouseSource->pointerObserved(resizingPoint.x(), resizingPoint.y());
            QCOMPARE(panes->property("wheelPointerTarget").toString(),
                     shrinkingPdf ? QStringLiteral("pdf") : QStringLiteral("editor"));
            panes->setProperty("splitFraction", newSplit);
            renderControl.polishItems();
            pane->setProperty("contentY", 0);
            pdf->setProperty("contentY", 0);
            mouseSource->processRawWheel(QStringLiteral("test-mouse"), -120);
            QCOMPARE(panes->property("wheelPointerTarget").toString(),
                     shrinkingPdf ? QStringLiteral("editor") : QStringLiteral("pdf"));
            QVERIFY((shrinkingPdf ? pane : pdf)->property("contentY").toReal() > 0);
            QCOMPARE((shrinkingPdf ? pdf : pane)->property("contentY").toReal(), qreal(0));
            panes->setProperty("splitFraction", originalSplit);
            renderControl.polishItems();
        }
    }
}

void AutoLoginTests::completesLatexCommands()
{
    IsolatedAiData isolatedData;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQuickView view;
    view.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    view.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(600, 800);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    view.setSource(base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(view.status() == QQuickView::Ready, qPrintable(view.errors().isEmpty()
             ? QString() : view.errors().first().toString()));
    QQuickItem *page = view.rootObject();
    page->setVisible(true);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    page->setProperty("currentFile", QStringLiteral("/main.tex"));
    page->setProperty("initialized", true);
    editor->setProperty("text", QStringLiteral("\\beg"));
    QQuickItem *input = qobject_cast<QQuickItem *>(editor->property("_editor").value<QObject *>());
    QVERIFY(input);
    input->forceActiveFocus();
    input->setProperty("cursorPosition", 4);
    QCOMPARE(page->property("latexCompletion").toString(), QStringLiteral("in{}"));
    QQuickItem *hint = page->findChild<QQuickItem *>(QStringLiteral("latexCompletionHint"));
    QVERIFY(hint);
    QTRY_VERIFY(hint->isVisible());
    QTRY_VERIFY(hint->width() > 0);
    QVERIFY(hint->height() > 0);
    QObject *shortcut = page->findChild<QObject *>(QStringLiteral("latexCompletionKeyFilter"));
    QVERIFY(shortcut);
    QVERIFY(shortcut->property("enabled").toBool());
    QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QCoreApplication::sendEvent(&view, &tab);
    QCOMPARE(input->property("text").toString(), QStringLiteral("\\begin{}"));
    QCOMPARE(input->property("cursorPosition").toInt(), 7);
    QVERIFY(page->property("dirty").toBool());

    editor->setProperty("text", QStringLiteral("  \\eqn"));
    input->setProperty("cursorPosition", 6);
    QVERIFY(hint->property("text").toString().startsWith(QStringLiteral(" -> \\begin{eqnarray}...")));
    QKeyEvent snippetTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QCoreApplication::sendEvent(input, &snippetTab);
    QCOMPARE(input->property("text").toString(),
             QStringLiteral("  \\begin{eqnarray}\n      \n  \\end{eqnarray}"));
    QCOMPARE(input->property("cursorPosition").toInt(),
             QStringLiteral("  \\begin{eqnarray}\n      ").length());
    QVERIFY(QMetaObject::invokeMethod(input, "undo"));
    QCOMPARE(input->property("text").toString(), QStringLiteral("  \\eqn"));

    const QList<QPair<QString, QString>> snippets = {
        {QStringLiteral("\\equ"), QStringLiteral("equation")},
        {QStringLiteral("\\equation"), QStringLiteral("equation")},
        {QStringLiteral("\\tab"), QStringLiteral("tabular")},
        {QStringLiteral("\\tabular"), QStringLiteral("tabular")},
        {QStringLiteral("\\fig"), QStringLiteral("figure")},
        {QStringLiteral("\\figure"), QStringLiteral("figure")},
        {QStringLiteral("\\align"), QStringLiteral("align")},
        {QStringLiteral("\\itemize"), QStringLiteral("itemize")},
        {QStringLiteral("\\enumerate"), QStringLiteral("enumerate")}
    };
    for (const auto &snippet : snippets) {
        editor->setProperty("text", snippet.first);
        input->setProperty("cursorPosition", snippet.first.length());
        QVERIFY2(shortcut->property("enabled").toBool(), qPrintable(snippet.first));
        QVERIFY(hint->property("text").toString().contains(snippet.second));
        QKeyEvent key(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
        QCoreApplication::sendEvent(&view, &key);
        const QString extra = snippet.second == QStringLiteral("tabular") ? QStringLiteral("{c}") : QString();
        const QString opening = QStringLiteral("\\begin{%1}%2\n    ").arg(snippet.second, extra);
        QCOMPARE(input->property("text").toString(),
                 opening + QStringLiteral("\n\\end{%1}").arg(snippet.second));
        QCOMPARE(input->property("cursorPosition").toInt(), opening.length());
        QVERIFY(QMetaObject::invokeMethod(input, "undo"));
        QCOMPARE(input->property("text").toString(), snippet.first);
    }

    const QList<QPair<QString, QString>> pythonSnippets = {
        {QStringLiteral("\\lstlisting"), QString()},
        {QStringLiteral("\\lstpython"), QStringLiteral("[language=Python]")}
    };
    for (const auto &snippet : pythonSnippets) {
        editor->setProperty("text", snippet.first);
        input->setProperty("cursorPosition", snippet.first.length());
        QVERIFY2(shortcut->property("enabled").toBool(), qPrintable(snippet.first));
        QVERIFY(hint->property("text").toString().contains(
                    QStringLiteral("\\begin{lstlisting}") + snippet.second));
        QKeyEvent key(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
        QCoreApplication::sendEvent(input, &key);
        const QString opening = QStringLiteral("\\begin{lstlisting}%1\n    ").arg(snippet.second);
        QCOMPARE(input->property("text").toString(),
                 opening + QStringLiteral("\n\\end{lstlisting}"));
        QCOMPARE(input->property("cursorPosition").toInt(), opening.length());
        QVERIFY(QMetaObject::invokeMethod(input, "undo"));
        QCOMPARE(input->property("text").toString(), snippet.first);
    }

    editor->setProperty("text", QStringLiteral("\\begin{lst"));
    input->setProperty("cursorPosition", QStringLiteral("\\begin{lst").length());
    QCOMPARE(page->property("latexCompletion").toString(), QStringLiteral("listing}"));
    QKeyEvent listingEnvironmentTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QCoreApplication::sendEvent(input, &listingEnvironmentTab);
    QCOMPARE(input->property("text").toString(), QStringLiteral("\\begin{lstlisting}"));

    editor->setProperty("text", QStringLiteral("\\begin{eqn}"));
    input->setProperty("cursorPosition", 10);
    QCOMPARE(page->property("latexCompletion").toString(), QStringLiteral("array"));
    QKeyEvent environmentTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QCoreApplication::sendEvent(input, &environmentTab);
    QCOMPARE(input->property("text").toString(), QStringLiteral("\\begin{eqnarray}"));
    QCOMPARE(input->property("cursorPosition").toInt(), 16);

    editor->setProperty("text", QStringLiteral("% \\beg"));
    input->setProperty("cursorPosition", 6);
    QCOMPARE(page->property("latexCompletion").toString(), QString());
    editor->setProperty("text", QStringLiteral("\\\\beg"));
    input->setProperty("cursorPosition", 5);
    QCOMPARE(page->property("latexCompletion").toString(), QString());
    editor->setProperty("text", QStringLiteral("\\beg trailing"));
    input->setProperty("cursorPosition", 4);
    QCOMPARE(page->property("latexCompletion").toString(), QStringLiteral("in{}"));
    QQuickItem *popup = page->findChild<QQuickItem *>(QStringLiteral("latexCompletionPopup"));
    QVERIFY(popup);
    QVERIFY(popup->isVisible());
    QKeyEvent inlineTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QCoreApplication::sendEvent(&view, &inlineTab);
    QCOMPARE(input->property("text").toString(), QStringLiteral("\\begin{} trailing"));
    editor->setProperty("text", QStringLiteral("\\sec{Title}"));
    input->setProperty("cursorPosition", 4);
    QCOMPARE(page->property("latexCompletion").toString(), QStringLiteral("tion"));
    QKeyEvent braceTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QCoreApplication::sendEvent(&view, &braceTab);
    QCOMPARE(input->property("text").toString(), QStringLiteral("\\section{Title}"));
    editor->setProperty("text", QStringLiteral("\\"));
    input->setProperty("cursorPosition", 1);
    QVERIFY(!page->property("latexCompletion").toString().isEmpty());
    editor->setProperty("text", QStringLiteral("\\a"));
    input->setProperty("cursorPosition", 2);
    QVERIFY(!page->property("latexCompletion").toString().isEmpty());
    editor->setProperty("text", QStringLiteral("\\in"));
    input->setProperty("cursorPosition", 3);
    QCOMPARE(page->property("latexCompletion").toString(), QString());
    editor->setProperty("text", QStringLiteral("\\unknowncommand"));
    input->setProperty("cursorPosition", 15);
    QCOMPARE(page->property("latexCompletion").toString(), QString());
    QVERIFY(!hint->isVisible());
    QVERIFY(!shortcut->property("enabled").toBool());
    editor->setProperty("text", QStringLiteral("\\begin{unknown}"));
    input->setProperty("cursorPosition", 14);
    QVERIFY(!hint->isVisible());
    QVERIFY(!popup->isVisible());
    QVERIFY(!shortcut->property("enabled").toBool());
    editor->setProperty("text", QStringLiteral("\\beg"));
    QVERIFY(QMetaObject::invokeMethod(input, "select", Q_ARG(int, 1), Q_ARG(int, 4)));
    QCOMPARE(page->property("latexCompletion").toString(), QString());
    QVERIFY(QMetaObject::invokeMethod(input, "deselect"));
    page->setProperty("currentFile", QStringLiteral("/refs.bib"));
    input->setProperty("cursorPosition", 4);
    QCOMPARE(page->property("latexCompletion").toString(), QStringLiteral("in{}"));
    page->setProperty("currentFile", QStringLiteral("/notes.txt"));
    QCOMPARE(page->property("latexCompletion").toString(), QString());
    page->setProperty("currentFile", QStringLiteral("/main.tex"));
    editor->setProperty("text", QStringLiteral("ordinary"));
    input->setProperty("cursorPosition", 8);
    QVERIFY(!shortcut->property("enabled").toBool());

    QQmlComponent containerComponent(view.engine());
    containerComponent.setData(
        "import QtQuick 2.5\n"
        "import Sailfish.Silica 1.0\n"
        "Item { property int status: PageStatus.Active; property int activeStatus: PageStatus.Active; "
        "property int inactiveStatus: PageStatus.Inactive; property int navigation: 0; "
        "property int navigationPending: 0; property int direction: 0 }", QUrl());
    QScopedPointer<QObject> container(containerComponent.create());
    QVERIFY2(container, qPrintable(containerComponent.errorString()));
    page->setProperty("__stack_container", QVariant::fromValue(qobject_cast<QQuickItem *>(container.data())));
    QObject *wolframShortcut = page->findChild<QObject *>(QStringLiteral("wolframAlphaShortcut"));
    QQuickItem *wolframPopup = page->findChild<QQuickItem *>(QStringLiteral("wolframAlphaPopup"));
    QObject *wolframText = page->findChild<QObject *>(QStringLiteral("wolframAlphaPopupText"));
    QQuickItem *codePane = page->findChild<QQuickItem *>(QStringLiteral("editorCodePane"));
    QVERIFY(wolframShortcut && wolframPopup && wolframText && codePane);
    QCOMPARE(wolframShortcut->property("portableText").toString(), QStringLiteral("Ctrl+W"));
    QVERIFY(page->property("keyboardShortcutHintText").toString().contains(QStringLiteral("Ctrl+W")));
    input->forceActiveFocus();
    QVERIFY(wolframShortcut->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(wolframShortcut, "activated"));
    QVERIFY(!wolframPopup->isVisible());
    editor->setProperty("text", QStringLiteral("$x=1$"));
    input->setProperty("cursorPosition", 2);
    QVERIFY(!wolframPopup->isVisible());
    QVERIFY(QMetaObject::invokeMethod(wolframShortcut, "activated"));
    QObject *wolframError = page->findChild<QObject *>(QStringLiteral("wolframAlphaError"));
    QVERIFY(wolframError);
    QCOMPARE(wolframError->property("text").toString(), QStringLiteral("Add your WolframAlpha AppID in Settings first."));
    QVERIFY(!wolframPopup->isVisible());
    QVERIFY(wolframText->property("text").toString().isEmpty());
    page->setProperty("wolframVisible", true);
    for (const QSize &size : {QSize(600, 800), QSize(1024, 600)}) {
        view.resize(size);
        QCoreApplication::processEvents();
        QVERIFY(wolframPopup->width() <= codePane->width());
        QVERIFY(wolframPopup->height() <= codePane->height());
        QVERIFY(wolframPopup->x() >= codePane->x());
        QVERIFY(wolframPopup->x() + wolframPopup->width() <= codePane->x() + codePane->width());
        QVERIFY(wolframPopup->y() >= codePane->y());
        QVERIFY(wolframPopup->y() + wolframPopup->height() <= codePane->y() + codePane->height());
    }
    QObject *wolframButton = page->findChild<QObject *>(QStringLiteral("editorWolframAlpha"));
    QObject *wolframIcon = page->findChild<QObject *>(QStringLiteral("editorWolframAlphaIcon"));
    QQuickItem *inputPopup = page->findChild<QQuickItem *>(QStringLiteral("wolframAlphaInputPopup"));
    QObject *formula = page->findChild<QObject *>(QStringLiteral("wolframAlphaInput"));
    QObject *formulaResult = page->findChild<QObject *>(QStringLiteral("wolframAlphaInputResult"));
    QObject *submit = page->findChild<QObject *>(QStringLiteral("wolframAlphaSubmit"));
    QVERIFY(wolframButton && wolframIcon && inputPopup && formula && formulaResult && submit);
    QVERIFY(!page->findChild<QObject *>(QStringLiteral("wolframAlphaInputClose")));
    QVERIFY(!page->findChild<QObject *>(QStringLiteral("wolframAlphaClose")));
    QTRY_COMPARE(wolframIcon->property("status").toInt(), 1);
    const QString iconSource = wolframIcon->property("source").toUrl().toString();
    QVERIFY(iconSource.endsWith(QStringLiteral("rheniumbeta-dark.png"))
            || iconSource.endsWith(QStringLiteral("rheniumbeta-light.png")));
    for (const QString &name : {QStringLiteral("rheniumbeta-dark.png"),
                                QStringLiteral("rheniumbeta-light.png")}) {
        const QImage icon(base.resolved(QUrl(QStringLiteral("../icons/") + name)).toLocalFile());
        QVERIFY(!icon.isNull());
        QCOMPARE(qAlpha(icon.pixel(0, 0)), 0);
        QVERIFY(qAlpha(icon.pixel(icon.width() / 2, icon.height() / 2)) > 0);
    }
    QVERIFY(wolframButton->property("text").toString().isEmpty());
    void *mouseEvent = nullptr;
    QVERIFY(QMetaObject::invokeMethod(wolframButton, "clicked",
                                      QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(inputPopup->isVisible());
    QVERIFY(!wolframPopup->isVisible());
    QVERIFY(!page->property("wolframInputSubmitted").toBool());
    formula->setProperty("text", QStringLiteral("x^2=1"));
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QCoreApplication::sendEvent(formula, &enter);
    QVERIFY(page->property("wolframInputSubmitted").toBool());
    QVERIFY(formulaResult->property("text").toString().isEmpty());
    QCOMPARE(wolframError->property("text").toString(),
             QStringLiteral("Add your WolframAlpha AppID in Settings first."));
    for (const QSize &size : {QSize(600, 800), QSize(1024, 600)}) {
        view.resize(size);
        QCoreApplication::processEvents();
        QQuickItem *parent = inputPopup->parentItem();
        QVERIFY(inputPopup->width() <= parent->width());
        QVERIFY(inputPopup->height() <= parent->height());
        QVERIFY(inputPopup->x() >= 0);
        QVERIFY(inputPopup->x() + inputPopup->width() <= parent->width());
        QVERIFY(inputPopup->y() >= 0);
        QVERIFY(inputPopup->y() + inputPopup->height() <= parent->height());
    }
    QVERIFY(QMetaObject::invokeMethod(page, "dismissUtilityPopups"));
    QVERIFY(!inputPopup->isVisible());

    QObject *reversoButton = page->findChild<QObject *>(QStringLiteral("editorReverso"));
    QObject *reversoShortcut = page->findChild<QObject *>(QStringLiteral("reversoShortcut"));
    QQuickItem *reversoPopup = page->findChild<QQuickItem *>(QStringLiteral("reversoPopup"));
    QObject *reversoInput = page->findChild<QObject *>(QStringLiteral("reversoInput"));
    QObject *reversoResult = page->findChild<QObject *>(QStringLiteral("reversoError"));
    QQuickItem *reversoInputContainer = page->findChild<QQuickItem *>(QStringLiteral("reversoInputContainer"));
    QQuickItem *reversoSubmit = page->findChild<QQuickItem *>(QStringLiteral("reversoSubmit"));
    QVERIFY(reversoButton && reversoShortcut && reversoPopup && reversoInput && reversoResult
            && reversoInputContainer && reversoSubmit);
    QObject *reversoIcon = page->findChild<QObject *>(QStringLiteral("editorReversoIcon"));
    QVERIFY(reversoIcon);
    QTRY_COMPARE(reversoIcon->property("status").toInt(), 1);
    QVERIFY(page->property("keyboardShortcutHintText").toString().contains(QStringLiteral("Ctrl+R")));
    QCOMPARE(reversoShortcut->property("portableText").toString(), QStringLiteral("Ctrl+R"));
    QVERIFY(QMetaObject::invokeMethod(reversoButton, "clicked",
                                      QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(reversoPopup->isVisible());
    QVERIFY(reversoInputContainer->isVisible());
    QVERIFY(reversoSubmit->isVisible());
    QVERIFY(!inputPopup->isVisible());
    QVERIFY(!reversoShortcut->property("enabled").toBool());
    for (const QSize &size : {QSize(600, 800), QSize(1024, 600)}) {
        view.resize(size);
        QCoreApplication::processEvents();
        QQuickItem *parent = reversoPopup->parentItem();
        QVERIFY(reversoPopup->width() <= parent->width());
        QVERIFY(reversoPopup->height() <= parent->height());
        QVERIFY(reversoPopup->x() >= 0);
        QVERIFY(reversoPopup->x() + reversoPopup->width() <= parent->width());
        QVERIFY(reversoPopup->y() >= 0);
        QVERIFY(reversoPopup->y() + reversoPopup->height() <= parent->height());
    }
    QVERIFY(QMetaObject::invokeMethod(reversoPopup, "close"));
    const QString selection = QStringLiteral("first line\n") + QString(1001, QLatin1Char('a'));
    editor->setProperty("text", selection + QStringLiteral(" trailing"));
    QVERIFY(QMetaObject::invokeMethod(input, "select", Q_ARG(int, 0), Q_ARG(int, selection.size())));
    input->forceActiveFocus();
    QVERIFY(reversoShortcut->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(reversoShortcut, "activated"));
    QVERIFY(reversoPopup->isVisible());
    QVERIFY(reversoPopup->property("reverseDirection").toBool());
    QVERIFY(!reversoInputContainer->isVisible());
    QVERIFY(!reversoSubmit->isVisible());
    QCOMPARE(reversoPopup->property("translatedWord").toString(), selection);
    QVERIFY(reversoResult->property("text").toString().contains(QStringLiteral("too long")));
    for (const QSize &size : {QSize(600, 800), QSize(1024, 600)}) {
        view.resize(size);
        QCoreApplication::processEvents();
        const QPointF origin = codePane->mapToItem(reversoPopup->parentItem(), QPointF());
        const QRectF cursor = input->property("cursorRectangle").toRectF();
        const QPointF cursorPoint = input->mapToItem(codePane, cursor.topLeft());
        const qreal cursorTop = qBound(qreal(0), cursorPoint.y(), codePane->height());
        const qreal cursorBottom = qBound(qreal(0), cursorPoint.y() + cursor.height(), codePane->height());
        QVERIFY(reversoPopup->x() >= origin.x() - 0.1);
        QVERIFY(reversoPopup->x() + reversoPopup->width() <= origin.x() + codePane->width() + 0.1);
        QVERIFY(reversoPopup->y() >= origin.y() - 0.1);
        QVERIFY(reversoPopup->y() + reversoPopup->height() <= origin.y() + codePane->height() + 0.1);
        QVERIFY(qAbs(reversoPopup->y() - (origin.y() + cursorBottom)) < 1
                || qAbs(reversoPopup->y() + reversoPopup->height() - (origin.y() + cursorTop)) < 1);
    }
    editor->setProperty("text", QStringLiteral("changed"));
    QVERIFY(!reversoPopup->isVisible());
    editor->setProperty("text", QStringLiteral("ordinary $x^2$ tail"));
    input->setProperty("cursorPosition", 11);
    QVERIFY(QMetaObject::invokeMethod(reversoShortcut, "activated"));
    QVERIFY(!reversoPopup->isVisible());
    QVERIFY(QMetaObject::invokeMethod(input, "select", Q_ARG(int, 0), Q_ARG(int, 14)));
    QVERIFY(QMetaObject::invokeMethod(reversoShortcut, "activated"));
    QVERIFY(!reversoPopup->isVisible());
    editor->setProperty("text", QStringLiteral("ordinary words"));
    input->setProperty("cursorPosition", 3);
    input->forceActiveFocus();
    QObject *sourceLanguage = page->findChild<QObject *>(QStringLiteral("reversoSourceLanguage"));
    QObject *targetLanguage = page->findChild<QObject *>(QStringLiteral("reversoTargetLanguage"));
    QVERIFY(sourceLanguage && targetLanguage);
    targetLanguage->setProperty("currentIndex", sourceLanguage->property("currentIndex"));
    QVERIFY(QMetaObject::invokeMethod(reversoShortcut, "activated"));
    QVERIFY(reversoPopup->isVisible());
    QCOMPARE(reversoPopup->property("translatedWord").toString(), QStringLiteral("ordinary"));
    QVERIFY(!reversoInputContainer->isVisible());
    QVERIFY(QMetaObject::invokeMethod(reversoPopup, "close"));
    QVERIFY(QMetaObject::invokeMethod(reversoButton, "clicked",
                                      QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(reversoPopup->isVisible());
    QVERIFY(reversoInputContainer->isVisible());
    QVERIFY(reversoSubmit->isVisible());
    container->setProperty("status", container->property("inactiveStatus"));
    QVERIFY(!wolframShortcut->property("enabled").toBool());
    QVERIFY(!wolframPopup->isVisible());
    QVERIFY(!reversoShortcut->property("enabled").toBool());
    QVERIFY(!reversoPopup->isVisible());
}

void AutoLoginTests::completionTabHint()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQuickView view;
    view.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    view.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(600, 800);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    view.setSource(base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(view.status() == QQuickView::Ready, qPrintable(view.errors().isEmpty()
             ? QString() : view.errors().first().toString()));
    QQuickItem *page = view.rootObject();
    page->setVisible(true);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    QQuickItem *input = qobject_cast<QQuickItem *>(editor->property("_editor").value<QObject *>());
    QQuickItem *hint = page->findChild<QQuickItem *>(QStringLiteral("latexCompletionHint"));
    QQuickItem *popup = page->findChild<QQuickItem *>(QStringLiteral("latexCompletionPopup"));
    QObject *text = page->findChild<QObject *>(QStringLiteral("latexCompletionPopupText"));
    QVERIFY(input && hint && popup && text);
    page->setProperty("currentFile", QStringLiteral("/main.tex"));
    page->setProperty("initialized", true);
    input->forceActiveFocus();

    for (int i = 1; i <= 5; ++i) {
        editor->setProperty("text", QStringLiteral("\\beg"));
        input->setProperty("cursorPosition", 4);
        QTRY_COMPARE(client.completionHintCount, i);
        QVERIFY(hint->isVisible());
        QVERIFY(!popup->isVisible());
        QCOMPARE(hint->property("text").toString(), QStringLiteral("in{}  <- Press Tab to accept"));
        if (i == 1) {
            editor->setProperty("text", QStringLiteral("\\beg trailing"));
            input->setProperty("cursorPosition", 4);
            QCoreApplication::processEvents();
            QCOMPARE(client.completionHintCount, i);
            QVERIFY(popup->isVisible());
            QCOMPARE(text->property("text").toString(), QStringLiteral("in{}  <- Press Tab to accept"));
        }
        editor->setProperty("text", QStringLiteral("\\be"));
        input->setProperty("cursorPosition", 3);
        QCoreApplication::processEvents();
        QCOMPARE(client.completionHintCount, i);
        editor->setProperty("text", QStringLiteral("plain"));
        QVERIFY(!popup->isVisible());
        QTRY_VERIFY(!page->property("completionWasAvailable").toBool());
    }

    editor->setProperty("text", QStringLiteral("\\beg trailing"));
    input->setProperty("cursorPosition", 4);
    QCOMPARE(client.completionHintCount, 5);
    QVERIFY(popup->isVisible());
    QCOMPARE(text->property("text").toString(), QStringLiteral("in{}"));
    editor->setProperty("text", QStringLiteral("\\beg"));
    input->setProperty("cursorPosition", 4);
    QVERIFY(!popup->isVisible());
    QCOMPARE(hint->property("text").toString(), QStringLiteral("in{}"));
}

void AutoLoginTests::findsAndReplacesText()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQuickView view;
    view.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    view.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    view.resize(600, 800);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    view.setSource(base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(view.status() == QQuickView::Ready, qPrintable(view.errors().isEmpty()
             ? QString() : view.errors().first().toString()));
    QQuickItem *page = view.rootObject();
    page->setVisible(true);
    page->setProperty("initialized", true);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QObject *search = page->findChild<QObject *>(QStringLiteral("searchInput"));
    QObject *replacement = page->findChild<QObject *>(QStringLiteral("replaceInput"));
    QObject *shortcut = page->findChild<QObject *>(QStringLiteral("editorSearchShortcut"));
    QObject *menu = page->findChild<QObject *>(QStringLiteral("editorSearch"));
    QObject *previous = page->findChild<QObject *>(QStringLiteral("searchPrevious"));
    QObject *next = page->findChild<QObject *>(QStringLiteral("searchNext"));
    QObject *close = page->findChild<QObject *>(QStringLiteral("searchClose"));
    QObject *replace = page->findChild<QObject *>(QStringLiteral("searchReplace"));
    QObject *replaceAll = page->findChild<QObject *>(QStringLiteral("searchReplaceAll"));
    QVERIFY(editor && search && replacement && shortcut && menu && previous && next && close && replace && replaceAll);
    QCOMPARE(shortcut->property("portableText").toString(), QStringLiteral("Ctrl+F"));
    QVERIFY(QMetaObject::invokeMethod(shortcut, "activated"));
    QVERIFY(page->property("searchVisible").toBool());
    page->setProperty("searchVisible", false);
    void *mouseEvent = nullptr;
    QVERIFY(QMetaObject::invokeMethod(menu, "clicked",
                                      QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(page->property("searchVisible").toBool());
    QQuickItem *input = qobject_cast<QQuickItem *>(editor->property("_editor").value<QObject *>());
    QVERIFY(input);
    editor->setProperty("text", QStringLiteral("one TWO one"));
    input->setProperty("cursorPosition", 0);
    search->setProperty("text", QStringLiteral("one"));
    replacement->setProperty("text", QStringLiteral("x"));
    QVERIFY(QMetaObject::invokeMethod(next, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(input->property("selectionStart").toInt(), 0);
    QVERIFY(QMetaObject::invokeMethod(next, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(input->property("selectionStart").toInt(), 8);
    QVERIFY(QMetaObject::invokeMethod(page, "findText", Q_ARG(QVariant, false)));
    QCOMPARE(input->property("selectionStart").toInt(), 0);
    QVERIFY(QMetaObject::invokeMethod(previous, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(input->property("selectionStart").toInt(), 8);
    QVERIFY(QMetaObject::invokeMethod(page, "replaceMatch"));
    QCOMPARE(input->property("text").toString(), QStringLiteral("one TWO x"));
    QVERIFY(QMetaObject::invokeMethod(page, "replaceAllMatches"));
    QCOMPARE(input->property("text").toString(), QStringLiteral("x TWO x"));
    QVERIFY(QMetaObject::invokeMethod(input, "undo"));
    QCOMPARE(input->property("text").toString(), QStringLiteral("one TWO x"));
    search->setProperty("text", QStringLiteral("two"));
    QVERIFY(QMetaObject::invokeMethod(page, "findText", Q_ARG(QVariant, false)));
    QCOMPARE(page->property("searchMessage").toString(), QStringLiteral("No matches found."));
    editor->setProperty("text", QStringLiteral("a.$ a.$"));
    search->setProperty("text", QStringLiteral(".$"));
    replacement->setProperty("text", QStringLiteral("$1"));
    QVERIFY(QMetaObject::invokeMethod(page, "replaceAllMatches"));
    QCOMPARE(input->property("text").toString(), QStringLiteral("a$1 a$1"));
    search->setProperty("text", QString());
    QVERIFY(QMetaObject::invokeMethod(page, "replaceAllMatches"));
    QCOMPARE(input->property("text").toString(), QStringLiteral("a$1 a$1"));
    search->setProperty("text", QStringLiteral("a"));
    replacement->setProperty("text", QString());
    QVERIFY(!replace->property("enabled").toBool());
    QVERIFY(!replaceAll->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(page, "replaceMatch"));
    QVERIFY(QMetaObject::invokeMethod(page, "replaceAllMatches"));
    QCOMPARE(input->property("text").toString(), QStringLiteral("a$1 a$1"));
    replacement->setProperty("text", QStringLiteral(" "));
    QVERIFY(replace->property("enabled").toBool());
    QVERIFY(replaceAll->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(page, "replaceAllMatches"));
    QCOMPARE(input->property("text").toString(), QStringLiteral(" $1  $1"));
    QVERIFY(QMetaObject::invokeMethod(close, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(!page->property("searchVisible").toBool());
    QVERIFY(page->property("dirty").toBool());
}

void AutoLoginTests::editorScrollsLongDocuments()
{
    IsolatedAiSettings settings;
    IsolatedAiData aiData;
    LocalOnlyProxy proxy;
    QVERIFY(aiData.saveKey());
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    FakePageStack stack;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QQmlComponent containerComponent(&engine);
    containerComponent.setData(
        "import QtQuick 2.5\n"
        "import Sailfish.Silica 1.0\n"
        "Item { property int status: PageStatus.Active; property int navigation: 0; "
        "property int navigationPending: 0; property int direction: 0 }", QUrl());
    QVERIFY2(containerComponent.isReady(), qPrintable(containerComponent.errorString()));
    QScopedPointer<QObject> container(containerComponent.create());
    QVERIFY(container);
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(600, 800);
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("__stack_container", QVariant::fromValue(qobject_cast<QQuickItem *>(container.data())));
    component.completeCreate();
    page->setProperty("visible", true);
    QQuickItem *pageItem = qobject_cast<QQuickItem *>(page.data());
    pageItem->setParentItem(window.contentItem());
    pageItem->setSize(QSizeF(600, 800));
    QQuickItem *editor = page->findChild<QQuickItem *>(QStringLiteral("draftEditor"));
    QQuickItem *pane = page->findChild<QQuickItem *>(QStringLiteral("editorCodePane"));
    QVERIFY(editor && pane);
    QObject *loading = page->findChild<QObject *>(QStringLiteral("sourceLoadingIndicator"));
    QVERIFY(loading);
    QVERIFY(!loading->property("visible").toBool());
    client.setSourceBusy(true);
    QVERIFY(loading->property("visible").toBool());
    client.setSourceBusy(false);
    QVERIFY(!loading->property("visible").toBool());
    page->setProperty("pendingCompileRoot", QStringLiteral("main.tex"));
    client.setSourceBusy(true);
    QVERIFY(!loading->property("visible").toBool());
    client.setSourceBusy(false);
    client.setSourceError(QStringLiteral("Save failed"));
    QVERIFY(page->property("pendingCompileRoot").toString().isEmpty());
    client.setSourceError(QString());
    client.setSourceBusy(true);
    QVERIFY(loading->property("visible").toBool());
    client.setSourceBusy(false);
    QQuickItem *column = editor->parentItem();
    QVERIFY(column);
    for (QQuickItem *item : column->childItems())
        QVERIFY2(item == editor || !item->inherits("QQuickMouseArea") || item->z() <= editor->z(),
                 "An overlay must not intercept editor scrolling");
    editor->setProperty("text", QStringLiteral("Line of text\n").repeated(100) + QStringLiteral("needle\nneedle"));
    renderControl.polishItems();
    QTRY_VERIFY(pane->property("contentHeight").toReal() > pane->height());
    QObject *search = page->findChild<QObject *>(QStringLiteral("searchInput"));
    QQuickItem *panel = page->findChild<QQuickItem *>(QStringLiteral("editorSearchPanel"));
    QVERIFY(search && panel);
    page->setProperty("searchVisible", true);
    QQuickItem *actions = page->findChild<QQuickItem *>(QStringLiteral("searchActions"));
    QQuickItem *row = page->findChild<QQuickItem *>(QStringLiteral("searchActionsRow"));
    QVERIFY(actions && row);
    renderControl.polishItems();
    const QStringList actionNames = {QStringLiteral("searchPrevious"), QStringLiteral("searchNext"),
                                     QStringLiteral("searchReplace"), QStringLiteral("searchReplaceAll"),
                                     QStringLiteral("searchClose")};
    qreal previousRight = 0;
    for (const QString &name : actionNames) {
        QQuickItem *item = page->findChild<QQuickItem *>(name);
        QVERIFY(item);
        QCOMPARE(item->parentItem(), row);
        QVERIFY(item->x() >= previousRight);
        previousRight = item->x() + item->width();
        QCOMPARE(item->y() + item->height() / 2, row->height() / 2);
        if (name == QStringLiteral("searchPrevious") || name == QStringLiteral("searchNext")
                || name == QStringLiteral("searchClose"))
            QCOMPARE(item->width(), item->height());
    }
    QVERIFY(actions->property("contentWidth").toReal() >= previousRight);
    const QStringList iconNames = {QStringLiteral("searchPrevious"), QStringLiteral("searchNext"),
                                   QStringLiteral("searchClose")};
    const QStringList iconSources = {QStringLiteral("image://theme/icon-m-up-alt"),
                                     QStringLiteral("image://theme/icon-m-down-alt"),
                                     QStringLiteral("image://theme/icon-m-cancel")};
    for (int i = 0; i < iconNames.size(); ++i) {
        QObject *button = page->findChild<QObject *>(iconNames.at(i));
        QObject *icon = button->findChild<QObject *>(QStringLiteral("image"));
        QVERIFY(icon);
        QCOMPARE(icon->property("source").toUrl().toString(), iconSources.at(i));
    }
    search->setProperty("text", QStringLiteral("needle"));
    page->setProperty("initialized", true);
    QQuickItem *searchField = qobject_cast<QQuickItem *>(search->property("_editor").value<QObject *>());
    QQuickItem *textInput = qobject_cast<QQuickItem *>(editor->property("_editor").value<QObject *>());
    QObject *previousShortcut = page->findChild<QObject *>(QStringLiteral("searchPreviousShortcut"));
    QObject *nextShortcut = page->findChild<QObject *>(QStringLiteral("searchNextShortcut"));
    QVERIFY(searchField && textInput && previousShortcut && nextShortcut);
    window.show();
    window.requestActivate();
    textInput->forceActiveFocus();
    QTRY_VERIFY(textInput->hasActiveFocus());
    OpenRouterClient *aiClient = page->findChild<OpenRouterClient *>(QStringLiteral("editorAiClient"));
    QVERIFY(aiClient);
    QVERIFY(aiClient->authenticated());
    const QString longContext = QStringLiteral("a").repeated(600) + QStringLiteral("b").repeated(200);
    QVariant contextResult;
    QVERIFY(QMetaObject::invokeMethod(page.data(), "aiCompletionContext", Q_RETURN_ARG(QVariant, contextResult),
                                      Q_ARG(QVariant, longContext), Q_ARG(QVariant, 600)));
    const QVariantMap context = contextResult.value<QJSValue>().toVariant().toMap();
    QCOMPARE(context.value(QStringLiteral("before")).toString(), QStringLiteral("a").repeated(512));
    QCOMPARE(context.value(QStringLiteral("after")).toString(), QStringLiteral("b").repeated(128));
    const bool oldAiEnabled = aiClient->aiEnabled();
    aiClient->setAiEnabled(false);
    const int disabledPushes = stack.pushes;
    QTest::keyClick(&window, Qt::Key_I, Qt::ControlModifier);
    QTest::keyClick(&window, Qt::Key_I, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(stack.pushes, disabledPushes);
    QVERIFY(!aiClient->busy());
    aiClient->setAiEnabled(true);
    editor->setProperty("text", QStringLiteral("\\beg"));
    textInput->setProperty("cursorPosition", 4);
    QCOMPARE(page->property("latexCompletion").toString(), QStringLiteral("in{}"));
    QTest::qWait(3200);
    QVERIFY(!aiClient->busy());
    QTest::keyClick(&window, Qt::Key_I, Qt::ControlModifier);
    QVERIFY(aiClient->busy());
    QVERIFY(page->property("aiCompletionPending").toBool());
    QQuickItem *aiProgress = page->findChild<QQuickItem *>(QStringLiteral("aiCompletionProgress"));
    QVERIFY(aiProgress && aiProgress->isVisible());
    QCOMPARE(aiProgress->parentItem(), pane->parentItem());
    QVERIFY(aiProgress->width() > 0 && aiProgress->width() <= pane->width());
    QCOMPARE(aiProgress->property("leftMargin").toReal(), qreal(0));
    QCOMPARE(aiProgress->property("rightMargin").toReal(), qreal(0));
    const QRectF cursorRect = textInput->property("cursorRectangle").toRectF();
    const QPointF cursorPoint = textInput->mapToItem(pane, cursorRect.topLeft());
    QCOMPARE(aiProgress->x(), pane->x() + qMax(qreal(0), qMin(pane->width() - aiProgress->width(), cursorPoint.x())));
    QCOMPARE(aiProgress->y(), pane->y() + qMax(qreal(0), cursorPoint.y() + cursorRect.height()));
    QCOMPARE(page->property("latexCompletion").toString(), QStringLiteral("in{}"));
    emit aiClient->resultReady(QStringLiteral(
        "```json\n{\"action\":\"replace\",\"old_text\":\"\\\\beg\",\"new_text\":\"\\\\begin{}\"}\n```"));
    aiClient->cancel();
    QVERIFY(!aiProgress->isVisible());
    QCOMPARE(page->property("aiSuggestion").toString(), QStringLiteral("\\begin{}"));
    QVERIFY(page->property("latexCompletion").toString().isEmpty());
    QQuickItem *popup = page->findChild<QQuickItem *>(QStringLiteral("latexCompletionPopup"));
    QObject *popupText = page->findChild<QObject *>(QStringLiteral("latexCompletionPopupText"));
    QVERIFY(popup && popupText && popup->isVisible());
    QVERIFY(popupText->property("text").toString().contains(QStringLiteral("\\beg")));
    QVERIFY(popupText->property("text").toString().contains(QStringLiteral("\\begin{}")));
    QTest::keyClick(&window, Qt::Key_Tab);
    QCOMPARE(textInput->property("text").toString(), QStringLiteral("\\begin{}"));

    textInput->setProperty("cursorPosition", textInput->property("text").toString().length());
    QTest::keyClick(&window, Qt::Key_I, Qt::ControlModifier);
    QVERIFY(aiClient->busy());
    textInput->setProperty("cursorPosition", 1);
    QVERIFY(!aiClient->busy());
    QVERIFY(!aiProgress->isVisible());
    QVERIFY(!page->property("aiCompletionPending").toBool());
    emit aiClient->resultReady(QStringLiteral(" stale"));
    QVERIFY(page->property("aiSuggestion").toString().isEmpty());
    textInput->setProperty("cursorPosition", textInput->property("text").toString().length());
    QTest::keyClick(&window, Qt::Key_I, Qt::ControlModifier);
    QVERIFY(aiClient->busy());
    client.offline = true;
    emit client.offlineChanged();
    QVERIFY(!aiClient->busy());
    QVERIFY(!page->property("aiCompletionPending").toBool());
    client.offline = false;
    emit client.offlineChanged();
    const int pushes = stack.pushes;
    QTest::keyClick(&window, Qt::Key_I, Qt::ControlModifier | Qt::ShiftModifier);
    QQuickItem *generatorPopup = page->findChild<QQuickItem *>(QStringLiteral("aiGeneratorPopup"));
    QVERIFY(generatorPopup);
    QTRY_VERIFY(generatorPopup->isVisible());
    QCOMPARE(stack.pushes, pushes);
    QVERIFY(QMetaObject::invokeMethod(generatorPopup, "close"));
    QTest::qWait(20);
    textInput->forceActiveFocus();
    editor->setProperty("text", QStringLiteral("Line of text\n").repeated(100) + QStringLiteral("needle\nneedle"));
    const int cursor = textInput->property("text").toString().length();
    textInput->setProperty("cursorPosition", cursor);
    page->setProperty("aiRequestText", editor->property("text"));
    page->setProperty("aiRequestFile", page->property("currentFile"));
    page->setProperty("aiRequestPosition", cursor);
    page->setProperty("aiCompletionPending", true);
    emit aiClient->resultReady(QStringLiteral("{\"action\":\"insert\",\"new_text\":\" AI\"}"));
    QCOMPARE(page->property("aiSuggestion").toString(), QStringLiteral(" AI"));
    QTest::keyClick(&window, Qt::Key_Tab);
    QTRY_VERIFY(textInput->property("text").toString().endsWith(QStringLiteral("needle AI")));
    page->setProperty("aiRequestText", QStringLiteral("stale"));
    page->setProperty("aiRequestPosition", textInput->property("cursorPosition"));
    page->setProperty("aiCompletionPending", true);
    emit aiClient->resultReady(QStringLiteral(" stale"));
    QVERIFY(page->property("aiSuggestion").toString().isEmpty());
    const QString beforeMidline = textInput->property("text").toString();
    const int midlinePosition = beforeMidline.length() - 3;
    textInput->setProperty("cursorPosition", midlinePosition);
    page->setProperty("aiSuggestion", QStringLiteral("inline"));
    page->setProperty("aiRequestText", editor->property("text"));
    page->setProperty("aiRequestFile", page->property("currentFile"));
    page->setProperty("aiRequestPosition", midlinePosition);
    page->setProperty("aiCompletionStart", midlinePosition);
    page->setProperty("aiCompletionEnd", midlinePosition);
    QVERIFY(popup && popupText);
    QVERIFY(popup->isVisible());
    QCOMPARE(popupText->property("text").toString(), QStringLiteral("inline"));
    QTest::keyClick(&window, Qt::Key_Tab);
    QCOMPARE(textInput->property("text").toString(),
             beforeMidline.left(midlinePosition) + QStringLiteral("inline") + beforeMidline.mid(midlinePosition));

    editor->setProperty("text", QStringLiteral("xabcx"));
    textInput->setProperty("cursorPosition", 3);
    page->setProperty("aiRequestText", editor->property("text"));
    page->setProperty("aiRequestFile", page->property("currentFile"));
    page->setProperty("aiRequestPosition", 3);
    page->setProperty("aiCompletionPending", true);
    emit aiClient->resultReady(QStringLiteral("{\"action\":\"replace\",\"old_text\":\"abc\",\"new_text\":\"z\"}"));
    QCOMPARE(page->property("aiCompletionStart").toInt(), 1);
    QCOMPARE(page->property("aiCompletionEnd").toInt(), 4);
    QTest::keyClick(&window, Qt::Key_Tab);
    QCOMPARE(textInput->property("text").toString(), QStringLiteral("xzx"));

    editor->setProperty("text", QStringLiteral("aaaa"));
    textInput->setProperty("cursorPosition", 2);
    page->setProperty("aiRequestText", editor->property("text"));
    page->setProperty("aiRequestFile", page->property("currentFile"));
    page->setProperty("aiRequestPosition", 2);
    page->setProperty("aiCompletionPending", true);
    emit aiClient->resultReady(QStringLiteral("{\"action\":\"replace\",\"old_text\":\"aa\",\"new_text\":\"z\"}"));
    QVERIFY(page->property("aiSuggestion").toString().isEmpty());
    QVERIFY(!page->property("aiCompletionError").toString().isEmpty());
    QCOMPARE(textInput->property("text").toString(), QStringLiteral("aaaa"));

    page->setProperty("aiCompletionPending", true);
    emit aiClient->resultReady(QStringLiteral("{\"action\":\"replace\",\"old_text\":\"missing\",\"new_text\":\"z\"}"));
    QVERIFY(page->property("aiSuggestion").toString().isEmpty());
    QVERIFY(!page->property("aiCompletionError").toString().isEmpty());
    page->setProperty("aiCompletionPending", true);
    emit aiClient->resultReady(QStringLiteral("not JSON"));
    QVERIFY(page->property("aiSuggestion").toString().isEmpty());
    QVERIFY(!page->property("aiCompletionError").toString().isEmpty());
    QObject *aiErrorNotice = page->findChild<QObject *>(QStringLiteral("aiCompletionErrorNotice"));
    QVERIFY(aiErrorNotice);
    QVERIFY(!popup->isVisible());
    QCOMPARE(aiErrorNotice->property("text").toString(), page->property("aiCompletionError").toString());

    QCoreApplication::processEvents();
    QTest::keyClick(&window, Qt::Key_I, Qt::ControlModifier);
    QVERIFY(aiClient->busy());
    QTRY_VERIFY(!aiClient->busy());
    QVERIFY(!aiProgress->isVisible());
    QVERIFY(!aiClient->error().isEmpty());
    QCOMPARE(page->property("aiCompletionError").toString(), aiClient->error());
    QVERIFY(!popup->isVisible());
    QCOMPARE(aiErrorNotice->property("text").toString(), aiClient->error());
    const int errorChatPushes = stack.pushes;
    QTest::keyClick(&window, Qt::Key_I, Qt::ControlModifier | Qt::ShiftModifier);
    QTRY_VERIFY(generatorPopup->isVisible());
    QCOMPARE(stack.pushes, errorChatPushes);
    OpenRouterClient *generatorClient = page->findChild<OpenRouterClient *>(QStringLiteral("aiGeneratorClient"));
    QVERIFY(generatorClient);
    QVERIFY(generatorClient != aiClient);
    QCOMPARE(generatorPopup->property("client").value<QObject *>(), static_cast<QObject *>(generatorClient));
    QVERIFY(generatorClient->authenticated());
    QVERIFY(generatorClient->error().isEmpty());
    QVERIFY(!aiClient->error().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(generatorPopup, "close"));
    textInput->forceActiveFocus();
    aiClient->signOut();
    QVERIFY(!aiClient->authenticated());
    for (int attempt = 0; attempt < 2; ++attempt) {
        QTest::keyClick(&window, Qt::Key_I, Qt::ControlModifier);
        QVERIFY(!aiClient->busy());
        QVERIFY(!page->property("aiCompletionPending").toBool());
        QVERIFY(!page->property("aiCompletionError").toString().isEmpty());
        QVERIFY(popup->isVisible());
        QCOMPARE(popupText->property("text").toString(), aiClient->error());
    }
    aiClient->setAiEnabled(oldAiEnabled);
    editor->setProperty("text", QStringLiteral("Line of text\n").repeated(100) + QStringLiteral("needle\nneedle"));
    searchField->forceActiveFocus();
    QTRY_VERIFY(searchField->hasActiveFocus());
    QVERIFY(previousShortcut->property("enabled").toBool());
    QVERIFY(nextShortcut->property("enabled").toBool());
    textInput->setProperty("cursorPosition", 0);
    QTest::keyClick(&window, Qt::Key_Down);
    const int first = textInput->property("selectionStart").toInt();
    QCOMPARE(first, QStringLiteral("Line of text\n").repeated(100).size());
    QTest::keyClick(&window, Qt::Key_Down);
    QCOMPARE(textInput->property("selectionStart").toInt(), first + 7);
    QTest::keyClick(&window, Qt::Key_Up);
    QCOMPARE(textInput->property("selectionStart").toInt(), first);
    QTest::keyClick(&window, Qt::Key_Escape);
    QVERIFY(!page->property("searchVisible").toBool());
    page->setProperty("searchVisible", true);
    QObject *replaceField = page->findChild<QObject *>(QStringLiteral("replaceInput"));
    QVERIFY(replaceField);
    QQuickItem *replaceEditor = qobject_cast<QQuickItem *>(replaceField->property("_editor").value<QObject *>());
    QVERIFY(replaceEditor);
    replaceEditor->forceActiveFocus();
    QTRY_VERIFY(replaceEditor->hasActiveFocus());
    QTest::keyClick(&window, Qt::Key_Down);
    QCOMPARE(textInput->property("selectionStart").toInt(), first + 7);
    replaceField->setProperty("text", QStringLiteral("x"));
    QObject *replaceShortcut = page->findChild<QObject *>(QStringLiteral("searchReplaceShortcut"));
    QVERIFY(replaceShortcut);
    QVERIFY(replaceShortcut->property("enabled").toBool());
    QTest::keyClick(&window, Qt::Key_Tab);
    QVERIFY(textInput->property("text").toString().endsWith(QStringLiteral("needle\nx")));
    QVERIFY(replaceEditor->hasActiveFocus());
    searchField->forceActiveFocus();
    QTRY_VERIFY(searchField->hasActiveFocus());
    QTest::keyClick(&window, Qt::Key_Tab);
    QVERIFY(textInput->property("text").toString().endsWith(QStringLiteral("x\nx")));
    QVERIFY(searchField->hasActiveFocus());
    editor->setProperty("text", QStringLiteral("Line of text\n").repeated(100) + QStringLiteral("needle\nneedle"));
    client.offline = true;
    emit client.offlineChanged();
    QVERIFY(!replaceShortcut->property("enabled").toBool());
    client.offline = false;
    emit client.offlineChanged();
    QTest::keyClick(&window, Qt::Key_Escape);
    QVERIFY(!page->property("searchVisible").toBool());
    page->setProperty("searchVisible", true);
    textInput->forceActiveFocus();
    QTRY_VERIFY(textInput->hasActiveFocus());
    QVERIFY(!nextShortcut->property("enabled").toBool());
    QVERIFY(!replaceShortcut->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(page.data(), "findText", Q_ARG(QVariant, false)));
    QVERIFY(pane->property("contentY").toReal() > 0);
    QVERIFY(panel->isVisible());
    QCOMPARE(panel->y(), qreal(0));
    QTest::keyClick(&window, Qt::Key_Escape);
    QVERIFY(!page->property("searchVisible").toBool());
    QVERIFY(!nextShortcut->property("enabled").toBool());
    const qreal bottom = pane->property("contentHeight").toReal() - pane->height();
    QVERIFY(pane->setProperty("contentY", bottom));
    QCOMPARE(pane->property("contentY").toReal(), bottom);
    pane->setProperty("contentY", 0);
    window.show();
    const QPointF point = pane->mapToScene(QPointF(pane->width() / 2, pane->height() / 2));
    QWheelEvent wheel(point, -120, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &wheel);
    QVERIFY(pane->property("contentY").toReal() > 0);
    QQuickItem *appBar = page->findChild<QQuickItem *>(QStringLiteral("editorAppBar"));
    QVERIFY(appBar);
    QVERIFY(!page->findChild<QObject *>(QStringLiteral("editorPulleyWheel")));
    QWheelEvent wheelUp(point, 120, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &wheelUp);
    QCOMPARE(pane->property("contentY").toReal(), 0.0);
    page->setProperty("zoomTarget", QStringLiteral("pdf"));
    QWheelEvent editorZoomIn(point, 120, Qt::NoButton, Qt::ControlModifier);
    QCoreApplication::sendEvent(&window, &editorZoomIn);
    QCOMPARE(client.editorFontScale, 110);
    QCOMPARE(page->property("zoomTarget").toString(), QStringLiteral("editor"));
    QCOMPARE(pane->property("contentY").toReal(), 0.0);
    QWheelEvent editorZoomOut(point, -120, Qt::NoButton, Qt::ControlModifier);
    QCoreApplication::sendEvent(&window, &editorZoomOut);
    QCOMPARE(client.editorFontScale, 100);

    const QString pdfPath = QDir(directory.path()).filePath(QStringLiteral("scroll.pdf"));
    {
        QPdfWriter writer(pdfPath);
        QPainter painter(&writer);
        QVERIFY(painter.isActive());
        painter.drawText(100, 100, QStringLiteral("First page"));
        QVERIFY(writer.newPage());
        painter.drawText(100, 100, QStringLiteral("Second page"));
    }
    page->setProperty("largeScreen", true);
    client.twoPaneLayout = true;
    emit client.twoPaneLayoutChanged();
    window.setGeometry(0, 0, 800, 600);
    pageItem->setSize(QSizeF(800, 600));
    textInput->forceActiveFocus();
    QTRY_VERIFY(textInput->hasActiveFocus());
    const int midDocument = QStringLiteral("Line of text\n").repeated(40).length();
    textInput->setProperty("cursorPosition", midDocument);
    QQuickItem *contentItem = qobject_cast<QQuickItem *>(pane->property("contentItem").value<QObject *>());
    QVERIFY(contentItem);
    const QRectF beforePolishCursor = textInput->property("cursorRectangle").toRectF();
    const QPointF documentPoint = textInput->mapToItem(contentItem, beforePolishCursor.topLeft());
    pane->setProperty("contentY", qMax(qreal(0), documentPoint.y() - pane->height() / 2));
    page->setProperty("aiRequestPosition", midDocument);
    page->setProperty("aiCompletionPending", true);
    renderControl.polishItems();
    QVERIFY(aiProgress->isVisible());
    QVERIFY(aiProgress->width() > 0 && aiProgress->width() <= pane->width());
    const QRectF middleCursor = textInput->property("cursorRectangle").toRectF();
    const QPointF middlePoint = textInput->mapToItem(pane, middleCursor.topLeft());
    QCOMPARE(aiProgress->x(), pane->x() + qMax(qreal(0), qMin(pane->width() - aiProgress->width(), middlePoint.x())));
    const qreal expectedY = middlePoint.y() + middleCursor.height() + aiProgress->height() <= pane->height()
            ? qMax(qreal(0), middlePoint.y() + middleCursor.height())
            : qMax(qreal(0), middlePoint.y() - aiProgress->height());
    QCOMPARE(aiProgress->y(), pane->y() + expectedY);
    page->setProperty("aiSuggestion", QStringLiteral("OpenRouter suggestion"));
    QVERIFY(popup->isVisible());
    QCOMPARE(popupText->property("text").toString(), QStringLiteral("OpenRouter suggestion"));
    QVERIFY(popup->x() >= 0 && popup->x() + popup->width() <= pane->width());
    QVERIFY(popup->y() >= 0 && popup->y() + popup->height() <= pane->height());
    page->setProperty("aiSuggestion", QString());
    const qreal previousY = aiProgress->y();
    pane->setProperty("contentY", pane->property("contentY").toReal() + 20);
    QCOMPARE(aiProgress->y(), previousY - 20);
    client.pdfOnLeft = true;
    emit client.pdfOnLeftChanged();
    const QPointF movedPoint = textInput->mapToItem(pane, middleCursor.topLeft());
    QCOMPARE(aiProgress->x(), pane->x() + qMax(qreal(0), qMin(pane->width() - aiProgress->width(), movedPoint.x())));
    QVERIFY(aiProgress->x() + aiProgress->width() <= pane->x() + pane->width());
    client.pdfOnLeft = false;
    emit client.pdfOnLeftChanged();
    page->setProperty("aiCompletionPending", false);
    client.setPdfPath(pdfPath);
    QObject *loader = page->findChild<QObject *>(QStringLiteral("pdfLoader"));
    QVERIFY(loader);
    QObject *preview = loader->property("item").value<QObject *>();
    QVERIFY(preview);
    QTRY_COMPARE(preview->property("status").toInt(), 2);
    renderControl.polishItems();
    QQuickItem *pdfPane = page->findChild<QQuickItem *>(QStringLiteral("editorPdfPane"));
    QVERIFY(pdfPane);
    const QPointF pdfPoint = pdfPane->mapToScene(QPointF(pdfPane->width() / 2, pdfPane->height() / 2));
    const QPointF editorPoint = pane->mapToScene(QPointF(pane->width() / 2, pane->height() / 2));
    QTest::mouseMove(&window, pdfPoint.toPoint());
    page->setProperty("zoomTarget", QStringLiteral("pdf"));
    QTest::mouseMove(&window, editorPoint.toPoint());
    QTRY_COMPARE(page->property("zoomTarget").toString(), QStringLiteral("editor"));
    page->setProperty("zoomTarget", QStringLiteral("editor"));
    QTest::mouseMove(&window, pdfPoint.toPoint());
    QTRY_COMPARE(page->property("zoomTarget").toString(), QStringLiteral("pdf"));
    QSignalSpy pdfClicks(preview, SIGNAL(clicked()));
    QVERIFY(pdfClicks.isValid());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, pdfPoint.toPoint());
    QTRY_COMPARE(pdfClicks.count(), 1);
    const qreal originalZoom = preview->property("zoom").toReal();
    window.requestActivate();
    QTest::keyClick(&window, Qt::Key_Plus, Qt::ControlModifier);
    QVERIFY(preview->property("zoom").toReal() > originalZoom);
    QTest::keyClick(&window, Qt::Key_Minus, Qt::ControlModifier);
    QVERIFY(qAbs(preview->property("zoom").toReal() - originalZoom) < 0.001);
    QTest::mouseMove(&window, editorPoint.toPoint());
    QTRY_COMPARE(page->property("zoomTarget").toString(), QStringLiteral("editor"));
    QTest::keyClick(&window, Qt::Key_Plus, Qt::ControlModifier);
    QCOMPARE(client.editorFontScale, 110);
    QTest::keyClick(&window, Qt::Key_Minus, Qt::ControlModifier);
    QCOMPARE(client.editorFontScale, 100);
    QWheelEvent pdfZoomIn(pdfPoint, 120, Qt::NoButton, Qt::ControlModifier);
    QCoreApplication::sendEvent(&window, &pdfZoomIn);
    QVERIFY(preview->property("zoom").toReal() > originalZoom);
    QCOMPARE(page->property("zoomTarget").toString(), QStringLiteral("pdf"));
    QWheelEvent pdfZoomOut(pdfPoint, -120, Qt::NoButton, Qt::ControlModifier);
    QCoreApplication::sendEvent(&window, &pdfZoomOut);
    QVERIFY(qAbs(preview->property("zoom").toReal() - originalZoom) < 0.001);
    QTest::mouseMove(&window, pdfPoint.toPoint());
    QTest::qWait(250);
    QWheelEvent pdfScroll(pdfPoint, -120, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &pdfScroll);
    QTRY_VERIFY(preview->property("contentY").toReal() > 0);
    QTest::qWait(500);
    client.setPdfPath(QString());
    QTest::qWait(100);
}

void AutoLoginTests::offlineEditorDoesNotUseLegacyDraft()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    client.offline = true;
    QVERIFY(drafts.saveFile(client.server(), QStringLiteral("one"), QStringLiteral("/main.tex"),
                            QStringLiteral("another account's draft")));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("projectId", QStringLiteral("one"));
    component.completeCreate();
    QCOMPARE(client.mainOpens, 1);
    client.setSource(QStringLiteral("/main.tex"), QStringLiteral("cached server text"));
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    QCOMPARE(editor->property("text").toString(), QStringLiteral("cached server text"));
    QObject *input = editor->property("_editor").value<QObject *>();
    QVERIFY(input);
    QVERIFY(input->property("readOnly").toBool());
    client.error = QStringLiteral("connection failed");
    emit client.errorChanged();
    QObject *error = page->findChild<QObject *>(QStringLiteral("editorError"));
    QVERIFY(error);
    QCOMPARE(error->property("text").toString(), QStringLiteral("connection failed"));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "saveAndCompile"));
    QCOMPARE(client.saves, 0);
    QCOMPARE(client.compiles, 0);
    QVERIFY(drafts.loadFile(client.server(), QStringLiteral("one"), QStringLiteral("/main.tex")));
    QCOMPARE(drafts.text(), QStringLiteral("another account's draft"));
    client.offline = false;
    emit client.offlineChanged();
    QVERIFY(client.openedPath.isEmpty());
    emit client.reconnected();
    QCOMPARE(client.openedPath, QStringLiteral("/main.tex"));
}

void AutoLoginTests::projectViewFiltersArchived()
{
    FakeProjectClient client;
    client.projectsCached = true;
    client.projectsError = QStringLiteral("Project refresh failed");
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    property var projectsPage
    initialPage: Component { Page {} }
    function openProjects() {
        projectsPage = pageStack.push(Qt.resolvedUrl("ProjectsPage.qml"), {}, PageStackAction.Immediate)
    }
}
)QML", base);
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    QScopedPointer<QQuickItem> root(qobject_cast<QQuickItem *>(component.create()));
    QVERIFY2(root, qPrintable(component.errorString()));
    root->setParentItem(window.contentItem());
    const QSize wideSize(1024, 800);
    window.resize(wideSize);
    window.contentItem()->setSize(wideSize);
    root->setSize(wideSize);
    QVERIFY(QMetaObject::invokeMethod(root.data(), "openProjects"));
    QQuickItem *page = root->property("projectsPage").value<QQuickItem *>();
    QVERIFY(page);
    QVERIFY(page->property("backNavigation").toBool());
    QObject *list = page->findChild<QObject *>(QStringLiteral("projectList"));
    QQuickItem *status = page->findChild<QQuickItem *>(QStringLiteral("projectsStatus"));
    QQuickItem *statusLabel = page->findChild<QQuickItem *>(QStringLiteral("projectsStatusLabel"));
    QObject *create = page->findChild<QObject *>(QStringLiteral("createProject"));
    QObject *archive = page->findChild<QObject *>(QStringLiteral("showArchived"));
    QObject *trash = page->findChild<QObject *>(QStringLiteral("showTrash"));
    QObject *server = page->findChild<QObject *>(QStringLiteral("changeServer"));
    QObject *settings = page->findChild<QObject *>(QStringLiteral("projectSettings"));
    QQuickItem *appBar = page->findChild<QQuickItem *>(QStringLiteral("projectsAppBar"));
    QQuickItem *listItem = qobject_cast<QQuickItem *>(list);
    QQuickItem *birches = page->findChild<QQuickItem *>(QStringLiteral("seasonalBirches"));
    QQuickItem *birchesLeft = page->findChild<QQuickItem *>(QStringLiteral("seasonalBirchesLeft"));
    QQuickItem *birchesRight = page->findChild<QQuickItem *>(QStringLiteral("seasonalBirchesRight"));
    QVERIFY(list);
    QVERIFY(appBar && listItem && birches && birchesLeft && birchesRight);
    for (const auto &season : {qMakePair(0, QStringLiteral("winter")),
                               qMakePair(2, QStringLiteral("spring")),
                               qMakePair(5, QStringLiteral("summer")),
                               qMakePair(8, QStringLiteral("autumn")),
                               qMakePair(11, QStringLiteral("winter"))}) {
        birches->setProperty("month", season.first);
        QCOMPARE(birches->property("season").toString(), season.second);
        QVERIFY(birchesLeft->property("source").toUrl().toString().contains(season.second));
        QTRY_COMPARE(birchesLeft->property("status").toInt(), 1);
        QTRY_COMPARE(birchesRight->property("status").toInt(), 1);
    }
    for (const QSize size : {QSize(360, 800), QSize(800, 360)}) {
        window.resize(size);
        window.contentItem()->setSize(size);
        root->setSize(size);
        QCoreApplication::processEvents();
        renderControl.polishItems();
        QCOMPARE(birches->height(), page->height() / 6);
        QCOMPARE(birchesRight->property("visible").toBool(), size.width() == 800);
        QVERIFY(birchesLeft->width() <= page->width());
        if (birchesRight->property("visible").toBool())
            QVERIFY(birchesRight->x() - birchesLeft->width() >= page->width() / 3 - 0.1);
    }
    window.resize(wideSize);
    window.contentItem()->setSize(wideSize);
    root->setSize(wideSize);
    QCoreApplication::processEvents();
    renderControl.polishItems();
    QTRY_VERIFY(appBar->property("actionsMeasured").toBool());
    QVERIFY(status && statusLabel);
    const QQuickItem *header = list->property("headerItem").value<QQuickItem *>();
    QVERIFY(header);
    for (const QQuickItem *item : header->childItems())
        QVERIFY(item->property("text").toString() != client.projectsError);
    QVERIFY(!page->findChild<QObject *>(QStringLiteral("refreshProjects")));
    QVERIFY(!page->findChild<QObject *>(QStringLiteral("projectsRefreshSpacer")));
    QVERIFY(create && archive && trash && server && settings);
    const QList<QQuickItem *> actionOrder = {
        qobject_cast<QQuickItem *>(create), qobject_cast<QQuickItem *>(archive),
        qobject_cast<QQuickItem *>(trash), qobject_cast<QQuickItem *>(server),
        qobject_cast<QQuickItem *>(settings)
    };
    const QList<QQuickItem *> appBarItems = actionOrder.first()->parentItem()->childItems();
    QVERIFY(appBarItems.contains(status));
    for (int i = 0; i + 1 < actionOrder.size(); ++i) {
        const int position = appBarItems.indexOf(actionOrder.at(i));
        QVERIFY(position >= 0);
        QVERIFY(position < appBarItems.indexOf(actionOrder.at(i + 1)));
    }
    QCOMPARE(create->property("text").toString(), QStringLiteral("New project"));
    QCOMPARE(archive->property("text").toString(), QStringLiteral("Archive"));
    QCOMPARE(trash->property("text").toString(), QStringLiteral("Trash"));
    QCOMPARE(server->property("text").toString(), QStringLiteral("Server"));
    QCOMPARE(settings->property("text").toString(), QStringLiteral("Settings"));
    QVERIFY(!appBar->property("compactActions").toBool());
    QVERIFY(!status->isVisible());
    client.offline = true;
    emit client.offlineChanged();
    QVERIFY(appBar->isVisible());
    QVERIFY(status->isVisible());
    QVERIFY(!status->property("loading").toBool());
    QCOMPARE(statusLabel->property("text").toString(), QStringLiteral("Offline"));
    for (const QSize &size : {QSize(560, 800), QSize(600, 800), QSize(800, 600),
                              QSize(1024, 800)}) {
        window.resize(size);
        window.contentItem()->setSize(size);
        root->setSize(size);
        QCoreApplication::processEvents();
        renderControl.polishItems();
        QTRY_COMPARE(page->width(), qreal(size.width()));
        QCOMPARE(appBar->width(), page->width());
        if (size.width() == 560) {
            QVERIFY(appBar->property("compactActions").toBool());
            const QList<QQuickItem *> buttons = {
                qobject_cast<QQuickItem *>(create), qobject_cast<QQuickItem *>(archive),
                qobject_cast<QQuickItem *>(trash), qobject_cast<QQuickItem *>(server),
                qobject_cast<QQuickItem *>(settings)
            };
            const QStringList contexts = {
                QStringLiteral("New project"), QStringLiteral("Archive"),
                QStringLiteral("Trash"), QStringLiteral("Server"),
                QStringLiteral("Settings")
            };
            for (int i = 0; i < buttons.size(); ++i) {
                QVERIFY(buttons.at(i)->isVisible());
                QVERIFY(buttons.at(i)->width() > 0);
                QVERIFY(buttons.at(i)->property("text").toString().isEmpty());
                QCOMPARE(buttons.at(i)->property("context").toString(), contexts.at(i));
            }
        } else if (size.width() == 1024) {
            QVERIFY(!appBar->property("compactActions").toBool());
            QCOMPARE(create->property("text").toString(), QStringLiteral("New project"));
            QCOMPARE(archive->property("text").toString(), QStringLiteral("Archive"));
            QCOMPARE(trash->property("text").toString(), QStringLiteral("Trash"));
            QCOMPARE(server->property("text").toString(), QStringLiteral("Server"));
            QCOMPARE(settings->property("text").toString(), QStringLiteral("Settings"));
        }
        for (bool loading : {false, true}) {
            client.backgroundCookiePending = loading;
            emit client.backgroundCookiePendingChanged();
            QCoreApplication::processEvents();
            renderControl.polishItems();
            QVERIFY(statusLabel->isVisible());
            QCOMPARE(statusLabel->property("text").toString(),
                     loading ? QStringLiteral("Loading") : QStringLiteral("Offline"));
            const QRectF labelBounds = statusLabel->mapRectToItem(status, statusLabel->boundingRect());
            QVERIFY(labelBounds.left() > 0);
            QVERIFY(labelBounds.right() <= status->width());
            const QRectF statusBounds = status->mapRectToItem(appBar, status->boundingRect());
            QVERIFY(statusBounds.left() >= 0);
            QVERIFY(statusBounds.right() <= appBar->width());
            QVERIFY(status->x() + status->width() <= actionOrder.first()->x());
        }
        QVERIFY(qAbs(listItem->y() - (appBar->y() + appBar->height())) < 1.0);
        QVERIFY(qAbs(listItem->height() + listItem->y() - page->height()) < 1.0);
    }
    QVERIFY(status->property("loading").toBool());
    client.backgroundCookiePending = false;
    emit client.backgroundCookiePendingChanged();
    QVERIFY(!status->property("loading").toBool());
    client.offline = false;
    emit client.offlineChanged();
    QVERIFY(!status->isVisible());
    QVERIFY(QMetaObject::invokeMethod(page, "refreshProjectsFromPull"));
    QCOMPARE(client.refreshCount, 1);
    QVERIFY(page->property("pullRefreshPending").toBool());
    client.setBusy(true);
    QVERIFY(page->property("pullRefreshPending").toBool());
    QVERIFY(status->isVisible());
    QVERIFY(status->property("loading").toBool());
    QCOMPARE(statusLabel->property("text").toString(), QStringLiteral("Loading"));
    client.projectsCached = false;
    client.setBusy(false);
    QTRY_VERIFY(!page->property("pullRefreshPending").toBool());
    QVERIFY(!status->isVisible());
    QCOMPARE(list->property("count").toInt(), 1);
    const QVariantList active = list->property("model").toList();
    QCOMPARE(active.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Active"));
    page->setProperty("showArchived", true);
    QCOMPARE(archive->property("text").toString(), QStringLiteral("Projects"));
    QVERIFY(!create->property("visible").toBool());
    QCOMPARE(list->property("count").toInt(), 1);
    const QVariantList archived = list->property("model").toList();
    QCOMPARE(archived.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Archived"));
    page->setProperty("showTrash", true);
    QVERIFY(!archive->property("visible").toBool());
    QCOMPARE(trash->property("text").toString(), QStringLiteral("Projects"));
    QCOMPARE(list->property("count").toInt(), 2);
}

void AutoLoginTests::savesProjectOnDevice()
{
    FakeProjectClient client;
    FakeLocalProjects localProjects;
    FakePageStack stack;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("localProjects"), &localProjects);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ProjectsPage.qml"))));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    const QVariant project = QVariantMap{{QStringLiteral("id"), QStringLiteral("one")},
                                         {QStringLiteral("name"), QStringLiteral("Active")}};

    localProjects.error = QStringLiteral("identity error");
    QVERIFY(QMetaObject::invokeMethod(page.data(), "saveOnDevice", Q_ARG(QVariant, project)));
    QCOMPARE(page->property("navigationError").toString(), localProjects.error);
    QCOMPARE(stack.pushes, 0);
    localProjects.error.clear();
    localProjects.serverCopy = true;
    QVERIFY(QMetaObject::invokeMethod(page.data(), "saveOnDevice", Q_ARG(QVariant, project)));
    QVERIFY(stack.pushProperties.value(QStringLiteral("overwrite")).toBool());
    QQmlComponent *dialogComponent = qobject_cast<QQmlComponent *>(stack.pushedComponent);
    QVERIFY(dialogComponent);
    QScopedPointer<QObject> dialog(dialogComponent->beginCreate(dialogComponent->creationContext()));
    QVERIFY(dialog);
    dialog->setProperty("project", project);
    dialog->setProperty("overwrite", true);
    dialogComponent->completeCreate();
    QVERIFY2(!dialogComponent->isError(), qPrintable(dialogComponent->errorString()));

    client.archiveBusy = true;
    QVERIFY(QMetaObject::invokeMethod(dialog.data(), "accepted"));
    QVERIFY(!page->property("savingLocal").toBool());
    QVERIFY(client.localArchiveProject.isEmpty());
    QVERIFY(!page->property("navigationError").toString().isEmpty());

    client.archiveBusy = false;
    QVERIFY(QMetaObject::invokeMethod(dialog.data(), "accepted"));
    QCOMPARE(client.localArchiveProject, QStringLiteral("one"));
    QVERIFY(client.localArchiveOverwrite);
    QVERIFY(page->property("savingLocal").toBool());
    localProjects.error = QStringLiteral("import failed");
    emit localProjects.changed();
    client.archiveBusy = false;
    emit client.archiveBusyChanged();
    QVERIFY(!page->property("savingLocal").toBool());
    QCOMPARE(page->property("navigationError").toString(), QStringLiteral("import failed"));
    localProjects.error.clear();
    localProjects.refresh();
    QCOMPARE(page->property("navigationError").toString(), QStringLiteral("import failed"));

    localProjects.serverCopy = false;
    QVERIFY(QMetaObject::invokeMethod(page.data(), "saveOnDevice", Q_ARG(QVariant, project)));
    QVERIFY(!stack.pushProperties.value(QStringLiteral("overwrite")).toBool());
}

void AutoLoginTests::uploadsLocalProjectFromProjectPage()
{
    FakeProjectClient client;
    FakeLocalProjects localProjects;
    FakePageStack stack;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("localProjects"), &localProjects);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ProjectsPage.qml"))));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    const QVariant project = QVariantMap{{QStringLiteral("id"), QStringLiteral("one")},
                                         {QStringLiteral("name"), QStringLiteral("Active")}};

    localProjects.pluginInstalled = true;
    localProjects.serverCopy = true;
    localProjects.snapshotEntries = {
        QVariantMap{{QStringLiteral("path"), QStringLiteral("main.tex")},
                    {QStringLiteral("type"), QStringLiteral("file")}}
    };
    localProjects.snapshotError = QStringLiteral("The local copy changed after confirmation.");
    QVERIFY(QMetaObject::invokeMethod(page.data(), "uploadLocalCopy", Q_ARG(QVariant, project)));
    QCOMPARE(stack.pushProperties.value(QStringLiteral("fingerprint")).toString(),
             localProjects.fingerprint);
    QQmlComponent *dialogComponent = qobject_cast<QQmlComponent *>(stack.pushedComponent);
    QVERIFY(dialogComponent);
    QScopedPointer<QObject> dialog(dialogComponent->beginCreate(dialogComponent->creationContext()));
    QVERIFY(dialog);
    dialog->setProperty("project", project);
    dialog->setProperty("fingerprint", localProjects.fingerprint);
    dialogComponent->completeCreate();
    QVERIFY2(!dialogComponent->isError(), qPrintable(dialogComponent->errorString()));
    QVERIFY(QMetaObject::invokeMethod(dialog.data(), "accepted"));
    QCOMPARE(localProjects.snapshots, 1);
    QCOMPARE(page->property("navigationError").toString(), localProjects.snapshotError);
    QVERIFY(client.localUploadProject.isEmpty());

    localProjects.snapshotError.clear();
    QVERIFY(QMetaObject::invokeMethod(page.data(), "uploadLocalCopy", Q_ARG(QVariant, project)));
    dialogComponent = qobject_cast<QQmlComponent *>(stack.pushedComponent);
    QVERIFY(dialogComponent);
    dialog.reset(dialogComponent->beginCreate(dialogComponent->creationContext()));
    QVERIFY(dialog);
    dialog->setProperty("project", project);
    dialog->setProperty("fingerprint", localProjects.fingerprint);
    dialogComponent->completeCreate();
    QVERIFY2(!dialogComponent->isError(), qPrintable(dialogComponent->errorString()));
    QVERIFY(QMetaObject::invokeMethod(dialog.data(), "accepted"));
    QCOMPARE(localProjects.snapshots, 2);
    QCOMPARE(client.localUploadProject, QStringLiteral("one"));
    QCOMPARE(client.localUploadEntries.size(), 1);
    QCOMPARE(client.localUploadEntries.first().toMap().value(QStringLiteral("path")).toString(),
             QStringLiteral("main.tex"));
    QVERIFY(page->property("uploadingLocal").toBool());

    client.localUploadBusy = false;
    emit client.localUploadStatusChanged();
    QVERIFY(!page->property("uploadingLocal").toBool());
    QCOMPARE(localProjects.releases, 1);
    QVERIFY(page->property("localMessage").toString().contains(QStringLiteral("Cloud-only")));
}

void AutoLoginTests::createsProjectFromToolbar()
{
    FakeProjectClient client;
    FakePageStack stack;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ProjectsPage.qml"))));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    QObject *action = page->findChild<QObject *>(QStringLiteral("createProject"));
    QVERIFY(action);
    QVERIFY(action->property("enabled").toBool());
    void *mouseEvent = nullptr;
    QVERIFY(QMetaObject::invokeMethod(action, "clicked",
                                      QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QQmlComponent *dialogComponent = qobject_cast<QQmlComponent *>(stack.pushedComponent);
    QVERIFY(dialogComponent);
    QScopedPointer<QObject> dialog(dialogComponent->create());
    QVERIFY2(dialog, qPrintable(dialogComponent->errorString()));
    QObject *input = dialog->findChild<QObject *>(QStringLiteral("projectNameInput"));
    QVERIFY(input);
    input->setProperty("text", QStringLiteral("  "));
    QVERIFY(!dialog->property("canAccept").toBool());
    input->setProperty("text", QStringLiteral("  Thesis  "));
    QVERIFY(dialog->property("canAccept").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog.data(), "accepted"));
    QCOMPARE(client.createdName, QStringLiteral("Thesis"));
    client.projectCreationBusy = true;
    emit client.projectCreationChanged();
    QVERIFY(!action->property("enabled").toBool());
}

void AutoLoginTests::managesProjectTrash()
{
    FakeProjectClient client;
    FakePageStack stack;
    FakeFileEditor editor;
    editor.projectId = QStringLiteral("one");
    client.coverEditor = &editor;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    QVERIFY(drafts.saveLastProject(client.server(), QStringLiteral("one")));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ProjectsPage.qml"))));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    const QVariant project = QVariantMap{{QStringLiteral("id"), QStringLiteral("one")},
                                         {QStringLiteral("name"), QStringLiteral("Active")}};
    editor.dirty = true;
    QVERIFY(QMetaObject::invokeMethod(page.data(), "openProjectActionDialog",
                                      Q_ARG(QVariant, project), Q_ARG(QVariant, QVariant("trash"))));
    QCOMPARE(stack.pushes, 0);
    editor.dirty = false;
    QVERIFY(QMetaObject::invokeMethod(page.data(), "openProjectActionDialog",
                                      Q_ARG(QVariant, project), Q_ARG(QVariant, QVariant("trash"))));
    QCOMPARE(stack.pushes, 1);
    QQmlComponent *dialogComponent = qobject_cast<QQmlComponent *>(stack.pushedComponent);
    QVERIFY(dialogComponent);
    QScopedPointer<QObject> dialog(dialogComponent->beginCreate(engine.rootContext()));
    QVERIFY(dialog);
    dialog->setProperty("project", project);
    dialog->setProperty("action", QStringLiteral("trash"));
    dialogComponent->completeCreate();
    QVERIFY(QMetaObject::invokeMethod(dialog.data(), "accepted"));
    QCOMPARE(client.actionProject, QStringLiteral("one"));
    QCOMPARE(client.actionName, QStringLiteral("trash"));
    QCOMPARE(drafts.loadLastProject(client.server()), QStringLiteral("one"));
    emit client.projectTrashChanged(QStringLiteral("one"), QStringLiteral("trash"));
    QVERIFY(drafts.loadLastProject(client.server()).isEmpty());
    QVERIFY(!client.coverEditor);
}

void AutoLoginTests::opensCollaborationPage()
{
    OverleafClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ProjectCollaborationPage.qml"))));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("projectId", QStringLiteral("test"));
    page->setProperty("mode", QStringLiteral("chat"));
    component.completeCreate();
    QObject *collaboration = client.collaboration();
    QVERIFY(collaboration);
    QVERIFY(!collaboration->property("error").toString().isEmpty());
}

void AutoLoginTests::pullRefreshPages()
{
    FakeFileClient client;
    FakeFileEditor editor;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    for (const QString &file : {QStringLiteral("ProjectFilesPage.qml"), QStringLiteral("CompileRootPage.qml")}) {
        QQmlComponent component(&engine, base.resolved(QUrl(file)));
        QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
        QVERIFY2(page, qPrintable(component.errorString()));
        page->setProperty("projectId", QStringLiteral("project"));
        page->setProperty("editorPage", QVariant::fromValue(static_cast<QObject *>(&editor)));
        component.completeCreate();
        const int initialLoads = client.loadCount;
        client.asyncLoad = true;
        QVERIFY(QMetaObject::invokeMethod(page.data(), "refreshFromPull"));
        QCOMPARE(client.loadCount, initialLoads + 1);
        QVERIFY(page->property("pullRefreshPending").toBool());
        QVERIFY(QMetaObject::invokeMethod(page.data(), "refreshFromPull"));
        QCOMPARE(client.loadCount, initialLoads + 1);
        client.filesErrorValue = QStringLiteral("network error");
        emit client.filesErrorChanged();
        client.finishFileLoad();
        QTRY_VERIFY(!page->property("pullRefreshPending").toBool());
        client.filesErrorValue.clear();
        emit client.filesErrorChanged();
        client.asyncLoad = false;
        QVERIFY(QMetaObject::invokeMethod(page.data(), "refreshFromPull"));
        QTRY_VERIFY(!page->property("pullRefreshPending").toBool());
        QCOMPARE(client.loadCount, initialLoads + 2);
        if (file == QStringLiteral("ProjectFilesPage.qml")) {
            client.offline = true;
            emit client.offlineChanged();
            QVERIFY(QMetaObject::invokeMethod(page.data(), "refreshFromPull"));
            QCOMPARE(client.loadCount, initialLoads + 2);
            client.offline = false;
            emit client.offlineChanged();
            client.sourceBusy = true;
            emit client.sourceBusyChanged();
            QVERIFY(QMetaObject::invokeMethod(page.data(), "refreshFromPull"));
            QCOMPARE(client.loadCount, initialLoads + 2);
            client.sourceBusy = false;
            emit client.sourceBusyChanged();
        }
    }

    FakeCollaborationHost host;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &host);
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ProjectCollaborationPage.qml"))));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "refreshFromPull"));
    QCOMPARE(host.client.refreshCount, 1);
    QVERIFY(page->property("pullRefreshPending").toBool());
    QVERIFY(QMetaObject::invokeMethod(page.data(), "refreshFromPull"));
    QCOMPARE(host.client.refreshCount, 1);
    host.client.errorValue = QStringLiteral("network error");
    host.client.finishRefresh();
    QTRY_VERIFY(!page->property("pullRefreshPending").toBool());
}

void AutoLoginTests::historyNavigatesToCurrentFile()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("visible", true);
    page->setProperty("projectId", QStringLiteral("project"));
    page->setProperty("currentFile", QStringLiteral("/main.tex"));
    page->setProperty("initialized", true);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    const QString text = QStringLiteral("first\nunique passage\nlast");
    editor->setProperty("text", text);
    page->setProperty("baseText", text);
    page->setProperty("baseKnown", true);
    client.setPdfPath(QStringLiteral("/nonexistent-test.pdf"));
    QVariant result;
    const QVariant target = QVariantMap{{QStringLiteral("path"), QStringLiteral("main.tex")},
                                        {QStringLiteral("text"), QStringLiteral("unique passage")}};
    QVERIFY(QMetaObject::invokeMethod(page.data(), "openHistoryLocation", Q_RETURN_ARG(QVariant, result),
                                      Q_ARG(QVariant, target)));
    QVERIFY(result.toBool());
    QObject *input = editor->property("_editor").value<QObject *>();
    QVERIFY(input);
    QCOMPARE(input->property("cursorPosition").toInt(), 6);
    QCOMPARE(client.syncFile, QStringLiteral("/main.tex"));
    QCOMPARE(client.syncLine, 2);
    QCOMPARE(client.syncColumn, 0);
    client.syncLine = 0;
    const QVariant ambiguous = QVariantMap{{QStringLiteral("path"), QStringLiteral("main.tex")},
                                           {QStringLiteral("text"), QStringLiteral("s")}};
    QVERIFY(QMetaObject::invokeMethod(page.data(), "openHistoryLocation", Q_RETURN_ARG(QVariant, result),
                                      Q_ARG(QVariant, ambiguous)));
    QVERIFY(result.toBool());
    QCOMPARE(client.syncLine, 0);
    const QVariant invalid = QVariantMap{{QStringLiteral("path"), QStringLiteral("../escape.tex")}};
    QVERIFY(QMetaObject::invokeMethod(page.data(), "openHistoryLocation", Q_RETURN_ARG(QVariant, result),
                                      Q_ARG(QVariant, invalid)));
    QVERIFY(!result.toBool());
}

void AutoLoginTests::historyListUpdatesVisibleEntries()
{
    FakeCollaborationHost host;
    QVariantList entries;
    for (int i = 0; i < 100; ++i) {
        entries.append(QVariantMap{
            {QStringLiteral("body"), QStringLiteral("Version %1").arg(i)},
            {QStringLiteral("changes"), QVariantList{
                QVariantMap{{QStringLiteral("action"), QStringLiteral("Edited")},
                            {QStringLiteral("path"), QStringLiteral("main.tex")}}}}});
    }
    host.client.model.reset(entries);
    QQuickView view;
    view.resize(600, 800);
    view.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &host);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(view.engine());
    component.setData(R"(
        import QtQuick 2.0
        import Sailfish.Silica 1.0
        import "." as Pages
        ApplicationWindow {
            width: 600; height: 800
            initialPage: Component { Pages.ProjectCollaborationPage { projectId: "test"; mode: "history" } }
        }
    )", base);
    QScopedPointer<QObject> window(component.create());
    QVERIFY2(window, qPrintable(component.errorString()));
    qobject_cast<QQuickItem *>(window.data())->setParentItem(view.contentItem());
    QObject *list = window->findChild<QObject *>(QStringLiteral("collaborationList"));
    QVERIFY(list);
    QTRY_COMPARE(list->property("count").toInt(), 100);
    QTRY_VERIFY(list->property("currentItem").value<QObject *>());
    QObject *current = list->property("currentItem").value<QObject *>();
    QPointer<QObject> first = current->findChild<QObject *>(QStringLiteral("historyChanges"));
    QVERIFY(first);
    QQuickItem *content = list->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    QVERIFY(content->childItems().size() < 100);
    QVariantMap updated = entries.at(0).toMap();
    updated[QStringLiteral("preview")] = QVariantList{
        QVariantMap{{QStringLiteral("kind"), QStringLiteral("i")},
                    {QStringLiteral("text"), QStringLiteral("new content")}}};
    host.client.model.update(0, updated);
    QTRY_VERIFY(first);
    QCOMPARE(list->property("currentItem").value<QObject *>(), current);
    QTRY_VERIFY(current->property("entryData").toMap().contains(QStringLiteral("preview")));
    QObject *repeater = first->findChild<QObject *>(QStringLiteral("historyPreviewRepeater"));
    QVERIFY(repeater);
    QTRY_COMPARE(repeater->property("count").toInt(), 1);
    QQuickItem *preview = nullptr;
    QVERIFY(QMetaObject::invokeMethod(repeater, "itemAt", Q_RETURN_ARG(QQuickItem *, preview), Q_ARG(int, 0)));
    QVERIFY(preview);
    QCOMPARE(preview->property("text").toString(), QStringLiteral("+ new content"));
}

void AutoLoginTests::opensProjectFilesByType()
{
    FakeFileClient client;
    FakeFileEditor editor;
    FakePageStack stack;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ProjectFilesPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("projectId", QStringLiteral("project"));
    page->setProperty("editorPage", QVariant::fromValue(static_cast<QObject *>(&editor)));
    const QVariant folder = QVariantMap{{QStringLiteral("type"), QStringLiteral("folder")},
                                        {QStringLiteral("path"), QStringLiteral("/figures")}};
    QVERIFY(QMetaObject::invokeMethod(page.data(), "openFile", Q_ARG(QVariant, folder)));
    QCOMPARE(stack.pushProperties.value(QStringLiteral("directory")).toString(), QStringLiteral("/figures"));
    QVERIFY(!stack.pushProperties.value(QStringLiteral("ownsFiles")).toBool());
    const QVariant image = QVariantMap{{QStringLiteral("type"), QStringLiteral("file")},
                                       {QStringLiteral("path"), QStringLiteral("/figures/image.png")}};
    QVERIFY(QMetaObject::invokeMethod(page.data(), "openFile", Q_ARG(QVariant, image)));
    QCOMPARE(client.openedProject, QStringLiteral("project"));
    QCOMPARE(client.openedPath, QStringLiteral("/figures/image.png"));
    QCOMPARE(stack.pops, 0);
    const QVariant doc = QVariantMap{{QStringLiteral("type"), QStringLiteral("doc")},
                                     {QStringLiteral("path"), QStringLiteral("/main.tex")}};
    QVERIFY(QMetaObject::invokeMethod(page.data(), "openFile", Q_ARG(QVariant, doc)));
    QCOMPARE(editor.openedPath, QStringLiteral("/main.tex"));
    QCOMPARE(stack.pops, 1);
    client.openedPath.clear();
    client.sourceBusy = true;
    emit client.sourceBusyChanged();
    QVERIFY(QMetaObject::invokeMethod(page.data(), "openFile", Q_ARG(QVariant, image)));
    QVERIFY(client.openedPath.isEmpty());
    QCOMPARE(stack.pops, 1);
}

void AutoLoginTests::folderBackNavigation()
{
    FakeFileClient client;
    FakeFileEditor editor;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("fakeEditor"), &editor);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick 2.0
        import Sailfish.Silica 1.0
        ApplicationWindow {
            property var rootFiles
            property var folderFiles
            property var activePage: pageStack.currentPage
            initialPage: Component { Page { id: editorPage } }
            function openFiles() {
                rootFiles = pageStack.push(Qt.resolvedUrl("ProjectFilesPage.qml"),
                    { projectId: "project", projectName: "Project", editorPage: fakeEditor },
                    PageStackAction.Immediate)
            }
            function openFolder() {
                rootFiles.openFile({ type: "folder", path: "/figures" })
                pageStack.completeAnimation()
                folderFiles = pageStack.currentPage
            }
            function back() { pageStack.navigateBack(PageStackAction.Immediate) }
        }
    )", base);
    QScopedPointer<QObject> window(component.create());
    QVERIFY2(window, qPrintable(component.errorString()));
    QVERIFY(QMetaObject::invokeMethod(window.data(), "openFiles"));
    QVERIFY(QMetaObject::invokeMethod(window.data(), "openFolder"));
    QObject *folder = window->property("folderFiles").value<QObject *>();
    QVERIFY(folder);
    QCOMPARE(folder->property("directory").toString(), QStringLiteral("/figures"));
    QVERIFY(QMetaObject::invokeMethod(window.data(), "back"));
    QCOMPARE(window->property("activePage").value<QObject *>(),
             window->property("rootFiles").value<QObject *>());
}

void AutoLoginTests::protectsDraftsDuringFileChanges()
{
    FakeFileClient client;
    client.files = {QVariantMap{{QStringLiteral("type"), QStringLiteral("doc")},
                                {QStringLiteral("path"), QStringLiteral("chapter/a.tex")}}};
    FakeFileEditor editor;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    QVERIFY(drafts.saveFileWithBase(client.server(), QStringLiteral("project"),
                                    QStringLiteral("/chapter/a.tex"), QStringLiteral("unsaved"),
                                    QStringLiteral("base"), true));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ProjectFilesPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("projectId", QStringLiteral("project"));
    page->setProperty("editorPage", QVariant::fromValue(static_cast<QObject *>(&editor)));
    QObject *list = page->findChild<QObject *>(QStringLiteral("projectFileList"));
    QVERIFY(list);
    QVariantList shown = list->property("model").toList();
    QCOMPARE(shown.size(), 1);
    QCOMPARE(shown.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("chapter"));
    QCOMPARE(shown.at(0).toMap().value(QStringLiteral("type")).toString(), QStringLiteral("folder"));
    page->setProperty("directory", QStringLiteral("/chapter"));
    shown = list->property("model").toList();
    QCOMPARE(shown.size(), 1);
    QCOMPARE(shown.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("a.tex"));
    QVariant result;
    QVERIFY(QMetaObject::invokeMethod(page.data(), "canChange", Q_RETURN_ARG(QVariant, result),
                                      Q_ARG(QVariant, QVariant("/chapter")),
                                      Q_ARG(QVariant, QVariant("folder")),
                                      Q_ARG(QVariant, QVariant("/renamed")),
                                      Q_ARG(QVariant, false)));
    QVERIFY(!result.toBool());
    QVERIFY(drafts.loadFile(client.server(), QStringLiteral("project"), QStringLiteral("/chapter/a.tex")));
    QCOMPARE(drafts.text(), QStringLiteral("unsaved"));
    QVERIFY(drafts.saveFileWithBase(client.server(), QStringLiteral("project"),
                                    QStringLiteral("/chapter/a.tex"), QStringLiteral("base"),
                                    QStringLiteral("base"), true));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "canChange", Q_RETURN_ARG(QVariant, result),
                                      Q_ARG(QVariant, QVariant("/chapter")),
                                      Q_ARG(QVariant, QVariant("folder")),
                                      Q_ARG(QVariant, QVariant("/renamed")),
                                      Q_ARG(QVariant, false)));
    QVERIFY(result.toBool());
    editor.currentFile = QStringLiteral("/chapter/a.tex");
    QVERIFY(QMetaObject::invokeMethod(page.data(), "canChange", Q_RETURN_ARG(QVariant, result),
                                      Q_ARG(QVariant, QVariant("/chapter")),
                                      Q_ARG(QVariant, QVariant("folder")),
                                      Q_ARG(QVariant, QVariant("/renamed")),
                                      Q_ARG(QVariant, false)));
    QVERIFY(!result.toBool());
}

void AutoLoginTests::savesOpenFileBeforeFileOperations()
{
    FakeFileClient client;
    client.files = {QVariantMap{{QStringLiteral("type"), QStringLiteral("doc")},
                                {QStringLiteral("path"), QStringLiteral("/chapter/a.tex")}}};
    FakeFileEditor editor;
    editor.currentFile = QStringLiteral("/chapter/a.tex");
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ProjectFilesPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.create());
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("project"));
    page->setProperty("editorPage", QVariant::fromValue(static_cast<QObject *>(&editor)));
    auto start = [&]() {
        return QMetaObject::invokeMethod(page.data(), "startFileOperation",
                                         Q_ARG(QVariant, "rename"), Q_ARG(QVariant, "/chapter"),
                                         Q_ARG(QVariant, "folder"), Q_ARG(QVariant, "/renamed"),
                                         Q_ARG(QVariant, "renamed"), Q_ARG(QVariant, ""));
    };
    QVERIFY(start());
    QCOMPARE(editor.saves, 1);
    QVERIFY(client.operation.isEmpty());
    client.sourceError = QStringLiteral("conflict");
    emit client.sourceErrorChanged();
    QCOMPARE(page->property("externalError").toString(), QStringLiteral("conflict"));
    QVERIFY(client.operation.isEmpty());

    client.sourceError.clear();
    QVERIFY(start());
    emit client.sourceSaved(editor.currentFile, QStringLiteral("saved"));
    QCOMPARE(client.operation, QStringLiteral("rename"));
    QCOMPARE(client.operationPath, QStringLiteral("/chapter"));
    emit client.projectFileOperationFinished(QStringLiteral("rename"), QStringLiteral("/chapter"),
                                             QStringLiteral("folder"), QStringLiteral("/renamed"));
    QCOMPARE(editor.changedTo, QStringLiteral("/renamed"));

    client.operation.clear();
    editor.finishSuccess = false;
    QVERIFY(start());
    emit client.sourceSaved(editor.currentFile, QStringLiteral("saved"));
    QVERIFY(client.operation.isEmpty());
    QVERIFY(!page->property("externalError").toString().isEmpty());
}

void AutoLoginTests::uploadsMultipleFiles()
{
    FakeFileClient client;
    FakeFileEditor editor;
    FakePageStack stack;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ProjectFilesPage.qml"))));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("projectId", QStringLiteral("project"));
    page->setProperty("directory", QStringLiteral("/figures"));
    page->setProperty("editorPage", QVariant::fromValue(static_cast<QObject *>(&editor)));
    const QVariant files = QVariantList{
        QVariantMap{{QStringLiteral("name"), QStringLiteral("one.png")},
                    {QStringLiteral("url"), QUrl(QStringLiteral("file:///one.png"))}},
        QVariantMap{{QStringLiteral("name"), QStringLiteral("two.png")},
                    {QStringLiteral("url"), QUrl(QStringLiteral("file:///two.png"))}}
    };
    QVERIFY(QMetaObject::invokeMethod(page.data(), "uploadSelected", Q_ARG(QVariant, files)));
    QCOMPARE(client.uploads.size(), 1);
    QCOMPARE(client.operationPath, QStringLiteral("/figures"));
    emit client.projectFileOverwriteRequested(QStringLiteral("/figures/one.png"),
                                              QStringLiteral("file"), QStringLiteral("file-id"));
    QCOMPARE(stack.pushes, 1);
    QCOMPARE(stack.pushProperties.value(QStringLiteral("entityId")).toString(), QStringLiteral("file-id"));
    QQmlComponent *dialogComponent = qobject_cast<QQmlComponent *>(stack.pushedComponent);
    QVERIFY(dialogComponent);
    QScopedPointer<QObject> dialog(dialogComponent->beginCreate(dialogComponent->creationContext()));
    QVERIFY(dialog);
    for (auto it = stack.pushProperties.constBegin(); it != stack.pushProperties.constEnd(); ++it)
        dialog->setProperty(it.key().toUtf8().constData(), it.value());
    dialogComponent->completeCreate();
    QVERIFY(QMetaObject::invokeMethod(dialog.data(), "accepted"));
    QCOMPARE(client.operation, QStringLiteral("overwrite"));
    QCOMPARE(client.overwriteId, QStringLiteral("file-id"));
    QCOMPARE(client.overwriteType, QStringLiteral("file"));
    emit client.projectFileOperationFinished(QStringLiteral("upload"), QStringLiteral("/figures"),
                                             QStringLiteral("folder"), QString());
    QTRY_COMPARE(client.uploads.size(), 3);
    QCOMPARE(client.uploads.at(2), QUrl(QStringLiteral("file:///two.png")));
    emit client.projectFileOperationFinished(QStringLiteral("upload"), QStringLiteral("/figures"),
                                             QStringLiteral("folder"), QString());
    QTRY_VERIFY(page->property("backNavigation").toBool());

    QVERIFY(QMetaObject::invokeMethod(page.data(), "uploadSelected", Q_ARG(QVariant, files)));
    QCOMPARE(client.uploads.size(), 4);
    emit client.projectFileOverwriteRequested(QStringLiteral("/figures/one.png"),
                                              QStringLiteral("file"), QStringLiteral("file-id"));
    QVERIFY(QMetaObject::invokeMethod(dialog.data(), "rejected"));
    QTRY_COMPARE(client.uploads.size(), 5);
    QCOMPARE(client.uploads.last(), QUrl(QStringLiteral("file:///two.png")));
    emit client.projectFileOperationFinished(QStringLiteral("upload"), QStringLiteral("/figures"),
                                             QStringLiteral("folder"), QString());
    QTRY_VERIFY(page->property("backNavigation").toBool());

    QVERIFY(QMetaObject::invokeMethod(page.data(), "uploadSelected", Q_ARG(QVariant, files)));
    QCOMPARE(client.uploads.size(), 6);
    client.sourceError = QStringLiteral("upload failed");
    emit client.sourceErrorChanged();
    QCOMPARE(page->property("externalError").toString(), QStringLiteral("upload failed"));
    QVERIFY(page->property("backNavigation").toBool());
    QTest::qWait(150);
    QCOMPARE(client.uploads.size(), 6);
    client.sourceError.clear();
    page->setProperty("externalError", QString());

    QVERIFY(drafts.saveFile(client.server(), QStringLiteral("project"),
                            QStringLiteral("/figures/one.png"), QStringLiteral("unsaved")));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "uploadSelected", Q_ARG(QVariant, files)));
    QCOMPARE(client.uploads.size(), 6);
    QVERIFY(!page->property("externalError").toString().isEmpty());
}

void AutoLoginTests::updatesEditorAfterFileOperations()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.create());
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("project"));
    page->setProperty("currentFile", QStringLiteral("/chapter/a.tex"));
    page->setProperty("compileRoot", QStringLiteral("/chapter/a.tex"));
    page->setProperty("initialized", true);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    editor->setProperty("text", QStringLiteral("changed"));
    QVariant saved;
    QVERIFY(QMetaObject::invokeMethod(page.data(), "finishFileOperationSave", Q_RETURN_ARG(QVariant, saved),
                                      Q_ARG(QVariant, "/chapter/a.tex"), Q_ARG(QVariant, "changed")));
    QVERIFY(saved.toBool());
    QVERIFY(QMetaObject::invokeMethod(page.data(), "fileOperationFinished",
                                      Q_ARG(QVariant, "rename"), Q_ARG(QVariant, "/chapter"),
                                      Q_ARG(QVariant, "folder"), Q_ARG(QVariant, "/renamed")));
    QCOMPARE(page->property("currentFile").toString(), QStringLiteral("/renamed/a.tex"));
    QCOMPARE(page->property("compileRoot").toString(), QStringLiteral("/renamed/a.tex"));
    QCOMPARE(drafts.loadLastFile(client.server(), QStringLiteral("project")), QStringLiteral("/renamed/a.tex"));
    QVERIFY(drafts.loadFile(client.server(), QStringLiteral("project"), QStringLiteral("/renamed/a.tex")));
    QCOMPARE(drafts.text(), QStringLiteral("changed"));
    QVERIFY(drafts.baseKnown());
    QCOMPARE(drafts.baseText(), QStringLiteral("changed"));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "fileOperationFinished",
                                      Q_ARG(QVariant, "delete"), Q_ARG(QVariant, "/renamed/a.tex"),
                                      Q_ARG(QVariant, "doc"), Q_ARG(QVariant, "")));
    QVERIFY(page->property("currentFile").toString().isEmpty());
    QVERIFY(page->property("compileRoot").toString().isEmpty());
    QVERIFY(editor->property("text").toString().isEmpty());
    QVERIFY(drafts.loadLastFile(client.server(), QStringLiteral("project")).isEmpty());
    QVERIFY(drafts.error().isEmpty());
}

void AutoLoginTests::pdfPaneLoadsDocument()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString pdfPath = QDir(directory.path()).filePath(QStringLiteral("preview.pdf"));
    const QString secondPath = QDir(directory.path()).filePath(QStringLiteral("preview2.pdf"));
    {
        QPdfWriter writer(pdfPath);
        QPainter painter(&writer);
        QVERIFY(painter.isActive());
        painter.drawText(100, 100, QStringLiteral("Abedul"));
    }
    {
        QPdfWriter writer(secondPath);
        QPainter painter(&writer);
        QVERIFY(painter.isActive());
        painter.drawText(100, 100, QStringLiteral("Updated"));
        QVERIFY(writer.newPage());
        painter.drawText(100, 100, QStringLiteral("Second page"));
    }
    DraftStore drafts(QDir(directory.path()).filePath(QStringLiteral("drafts")));
    FakePdfClient client;
    client.twoPaneLayout = true;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("projectId", QStringLiteral("test"));
    component.completeCreate();
    page->setProperty("visible", true);
    page->setProperty("largeScreen", true);
    page->setProperty("width", 800);
    page->setProperty("height", 600);
    QObject *loader = page->findChild<QObject *>(QStringLiteral("pdfLoader"));
    QObject *compileButton = page->findChild<QObject *>(QStringLiteral("pdfCompileButton"));
    QObject *progress = page->findChild<QObject *>(QStringLiteral("compileProgress"));
    QObject *progressLabel = page->findChild<QObject *>(QStringLiteral("compileProgressLabel"));
    QObject *hintTimer = page->findChild<QObject *>(QStringLiteral("compileHintTimer"));
    QVERIFY(loader);
    QVERIFY(compileButton);
    QVERIFY(progress);
    QVERIFY(progressLabel);
    QVERIFY(hintTimer);
    QVERIFY(compileButton->property("visible").toBool());
    QVERIFY(!progress->property("visible").toBool());
    page->setProperty("pendingCompileRoot", QStringLiteral("main.tex"));
    client.setSourceBusy(true);
    QVERIFY(progress->property("visible").toBool());
    QVERIFY(!compileButton->property("visible").toBool());
    QCOMPARE(progressLabel->property("text").toString(), QStringLiteral("Saving…"));
    client.setPdfBusy(true);
    client.setSourceBusy(false);
    QCOMPARE(progressLabel->property("text").toString(), QStringLiteral("Compiling…"));
    client.setPdfBusy(false);
    QVERIFY(!progress->property("visible").toBool());
    QVERIFY(compileButton->property("visible").toBool());
    QVERIFY(!hintTimer->property("running").toBool());
    client.setPdfPath(pdfPath);
    QVERIFY(!compileButton->property("visible").toBool());
    QVERIFY(hintTimer->property("running").toBool());
    client.setPdfBusy(true);
    QVERIFY(progress->property("visible").toBool());
    client.setPdfBusy(false);
    QVERIFY(!progress->property("visible").toBool());
    QObject *preview = loader->property("item").value<QObject *>();
    QVERIFY(preview);
    QTRY_COMPARE(preview->property("status").toInt(), 2);
    QCOMPARE(preview->property("count").toInt(), 1);
    QObject *geometry = page->findChild<QObject *>(QStringLiteral("pdfGeometry"));
    QVERIFY(geometry);
    QTRY_VERIFY(geometry->property("ready").toBool());
    QSignalSpy syncFailures(preview, SIGNAL(syncFailure(QString)));
    QVERIFY(syncFailures.isValid());
    QVariantMap position{{QStringLiteral("page"), 1}, {QStringLiteral("h"), 20},
                         {QStringLiteral("v"), 30}};
    QVERIFY(QMetaObject::invokeMethod(preview, "showSyncPosition",
                                     Q_ARG(QVariant, QVariant(position))));
    QCOMPARE(syncFailures.count(), 0);
    QCOMPARE(preview->property("syncHighlightPage").toInt(), 0);
    position[QStringLiteral("h")] = -1;
    QVERIFY(QMetaObject::invokeMethod(preview, "showSyncPosition",
                                     Q_ARG(QVariant, QVariant(position))));
    QCOMPARE(syncFailures.count(), 1);
    page->setProperty("zoomTarget", QStringLiteral("editor"));
    QVERIFY(QMetaObject::invokeMethod(preview, "clicked"));
    QCOMPARE(page->property("zoomTarget").toString(), QStringLiteral("pdf"));
    QPointer<QObject> oldPreview(preview);
    client.setPdfPath(QString());
    QVERIFY(compileButton->property("visible").toBool());
    QVERIFY(!hintTimer->property("running").toBool());
    client.setPdfPath(secondPath);
    QVERIFY(!hintTimer->property("running").toBool());
    preview = loader->property("item").value<QObject *>();
    QVERIFY(preview);
    QVERIFY(preview != oldPreview.data());
    QTRY_COMPARE(preview->property("count").toInt(), 2);
    QCOMPARE(preview->property("status").toInt(), 2);
}

void AutoLoginTests::pdfPaneReplacesRenderedPage()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString firstPath = QDir(directory.path()).filePath(QStringLiteral("first.pdf"));
    const QString secondPath = QDir(directory.path()).filePath(QStringLiteral("second.pdf"));
    for (int i = 0; i < 2; ++i) {
        QPdfWriter writer(i == 0 ? firstPath : secondPath);
        QPainter painter(&writer);
        QVERIFY(painter.isActive());
        painter.drawText(100, 100, i == 0 ? QStringLiteral("Original") : QStringLiteral("Updated"));
    }

    DraftStore drafts(QDir(directory.path()).filePath(QStringLiteral("drafts")));
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("test"));
    component.completeCreate();
    QQuickItem *pageItem = qobject_cast<QQuickItem *>(page.data());
    QVERIFY(pageItem);
    pageItem->setSize(QSizeF(600, 800));
    QObject *loader = page->findChild<QObject *>(QStringLiteral("pdfLoader"));
    QVERIFY(loader);
    auto pageContainer = [](QObject *preview) -> QObject * {
        for (QObject *child : preview->findChildren<QObject *>()) {
            if (child->inherits("PdfPageContainer"))
                return child;
        }
        return nullptr;
    };
    client.setPdfPath(firstPath);
    QObject *preview = loader->property("item").value<QObject *>();
    QVERIFY(preview);
    QTRY_COMPARE(preview->property("status").toInt(), 2);
    QTRY_VERIFY(pageContainer(preview));
    QPointer<QObject> original(pageContainer(preview));
    QPointer<QObject> oldPreview(preview);
    client.setPdfPath(QString());
    client.setPdfPath(secondPath);
    preview = loader->property("item").value<QObject *>();
    QVERIFY(preview);
    QVERIFY(preview != oldPreview.data());
    QTRY_COMPARE(preview->property("pdfPath").toString(), secondPath);
    QTRY_COMPARE(preview->property("status").toInt(), 2);
    QTRY_VERIFY(original.isNull());
    QTRY_VERIFY(pageContainer(preview));
    QPointer<QObject> second(pageContainer(preview));
    client.setPdfPath(QString());
    client.setPdfPath(firstPath);
    preview = loader->property("item").value<QObject *>();
    QVERIFY(preview);
    QTRY_COMPARE(preview->property("status").toInt(), 2);
    QTRY_COMPARE(preview->property("pdfPath").toString(), firstPath);
    QTRY_VERIFY(second.isNull());
    QTRY_VERIFY(pageContainer(preview));
}

void AutoLoginTests::sourcePreservesLocalEdits()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("test"));
    component.completeCreate();
    page->setProperty("visible", true);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QObject *status = page->findChild<QObject *>(QStringLiteral("sourceStatus"));
    QVERIFY(editor);
    QVERIFY(status);
    QVERIFY(!status->property("visible").toBool());
    const QString serverText = QStringLiteral("\\ref{section} $x + \\alpha$ \\newcommand \\foobar \\% % comment");
    client.setSource(QStringLiteral("/main.tex"), serverText);
    QCOMPARE(editor->property("text").toString(), serverText);
    QVERIFY(drafts.loadFile(client.server(), QStringLiteral("test"), QStringLiteral("/main.tex")));
    QCOMPARE(drafts.text(), serverText);
    QVERIFY(drafts.baseKnown());
    QVERIFY(!status->property("visible").toBool());
    QObject *highlighter = page->property("highlighter").value<QObject *>();
    QVERIFY(highlighter);
    QQuickTextDocument *quickDocument = highlighter->property("textDocument").value<QQuickTextDocument *>();
    QVERIFY(quickDocument);
    QTRY_VERIFY(!quickDocument->textDocument()->firstBlock().layout()->additionalFormats().isEmpty());
    const auto ranges = quickDocument->textDocument()->firstBlock().layout()->additionalFormats();
    auto colorAt = [&ranges](int pos) {
        for (const auto &range : ranges) {
            if (pos >= range.start && pos < range.start + range.length)
                return range.format.foreground().color();
        }
        return QColor();
    };
    const QColor commandColor = colorAt(0);
    const QColor argumentColor = colorAt(serverText.indexOf(QStringLiteral("section")));
    const QColor mathColor = colorAt(serverText.indexOf(QLatin1Char('x')));
    const QColor commentColor = colorAt(serverText.lastIndexOf(QLatin1Char('%')));
    QVERIFY(commandColor.isValid());
    QVERIFY(argumentColor.isValid());
    QVERIFY(mathColor.isValid());
    QVERIFY(commentColor.isValid());
    QVERIFY(commandColor != argumentColor);
    QVERIFY(argumentColor != mathColor);
    QVERIFY(mathColor != commentColor);
    QCOMPARE(colorAt(serverText.indexOf(QStringLiteral("\\alpha"))), commandColor);
    QCOMPARE(colorAt(serverText.indexOf(QStringLiteral("\\newcommand"))), commandColor);
    QCOMPARE(colorAt(serverText.indexOf(QStringLiteral("\\foobar"))), commandColor);
    QCOMPARE(colorAt(serverText.indexOf(QStringLiteral("\\%"))), commandColor);
    editor->setProperty("text", QStringLiteral("local edits"));
    QVERIFY(status->property("visible").toBool());
    QTRY_VERIFY(!page->property("dirty").toBool());
    client.setSource(QStringLiteral("/other.tex"), QStringLiteral("other"));
    QCOMPARE(editor->property("text").toString(), QStringLiteral("other"));
    client.setSource(QStringLiteral("/main.tex"), QStringLiteral("changed server text"));
    QCOMPARE(editor->property("text").toString(), QStringLiteral("local edits"));
}

void AutoLoginTests::latexHighlightingPreservesText()
{
    QTextDocument document;
    LatexSyntaxHighlighter highlighter(&document);
    highlighter.commandColor = Qt::red;
    highlighter.commentColor = Qt::gray;
    highlighter.mathColor = Qt::blue;
    const QString text = QStringLiteral("\\section{A} $x$ \\% not a comment % comment\n$$\ny\n$$");
    document.setPlainText(text);
    highlighter.rehighlight();
    QCOMPARE(document.toPlainText(), text);
    const QTextBlock first = document.firstBlock();
    const auto ranges = first.layout()->additionalFormats();
    QVERIFY(!ranges.isEmpty());
    bool command = false, math = false, comment = false;
    for (const auto &range : ranges) {
        if (range.start == 0 && range.format.foreground().color() == QColor(Qt::red))
            command = true;
        if (range.format.foreground().color() == QColor(Qt::blue))
            math = true;
        if (range.start == text.indexOf(QStringLiteral("% comment"))
                && range.format.foreground().color() == QColor(Qt::gray))
            comment = true;
    }
    QVERIFY(command);
    QVERIFY(math);
    QVERIFY(comment);
    QCOMPARE(first.next().userState(), 2);
    QCOMPARE(first.next().next().userState(), 2);
    QCOMPARE(first.next().next().next().userState(), 0);
    document.setPlainText(QStringLiteral("\\alpha"));
    highlighter.rehighlight();
    QCOMPARE(document.toPlainText(), QStringLiteral("\\alpha"));
    QVERIFY(!document.firstBlock().layout()->additionalFormats().isEmpty());
}

void AutoLoginTests::highlightsLatexContexts()
{
    QTextDocument document;
    LatexSyntaxHighlighter highlighter(&document);
    highlighter.commandColor = Qt::red;
    highlighter.commentColor = Qt::gray;
    highlighter.mathColor = Qt::blue;
    highlighter.argumentColor = Qt::green;
    const QString text = QStringLiteral(
                "\\ref{sec:intro} \\verb|% $| % comment\n"
                "\\[\nx + y\n\\]\n"
                "\\begin{align*}\na + b\n\\end{align*}\n"
                "\\begin{verbatim}\n% \\section{$}\n\\end{verbatim}\n"
                "\\% text % real comment");
    document.setPlainText(text);
    highlighter.rehighlight();
    auto colorAt = [](const QTextBlock &block, int pos) {
        const auto ranges = block.layout()->additionalFormats();
        for (const auto &range : ranges) {
            if (pos >= range.start && pos < range.start + range.length)
                return range.format.foreground().color();
        }
        return QColor();
    };
    QTextBlock block = document.firstBlock();
    QCOMPARE(colorAt(block, 0), QColor(Qt::red));
    QCOMPARE(colorAt(block, 6), QColor(Qt::green));
    QCOMPARE(colorAt(block, block.text().indexOf(QLatin1Char('%'))), QColor(Qt::green));
    QCOMPARE(colorAt(block, block.text().lastIndexOf(QLatin1Char('%'))), QColor(Qt::gray));
    block = block.next();
    QCOMPARE(block.userState(), 4);
    block = block.next();
    QCOMPARE(colorAt(block, 0), QColor(Qt::blue));
    block = block.next();
    QCOMPARE(block.userState(), 0);
    block = block.next();
    QVERIFY(block.userState() >= 10);
    block = block.next();
    QCOMPARE(colorAt(block, 0), QColor(Qt::blue));
    block = block.next();
    QCOMPARE(block.userState(), 0);
    block = block.next();
    QVERIFY(block.userState() >= 100);
    block = block.next();
    QCOMPARE(colorAt(block, 0), QColor(Qt::green));
    QCOMPARE(colorAt(block, 2), QColor(Qt::green));
    block = block.next();
    QCOMPARE(block.userState(), 0);
    block = block.next();
    QCOMPARE(colorAt(block, 0), QColor(Qt::red));
    QCOMPARE(colorAt(block, block.text().lastIndexOf(QLatin1Char('%'))), QColor(Qt::gray));
    QCOMPARE(document.toPlainText(), text);
}

void AutoLoginTests::highlightsBibliography()
{
    QTextDocument document;
    LatexSyntaxHighlighter highlighter(&document);
    highlighter.bibMode = true;
    highlighter.commandColor = Qt::red;
    highlighter.commentColor = Qt::gray;
    highlighter.mathColor = Qt::blue;
    highlighter.argumentColor = Qt::green;
    document.setPlainText(QStringLiteral("@article{smith,\n  title = \"100% useful\",\n  year = 2024 % comment\n}"));
    highlighter.rehighlight();
    auto colorAt = [](const QTextBlock &block, int pos) {
        for (const auto &range : block.layout()->additionalFormats()) {
            if (pos >= range.start && pos < range.start + range.length)
                return range.format.foreground().color();
        }
        return QColor();
    };
    const QTextBlock first = document.firstBlock();
    QCOMPARE(colorAt(first, 0), QColor(Qt::red));
    QCOMPARE(colorAt(first, 9), QColor(Qt::green));
    const QTextBlock second = first.next();
    QCOMPARE(colorAt(second, second.text().indexOf(QStringLiteral("title"))), QColor(Qt::red));
    QCOMPARE(colorAt(second, second.text().indexOf(QLatin1Char('%'))), QColor(Qt::blue));
    const QTextBlock third = second.next();
    QCOMPARE(colorAt(third, third.text().indexOf(QLatin1Char('%'))), QColor(Qt::gray));
}

void AutoLoginTests::completesPythonInLocalEditor()
{
    IsolatedAiData isolatedData;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient cloud;
    FakePdfClient local;
    cloud.offline = true;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &cloud);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    engine.rootContext()->setContextProperty(QStringLiteral("localProjectClient"), &local);
    engine.rootContext()->setContextProperty(QStringLiteral("localDraftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    property var editorPage
    initialPage: Component { Page {} }
    function openEditor() {
        editorPage = pageStack.push(Qt.resolvedUrl("EditorPage.qml"),
                                    { projectId: "test", localMode: true }, PageStackAction.Immediate)
    }
}
)QML", base);
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(600, 800);
    window.contentItem()->setSize(window.size());
    window.show();
    window.requestActivate();
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    QQuickItem *rootItem = qobject_cast<QQuickItem *>(root.data());
    QVERIFY(rootItem);
    rootItem->setParentItem(window.contentItem());
    rootItem->setSize(window.size());
    QVERIFY(QMetaObject::invokeMethod(root.data(), "openEditor"));
    QObject *page = root->property("editorPage").value<QObject *>();
    QVERIFY(page);
    page->setProperty("currentFile", QStringLiteral("/script.py"));
    page->setProperty("initialized", true);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    QQuickItem *input = qobject_cast<QQuickItem *>(editor->property("_editor").value<QObject *>());
    QVERIFY(input);
    QQuickItem *hint = page->findChild<QQuickItem *>(QStringLiteral("latexCompletionHint"));
    QVERIFY(hint);
    QObject *shortcut = page->findChild<QObject *>(QStringLiteral("latexCompletionKeyFilter"));
    QVERIFY(shortcut);
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        window.resize(size);
        window.contentItem()->setSize(size);
        rootItem->setSize(size);
        input->forceActiveFocus();
        QTRY_VERIFY(input->hasActiveFocus());
        editor->setProperty("text", QString());
        QTest::keyClick(&window, Qt::Key_P);
        QTest::keyClick(&window, Qt::Key_R);
        QTest::keyClick(&window, Qt::Key_I);
        QCOMPARE(input->property("text").toString(), QStringLiteral("pri"));
        QTRY_COMPARE(page->property("latexCompletion").toString(), QStringLiteral("nt"));
        QTRY_VERIFY(hint->isVisible());
        QTest::keyClick(&window, Qt::Key_Tab);
        QCOMPARE(input->property("text").toString(), QStringLiteral("print"));

        editor->setProperty("text", QStringLiteral("total_value = 5\ntotal_v"));
        input->setProperty("cursorPosition", input->property("text").toString().size());
        QCOMPARE(page->property("latexCompletion").toString(), QStringLiteral("alue"));
        QTest::keyClick(&window, Qt::Key_Tab);
        QCOMPARE(input->property("text").toString(), QStringLiteral("total_value = 5\ntotal_value"));

        editor->setProperty("text", QStringLiteral("  def"));
        input->setProperty("cursorPosition", 5);
        QTest::keyClick(&window, Qt::Key_Tab);
        QCOMPARE(input->property("text").toString(), QStringLiteral("  def ():\n      "));
        QCOMPARE(input->property("cursorPosition").toInt(), 6);
        QVERIFY(QMetaObject::invokeMethod(input, "undo"));
        QCOMPARE(input->property("text").toString(), QStringLiteral("  def"));

        editor->setProperty("text", QStringLiteral("# pri"));
        input->setProperty("cursorPosition", 5);
        QVERIFY(!shortcut->property("enabled").toBool());
        editor->setProperty("text", QStringLiteral("'''hello\npri"));
        input->setProperty("cursorPosition", input->property("text").toString().size());
        QVERIFY(!shortcut->property("enabled").toBool());
    }
}

void AutoLoginTests::highlightsPythonDocumentsAndExecutedBlocks()
{
    QTextDocument document;
    QVERIFY(document.documentLayout());
    LatexSyntaxHighlighter highlighter(&document);
    highlighter.commandColor = Qt::red;
    highlighter.commentColor = Qt::gray;
    highlighter.mathColor = Qt::blue;
    highlighter.argumentColor = Qt::green;
    auto colorAt = [&document](int position) {
        const QTextBlock block = document.findBlock(position);
        const int offset = position - block.position();
        for (const auto &range : block.layout()->additionalFormats()) {
            if (offset >= range.start && offset < range.start + range.length)
                return range.format.foreground().color();
        }
        return QColor();
    };
    const QString python = QStringLiteral(
                "@decorator\n"
                "class Sample:\n"
                "    def run(self):\n"
                "        value = 42\n"
                "        text = f'''first line\n"
                "second line {value}'''\n"
                "        # comment\n"
                "        return print(text)\n");
    highlighter.pythonMode = true;
    document.setPlainText(python);
    highlighter.rehighlight();
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("@decorator"))), QColor(Qt::red));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("42"))), QColor(Qt::green));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("f'''"))), QColor(Qt::blue));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("# comment"))), QColor(Qt::gray));
    highlighter.highlightPythonRange(0, python.size());
    QVERIFY(colorAt(python.indexOf(QStringLiteral("@decorator"))) == QColor(Qt::red));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("class"))), QColor(Qt::red));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("Sample"))), QColor(Qt::red));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("def run"))), QColor(Qt::red));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("42"))), QColor(Qt::green));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("f'''"))), QColor(Qt::blue));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("second line"))), QColor(Qt::blue));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("# comment"))), QColor(Qt::gray));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("print"))), QColor(Qt::green));
    QCOMPARE(document.toPlainText(), python);
    highlighter.clearPythonHighlight();
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("class"))), QColor(Qt::red));
    QCOMPARE(colorAt(python.indexOf(QStringLiteral("print"))), QColor(Qt::green));

    highlighter.pythonMode = false;
    const QString tex = QStringLiteral(
                "\\begin{minted}{python}\n"
                "def run():\n"
                "    print(42) # comment\n"
                "\\end{minted}\n"
                "\\section{Unchanged}\n");
    document.setPlainText(tex);
    highlighter.rehighlight();
    const int start = tex.indexOf(QLatin1Char('\n')) + 1;
    const int end = tex.indexOf(QStringLiteral("\\end{minted}"));
    highlighter.highlightPythonRange(start, end - start);
    QCOMPARE(colorAt(tex.indexOf(QStringLiteral("def"))), QColor(Qt::red));
    QCOMPARE(colorAt(tex.indexOf(QStringLiteral("print"))), QColor(Qt::green));
    QCOMPARE(colorAt(tex.indexOf(QStringLiteral("42"))), QColor(Qt::green));
    QCOMPARE(colorAt(tex.indexOf(QStringLiteral("# comment"))), QColor(Qt::gray));
    QCOMPARE(colorAt(tex.indexOf(QStringLiteral("\\section"))), QColor(Qt::red));
    highlighter.clearPythonHighlight();
    QCOMPARE(colorAt(tex.indexOf(QStringLiteral("run"))), QColor(Qt::green));
    QCOMPARE(document.toPlainText(), tex);

    highlighter.highlightPythonFocus(start, end - start);
    QCOMPARE(colorAt(tex.indexOf(QStringLiteral("def"))), QColor(Qt::red));
    QVERIFY(!colorAt(tex.indexOf(QStringLiteral("\\section"))).isValid());
    QTextCursor cursor(&document);
    cursor.setPosition(0);
    cursor.insertText(QStringLiteral("% inserted\n"));
    QString edited = document.toPlainText();
    QCOMPARE(colorAt(edited.indexOf(QStringLiteral("def"))), QColor(Qt::red));
    QVERIFY(!colorAt(edited.indexOf(QStringLiteral("\\section"))).isValid());
    cursor.setPosition(edited.indexOf(QStringLiteral("print")));
    cursor.insertText(QStringLiteral("return "));
    edited = document.toPlainText();
    QTRY_COMPARE(colorAt(edited.indexOf(QStringLiteral("return"))), QColor(Qt::red));
    cursor.setPosition(0);
    cursor.setPosition(QStringLiteral("% inserted\n").length(), QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    edited = document.toPlainText();
    QCOMPARE(colorAt(edited.indexOf(QStringLiteral("return"))), QColor(Qt::red));
    QVERIFY(!colorAt(edited.indexOf(QStringLiteral("\\section"))).isValid());
    const int editedStart = edited.indexOf(QStringLiteral("def"));
    const int editedEnd = edited.indexOf(QStringLiteral("\\end{minted}"));
    cursor.setPosition(editedStart);
    cursor.setPosition(editedEnd, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    edited = document.toPlainText();
    QVERIFY(!colorAt(edited.indexOf(QStringLiteral("\\section"))).isValid());
    cursor.insertText(QStringLiteral("print(2)\n"));
    edited = document.toPlainText();
    QTRY_COMPARE(colorAt(edited.indexOf(QStringLiteral("print"))), QColor(Qt::green));
    QVERIFY(!colorAt(edited.indexOf(QStringLiteral("\\section"))).isValid());
    highlighter.clearPythonHighlight();
    QCOMPARE(colorAt(edited.indexOf(QStringLiteral("\\section"))), QColor(Qt::red));
}

void AutoLoginTests::highlightsPythonThroughEditor()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    client.twoPaneLayout = true;
    FakePythonClient python;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    engine.rootContext()->setContextProperty(QStringLiteral("pythonClient"), &python);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    property var editorPage
    initialPage: Component { Page {} }
    function openEditor() {
        editorPage = pageStack.push(Qt.resolvedUrl("EditorPage.qml"),
                                    { projectId: "test" }, PageStackAction.Immediate)
    }
}
)QML", base);
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(800, 600);
    window.contentItem()->setSize(window.size());
    window.show();
    window.requestActivate();
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    QQuickItem *rootItem = qobject_cast<QQuickItem *>(root.data());
    QVERIFY(rootItem);
    rootItem->setParentItem(window.contentItem());
    rootItem->setSize(window.size());
    QVERIFY(QMetaObject::invokeMethod(root.data(), "openEditor"));
    QObject *page = root->property("editorPage").value<QObject *>();
    QVERIFY(page);
    const QString tex = QStringLiteral("\\section{Test}\n\\begin{lstlisting}[language=Python]\ndef run():\n    print(42)\n\\end{lstlisting}\n");
    client.setSource(QStringLiteral("/main.tex"), tex);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    QObject *input = editor->property("_editor").value<QObject *>();
    QVERIFY(input);
    QQuickTextDocument *quickDocument = input->property("textDocument").value<QQuickTextDocument *>();
    QVERIFY(quickDocument);
    QTextDocument *document = quickDocument->textDocument();
    QVERIFY(document);
    const auto colorAt = [document](int position) {
        const QTextBlock block = document->findBlock(position);
        const int offset = position - block.position();
        for (const auto &range : block.layout()->additionalFormats()) {
            if (offset >= range.start && offset < range.start + range.length)
                return range.format.foreground().color();
        }
        return QColor();
    };
    const int keyword = tex.indexOf(QStringLiteral("def"));
    input->setProperty("cursorPosition", keyword);
    const QColor before = colorAt(keyword);
    QQuickItem *inputItem = qobject_cast<QQuickItem *>(input);
    QVERIFY(inputItem);
    inputItem->forceActiveFocus();
    QTRY_VERIFY(inputItem->hasActiveFocus());
    QObject *shortcut = page->findChild<QObject *>(QStringLiteral("pythonRunShortcut"));
    QVERIFY(shortcut);
    QCOMPARE(shortcut->property("portableText").toString(), QStringLiteral("Ctrl+P"));
    QVERIFY(shortcut->property("enabled").toBool());
    input->setProperty("cursorPosition", 0);
    QTest::keyClick(&window, Qt::Key_P, Qt::ControlModifier);
    QVERIFY(python.source.isEmpty());
    QVERIFY(!page->property("pythonResultVisible").toBool());
    QVERIFY(colorAt(0).isValid());
    input->setProperty("cursorPosition", keyword);
    QTest::keyClick(&window, Qt::Key_P, Qt::ControlModifier);
    QCOMPARE(python.source, QStringLiteral("def run():\n    print(42)\n"));
    QVERIFY(page->property("pythonWaiting").toBool());
    QCOMPARE(page->property("pendingPythonHighlightStart").toInt(), keyword);
    QCOMPARE(page->property("pendingPythonHighlightText").toString(), tex);
    QTRY_VERIFY(colorAt(keyword) != before);
    QVERIFY(colorAt(keyword).isValid());
    QVERIFY(!colorAt(0).isValid());
    QVERIFY(!page->property("dirty").toBool());
    input->setProperty("cursorPosition", 0);
    const int invalidations = python.invalidations;
    QTest::keyClick(&window, Qt::Key_P, Qt::ControlModifier);
    QCOMPARE(python.runs, 1);
    QCOMPARE(python.invalidations, invalidations);
    QVERIFY(page->property("pythonWaiting").toBool());
    QVERIFY(!colorAt(0).isValid());
    QVERIFY(QMetaObject::invokeMethod(input, "insert", Q_ARG(int, 0), Q_ARG(QString, QStringLiteral("% hello\n"))));
    const int shiftedKeyword = keyword + QStringLiteral("% hello\n").length();
    QTRY_VERIFY(colorAt(shiftedKeyword).isValid());
    QVERIFY(!colorAt(QStringLiteral("% hello\n").length()).isValid());
    QVERIFY(page->property("dirty").toBool());
    emit python.finished(QString(), QString(), QStringLiteral("failed"), QStringList(), false);
    QVERIFY(!page->property("pythonWaiting").toBool());
    LatexHighlighter *actualHighlighter = page->property("highlighter").value<LatexHighlighter *>();
    QVERIFY(actualHighlighter);
    QCOMPARE(actualHighlighter->textDocument(), quickDocument);
    QVERIFY(colorAt(shiftedKeyword).isValid());
    QVERIFY(!colorAt(QStringLiteral("% hello\n").length()).isValid());
    client.setPdfBusy(true);
    QTRY_COMPARE(colorAt(shiftedKeyword), before);
    client.setPdfBusy(false);
    client.setSource(QStringLiteral("/script.py"), QStringLiteral("def run():\n    print(42)\n"));
    QTRY_VERIFY(colorAt(0).isValid());
    const QColor pythonColor = colorAt(0);
    inputItem->forceActiveFocus();
    QTest::keyClick(&window, Qt::Key_P, Qt::ControlModifier);
    QCOMPARE(python.source, QStringLiteral("def run():\n    print(42)\n"));
    QCOMPARE(python.runs, 2);
    client.setPdfBusy(true);
    QTRY_COMPARE(colorAt(0), pythonColor);
}

void AutoLoginTests::compileWaitsForSave()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("test"));
    component.completeCreate();
    client.setSource(QStringLiteral("/main.tex"), QStringLiteral("old"));
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    editor->setProperty("text", QStringLiteral("new"));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "saveAndCompile"));
    QCOMPARE(client.saves, 1);
    QCOMPARE(client.compiles, 0);
    emit client.sourceSaved(QStringLiteral("/main.tex"), QStringLiteral("new"));
    QCOMPARE(client.compiles, 1);
    QCOMPARE(client.root, QStringLiteral("/main.tex"));
}

void AutoLoginTests::saveShortcutOnlyOnActiveEditor()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent editorComponent(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(editorComponent.isReady(), qPrintable(editorComponent.errorString()));
    QQmlComponent containerComponent(&engine);
    containerComponent.setData(
        "import QtQuick 2.5\n"
        "import Sailfish.Silica 1.0\n"
        "Item { property int status: PageStatus.Inactive; property int activeStatus: PageStatus.Active; "
        "property int inactiveStatus: PageStatus.Inactive; property int navigation: 0; "
        "property int navigationPending: 0; property int direction: 0 }", QUrl());
    QVERIFY2(containerComponent.isReady(), qPrintable(containerComponent.errorString()));
    QScopedPointer<QObject> container(containerComponent.create());
    QScopedPointer<QObject> attachedContainer(containerComponent.create());
    QVERIFY(container);
    QVERIFY(attachedContainer);
    QScopedPointer<QObject> page(editorComponent.beginCreate(engine.rootContext()));
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("test"));
    page->setProperty("__stack_container", QVariant::fromValue(qobject_cast<QQuickItem *>(container.data())));
    editorComponent.completeCreate();
    QScopedPointer<QObject> attached(editorComponent.beginCreate(engine.rootContext()));
    QVERIFY(attached);
    attached->setProperty("projectId", QStringLiteral("test"));
    attached->setProperty("deferOpen", true);
    attached->setProperty("__stack_container", QVariant::fromValue(qobject_cast<QQuickItem *>(attachedContainer.data())));
    editorComponent.completeCreate();

    QObject *shortcut = page->findChild<QObject *>(QStringLiteral("saveAndCompileShortcut"));
    QObject *attachedShortcut = attached->findChild<QObject *>(QStringLiteral("saveAndCompileShortcut"));
    QVERIFY(shortcut);
    QVERIFY(attachedShortcut);
    QCOMPARE(shortcut->property("portableText").toString(), QStringLiteral("Ctrl+S"));
    QVERIFY(!shortcut->property("enabled").toBool());
    QVERIFY(!attachedShortcut->property("enabled").toBool());
    container->setProperty("status", container->property("activeStatus"));
    QVERIFY(shortcut->property("enabled").toBool());
    QVERIFY(!attachedShortcut->property("enabled").toBool());
    client.setSource(QStringLiteral("/main.tex"), QStringLiteral("content"));
    QVERIFY(QMetaObject::invokeMethod(shortcut, "activated"));
    QCOMPARE(client.saves, 1);
    container->setProperty("status", container->property("inactiveStatus"));
    attachedContainer->setProperty("status", attachedContainer->property("activeStatus"));
    QVERIFY(!shortcut->property("enabled").toBool());
    QVERIFY(attachedShortcut->property("enabled").toBool());
}

void AutoLoginTests::reopensLastFile()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QVERIFY(drafts.saveLastFile(client.server(), QStringLiteral("test"), QStringLiteral("/chapter.tex")));
    QVERIFY(drafts.saveFileWithBase(client.server(), QStringLiteral("test"), QStringLiteral("/chapter.tex"),
                                   QStringLiteral("cached local"), QStringLiteral("cached base"), true));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("test"));
    component.completeCreate();
    QCOMPARE(client.openedPath, QStringLiteral("/chapter.tex"));
    QCOMPARE(client.mainOpens, 0);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    QCOMPARE(editor->property("text").toString(), QStringLiteral("cached local"));
    QCOMPARE(page->property("baseText").toString(), QStringLiteral("cached base"));
    client.setSource(QStringLiteral("/chapter.tex"), QStringLiteral("changed server"));
    QCOMPARE(editor->property("text").toString(), QStringLiteral("cached local"));
    client.setSource(QStringLiteral("/other.bib"), QStringLiteral("content"));
    QCOMPARE(drafts.loadLastFile(client.server(), QStringLiteral("test")), QStringLiteral("/other.bib"));
}

void AutoLoginTests::opensMainForNewProject()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("new-project"));
    component.completeCreate();
    QCOMPARE(client.mainOpens, 1);
    client.setSource(QStringLiteral("/paper.tex"), QStringLiteral("document"));
    QCOMPARE(page->property("currentFile").toString(), QStringLiteral("/paper.tex"));
    QCOMPARE(page->property("compileRoot").toString(), QStringLiteral("/paper.tex"));
    page.reset();

    QVERIFY(drafts.save(client.server(), QStringLiteral("draft-project"), QStringLiteral("local draft")));
    client.mainOpens = 0;
    page.reset(component.beginCreate(engine.rootContext()));
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("draft-project"));
    component.completeCreate();
    QCOMPARE(client.mainOpens, 0);
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    QCOMPARE(editor->property("text").toString(), QStringLiteral("local draft"));
    page.reset();

    QVERIFY(drafts.saveCompileRoot(client.server(), QStringLiteral("root-project"), QStringLiteral("/chosen.tex")));
    client.openedPath.clear();
    page.reset(component.beginCreate(engine.rootContext()));
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("root-project"));
    component.completeCreate();
    QCOMPARE(client.openedPath, QStringLiteral("/chosen.tex"));
    QCOMPARE(client.mainOpens, 0);
}

void AutoLoginTests::attachedEditorDefersInitialization()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QVERIFY(drafts.saveLastFile(client.server(), QStringLiteral("test"), QStringLiteral("/chapter.tex")));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("test"));
    page->setProperty("deferOpen", true);
    component.completeCreate();
    QVERIFY(!page->property("started").toBool());
    QVERIFY(client.openedPath.isEmpty());
    page.reset();
    QCOMPARE(client.sourceCloses, 0);
    QCOMPARE(client.pdfCloses, 0);
}

void AutoLoginTests::removesServerCookies()
{
    FakeRemovalClient client;
    FakeRemovalCookies cookies;
    FakeSiteDataManager siteData;
    QQmlEngine engine;
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ServerCookieRemoval.qml"))));
    QScopedPointer<QObject> controller(component.beginCreate(engine.rootContext()));
    QVERIFY2(controller, qPrintable(component.errorString()));
    controller->setProperty("client", QVariant::fromValue(static_cast<QObject *>(&client)));
    controller->setProperty("cookieManager", QVariant::fromValue(static_cast<QObject *>(&cookies)));
    controller->setProperty("siteDataManager", QVariant::fromValue(static_cast<QObject *>(&siteData)));
    component.completeCreate();
    QVERIFY(QMetaObject::invokeMethod(controller.data(), "start",
                                     Q_ARG(QVariant, QStringLiteral("https://example.org"))));
    QVERIFY(client.pending);
    QCOMPARE(cookies.reads, 1);
    const QVariantMap first{{QStringLiteral("domain"), QStringLiteral("example.org")},
                            {QStringLiteral("path"), QStringLiteral("/")},
                            {QStringLiteral("name"), QStringLiteral("session")}};
    const QVariantMap second{{QStringLiteral("domain"), QStringLiteral("example.org")},
                             {QStringLiteral("path"), QStringLiteral("/private")},
                             {QStringLiteral("name"), QStringLiteral("other")}};
    const QVariantMap unrelated{{QStringLiteral("domain"), QStringLiteral("other.example")},
                                {QStringLiteral("path"), QStringLiteral("/")},
                                {QStringLiteral("name"), QStringLiteral("session")}};
    emit cookies.allCookiesAvailable({first, first, second, unrelated});
    QCOMPARE(cookies.deleted.size(), 1);
    QVERIFY(client.removed.isEmpty());
    emit cookies.cookiesDeleted(1);
    QCOMPARE(cookies.deleted.size(), 2);
    QVERIFY(client.removed.isEmpty());
    emit cookies.cookiesDeleted(1);
    QVERIFY(client.removed.isEmpty());
    QCOMPARE(cookies.reads, 2);
    emit cookies.allCookiesAvailable({unrelated});
    QCOMPARE(client.removed, QStringLiteral("https://example.org"));
    QVERIFY(!client.pending);
    client.removed.clear();
    cookies.allowRead = false;
    QVERIFY(QMetaObject::invokeMethod(controller.data(), "start",
                                     Q_ARG(QVariant, QStringLiteral("https://example.org"))));
    QVERIFY(!client.pending);
    QVERIFY(client.removed.isEmpty());
    QVERIFY(!client.error.isEmpty());
    cookies.allowRead = true;
    client.error.clear();
    QVERIFY(QMetaObject::invokeMethod(controller.data(), "start",
                                     Q_ARG(QVariant, QStringLiteral("https://example.org"))));
    emit cookies.allCookiesAvailable({});
    emit cookies.allCookiesAvailable({first});
    QVERIFY(!client.pending);
    QVERIFY(client.removed.isEmpty());
    QVERIFY(!client.error.isEmpty());
    client.error.clear();
    controller->setProperty("removeServerOnSuccess", false);
    QSignalSpy finished(controller.data(), SIGNAL(finished(bool,QString)));
    QVERIFY(finished.isValid());
    QVERIFY(QMetaObject::invokeMethod(controller.data(), "start",
                                      Q_ARG(QVariant, QStringLiteral("https://example.org"))));
    emit cookies.allCookiesAvailable({first, unrelated});
    emit cookies.cookiesDeleted(1);
    emit cookies.allCookiesAvailable({unrelated});
    QCOMPARE(finished.count(), 1);
    QVERIFY(finished.first().first().toBool());
    QVERIFY(client.removed.isEmpty());
    QVERIFY(!client.pending);
    QVERIFY(client.error.isEmpty());
    cookies.allowRead = false;
    QVERIFY(QMetaObject::invokeMethod(controller.data(), "start",
                                      Q_ARG(QVariant, QStringLiteral("https://example.org"))));
    QCOMPARE(finished.count(), 2);
    QVERIFY(!finished.last().first().toBool());
    QVERIFY(!finished.last().at(1).toString().isEmpty());
    QVERIFY(client.removed.isEmpty());
    QVERIFY(!client.pending);
}

void AutoLoginTests::handlesEmptyCookieStore()
{
    FakeRemovalClient client;
    FakeRemovalCookies cookies;
    FakeSiteDataManager siteData;
    siteData.cookieCount = 0;
    siteData.ready = false;
    QQmlEngine engine;
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ServerCookieRemoval.qml"))));
    QScopedPointer<QObject> controller(component.beginCreate(engine.rootContext()));
    QVERIFY2(controller, qPrintable(component.errorString()));
    controller->setProperty("client", QVariant::fromValue(static_cast<QObject *>(&client)));
    controller->setProperty("cookieManager", QVariant::fromValue(static_cast<QObject *>(&cookies)));
    controller->setProperty("siteDataManager", QVariant::fromValue(static_cast<QObject *>(&siteData)));
    controller->setProperty("removeServerOnSuccess", false);
    component.completeCreate();
    QSignalSpy finished(controller.data(), SIGNAL(finished(bool,QString)));
    const auto start = [&controller]() {
        return QMetaObject::invokeMethod(controller.data(), "start",
                                        Q_ARG(QVariant, QStringLiteral("https://example.org")));
    };
    QVERIFY(start());
    QVERIFY(client.pending);
    QCOMPARE(siteData.updates, 0);
    QCOMPARE(cookies.reads, 0);
    QCOMPARE(finished.count(), 0);
    siteData.ready = true;
    emit siteData.readyChanged();
    QCOMPARE(finished.count(), 1);
    QVERIFY(finished.last().first().toBool());
    QCOMPARE(siteData.updates, 2);
    QCOMPARE(siteData.queries, 2);
    QCOMPARE(cookies.reads, 0);
    QVERIFY(cookies.deleted.isEmpty());
    QVERIFY(!client.pending);
    QVERIFY(client.removed.isEmpty());

    siteData.allowUpdate = false;
    QVERIFY(start());
    QCOMPARE(finished.count(), 2);
    QVERIFY(!finished.last().first().toBool());
    QVERIFY(!finished.last().at(1).toString().isEmpty());
    QCOMPARE(cookies.reads, 0);
    QVERIFY(!client.pending);
    siteData.allowUpdate = true;
    siteData.allowQuery = false;
    QVERIFY(start());
    QCOMPARE(finished.count(), 3);
    QVERIFY(!finished.last().first().toBool());
    QVERIFY(!finished.last().at(1).toString().isEmpty());
    QCOMPARE(cookies.reads, 0);
    QVERIFY(!client.pending);

    siteData.allowQuery = true;
    QVERIFY(start());
    QCOMPARE(finished.count(), 4);
    QVERIFY(finished.last().first().toBool());
    QVERIFY(!client.pending);
    controller->setProperty("removeServerOnSuccess", true);
    QVERIFY(start());
    QCOMPARE(client.removed, QStringLiteral("https://example.org"));
    QVERIFY(!client.pending);
    QCOMPARE(cookies.reads, 0);

    controller->setProperty("removeServerOnSuccess", false);
    siteData.deferQuery = true;
    const int finishedBeforeQuery = finished.count();
    QVERIFY(start());
    emit siteData.siteDataInfoAvailable(QStringLiteral("https://other.example"), 0, 0, 0, 0);
    QVERIFY(client.pending);
    QCOMPARE(finished.count(), finishedBeforeQuery);
    emit siteData.siteDataInfoAvailable(QStringLiteral("https://example.org/"), 0, 0, 0, 0);
    QVERIFY(client.pending);
    QCOMPARE(finished.count(), finishedBeforeQuery);
    emit siteData.siteDataInfoAvailable(QStringLiteral("https://example.org/"), 0, 0, 0, 0);
    QCOMPARE(finished.count(), finishedBeforeQuery + 1);
    QVERIFY(finished.last().first().toBool());
    QVERIFY(!client.pending);
    QCOMPARE(cookies.reads, 0);
}

void AutoLoginTests::serverSignInStartsWithoutAccountCookies()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QDir root(directory.path());
    QVERIFY(root.mkpath(QStringLiteral("ru/auroraos/WebView")));
    const QString module = root.filePath(QStringLiteral("ru/auroraos/WebView/"));
    const auto writeModuleFile = [&module](const QString &name, const QByteArray &contents) {
        QFile file(module + name);
        return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
    };
    QVERIFY(writeModuleFile(QStringLiteral("qmldir"),
        "module ru.auroraos.WebView\nWebView 1.0 WebView.qml\n"
        "TouchInput 1.0 TouchInput.qml\nKeyboardInput 1.0 KeyboardInput.qml\n"
        "singleton PreferenceManager 1.0 PreferenceManager.qml\n"
        "singleton CookieManager 1.0 CookieManager.qml\n"
        "singleton BrowsingDataManager 1.0 BrowsingDataManager.qml\n"));
    QVERIFY(writeModuleFile(QStringLiteral("PreferenceManager.qml"),
        "pragma Singleton\nimport QtQuick 2.0\nQtObject { "
        "property bool isReady: false; signal ready() }\n"));
    QVERIFY(writeModuleFile(QStringLiteral("WebView.qml"),
        "import QtQuick 2.0\nItem { property url url; property bool loading: false; "
        "signal loadStart(); signal loadFinished(int httpStatusCode) }\n"));
    QVERIFY(writeModuleFile(QStringLiteral("TouchInput.qml"), "import QtQuick 2.0\nQtObject {}\n"));
    QVERIFY(writeModuleFile(QStringLiteral("KeyboardInput.qml"),
        "import QtQuick 2.0\nQtObject { property bool enabled: false }\n"));
    QVERIFY(writeModuleFile(QStringLiteral("CookieManager.qml"),
        "pragma Singleton\nimport QtQuick 2.0\nimport ru.auroraos.WebView 1.0\nItem { id: manager; "
        "property bool accessible: false; "
        "Component.onCompleted: { accessible = PreferenceManager.isReady; "
        "cookieBackend.managerCreated(accessible) } "
        "signal urlCookiesAvailable(var cookies); signal allCookiesAvailable(var cookies); "
        "signal cookiesDeleted(int count); "
        "function retrieveUrlCookies(url) { return accessible } "
        "function retrieveAllCookies() { return accessible && cookieBackend.retrieveAllCookies() } "
        "function deleteCookies(url, name) { return accessible && cookieBackend.deleteCookies(url, name) } "
        "Connections { target: cookieBackend; "
        "onAllCookiesAvailable: manager.allCookiesAvailable(cookies); "
        "onCookiesDeleted: manager.cookiesDeleted(count) } }\n"));
    QVERIFY(writeModuleFile(QStringLiteral("BrowsingDataManager.qml"),
        "pragma Singleton\nimport QtQuick 2.0\nItem { id: manager; property bool ready: true; "
        "signal browsingDataInfoUpdated(); "
        "signal siteDataInfoAvailable(string url, double allCookiesCount, double partitionedCookiesCount, "
        "double totalStorageSize, double partitionedStorageSize); "
        "function updateBrowsingDataInfo() { return siteDataBackend.updateBrowsingDataInfo() } "
        "function getSiteDataInfo(url) { return siteDataBackend.getSiteDataInfo(url) } "
        "Connections { target: siteDataBackend; "
        "onBrowsingDataInfoUpdated: manager.browsingDataInfoUpdated(); "
        "onSiteDataInfoAvailable: manager.siteDataInfoAvailable(url, allCookiesCount, "
        "partitionedCookiesCount, totalStorageSize, partitionedStorageSize) } }\n"));

    FakeWebLoginClient client;
    FakeRemovalCookies cookies;
    FakeSiteDataManager siteData;
    FakePageStack stack;
    QQmlEngine engine;
    engine.addImportPath(directory.path());
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    engine.rootContext()->setContextProperty(QStringLiteral("cookieBackend"), &cookies);
    engine.rootContext()->setContextProperty(QStringLiteral("siteDataBackend"), &siteData);
    QQmlComponent preferencesComponent(&engine);
    preferencesComponent.setData(
        "import QtQuick 2.0\nimport ru.auroraos.WebView 1.0\n"
        "QtObject { property var manager: PreferenceManager }", QUrl());
    QScopedPointer<QObject> preferences(preferencesComponent.create());
    QVERIFY2(preferences, qPrintable(preferencesComponent.errorString()));
    QObject *manager = preferences->property("manager").value<QObject *>();
    QVERIFY(manager);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent cleanerComponent(&engine, base.resolved(QUrl(QStringLiteral("ServerCookieRemoval.qml"))));
    QScopedPointer<QObject> cleaner(cleanerComponent.beginCreate(engine.rootContext()));
    QVERIFY2(cleaner, qPrintable(cleanerComponent.errorString()));
    cleaner->setProperty("client", QVariant::fromValue(static_cast<QObject *>(&client)));
    cleaner->setProperty("removeServerOnSuccess", false);
    cleanerComponent.completeCreate();
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("WebLoginPage.qml"))));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("freshLogin", true);
    QVERIFY(page->setProperty("cookieCleaner", QVariant::fromValue(engine.newQObject(cleaner.data()))));
    component.completeCreate();
    QCOMPARE(page->property("cookieCleaner").value<QObject *>(), cleaner.data());
    QObject *webView = page->findChild<QObject *>(QStringLiteral("loginWebView"));
    QVERIFY(webView);
    QVERIFY(page->property("freshLogin").toBool());
    QVERIFY(!page->property("loginReady").toBool());
    QCOMPARE(webView->property("url").toUrl(), QUrl(QStringLiteral("about:blank")));
    QCOMPARE(cookies.reads, 0);
    QCOMPARE(cookies.managersCreated, 0);
    QVERIFY(!page->property("browserReady").toBool());
    QVERIFY(manager->setProperty("isReady", true));
    QVERIFY(QMetaObject::invokeMethod(manager, "ready"));
    QVERIFY(page->property("browserReady").toBool());
    QCOMPARE(cookies.managersCreated, 1);
    QVERIFY(cookies.managerCreatedReady);
    QVERIFY2(page->property("message").toString().isEmpty(),
             qPrintable(page->property("message").toString()));
    QCOMPARE(cookies.reads, 1);
    QCOMPARE(webView->property("url").toUrl(), QUrl(QStringLiteral("about:blank")));
    QVariantMap session{{QStringLiteral("domain"), QStringLiteral("example.org")},
                        {QStringLiteral("name"), QStringLiteral("session")},
                        {QStringLiteral("path"), QStringLiteral("/")}};
    QVariantMap unrelated{{QStringLiteral("domain"), QStringLiteral("other.org")},
                          {QStringLiteral("name"), QStringLiteral("other")},
                          {QStringLiteral("path"), QStringLiteral("/")}};
    emit cookies.allCookiesAvailable({session, unrelated});
    QCOMPARE(cookies.deleted, QStringList{QStringLiteral("https://example.org/ session")});
    QCOMPARE(webView->property("url").toUrl(), QUrl(QStringLiteral("about:blank")));
    emit cookies.cookiesDeleted(1);
    QCOMPARE(webView->property("url").toUrl(), QUrl(QStringLiteral("about:blank")));
    emit cookies.allCookiesAvailable({unrelated});
    QCOMPARE(webView->property("url").toUrl(), QUrl(QStringLiteral("https://example.org/login")));
    QVERIFY(client.removed.isEmpty());
    QCOMPARE(client.browserLogins, 0);

    cookies.allowRead = false;
    QScopedPointer<QObject> retryPage(component.beginCreate(engine.rootContext()));
    QVERIFY2(retryPage, qPrintable(component.errorString()));
    retryPage->setProperty("freshLogin", true);
    retryPage->setProperty("cookieCleaner", QVariant::fromValue(engine.newQObject(cleaner.data())));
    component.completeCreate();
    QObject *retryView = retryPage->findChild<QObject *>(QStringLiteral("loginWebView"));
    QVERIFY(retryView);
    QVERIFY(retryPage->property("browserReady").toBool());
    QVERIFY(!retryPage->property("clearingCookies").toBool());
    QCOMPARE(retryView->property("url").toUrl(), QUrl(QStringLiteral("about:blank")));
    QVERIFY(!retryPage->property("message").toString().isEmpty());
    QVERIFY(client.removed.isEmpty());
    cookies.allowRead = true;
    retryPage->setProperty("message", QString());
    QVERIFY(QMetaObject::invokeMethod(retryPage.data(), "prepareFreshLogin"));
    emit cookies.allCookiesAvailable({unrelated});
    emit cookies.allCookiesAvailable({unrelated});
    QCOMPARE(retryView->property("url").toUrl(), QUrl(QStringLiteral("https://example.org/login")));

    client.backgroundCookiePending = true;
    const int readsBeforePending = cookies.reads;
    QScopedPointer<QObject> waitingPage(component.beginCreate(engine.rootContext()));
    QVERIFY2(waitingPage, qPrintable(component.errorString()));
    waitingPage->setProperty("freshLogin", true);
    waitingPage->setProperty("cookieCleaner", QVariant::fromValue(engine.newQObject(cleaner.data())));
    component.completeCreate();
    QObject *waitingView = waitingPage->findChild<QObject *>(QStringLiteral("loginWebView"));
    QVERIFY(waitingView);
    QCOMPARE(cookies.reads, readsBeforePending);
    QCOMPARE(waitingView->property("url").toUrl(), QUrl(QStringLiteral("about:blank")));
    client.backgroundCookiePending = false;
    emit client.backgroundCookiePendingChanged();
    QCOMPARE(cookies.reads, readsBeforePending + 1);
    emit cookies.allCookiesAvailable({});
    emit cookies.allCookiesAvailable({});
    QCOMPARE(waitingView->property("url").toUrl(), QUrl(QStringLiteral("https://example.org/login")));

    const int readsBeforeRestore = cookies.reads;
    QScopedPointer<QObject> restorePage(component.beginCreate(engine.rootContext()));
    QVERIFY2(restorePage, qPrintable(component.errorString()));
    restorePage->setProperty("restoringSession", true);
    component.completeCreate();
    QObject *restoreView = restorePage->findChild<QObject *>(QStringLiteral("loginWebView"));
    QVERIFY(restoreView);
    QCOMPARE(restoreView->property("url").toUrl(), QUrl(QStringLiteral("https://example.org/project")));
    QCOMPARE(cookies.reads, readsBeforeRestore);

    QQmlComponent serviceComponent(&engine,
            base.resolved(QUrl(QStringLiteral("ServerCookieRemovalService.qml"))));
    QScopedPointer<QObject> service(serviceComponent.create());
    QVERIFY2(service, qPrintable(serviceComponent.errorString()));
    client.setServerRemovalPending(true);
    QVERIFY(QMetaObject::invokeMethod(service.data(), "start",
                                      Q_ARG(QVariant, QStringLiteral("https://example.org"))));
    QCOMPARE(cookies.reads, readsBeforeRestore + 1);
    emit cookies.allCookiesAvailable({session, unrelated});
    emit cookies.cookiesDeleted(1);
    emit cookies.allCookiesAvailable({unrelated});
    QCOMPARE(client.removed, QStringLiteral("https://example.org"));
    QVERIFY(!client.pending);
    QVERIFY(!client.serverRemovalPending);
}

void AutoLoginTests::reconnectsInBackground()
{
    FakeBackgroundClient client;
    QQmlEngine engine;
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("BackgroundLogin.qml"))));
    QScopedPointer<QObject> controller(component.beginCreate(engine.rootContext()));
    QVERIFY2(controller, qPrintable(component.errorString()));
    controller->setProperty("client", QVariant::fromValue(static_cast<QObject *>(&client)));
    component.completeCreate();
    client.offline = true;
    emit client.offlineChanged();
    QTRY_COMPARE(client.attempts, 1);
    emit client.reconnectRequested();
    QCOMPARE(client.attempts, 2);
    client.busy = true;
    emit client.reconnectRequested();
    QCOMPARE(client.attempts, 2);
    client.busy = false;
    client.offline = false;
    emit client.reconnectRequested();
    QCOMPARE(client.attempts, 2);
}

void AutoLoginTests::restoresLocalProjectsAtStartup()
{
    FakeLoginClient client;
    client.lastSectionLocal = true;
    client.cachedAccounts = {QVariantMap{{QStringLiteral("server"), QStringLiteral("https://cached.example")},
                                         {QStringLiteral("userId"), QStringLiteral("user-one")}}};
    FakeLocalProjects local;
    FakePageStack stack;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("localProjects"), &local);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("LoginPage.qml"))));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    QTRY_COMPARE(stack.pushes, 1);
    QVERIFY(stack.lastUrl.toString().endsWith(QStringLiteral("LocalProjectsPage.qml")));
    QVERIFY(client.cachedUser.isEmpty());
    QVERIFY(client.selected.isEmpty());
    QVERIFY(client.lastSectionLocal);
    QVERIFY(QMetaObject::invokeMethod(page.data(), "openServer",
                                      Q_ARG(QVariant, QStringLiteral("https://other.example"))));
    QVERIFY(!client.lastSectionLocal);
    QCOMPARE(client.selected, QStringLiteral("https://other.example"));
}

void AutoLoginTests::opensCachedAccountAtStartup()
{
    FakeLoginClient client;
    client.cachedAccounts = {QVariantMap{{QStringLiteral("server"), QStringLiteral("https://cached.example")},
                                        {QStringLiteral("userId"), QStringLiteral("user-one")},
                                        {QStringLiteral("label"), QStringLiteral("User")}}};
    FakePageStack stack;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("LoginPage.qml"))));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    QTRY_COMPARE(stack.pushes, 1);
    QCOMPARE(client.selected, QStringLiteral("https://cached.example"));
    QCOMPARE(client.cachedUser, QStringLiteral("user-one"));
    QVERIFY(stack.lastUrl.toString().endsWith(QStringLiteral("ProjectsPage.qml")));
    QObject *repeater = page->findChild<QObject *>(QStringLiteral("savedAccounts"));
    QVERIFY(repeater);
    QQuickItem *row = nullptr;
    QVERIFY(QMetaObject::invokeMethod(repeater, "itemAt", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, 0)));
    QVERIFY(row);
    QObject *remove = row->findChild<QObject *>(QStringLiteral("removeSavedAccount"));
    QVERIFY(remove);
    void *mouseEvent = nullptr;
    QVERIFY(QMetaObject::invokeMethod(remove, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(stack.pushProperties.value(QStringLiteral("accountId")).toString(), QStringLiteral("user-one"));
    QQmlComponent *dialogComponent = qobject_cast<QQmlComponent *>(stack.pushedComponent);
    QVERIFY(dialogComponent);
    QScopedPointer<QObject> dialog(dialogComponent->beginCreate(engine.rootContext()));
    QVERIFY(dialog);
    for (auto it = stack.pushProperties.constBegin(); it != stack.pushProperties.constEnd(); ++it)
        dialog->setProperty(it.key().toUtf8().constData(), it.value());
    dialogComponent->completeCreate();
    QVERIFY(QMetaObject::invokeMethod(dialog.data(), "accepted"));
    QCOMPARE(client.removedAccount, QStringLiteral("user-one"));
}

void AutoLoginTests::restoresServerAtStartup()
{
    FakeLoginClient client;
    FakePageStack stack;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("LoginPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    QVERIFY(page->property("restoringServer").toBool());
    QTRY_COMPARE(stack.pushes, 1);
    QCOMPARE(client.selected, QStringLiteral("https://example.org"));
    QVERIFY(stack.lastUrl.toString().endsWith(QStringLiteral("WebLoginPage.qml")));
    QVERIFY(stack.pushProperties.value(QStringLiteral("restoringSession")).toBool());
    QObject *repeater = page->findChild<QObject *>(QStringLiteral("previousServers"));
    QVERIFY(repeater);
    QQuickItem *previous = nullptr;
    QVERIFY(QMetaObject::invokeMethod(repeater, "itemAt", Q_RETURN_ARG(QQuickItem *, previous),
                                      Q_ARG(int, 1)));
    QVERIFY(previous);
    QObject *previousButton = previous->findChild<QObject *>(QStringLiteral("previousServer-1"));
    QVERIFY(previousButton);
    QCOMPARE(previousButton->property("text").toString(), QStringLiteral("https://other.example"));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "openServer",
                                     Q_ARG(QVariant, previousButton->property("text"))));
    QCOMPARE(client.selected, QStringLiteral("https://other.example"));
    QCOMPARE(stack.pushes, 2);
    QVERIFY(stack.pushProperties.value(QStringLiteral("freshLogin")).toBool());
    QObject *removeServer = previous->findChild<QObject *>(QStringLiteral("removeSavedServer"));
    QVERIFY(removeServer);
    void *mouseEvent = nullptr;
    QVERIFY(QMetaObject::invokeMethod(removeServer, "clicked", QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(stack.pushProperties.value(QStringLiteral("serverAddress")).toString(), QStringLiteral("https://other.example"));
}

void AutoLoginTests::showsServerSelectionWhenRestoreUnavailable()
{
    FakeLoginClient client;
    FakePageStack stack;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("LoginPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));

    client.remembered.clear();
    QScopedPointer<QObject> firstPage(component.create());
    QVERIFY2(firstPage, qPrintable(component.errorString()));
    QVERIFY(!firstPage->property("restoringServer").toBool());
    QTest::qWait(50);
    QCOMPARE(stack.pushes, 0);

    client.remembered = QStringLiteral("https://example.org");
    client.autoRestoreServer = false;
    QScopedPointer<QObject> forgottenPage(component.create());
    QVERIFY2(forgottenPage, qPrintable(component.errorString()));
    QVERIFY(!forgottenPage->property("restoringServer").toBool());
    QTest::qWait(50);
    QCOMPARE(stack.pushes, 0);
    client.autoRestoreServer = true;
    client.remembered = QStringLiteral("https://example.org");
    client.acceptServer = false;
    QScopedPointer<QObject> failedPage(component.create());
    QVERIFY2(failedPage, qPrintable(component.errorString()));
    QTRY_VERIFY(!failedPage->property("restoringServer").toBool());
    QCOMPARE(stack.pushes, 0);
}

void AutoLoginTests::serverInputAndSignInLayout()
{
    FakeLoginClient client;
    client.autoRestoreServer = false;
    FakePageStack stack;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("LoginPage.qml"))));
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem *page = qobject_cast<QQuickItem *>(object.data());
    QQuickItem *input = object->findChild<QQuickItem *>(QStringLiteral("serverAddressInput"));
    QQuickItem *button = object->findChild<QQuickItem *>(QStringLiteral("serverSignIn"));
    QVERIFY(page && input && button);
    page->setVisible(true);
    for (const QSize &size : {QSize(360, 640), QSize(640, 360)}) {
        page->setSize(size);
        QTRY_VERIFY(input->mapToItem(page, QPointF()).x() + input->width()
                    <= button->mapToItem(page, QPointF()).x());
        const QPointF inputPos = input->mapToItem(page, QPointF());
        const QPointF buttonPos = button->mapToItem(page, QPointF());
        QVERIFY(input->width() > 0);
        QVERIFY(button->width() > 0);
        QVERIFY(inputPos.x() >= 0);
        QVERIFY(inputPos.x() + input->width() <= buttonPos.x());
        QVERIFY(buttonPos.x() + button->width() <= page->width());
        QVERIFY(qAbs(inputPos.y() + input->height() / 2
                     - buttonPos.y() - button->height() / 2) < 1.0);
    }
    QVERIFY(input->setProperty("text", QStringLiteral("https://new.example")));
    void *mouseEvent = nullptr;
    QVERIFY(QMetaObject::invokeMethod(button, "clicked",
                                      QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QCOMPARE(client.selected, QStringLiteral("https://new.example"));
    QCOMPARE(stack.pushes, 1);
    QVERIFY(stack.pushProperties.value(QStringLiteral("freshLogin")).toBool());
}

void AutoLoginTests::localProjectsNavigationAndLandscape()
{
    FakeLoginClient client;
    client.remembered.clear();
    FakeLocalProjects local;
    FakePageStack stack;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("localProjects"), &local);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent login(&engine, base.resolved(QUrl(QStringLiteral("LoginPage.qml"))));
    QScopedPointer<QObject> loginPage(login.create());
    QVERIFY2(loginPage, qPrintable(login.errorString()));
    qobject_cast<QQuickItem *>(loginPage.data())->setVisible(true);
    QQuickItem *option = loginPage->findChild<QQuickItem *>(QStringLiteral("onDevice"));
    QVERIFY(option);
    QVERIFY(!option->isVisible());
    local.pluginInstalled = true;
    emit local.changed();
    QTRY_VERIFY(option->isVisible());
    QObject *servers = loginPage->findChild<QObject *>(QStringLiteral("previousServers"));
    QVERIFY(servers);
    QQuickItem *serverRow = nullptr;
    QVERIFY(QMetaObject::invokeMethod(servers, "itemAt", Q_RETURN_ARG(QQuickItem *, serverRow),
                                      Q_ARG(int, 0)));
    QVERIFY(serverRow);
    QQuickItem *serverButton = serverRow->findChild<QQuickItem *>(QStringLiteral("previousServer-0"));
    QVERIFY(serverButton);
    QQuickItem *loginItem = qobject_cast<QQuickItem *>(loginPage.data());
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        loginItem->setSize(size);
        QTRY_COMPARE(option->width(), serverButton->width());
        QCOMPARE(option->height(), serverButton->height());
        QCOMPARE(option->mapToItem(loginItem, QPointF()).x(),
                 serverButton->mapToItem(loginItem, QPointF()).x());
    }
    void *mouseEvent = nullptr;
    QVERIFY(QMetaObject::invokeMethod(option, "clicked",
                                      QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(stack.lastUrl.toString().endsWith(QStringLiteral("LocalProjectsPage.qml")));
    QVERIFY(client.lastSectionLocal);

    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("LocalProjectsPage.qml"))));
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QQuickItem *page = qobject_cast<QQuickItem *>(object.data());
    QQuickItem *bar = object->findChild<QQuickItem *>(QStringLiteral("localProjectsAppBar"));
    QQuickItem *scroller = object->findChild<QQuickItem *>(QStringLiteral("localProjectsAppBarScroller"));
    QQuickItem *list = object->findChild<QQuickItem *>(QStringLiteral("localProjectsList"));
    QQuickItem *settings = object->findChild<QQuickItem *>(QStringLiteral("localProjectSettings"));
    QQuickItem *create = object->findChild<QQuickItem *>(QStringLiteral("createLocalProject"));
    QQuickItem *birches = object->findChild<QQuickItem *>(QStringLiteral("seasonalBirches"));
    QQuickItem *birchesLeft = object->findChild<QQuickItem *>(QStringLiteral("seasonalBirchesLeft"));
    QQuickItem *birchesRight = object->findChild<QQuickItem *>(QStringLiteral("seasonalBirchesRight"));
    QVERIFY(page && bar && scroller && list && settings && create && birches && birchesLeft && birchesRight);
    QCOMPARE(create->property("text").toString(), QStringLiteral("New project"));
    QCOMPARE(settings->property("text").toString(), QStringLiteral("Settings"));
    page->setVisible(true);
    // A standalone Page has no ApplicationWindow to make its AppBar visible.
    bar->setVisible(true);
    for (const QSize &size : {QSize(360, 640), QSize(600, 800), QSize(800, 600), QSize(800, 360)}) {
        page->setSize(size);
        QTRY_VERIFY(bar->width() >= page->width());
        QCOMPARE(birches->height(), page->height() / 6);
        QCOMPARE(birchesRight->property("visible").toBool(), size == QSize(800, 360));
        QVERIFY(birchesLeft->width() <= page->width());
        if (birchesRight->property("visible").toBool())
            QVERIFY(birchesRight->x() - birchesLeft->width() >= page->width() / 3 - 0.1);
        QVERIFY(qAbs(list->y() - (scroller->y() + scroller->height())) < 1.0);
        QVERIFY(qAbs(list->height() + list->y() - page->height()) < 1.0);
        QTRY_VERIFY(settings->isVisible());
        QVERIFY(settings->width() > 0);
        const qreal left = settings->mapToItem(bar, QPointF()).x();
        const qreal createLeft = create->mapToItem(bar, QPointF()).x();
        QVERIFY(createLeft >= 0);
        QVERIFY(createLeft + create->width() <= left);
        QVERIFY(left >= 0);
        QVERIFY(left + settings->width() <= bar->width());
        QVERIFY(bar->width() - scroller->width() >=
                qMax(qreal(0), left + settings->width() - scroller->width()));
    }
    for (const auto &season : {qMakePair(0, QStringLiteral("winter")),
                               qMakePair(2, QStringLiteral("spring")),
                               qMakePair(5, QStringLiteral("summer")),
                               qMakePair(8, QStringLiteral("autumn"))}) {
        birches->setProperty("month", season.first);
        QCOMPARE(birches->property("season").toString(), season.second);
        QTRY_COMPARE(birchesLeft->property("status").toInt(), 1);
        QTRY_COMPARE(birchesRight->property("status").toInt(), 1);
    }
    QVERIFY(QMetaObject::invokeMethod(settings, "clicked",
                                      QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QVERIFY(stack.lastUrl.toString().endsWith(QStringLiteral("SettingsPage.qml")));
    QVERIFY(QMetaObject::invokeMethod(object.data(), "openProject",
                                      Q_ARG(QVariant, QStringLiteral("Paper")),
                                      Q_ARG(QVariant, QString()), Q_ARG(QVariant, -1)));
    QVERIFY(stack.lastUrl.toString().endsWith(QStringLiteral("EditorPage.qml")));
    QCOMPARE(stack.attachedProperties.value(QStringLiteral("projectId")).toString(), QStringLiteral("Paper"));
    QVERIFY(stack.attachedProperties.value(QStringLiteral("localMode")).toBool());
    QCOMPARE(stack.forwards, 1);

    QVERIFY(!object->findChild<QObject *>(QStringLiteral("showLocalPdf")));
    QVERIFY(!object->findChild<QObject *>(QStringLiteral("showLocalCompilationLog")));
    QQmlComponent filesComponent(&engine, base.resolved(QUrl(QStringLiteral("LocalProjectFilesPage.qml"))));
    QScopedPointer<QObject> filesObject(filesComponent.create());
    QVERIFY2(filesObject, qPrintable(filesComponent.errorString()));
    QQuickItem *filesPage = qobject_cast<QQuickItem *>(filesObject.data());
    QQuickItem *filesBar = filesObject->findChild<QQuickItem *>(QStringLiteral("localFilesAppBar"));
    QQuickItem *filesScroller = filesObject->findChild<QQuickItem *>(QStringLiteral("filesAppBarScroll"));
    QQuickItem *filesList = filesObject->findChild<QQuickItem *>(QStringLiteral("localFilesList"));
    QVERIFY(filesPage && filesBar && filesScroller && filesList);
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        filesPage->setSize(size);
        QTRY_COMPARE(filesScroller->width(), filesPage->width());
        QVERIFY(filesBar->width() >= filesScroller->width());
        QVERIFY(qAbs(filesList->y() - (filesScroller->y() + filesScroller->height())) < 1.0);
        QVERIFY(qAbs(filesList->height() + filesList->y() - filesPage->height()) < 1.0);
    }
}

void AutoLoginTests::importsPythonWithRealEditor_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<bool>("asFile");
    QTest::newRow("portrait-block") << QSize(600, 800) << false;
    QTest::newRow("portrait-file") << QSize(600, 800) << true;
    QTest::newRow("landscape-block") << QSize(800, 600) << false;
    QTest::newRow("landscape-file") << QSize(800, 600) << true;
}

void AutoLoginTests::importsPythonWithRealEditor()
{
    QFETCH(QSize, size);
    QFETCH(bool, asFile);
    QTemporaryDir directory;
    LocalProjects projects(QStringLiteral("missing"), directory.path());
    QVERIFY(projects.createProject(QStringLiteral("Paper")));
    const QString scriptPath = QDir(directory.path()).filePath(QStringLiteral("script.py"));
    QFile script(scriptPath);
    QVERIFY(script.open(QIODevice::WriteOnly));
    QCOMPARE(script.write("print(42)\n"), qint64(10));
    script.close();
    TinyTeXClient tiny(&projects);
    LocalProjectClient local(&projects, &tiny);
    DraftStore localDrafts(QDir(directory.path()).filePath(QStringLiteral("drafts")));
    localDrafts.setAccount(QStringLiteral("abedul-local"), QStringLiteral("device"));
    DraftStore cloudDrafts(QDir(directory.path()).filePath(QStringLiteral("cloud")));
    FakePdfClient cloud;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &cloud);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &cloudDrafts);
    engine.rootContext()->setContextProperty(QStringLiteral("localProjectClient"), &local);
    engine.rootContext()->setContextProperty(QStringLiteral("localDraftStore"), &localDrafts);
    engine.rootContext()->setContextProperty(QStringLiteral("localProjects"), &projects);
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick 2.0
import Sailfish.Silica 1.0
ApplicationWindow {
    id: root
    property var editorPage
    property var destination
    property url scriptUrl
    initialPage: Component { Page {} }
    function openEditor() {
        editorPage = pageStack.push(Qt.resolvedUrl("EditorPage.qml"), {
            projectId: "Paper", projectName: "Paper", localMode: true
        }, PageStackAction.Immediate)
    }
    function openDestination() {
        destination = pageStack.push(Qt.resolvedUrl("ExternalPythonPage.qml"), {
            document: { url: scriptUrl, name: "script.py", extension: "py", text: "print(42)\n" },
            editorPage: editorPage
        }, PageStackAction.Immediate)
    }
}
)QML", QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH)));
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(size);
    window.contentItem()->setSize(size);
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    root->setProperty("scriptUrl", QUrl::fromLocalFile(scriptPath));
    QQuickItem *rootItem = qobject_cast<QQuickItem *>(root.data());
    QVERIFY(rootItem);
    rootItem->setParentItem(window.contentItem());
    rootItem->setSize(size);
    QVERIFY(QMetaObject::invokeMethod(root.data(), "openEditor"));
    QObject *editorPage = root->property("editorPage").value<QObject *>();
    QVERIFY(editorPage);
    QObject *editor = editorPage->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    editor->setProperty("text", QStringLiteral("beforeAFTER"));
    QObject *input = editor->property("_editor").value<QObject *>();
    QVERIFY(input);
    input->setProperty("cursorPosition", 6);
    QVERIFY(QMetaObject::invokeMethod(root.data(), "openDestination"));
    QQuickItem *page = qobject_cast<QQuickItem *>(root->property("destination").value<QObject *>());
    QVERIFY(page);
    QQuickItem *button = page->findChild<QQuickItem *>(asFile
        ? QStringLiteral("externalPythonAddFile") : QStringLiteral("externalPythonInsertBlock"));
    QVERIFY(button);
    QTRY_VERIFY(button->isEnabled());
    renderControl.polishItems();
    const QPoint point = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(0, 0), size).contains(point));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
    const QString text = editor->property("text").toString();
    if (asFile) {
        QVERIFY2(text.contains(QStringLiteral("before\n\\lstinputlisting[language=Python]{\\detokenize{script.py}}\nAFTER")),
                 qPrintable(text));
        QVERIFY(QFileInfo::exists(QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper/script.py"))));
    } else {
        QVERIFY2(text.contains(QStringLiteral("before\n\\begin{lstlisting}[language=Python]\nprint(42)\n\\end{lstlisting}\nAFTER")),
                 qPrintable(text));
    }
}

void AutoLoginTests::localEditorUsesExistingEditorAndPreservesConflicts()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        LocalProjects projects(QStringLiteral("missing"), directory.path());
        QVERIFY(projects.createProject(QStringLiteral("Paper")));
        QFile file(QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper/main.tex")));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray initial = QByteArray::fromHex("efbbbf") + "\\begin{document}\r\n";
        QCOMPARE(file.write(initial), qint64(initial.size()));
        file.close();
        TinyTeXClient tiny(&projects);
        FakeCompilationLog compilationLog;
        LocalProjectClient local(&projects, &tiny);
        DraftStore localDrafts(QDir(directory.path()).filePath(QStringLiteral("drafts")));
        localDrafts.setAccount(QStringLiteral("abedul-local"), QStringLiteral("device"));
        DraftStore cloudDrafts(QDir(directory.path()).filePath(QStringLiteral("cloud")));
        FakePdfClient cloud;
        FakePageStack stack;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &cloud);
        engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &cloudDrafts);
        engine.rootContext()->setContextProperty(QStringLiteral("localProjectClient"), &local);
        engine.rootContext()->setContextProperty(QStringLiteral("localDraftStore"), &localDrafts);
        engine.rootContext()->setContextProperty(QStringLiteral("localProjects"), &projects);
        engine.rootContext()->setContextProperty(QStringLiteral("tinyTeX"), &compilationLog);
        engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
        const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
        QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
        QVERIFY(page);
        page->setProperty("projectId", QStringLiteral("Paper"));
        page->setProperty("projectName", QStringLiteral("Paper"));
        page->setProperty("localMode", true);
        component.completeCreate();
        QCOMPARE(page->property("currentFile").toString(), QStringLiteral("main.tex"));
        QVERIFY(QMetaObject::invokeMethod(page.data(), "activateCover"));
        QCOMPARE(cloud.coverEditor(), page.data());
        QVERIFY(!cloud.coverShowsProjects);
        QObject *logAction = page->findChild<QObject *>(QStringLiteral("editorCompilationLog"));
        QVERIFY(logAction);
        QVERIFY(!logAction->property("enabled").toBool());
        QVERIFY(!page->findChild<QObject *>(QStringLiteral("saveLocalFile")));
        compilationLog.projectName = QStringLiteral("other");
        compilationLog.log = QStringLiteral("TeX diagnostic");
        emit compilationLog.changed();
        QVERIFY(!logAction->property("enabled").toBool());
        compilationLog.projectName = QStringLiteral("Paper");
        emit compilationLog.changed();
        QTRY_VERIFY(logAction->property("enabled").toBool());
        void *mouseEvent = nullptr;
        QVERIFY(QMetaObject::invokeMethod(logAction, "clicked",
                                          QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
        QQmlComponent *logComponent = qobject_cast<QQmlComponent *>(stack.pushedComponent);
        QVERIFY(logComponent);
        QScopedPointer<QObject> logPage(logComponent->beginCreate(engine.rootContext()));
        QVERIFY(logPage);
        logPage->setProperty("logText", stack.pushProperties.value(QStringLiteral("logText")));
        logComponent->completeCreate();
        QVERIFY2(logPage, qPrintable(logComponent->errorString()));
        QCOMPARE(logPage->findChild<QObject *>(QStringLiteral("localLogText"))->property("text").toString(),
                 QStringLiteral("TeX diagnostic"));
        QQuickItem *logItem = qobject_cast<QQuickItem *>(logPage.data());
        QQuickItem *logBar = logPage->findChild<QQuickItem *>(QStringLiteral("localLogAppBar"));
        QQuickItem *logContent = logPage->findChild<QQuickItem *>(QStringLiteral("localLogFlickable"));
        QQuickItem *copy = logPage->findChild<QQuickItem *>(QStringLiteral("copyCompilationLog"));
        QVERIFY(logItem && logBar && logContent && copy);
        logItem->setVisible(true);
        logBar->setVisible(true);
        QVERIFY(copy->property("text").toString().isEmpty());
        QVERIFY(QMetaObject::invokeMethod(copy, "clicked",
                                          QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("TeX diagnostic"));
        for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
            logItem->setSize(size);
            QTRY_COMPARE(logContent->width(), logItem->width());
            QVERIFY(qAbs(logContent->y() - (logBar->y() + logBar->height())) < 1.0);
            QVERIFY(qAbs(logContent->height() + logContent->y() - logItem->height()) < 1.0);
            QTRY_VERIFY(copy->mapToItem(logItem, QPointF()).x() >= logItem->width() / 2);
            const qreal left = copy->mapToItem(logItem, QPointF()).x();
            QVERIFY(left >= logItem->width() / 2);
            QVERIFY(left + copy->width() <= logItem->width());
        }
        logPage.reset();
        QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
        QVERIFY(editor);
        QVERIFY(editor->property("text").toString().contains(QStringLiteral("\\begin{document}")));
        editor->setProperty("text", editor->property("text").toString() + QStringLiteral("line\n"));
        QVERIFY(QMetaObject::invokeMethod(page.data(), "saveAndCompile"));
        QVERIFY(!tiny.error().isEmpty());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), initial + "line\r\n");
        file.close();
        editor->setProperty("text", QStringLiteral("saved locally"));
        QVERIFY(QMetaObject::invokeMethod(page.data(), "saveLocalFile"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("saved locally"));
        file.close();
        QFile chapter(QDir(directory.path()).filePath(QStringLiteral("Abedul/Paper/chapter.tex")));
        QVERIFY(chapter.open(QIODevice::WriteOnly));
        QCOMPARE(chapter.write("chapter"), qint64(7));
        chapter.close();
        editor->setProperty("text", QStringLiteral("saved when switching"));
        QVariant opened;
        QVERIFY(QMetaObject::invokeMethod(page.data(), "openProjectFile", Q_RETURN_ARG(QVariant, opened),
                                          Q_ARG(QVariant, QStringLiteral("chapter.tex"))));
        QVERIFY(opened.toBool());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("saved when switching"));
        file.close();
        QVERIFY(QMetaObject::invokeMethod(page.data(), "openProjectFile", Q_RETURN_ARG(QVariant, opened),
                                          Q_ARG(QVariant, QStringLiteral("main.tex"))));
        QVERIFY(opened.toBool());
        editor->setProperty("text", QStringLiteral("my draft"));
        QVERIFY(QMetaObject::invokeMethod(page.data(), "saveDraft"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write("external"), qint64(8));
        file.close();
        QVERIFY(QMetaObject::invokeMethod(page.data(), "saveLocalFile"));
        QVERIFY(!local.sourceError().isEmpty());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("external"));
        file.close();
        QVERIFY(QMetaObject::invokeMethod(page.data(), "openProjectFile", Q_RETURN_ARG(QVariant, opened),
                                          Q_ARG(QVariant, QStringLiteral("chapter.tex"))));
        QVERIFY(!opened.toBool());
        QCOMPARE(editor->property("text").toString(), QStringLiteral("my draft"));
        page.reset();
        QScopedPointer<QObject> reopened(component.beginCreate(engine.rootContext()));
        QVERIFY(reopened);
        reopened->setProperty("projectId", QStringLiteral("Paper"));
        reopened->setProperty("projectName", QStringLiteral("Paper"));
        reopened->setProperty("localMode", true);
        component.completeCreate();
        QObject *reopenedEditor = reopened->findChild<QObject *>(QStringLiteral("draftEditor"));
        QVERIFY(reopenedEditor);
        QCOMPARE(reopenedEditor->property("text").toString(), QStringLiteral("my draft"));
        QVERIFY(QMetaObject::invokeMethod(reopened.data(), "saveLocalFile"));
        QVERIFY(!local.sourceError().isEmpty());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("external"));
    }

void AutoLoginTests::localEditorSyncTeX()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    DraftStore localDrafts(QDir(directory.path()).filePath(QStringLiteral("local")));
    localDrafts.setAccount(QStringLiteral("abedul-local"), QStringLiteral("device"));
    DraftStore cloudDrafts(QDir(directory.path()).filePath(QStringLiteral("cloud")));
    FakePdfClient cloud;
    FakeLocalSyncClient local;
    FakePageStack stack;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &cloud);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &cloudDrafts);
    engine.rootContext()->setContextProperty(QStringLiteral("localProjectClient"), &local);
    engine.rootContext()->setContextProperty(QStringLiteral("localDraftStore"), &localDrafts);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.beginCreate(engine.rootContext()));
    QVERIFY(page);
    page->setProperty("projectId", QStringLiteral("Paper"));
    page->setProperty("localMode", true);
    component.completeCreate();
    local.setSource(QStringLiteral("main.tex"), QStringLiteral("first\r\nsecond\r\n"));
    QObject *editor = page->findChild<QObject *>(QStringLiteral("draftEditor"));
    QVERIFY(editor);
    QCOMPARE(editor->property("text").toString(), QStringLiteral("first\nsecond\n"));
    const QString pdfPath = QDir(directory.path()).filePath(QStringLiteral("compiled.pdf"));
    {
        QPdfWriter writer(pdfPath);
        QPainter painter(&writer);
        QVERIFY(painter.isActive());
        painter.drawText(100, 100, QStringLiteral("SyncTeX"));
    }
    local.setPdfPath(pdfPath);
    QVariant allowed;
    QVERIFY(QMetaObject::invokeMethod(page.data(), "syncAllowed", Q_RETURN_ARG(QVariant, allowed)));
    QVERIFY(allowed.toBool());
    QCOMPARE(page->property("actionError").toString(), QString());
    QQuickItem *item = qobject_cast<QQuickItem *>(page.data());
    QVERIFY(item);
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        item->setSize(size);
        QCoreApplication::processEvents();
        DoubleTapMonitor *monitor = page->findChild<DoubleTapMonitor *>();
        QVERIFY(monitor);
        QVERIFY(QMetaObject::invokeMethod(monitor, "doubleTapped", Q_ARG(qreal, 10), Q_ARG(qreal, 10)));
        QCOMPARE(local.syncFile, QStringLiteral("main.tex"));
        QVERIFY(cloud.syncFile.isEmpty());
        QObject *preview = page->findChild<QObject *>(QStringLiteral("pdfPreview"));
        QVERIFY(preview);
        const int requests = local.inverseRequests;
        QVERIFY(QMetaObject::invokeMethod(preview, "syncToSource",
                                          Q_ARG(int, 1), Q_ARG(double, 100), Q_ARG(double, 100)));
        QCOMPARE(local.inverseRequests, requests + 1);
    }
    emit local.syncSourcePositions({QVariantMap{{QStringLiteral("file"), QStringLiteral("chapter/part.tex")},
                                                {QStringLiteral("line"), 1},
                                                {QStringLiteral("column"), -1}}});
    QCOMPARE(local.openedPath, QStringLiteral("chapter/part.tex"));
    local.setSource(QStringLiteral("chapter/part.tex"), QStringLiteral("chapter\n"));
    QCOMPARE(page->property("currentFile").toString(), QStringLiteral("chapter/part.tex"));
    QVERIFY(!page->property("pendingSyncSource").value<QJSValue>().isObject());
    local.snapshotCurrent = false;
    QVERIFY(QMetaObject::invokeMethod(page.data(), "syncAllowed", Q_RETURN_ARG(QVariant, allowed)));
    QVERIFY(!allowed.toBool());
    QCOMPARE(page->property("actionError").toString(), QStringLiteral("outdated snapshot"));
    local.snapshotCurrent = true;
    editor->setProperty("text", QStringLiteral("unsaved draft"));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "syncAllowed", Q_RETURN_ARG(QVariant, allowed)));
    QVERIFY(!allowed.toBool());
}

void AutoLoginTests::editorAppBarActions()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    client.commentsAvailable = false;
    QQuickView view;
    view.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    view.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(600, 800);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    view.setSource(base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(view.status() == QQuickView::Ready, qPrintable(view.errors().isEmpty()
             ? QString() : view.errors().first().toString()));
    QQuickItem *page = view.rootObject();
    QQuickItem *appBar = page->findChild<QQuickItem *>(QStringLiteral("editorAppBar"));
    QQuickItem *appBarScroller = page->findChild<QQuickItem *>(QStringLiteral("editorAppBarScroller"));
    QQuickItem *content = page->findChild<QQuickItem *>(QStringLiteral("editorContent"));
    QVERIFY(appBar && appBarScroller);
    QVERIFY(content);
    const QStringList actionNames = {
        QStringLiteral("saveAndCompile"), QStringLiteral("editorProjectFiles"),
        QStringLiteral("editorMoreActions"), QStringLiteral("downloadProjectArchive"),
        QStringLiteral("openCachedPdf"),
        QStringLiteral("editorSearch"), QStringLiteral("projectChat"),
        QStringLiteral("projectHistory"), QStringLiteral("projectSharing"),
        QStringLiteral("projectComments"), QStringLiteral("editorAiAssistant"),
        QStringLiteral("editorKeyboardShortcuts"),
        QStringLiteral("editorSettings"), QStringLiteral("editorPdfPreviewAction")
    };
    QList<QQuickItem *> actions;
    for (const QString &name : actionNames) {
        QQuickItem *action = page->findChild<QQuickItem *>(name);
        QVERIFY(action);
        actions.append(action);
    }
    QVERIFY(!actions.at(9)->property("enabled").toBool());
    QQuickItem *shortcutList = page->findChild<QQuickItem *>(QStringLiteral("editorShortcutList"));
    QVERIFY(shortcutList);
    const QString shortcutText = shortcutList->property("text").toString();
    QVERIFY(shortcutText.contains(QStringLiteral("Ctrl+S")));
    QVERIFY(shortcutText.contains(QStringLiteral("Ctrl+F")));
    QVERIFY(shortcutText.contains(QStringLiteral("Ctrl++ / Ctrl+-")));
    QVERIFY(shortcutText.contains(QStringLiteral("Escape")));
    QQuickItem *moreShortcutList = page->findChild<QQuickItem *>(
        QStringLiteral("editorMoreShortcutList"));
    QVERIFY(moreShortcutList);
    QCOMPARE(moreShortcutList->property("text").toString(), shortcutText);
    QObject *morePopup = page->findChild<QObject *>(QStringLiteral("editorMorePopup"));
    QVERIFY(morePopup);
    for (const QString &name : {
             QStringLiteral("moreDownloadProjectArchive"), QStringLiteral("moreEditorSearch"),
             QStringLiteral("moreProjectChat"), QStringLiteral("moreProjectHistory"),
             QStringLiteral("moreProjectSharing"), QStringLiteral("moreProjectComments"),
             QStringLiteral("moreKeyboardShortcuts"), QStringLiteral("moreEditorSettings")
         }) {
        QVERIFY(page->findChild<QObject *>(name));
    }
    QVERIFY(page->findChild<QObject *>(QStringLiteral("moreAiAssistant")));
    const QList<QQuickItem *> appBarItems = actions.first()->parentItem()->childItems();
    QQuickItem *reverso = page->findChild<QQuickItem *>(QStringLiteral("editorReverso"));
    QQuickItem *wolfram = page->findChild<QQuickItem *>(QStringLiteral("editorWolframAlpha"));
    QVERIFY(reverso && wolfram);
    QVERIFY(appBarItems.indexOf(reverso) >= 0);
    QVERIFY(appBarItems.indexOf(reverso) < appBarItems.indexOf(wolfram));
    QVERIFY(appBarItems.indexOf(wolfram) < appBarItems.indexOf(actions.at(10)));
    QQuickItem *rightActionsSpacer = page->findChild<QQuickItem *>(
        QStringLiteral("editorRightActionsSpacer"));
    QVERIFY(rightActionsSpacer);
    for (int i = 0; i + 1 < actions.size(); ++i) {
        const int position = appBarItems.indexOf(actions.at(i));
        QVERIFY(position >= 0);
        QVERIFY(position < appBarItems.indexOf(actions.at(i + 1)));
    }
    QVERIFY(appBarItems.indexOf(actions.at(2)) < appBarItems.indexOf(rightActionsSpacer));
    QVERIFY(appBarItems.indexOf(rightActionsSpacer) < appBarItems.indexOf(actions.at(3)));
    QQuickItem *sciHubPopup = page->findChild<QQuickItem *>(QStringLiteral("sciHubPopup"));
    QQuickItem *sciHubHat = page->findChild<QQuickItem *>(QStringLiteral("sciHubHat"));
    QQuickItem *sciHubTitle = page->findChild<QQuickItem *>(QStringLiteral("sciHubTitle"));
    QQuickItem *sciHubInput = page->findChild<QQuickItem *>(QStringLiteral("sciHubInput"));
    QQuickItem *sciHubSearch = page->findChild<QQuickItem *>(QStringLiteral("sciHubSearch"));
    QQuickItem *wolframFrame = page->findChild<QQuickItem *>(QStringLiteral("wolframAlphaInputFrame"));
    QVERIFY(sciHubPopup && sciHubHat && sciHubTitle && sciHubInput && sciHubSearch && wolframFrame);
    const qreal popupRadius = wolframFrame->property("radius").toReal();
    QVERIFY(popupRadius > 0);
    for (const QString &name : {QStringLiteral("sciHubPopup"), QStringLiteral("reversoPopup"),
                                QStringLiteral("aiGeneratorPopup"), QStringLiteral("wolframAlphaInputPopup"),
                                QStringLiteral("wolframAlphaPopup"), QStringLiteral("latexCompletionPopup")}) {
        QQuickItem *popup = page->findChild<QQuickItem *>(name);
        QVERIFY(popup);
        QCOMPARE(popup->property("radius").toReal(), popupRadius);
    }
    sciHubPopup->setProperty("visible", true);
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        view.resize(size);
        page->setSize(size);
        QTRY_COMPARE(page->width(), qreal(size.width()));
        QCOMPARE(appBarScroller->width(), page->width());
        QVERIFY(qAbs(content->y() - (appBarScroller->y() + appBarScroller->height())) < 1.0);
        QVERIFY(qAbs(content->height() + content->y() - page->height()) < 1.0);
        QTRY_COMPARE(sciHubHat->property("status").toInt(), 1);
        QCOMPARE(sciHubPopup->y(), qreal(0));
        QCOMPARE(sciHubPopup->y(), page->findChild<QQuickItem *>(
                     QStringLiteral("wolframAlphaInputPopup"))->y());
        QVERIFY(sciHubHat->width() > 0 && sciHubHat->height() > 0);
        const QRectF hatRect(sciHubHat->mapToItem(sciHubPopup, QPointF()),
                             QSizeF(sciHubHat->width(), sciHubHat->height()));
        const QFontMetricsF titleMetrics(qvariant_cast<QFont>(sciHubTitle->property("font")));
        QVERIFY(qAbs(hatRect.x() - sciHubHat->property("baseX").toReal()
                     - titleMetrics.width(QStringLiteral("Sci"))) < 1.0);
        QVERIFY(qAbs(hatRect.y() + sciHubHat->height() * 0.62
                     + titleMetrics.height() / 3) < 1.0);
        const QRectF titleRect(sciHubTitle->mapToItem(sciHubPopup, QPointF()),
                               QSizeF(sciHubTitle->width(), sciHubTitle->height()));
        QVERIFY(hatRect.intersects(titleRect));
        QCOMPARE(sciHubInput->parentItem(), sciHubSearch->parentItem());
        QVERIFY(sciHubInput->width() > 0);
        QVERIFY(sciHubInput->x() + sciHubInput->width() <= sciHubSearch->x());
        QQuickItem *sciHubText = qobject_cast<QQuickItem *>(sciHubInput->property("_editor").value<QObject *>());
        QVERIFY(sciHubText);
        const qreal textCenter = sciHubText->mapToItem(sciHubInput->parentItem(),
                                                       QPointF(0, sciHubText->height() / 2)).y();
        QVERIFY(qAbs(textCenter - sciHubSearch->y() - sciHubSearch->height() / 2) < 1.0);
    }
    const QStringList labels = {
        QStringLiteral("Compile"), QStringLiteral("Files"), QStringLiteral("More"),
        QString(),         QString(), QString(), QString(), QString(), QString(),
        QString(), QString(), QString(), QString(), QString()
    };
    for (int i = 0; i < actions.size(); ++i) {
        QCOMPARE(actions.at(i)->property("text").toString(), labels.at(i));
        if (!labels.at(i).isEmpty())
            QCOMPARE(actions.at(i)->property("layoutDirection").toInt(), int(Qt::LeftToRight));
    }
    QQuickItem *pdfPreviewGlyph = page->findChild<QQuickItem *>(
        QStringLiteral("editorPdfPreviewGlyph"));
    QVERIFY(pdfPreviewGlyph);
    QCOMPARE(pdfPreviewGlyph->property("text").toString(), QStringLiteral("PDF"));
    QVERIFY(actions.last()->property("visible").toBool());
    QCOMPARE(page->property("editorToolbarRightMargin").toReal(), qreal(0));
    QVERIFY(!page->findChild<QObject *>(QStringLiteral("editorPulleyWheel")));
    QCOMPARE(appBar->property("headerText").toString(), QString());
}

void AutoLoginTests::editorAppBarMouseClicks()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick 2.0
        import Sailfish.Silica 1.0
        ApplicationWindow {
            width: 2000; height: 600
            property var editorPage
            property var activePage: pageStack.currentPage
            initialPage: Component { Page {} }
            function openEditor() {
                editorPage = pageStack.push(Qt.resolvedUrl("EditorPage.qml"),
                    { projectId: "test", largeScreen: true }, PageStackAction.Immediate)
            }
        }
    )", base);
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(2000, 600);
    window.contentItem()->setSize(QSizeF(2000, 600));
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    QQuickItem *rootItem = qobject_cast<QQuickItem *>(root.data());
    QVERIFY(rootItem);
    rootItem->setParentItem(window.contentItem());
    QVERIFY(QMetaObject::invokeMethod(root.data(), "openEditor"));
    QObject *page = root->property("editorPage").value<QObject *>();
    QVERIFY(page);
    QQuickItem *scroller = page->findChild<QQuickItem *>(QStringLiteral("editorAppBarScroller"));
    QQuickItem *settings = page->findChild<QQuickItem *>(QStringLiteral("editorSettings"));
    QQuickItem *reverso = page->findChild<QQuickItem *>(QStringLiteral("editorReverso"));
    QQuickItem *reversoPopup = page->findChild<QQuickItem *>(QStringLiteral("reversoPopup"));
    QQuickItem *wolfram = page->findChild<QQuickItem *>(QStringLiteral("editorWolframAlpha"));
    QQuickItem *wolframPopup = page->findChild<QQuickItem *>(QStringLiteral("wolframAlphaInputPopup"));
    QQuickItem *sciHub = page->findChild<QQuickItem *>(QStringLiteral("editorSciHub"));
    QQuickItem *sciHubPopup = page->findChild<QQuickItem *>(QStringLiteral("sciHubPopup"));
    QQuickItem *sciHubHat = page->findChild<QQuickItem *>(QStringLiteral("sciHubHat"));
    QQuickItem *aiPopup = page->findChild<QQuickItem *>(QStringLiteral("aiGeneratorPopup"));
    QQuickItem *wolframResult = page->findChild<QQuickItem *>(QStringLiteral("wolframAlphaPopup"));
    QQuickItem *content = page->findChild<QQuickItem *>(QStringLiteral("editorContent"));
    QVERIFY(scroller && settings && reverso && reversoPopup && wolfram && wolframPopup
            && sciHub && sciHubPopup && sciHubHat && aiPopup && wolframResult && content);
    for (const QString &name : {QStringLiteral("aiGeneratorClose"), QStringLiteral("reversoClose"),
                                QStringLiteral("reversoQuickClose"), QStringLiteral("sciHubClose"),
                                QStringLiteral("wolframAlphaInputClose"), QStringLiteral("wolframAlphaClose")})
        QVERIFY(!page->findChild<QObject *>(name));
    const QList<QPair<QString, QString>> toolbarActions = {
        {QStringLiteral("saveAndCompile"), QStringLiteral("moreSaveAndCompile")},
        {QStringLiteral("downloadProjectArchive"), QStringLiteral("moreDownloadProjectArchive")},
        {QStringLiteral("openCachedPdf"), QStringLiteral("moreOpenCachedPdf")},
        {QStringLiteral("editorSearch"), QStringLiteral("moreEditorSearch")},
        {QStringLiteral("projectChat"), QStringLiteral("moreProjectChat")},
        {QStringLiteral("projectHistory"), QStringLiteral("moreProjectHistory")},
        {QStringLiteral("projectSharing"), QStringLiteral("moreProjectSharing")},
        {QStringLiteral("projectComments"), QStringLiteral("moreProjectComments")},
        {QStringLiteral("editorReverso"), QStringLiteral("moreEditorReverso")},
        {QStringLiteral("editorWolframAlpha"), QStringLiteral("moreEditorWolframAlpha")},
        {QStringLiteral("editorSciHub"), QStringLiteral("moreEditorSciHub")},
        {QStringLiteral("editorKeyboardShortcuts"), QStringLiteral("moreKeyboardShortcuts")},
        {QStringLiteral("editorSettings"), QStringLiteral("moreEditorSettings")}
    };
    QQuickItem *overflowButton = page->findChild<QQuickItem *>(QStringLiteral("editorMoreActions"));
    QQuickItem *filesButton = page->findChild<QQuickItem *>(QStringLiteral("editorProjectFiles"));
    QObject *overflowMenu = page->findChild<QObject *>(QStringLiteral("editorMorePopup"));
    QVERIFY(overflowButton && filesButton && overflowMenu);
    page->setProperty("projectName", QStringLiteral("A substantially longer project title"));
    for (const QSize &size : {QSize(360, 800), QSize(800, 360), QSize(2000, 600)}) {
        window.resize(size);
        window.contentItem()->setSize(size);
        rootItem->setSize(size);
        QTest::qWait(50);
        renderControl.polishItems();
        int overflowCount = 0;
        for (const auto &action : toolbarActions) {
            QQuickItem *button = page->findChild<QQuickItem *>(action.first);
            QVERIFY(button);
            QVariant inMore;
            QVERIFY(QMetaObject::invokeMethod(page, "editorActionInMore",
                                             Q_RETURN_ARG(QVariant, inMore), Q_ARG(QVariant, action.first)));
            QCOMPARE(button->isVisible(), !inMore.toBool());
            if (inMore.toBool()) {
                ++overflowCount;
            } else {
                const qreal left = button->mapToItem(scroller, QPointF()).x();
                QVERIFY2(left >= -0.5 && left + button->width() <= scroller->width() + 0.5,
                         qPrintable(action.first));
            }
        }
        QCOMPARE(overflowButton->isVisible(), overflowCount > 0);
        for (QQuickItem *button : {filesButton, overflowButton}) {
            if (button->isVisible()) {
                const qreal left = button->mapToItem(scroller, QPointF()).x();
                QVERIFY(left >= -0.5 && left + button->width() <= scroller->width() + 0.5);
            }
        }
        if (size.width() == 360)
            QVERIFY(overflowCount > 0);
        if (size.width() == 2000)
            QCOMPARE(overflowCount, 0);
        QVERIFY(client.hiddenEditorActions.isEmpty());
        if (overflowCount > 0) {
            QVERIFY(QMetaObject::invokeMethod(overflowMenu, "open"));
            for (const auto &action : toolbarActions) {
                QQuickItem *button = page->findChild<QQuickItem *>(action.first);
                QQuickItem *menuItem = page->findChild<QQuickItem *>(action.second);
                QVERIFY(menuItem);
                QCOMPARE(menuItem->isVisible(), !button->isVisible());
            }
            QVERIFY(QMetaObject::invokeMethod(overflowMenu, "close"));
        }
    }
    client.hiddenEditorActions = QStringList{QStringLiteral("editorSettings")};
    emit client.hiddenEditorActionsChanged();
    QVERIFY(!settings->isVisible() && overflowButton->isVisible());
    window.resize(360, 800);
    window.contentItem()->setSize(QSizeF(360, 800));
    rootItem->setSize(QSizeF(360, 800));
    QTest::qWait(50);
    window.resize(2000, 600);
    window.contentItem()->setSize(QSizeF(2000, 600));
    rootItem->setSize(QSizeF(2000, 600));
    QTest::qWait(50);
    QVERIFY(!settings->isVisible() && overflowButton->isVisible());
    client.hiddenEditorActions.clear();
    emit client.hiddenEditorActionsChanged();
    QVERIFY(settings->isVisible() && !overflowButton->isVisible());
    client.offline = true;
    emit client.offlineChanged();
    client.hiddenEditorActions = QStringList{QStringLiteral("projectChat")};
    emit client.hiddenEditorActionsChanged();
    QVERIFY(!overflowButton->isVisible());
    QVERIFY(!page->findChild<QQuickItem *>(QStringLiteral("projectChat"))->isVisible());
    client.offline = false;
    emit client.offlineChanged();
    QVERIFY(overflowButton->isVisible());
    client.hiddenEditorActions.clear();
    emit client.hiddenEditorActionsChanged();
    page->setProperty("projectName", QString());
    QTest::qWait(50);
    renderControl.polishItems();
    QVERIFY(page->property("wideTablet").toBool());
    QVERIFY(settings->isVisible() && settings->isEnabled());
    QVERIFY(settings->property("text").toString().isEmpty());
    QCOMPARE(scroller->property("contentWidth").toReal(), scroller->width());
    renderControl.polishItems();
    const QPoint reversoPoint = reverso->mapToScene(
        QPointF(reverso->width() / 2, reverso->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(0, 0), window.size()).contains(reversoPoint));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, reversoPoint);
    QVERIFY(reversoPopup->isVisible());
    renderControl.polishItems();
    QQuickItem *swap = page->findChild<QQuickItem *>(QStringLiteral("reversoSwapLanguages"));
    QObject *sourceLanguage = page->findChild<QObject *>(QStringLiteral("reversoSourceLanguage"));
    QObject *targetLanguage = page->findChild<QObject *>(QStringLiteral("reversoTargetLanguage"));
    QVERIFY(swap && sourceLanguage && targetLanguage);
    const QPoint swapPoint = swap->mapToScene(QPointF(swap->width() / 2, swap->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(0, 0), window.size()).contains(swapPoint));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, swapPoint);
    QCOMPARE(sourceLanguage->property("languageCode").toString(), QStringLiteral("en"));
    QCOMPARE(targetLanguage->property("languageCode").toString(), QStringLiteral("ru"));
    const QPoint outsidePoint = scroller->mapToScene(QPointF(5, scroller->height() / 2)).toPoint();
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, outsidePoint);
    QVERIFY(!reversoPopup->isVisible());
    const QPoint wolframPoint = wolfram->mapToScene(
        QPointF(wolfram->width() / 2, wolfram->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(0, 0), window.size()).contains(wolframPoint));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, wolframPoint);
    QVERIFY(wolframPopup->isVisible());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, outsidePoint);
    QVERIFY(!wolframPopup->isVisible());
    const QPoint sciHubPoint = sciHub->mapToScene(
        QPointF(sciHub->width() / 2, sciHub->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(0, 0), window.size()).contains(sciHubPoint));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, sciHubPoint);
    QVERIFY(sciHubPopup->isVisible());
    QVERIFY(sciHubHat->isVisible());
    const QPoint insidePoint = sciHubPopup->mapToScene(QPointF(sciHubPopup->width() - 10, 10)).toPoint();
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, insidePoint);
    QVERIFY(sciHubPopup->isVisible());
    const QPoint contentOutside = content->mapToScene(QPointF(5, content->height() - 5)).toPoint();
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, contentOutside);
    QVERIFY(!sciHubPopup->isVisible());
    aiPopup->setProperty("showing", true);
    QVERIFY(aiPopup->isVisible());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, outsidePoint);
    QVERIFY(!aiPopup->isVisible());
    page->setProperty("wolframVisible", true);
    QVERIFY(wolframResult->isVisible());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, outsidePoint);
    QVERIFY(!wolframResult->isVisible());
    window.show();
    window.requestActivate();
    QVERIFY(QMetaObject::invokeMethod(page, "openWolframInput"));
    QVERIFY(wolframPopup->isVisible());
    QTest::keyClick(&window, Qt::Key_Escape);
    QVERIFY(!wolframPopup->isVisible());
    QVERIFY(QMetaObject::invokeMethod(page, "openReverso"));
    QVERIFY(reversoPopup->isVisible());
    QTest::keyClick(&window, Qt::Key_Escape);
    QVERIFY(!reversoPopup->isVisible());
    sciHubPopup->setProperty("visible", true);
    QVERIFY(sciHubPopup->isVisible());
    QTest::keyClick(&window, Qt::Key_Escape);
    QVERIFY(!sciHubPopup->isVisible());
    aiPopup->setProperty("showing", true);
    QVERIFY(aiPopup->isVisible());
    QTest::keyClick(&window, Qt::Key_Escape);
    QVERIFY(!aiPopup->isVisible());

    const QList<QPair<QString, QString>> movedActions = {
        {QStringLiteral("downloadProjectArchive"), QStringLiteral("moreDownloadProjectArchive")},
        {QStringLiteral("openCachedPdf"), QStringLiteral("moreOpenCachedPdf")},
        {QStringLiteral("editorSearch"), QStringLiteral("moreEditorSearch")},
        {QStringLiteral("projectChat"), QStringLiteral("moreProjectChat")},
        {QStringLiteral("projectHistory"), QStringLiteral("moreProjectHistory")},
        {QStringLiteral("projectSharing"), QStringLiteral("moreProjectSharing")},
        {QStringLiteral("projectComments"), QStringLiteral("moreProjectComments")},
        {QStringLiteral("editorReverso"), QStringLiteral("moreEditorReverso")},
        {QStringLiteral("editorWolframAlpha"), QStringLiteral("moreEditorWolframAlpha")},
        {QStringLiteral("editorSciHub"), QStringLiteral("moreEditorSciHub")},
        {QStringLiteral("editorKeyboardShortcuts"), QStringLiteral("moreKeyboardShortcuts")},
        {QStringLiteral("editorSettings"), QStringLiteral("moreEditorSettings")}
    };
    for (const auto &action : movedActions)
        client.hiddenEditorActions.append(action.first);
    emit client.hiddenEditorActionsChanged();
    QQuickItem *more = page->findChild<QQuickItem *>(QStringLiteral("editorMoreActions"));
    QObject *morePopup = page->findChild<QObject *>(QStringLiteral("editorMorePopup"));
    QQuickItem *moreReverso = page->findChild<QQuickItem *>(QStringLiteral("moreEditorReverso"));
    QVERIFY(more && morePopup && moreReverso);
    QVERIFY(more->isVisible());
    QVERIFY(QMetaObject::invokeMethod(morePopup, "open"));
    QTRY_VERIFY(moreReverso->isVisible());
    for (const auto &action : movedActions) {
        QQuickItem *button = page->findChild<QQuickItem *>(action.first);
        QQuickItem *menuItem = page->findChild<QQuickItem *>(action.second);
        QVERIFY2(button && menuItem, qPrintable(action.first));
        QVERIFY2(!button->isVisible() && menuItem->isVisible(), qPrintable(action.first));
    }
    QVERIFY(QMetaObject::invokeMethod(moreReverso, "clicked"));
    QVERIFY(reversoPopup->isVisible());
    QVERIFY(QMetaObject::invokeMethod(morePopup, "close"));
    client.hiddenEditorActions.clear();
    emit client.hiddenEditorActionsChanged();
    QVERIFY(reverso->isVisible());
    QVERIFY(!more->isVisible());
}

void AutoLoginTests::editorSettingsMouseClick()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick 2.0
        import Sailfish.Silica 1.0
        ApplicationWindow {
            width: 2000; height: 600
            property var editorPage
            property var activePage: pageStack.currentPage
            initialPage: Component { Page {} }
            function openEditor() {
                editorPage = pageStack.push(Qt.resolvedUrl("EditorPage.qml"),
                    { projectId: "test", largeScreen: true }, PageStackAction.Immediate)
            }
        }
    )", base);
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(2000, 600);
    window.contentItem()->setSize(QSizeF(2000, 600));
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    QQuickItem *rootItem = qobject_cast<QQuickItem *>(root.data());
    QVERIFY(rootItem);
    rootItem->setParentItem(window.contentItem());
    QVERIFY(QMetaObject::invokeMethod(root.data(), "openEditor"));
    QObject *page = root->property("editorPage").value<QObject *>();
    QVERIFY(page);
    QQuickItem *scroller = page->findChild<QQuickItem *>(QStringLiteral("editorAppBarScroller"));
    QQuickItem *settings = page->findChild<QQuickItem *>(QStringLiteral("editorSettings"));
    QVERIFY(scroller && settings);
    QTest::qWait(50);
    scroller->setProperty("contentX", scroller->property("contentWidth").toReal() - scroller->width());
    renderControl.polishItems();
    const QPoint point = settings->mapToScene(QPointF(settings->width() / 2, settings->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(0, 0), window.size()).contains(point));
    QSignalSpy clicks(settings, SIGNAL(clicked(QQuickMouseEvent*)));
    QVERIFY(clicks.isValid());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
    QCOMPARE(clicks.count(), 1);
    QTRY_VERIFY(root->property("activePage").value<QObject *>() != page);
}

void AutoLoginTests::portraitAppBarNavigation()
{
    for (const QSize &size : {QSize(600, 800), QSize(360, 800)}) {
        QTemporaryDir directory;
        DraftStore drafts(directory.path());
        FakePdfClient client;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
        engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
        const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick 2.0
            import Sailfish.Silica 1.0
            ApplicationWindow {
                property var editorPage
                property var activePage: pageStack.currentPage
                initialPage: Component { Page {} }
                function openEditor(largeScreen) {
                    editorPage = pageStack.push(Qt.resolvedUrl("EditorPage.qml"),
                        { projectId: "test", largeScreen: largeScreen }, PageStackAction.Immediate)
                }
            }
        )", base);
        QQuickRenderControl renderControl;
        QQuickWindow window(&renderControl);
        window.resize(size);
        window.contentItem()->setSize(size);
        QScopedPointer<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        QQuickItem *rootItem = qobject_cast<QQuickItem *>(root.data());
        QVERIFY(rootItem);
        rootItem->setParentItem(window.contentItem());
        rootItem->setSize(size);
        QVERIFY(QMetaObject::invokeMethod(root.data(), "openEditor",
                                          Q_ARG(QVariant, size.width() == 600)));
        QObject *page = root->property("editorPage").value<QObject *>();
        QVERIFY(page);
        QTRY_VERIFY(page->property("forwardNavigation").toBool());
        QObject *pdfPage = page->property("attachedPdfPage").value<QObject *>();
        QVERIFY(pdfPage);
        QQuickItem *scroller = page->findChild<QQuickItem *>(QStringLiteral("editorAppBarScroller"));
        QQuickItem *button = page->findChild<QQuickItem *>(QStringLiteral("editorSciHub"));
        QQuickItem *popup = page->findChild<QQuickItem *>(QStringLiteral("sciHubPopup"));
        QVERIFY(scroller && button && popup);
        QVERIFY(scroller->width() < size.width());
        scroller->setProperty("contentX", scroller->property("contentWidth").toReal() - scroller->width());
        renderControl.polishItems();
        if (button->isVisible()) {
            const QPoint buttonPoint = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
            QVERIFY(buttonPoint.x() < scroller->width());
            QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, buttonPoint);
        } else {
            QQuickItem *more = page->findChild<QQuickItem *>(QStringLiteral("editorMoreActions"));
            QObject *menu = page->findChild<QObject *>(QStringLiteral("editorMorePopup"));
            QQuickItem *menuItem = page->findChild<QQuickItem *>(QStringLiteral("moreEditorSciHub"));
            QVERIFY(more && menu && menuItem);
            const QPoint morePoint = more->mapToScene(QPointF(more->width() / 2, more->height() / 2)).toPoint();
            QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, morePoint);
            QVERIFY(menuItem->isVisible());
            QVERIFY(QMetaObject::invokeMethod(menuItem, "clicked"));
            QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        }
        QVERIFY(popup->isVisible());
        QCOMPARE(root->property("activePage").value<QObject *>(), page);
        QVERIFY(QMetaObject::invokeMethod(page, "dismissUtilityPopups"));
        QTest::qWait(100);
        QObject *stackObject = root->property("pageStack").value<QObject *>();
        QObject *indicator = stackObject ? stackObject->property("_pageStackIndicator").value<QObject *>() : nullptr;
        QQuickItem *indicatorItem = qobject_cast<QQuickItem *>(indicator);
        QVERIFY(indicatorItem);
        const QPoint indicatorPoint = indicatorItem->mapToScene(
            QPointF(indicatorItem->width() - 2, indicatorItem->height() / 2)).toPoint();
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier,
                          indicatorPoint);
        QTRY_COMPARE(root->property("activePage").value<QObject *>(), pdfPage);
    }
}

void AutoLoginTests::pdfAppBarMouseClick()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick 2.0
        import Sailfish.Silica 1.0
        ApplicationWindow {
            width: 360; height: 800
            property var editorPage
            property var activePage: pageStack.currentPage
            property real indicatorVisualWidth: Theme.iconSizeSmall
            initialPage: Component { Page {} }
            function openEditor() {
                editorPage = pageStack.push(Qt.resolvedUrl("EditorPage.qml"),
                    { projectId: "test", largeScreen: false }, PageStackAction.Immediate)
            }
            function forward() { pageStack.navigateForward(PageStackAction.Immediate) }
        }
    )", base);
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(360, 800);
    window.contentItem()->setSize(QSizeF(360, 800));
    QScopedPointer<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    QQuickItem *rootItem = qobject_cast<QQuickItem *>(root.data());
    QVERIFY(rootItem);
    rootItem->setParentItem(window.contentItem());
    QVERIFY(QMetaObject::invokeMethod(root.data(), "openEditor"));
    QObject *editor = root->property("editorPage").value<QObject *>();
    QVERIFY(editor);
    QTRY_VERIFY(editor->property("attachedPdfPage").value<QObject *>());
    QObject *pdfPage = editor->property("attachedPdfPage").value<QObject *>();
    QVERIFY(QMetaObject::invokeMethod(root.data(), "forward"));
    QTRY_COMPARE(root->property("activePage").value<QObject *>(), pdfPage);
    QQuickItem *compile = pdfPage->findChild<QQuickItem *>(QStringLiteral("pdfPageCompile"));
    QVERIFY(compile && compile->isVisible() && compile->isEnabled());
    QVERIFY(compile->property("text").toString().isEmpty());
    QTest::qWait(50);
    renderControl.polishItems();
    const QPoint point = compile->mapToScene(
        QPointF(compile->width() / 2, compile->height() / 2)).toPoint();
    QVERIFY(QRect(QPoint(0, 0), window.size()).contains(point));
    QCOMPARE(editor->property("actionError").toString(), QString());
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, point);
    QCOMPARE(editor->property("actionError").toString(),
             QStringLiteral("Open a project file before saving."));
}

void AutoLoginTests::mouseButtonsFollowNavigationRules()
{
    FakePageStack stack;
    QQuickView view;
    view.rootContext()->setContextProperty(QStringLiteral("navigationStack"), &stack);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.resize(300, 300);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    view.setSource(base.resolved(QUrl(QStringLiteral("MouseNavigation.qml"))));
    QVERIFY(view.status() == QQuickView::Ready);
    view.rootObject()->setProperty("stack", QVariant::fromValue(static_cast<QObject *>(&stack)));
    const auto click = [&view](int button) {
        return QMetaObject::invokeMethod(view.rootObject(), "navigate", Q_ARG(QVariant, button));
    };
    QVERIFY(click(Qt::BackButton));
    QVERIFY(click(Qt::ForwardButton));
    QCOMPARE(stack.backwards, 1);
    QCOMPARE(stack.forwards, 1);
    stack.backNavigation = false;
    stack.forwardNavigation = false;
    QVERIFY(click(Qt::BackButton));
    QVERIFY(click(Qt::ForwardButton));
    QCOMPARE(stack.backwards, 1);
    QCOMPARE(stack.forwards, 1);
    stack.backNavigation = true;
    stack.busy = true;
    QVERIFY(click(Qt::BackButton));
    QCOMPARE(stack.backwards, 1);
}

void AutoLoginTests::editorSettingsAndZoom()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    client.twoPaneLayout = true;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("EditorPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    page->setProperty("largeScreen", true);
    QQuickItem *pageItem = qobject_cast<QQuickItem *>(page.data());
    pageItem->setSize(QSizeF(800, 600));
    QQuickItem *code = page->findChild<QQuickItem *>(QStringLiteral("editorCodePane"));
    QQuickItem *pdf = page->findChild<QQuickItem *>(QStringLiteral("editorPdfPane"));
    QQuickItem *panes = page->findChild<QQuickItem *>(QStringLiteral("editorPanes"));
    QQuickItem *divider = page->findChild<QQuickItem *>(QStringLiteral("paneDivider"));
    QVERIFY(code && pdf && panes && divider);
    QVERIFY(code->x() < pdf->x());
    QVERIFY(divider->isVisible());
    panes->setProperty("splitFraction", 0.25);
    QVERIFY(code->width() < pdf->width());
    QCOMPARE(code->width() + divider->width() + pdf->width(), panes->width());
    client.pdfOnLeft = true;
    emit client.pdfOnLeftChanged();
    QVERIFY(pdf->x() < code->x());
    QVERIFY(pdf->width() < code->width());
    QCOMPARE(pdf->width() + divider->width() + code->width(), panes->width());
    panes->setProperty("splitFraction", 0.0);
    QVERIFY(pdf->width() > 0);
    panes->setProperty("splitFraction", 1.0);
    QVERIFY(code->width() > 0);
    pageItem->setSize(QSizeF(600, 800));
    QVERIFY(!divider->isVisible());
    QCOMPARE(code->width(), qobject_cast<QQuickItem *>(code->parentItem())->width());
    QCOMPARE(code->x(), 0.0);
    QVERIFY(client.twoPaneLayout);
    client.twoPaneLayout = false;
    emit client.twoPaneLayoutChanged();
    QCOMPARE(code->x(), 0.0);
    QCOMPARE(pdf->x(), 0.0);
    QCOMPARE(code->height(), qobject_cast<QQuickItem *>(code->parentItem())->height());
    QVERIFY(!pdf->isVisible());
    QVERIFY(QMetaObject::invokeMethod(page.data(), "adjustZoom", Q_ARG(QVariant, 1)));
    QCOMPARE(client.editorFontScale, 110);
    QVERIFY(QMetaObject::invokeMethod(page.data(), "adjustZoom", Q_ARG(QVariant, -1)));
    QCOMPARE(client.editorFontScale, 100);

    engine.rootContext()->setContextProperty(QStringLiteral("appVersion"), QStringLiteral(ABEDUL_VERSION));
    QQmlComponent settings(&engine, base.resolved(QUrl(QStringLiteral("SettingsPage.qml"))));
    QVERIFY2(settings.isReady(), qPrintable(settings.errorString()));
    client.editorFontScale = 130;
    QQuickRenderControl settingsRenderControl;
    QQuickWindow settingsWindow(&settingsRenderControl);
    QScopedPointer<QObject> settingsPage(settings.create());
    QVERIFY2(settingsPage, qPrintable(settings.errorString()));
    QCOMPARE(client.editorFontScale, 130);
    QObject *slider = settingsPage->findChild<QObject *>(QStringLiteral("editorFontScaleSetting"));
    QVERIFY(slider);
    slider->setProperty("value", 140);
    QCOMPARE(client.editorFontScale, 140);
    QObject *zoomHint = settingsPage->findChild<QObject *>(QStringLiteral("zoomShortcutHint"));
    QVERIFY(zoomHint);
    QVERIFY(zoomHint->property("text").toString().contains(QStringLiteral("Ctrl")));
    QObject *saveHint = settingsPage->findChild<QObject *>(QStringLiteral("saveShortcutHint"));
    QVERIFY(saveHint);
    QVERIFY(saveHint->property("text").toString().contains(QStringLiteral("Ctrl+S")));
    QObject *apiHint = settingsPage->findChild<QObject *>(QStringLiteral("wolframAlphaApiHint"));
    QVERIFY(apiHint);
    QVERIFY(apiHint->property("text").toString().contains(QStringLiteral("Full Results API")));
    QVERIFY(apiHint->property("text").toString().contains(QStringLiteral("free")));
    QVERIFY(apiHint->property("text").toString().contains(QStringLiteral("https://products.wolframalpha.com/api")));
    QObject *about = settingsPage->findChild<QObject *>(QStringLiteral("aboutDescription"));
    QObject *links = settingsPage->findChild<QObject *>(QStringLiteral("aboutLinks"));
    QVERIFY(about);
    QVERIFY(about->property("text").toString().contains(QStringLiteral("Overleaf")));
    QVERIFY(links);
    QCOMPARE(links->property("url").toString(), QStringLiteral("https://github.com/Arpolend2/Abedul"));
    QObject *version = settingsPage->findChild<QObject *>(QStringLiteral("aboutVersion"));
    QObject *heading = settingsPage->findChild<QObject *>(QStringLiteral("aboutReferencesHeading"));
    QObject *notes = settingsPage->findChild<QObject *>(QStringLiteral("aboutReleaseNotes"));
    QVERIFY(version && heading && notes);
    QCOMPARE(version->property("text").toString(), QStringLiteral("Abedul ") + QStringLiteral(ABEDUL_VERSION));
    QVERIFY(!heading->property("text").toString().isEmpty());
    QVERIFY(!notes->property("text").toString().trimmed().isEmpty());
    QQuickItem *settingsContent = settingsPage->findChild<QQuickItem *>(QStringLiteral("settingsContent"));
    QVERIFY(settingsContent);
    QList<QQuickItem *> references;
    for (QQuickItem *item : settingsContent->childItems()) {
        if (item->objectName() == QStringLiteral("aboutReferenceLink"))
            references.append(item);
    }
    QCOMPARE(references.size(), 16);
    QVERIFY(references.at(2)->property("url").toString().contains(QStringLiteral("pdfium")));

    QQuickItem *settingsItem = qobject_cast<QQuickItem *>(settingsPage.data());
    QQuickItem *settingsAppBar = settingsPage->findChild<QQuickItem *>(QStringLiteral("settingsAppBar"));
    QQuickItem *aboutHeader = settingsPage->findChild<QQuickItem *>(QStringLiteral("aboutHeader"));
    QQuickItem *icon = settingsPage->findChild<QQuickItem *>(QStringLiteral("aboutIcon"));
    QQuickItem *description = qobject_cast<QQuickItem *>(about);
    QQuickItem *versionItem = qobject_cast<QQuickItem *>(version);
    QQuickItem *flickable = settingsPage->findChild<QQuickItem *>(QStringLiteral("settingsFlickable"));
    QQuickItem *layoutOptions = settingsPage->findChild<QQuickItem *>(QStringLiteral("layoutOptions"));
    QQuickItem *layoutSwitch = settingsItem ? findVisualItem(settingsItem, QStringLiteral("twoPaneLayoutSetting")) : nullptr;
    QQuickItem *focusedLayout = settingsItem ? findVisualItem(settingsItem, QStringLiteral("focusedLayoutSetting")) : nullptr;
    QQuickItem *focusedIllustration = focusedLayout ? findVisualItem(focusedLayout, QStringLiteral("layoutIllustration-focusedLayoutSetting")) : nullptr;
    QQuickItem *twoPaneIllustration = layoutSwitch ? findVisualItem(layoutSwitch, QStringLiteral("layoutIllustration-twoPaneLayoutSetting")) : nullptr;
    QQuickItem *focusedBadge = focusedLayout ? findVisualItem(focusedLayout, QStringLiteral("layoutPreviewBadge-focusedLayoutSetting")) : nullptr;
    QQuickItem *focusedPdf = focusedLayout ? findVisualItem(focusedLayout, QStringLiteral("layoutPreviewPdf-focusedLayoutSetting")) : nullptr;
    QQuickItem *twoPanePdf = layoutSwitch ? findVisualItem(layoutSwitch, QStringLiteral("layoutPreviewPdf-twoPaneLayoutSetting")) : nullptr;
    QQuickItem *twoPaneEditor = layoutSwitch ? findVisualItem(layoutSwitch, QStringLiteral("layoutPreviewEditor-twoPaneLayoutSetting")) : nullptr;
    QQuickItem *pdfOnLeftSwitch = settingsPage->findChild<QQuickItem *>(QStringLiteral("pdfOnLeftSetting"));
    QQuickItem *actionPreviewFrame = settingsPage->findChild<QQuickItem *>(QStringLiteral("editorActionsPreviewFrame"));
    QQuickItem *actionPreview = settingsPage->findChild<QQuickItem *>(QStringLiteral("editorActionsPreviewScroller"));
    QVERIFY(settingsItem && settingsAppBar && aboutHeader && icon && description && versionItem && flickable
            && layoutOptions && layoutSwitch && focusedLayout && focusedIllustration && twoPaneIllustration
            && focusedBadge && focusedPdf && twoPanePdf && twoPaneEditor
            && pdfOnLeftSwitch && actionPreviewFrame && actionPreview);
    settingsItem->setParentItem(settingsWindow.contentItem());
    QCOMPARE(settingsAppBar->property("headerText").toString(), QStringLiteral("Settings"));
    QCOMPARE(flickable->y(), settingsAppBar->height());
    settingsItem->setVisible(true);
    settingsItem->setSize(QSizeF(800, 600));
    QVERIFY(!pdfOnLeftSwitch->isVisible());
    QVERIFY(layoutSwitch->isVisible() && focusedLayout->isVisible());
    QVERIFY(focusedLayout->property("selected").toBool());
    QVERIFY(!layoutSwitch->property("selected").toBool());
    client.twoPaneLayout = true;
    emit client.twoPaneLayoutChanged();
    QVERIFY(pdfOnLeftSwitch->isVisible());
    QVERIFY(layoutSwitch->isVisible() && focusedLayout->isVisible());
    QVERIFY(layoutSwitch->property("selected").toBool());
    QVERIFY(!focusedLayout->property("selected").toBool());
    QQuickItem *portraitHint = settingsPage->findChild<QQuickItem *>(QStringLiteral("portraitLayoutHint"));
    QVERIFY(portraitHint);
    settingsItem->setSize(QSizeF(600, 800));
    QVERIFY(portraitHint->isVisible());
    QVERIFY(!layoutOptions->isEnabled());
    QVERIFY(!layoutSwitch->isEnabled());
    QVERIFY(!pdfOnLeftSwitch->property("enabled").toBool());
    QVERIFY(focusedLayout->property("selected").toBool());
    QVERIFY(!layoutSwitch->property("selected").toBool());
    QVERIFY(client.twoPaneLayout);
    settingsItem->setSize(QSizeF(800, 600));
    QVERIFY(!portraitHint->isVisible());
    QVERIFY(layoutOptions->isEnabled());
    QVERIFY(pdfOnLeftSwitch->property("enabled").toBool());
    QVERIFY(layoutSwitch->property("selected").toBool());
    for (bool twoPane : {false, true}) {
        client.twoPaneLayout = twoPane;
        emit client.twoPaneLayoutChanged();
        QVERIFY(focusedIllustration->isVisible() && twoPaneIllustration->isVisible());
        QVERIFY(focusedBadge->isVisible() && !focusedPdf->isVisible() && twoPanePdf->isVisible());
    }
    for (bool pdfOnLeft : {false, true}) {
        client.pdfOnLeft = pdfOnLeft;
        emit client.pdfOnLeftChanged();
        QCOMPARE(twoPanePdf->x() < twoPaneEditor->x(), pdfOnLeft);
    }
    QQuickItem *focusedTitle = findVisualItem(focusedLayout, QStringLiteral("layoutOptionTitle-focusedLayoutSetting"));
    QQuickItem *twoPaneTitle = findVisualItem(layoutSwitch, QStringLiteral("layoutOptionTitle-twoPaneLayoutSetting"));
    QVERIFY(focusedTitle && twoPaneTitle);
    QCOMPARE(focusedTitle->property("text").toString(), QStringLiteral("Focused"));
    QCOMPARE(twoPaneTitle->property("text").toString(), QStringLiteral("Two-pane"));
    pageItem->setSize(QSizeF(800, 600));
    settingsItem->setSize(QSizeF(800, 600));
    settingsWindow.resize(800, 600);
    settingsWindow.contentItem()->setSize(QSizeF(800, 600));
    settingsRenderControl.polishItems();
    const QStringList customizableActions = {
        QStringLiteral("downloadProjectArchive"), QStringLiteral("openCachedPdf"),
        QStringLiteral("editorSearch"), QStringLiteral("projectChat"),
        QStringLiteral("projectHistory"), QStringLiteral("projectSharing"),
        QStringLiteral("projectComments"), QStringLiteral("editorReverso"),
        QStringLiteral("editorWolframAlpha"), QStringLiteral("editorSciHub"),
        QStringLiteral("editorAiAssistant"), QStringLiteral("editorKeyboardShortcuts"),
        QStringLiteral("editorSettings")
    };
    for (const QString &name : customizableActions) {
        QQuickItem *button = page->findChild<QQuickItem *>(name);
        QQuickItem *preview = findVisualItem(actionPreview, QStringLiteral("preview-") + name);
        QVERIFY2(button && preview, qPrintable(name));
        const qreal desiredX = actionPreview->property("contentX").toReal()
                + preview->mapToItem(actionPreview, QPointF(preview->width() / 2, 0)).x()
                - actionPreview->width() / 2;
        const qreal maxX = actionPreview->property("contentWidth").toReal() - actionPreview->width();
        actionPreview->setProperty("contentX", qMax(qreal(0), qMin(desiredX, maxX)));
        QCoreApplication::processEvents();
        const qreal shownOpacity = preview->opacity();
        QVERIFY(shownOpacity > 0);
        QVERIFY(QMetaObject::invokeMethod(settingsPage.data(), "toggleEditorAction",
                                          Q_ARG(QVariant, name)));
        QVERIFY(client.hiddenEditorActions.contains(name));
        QVERIFY(preview->opacity() < shownOpacity);
        QVERIFY(!button->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(settingsPage.data(), "toggleEditorAction",
                                          Q_ARG(QVariant, name)));
        QVERIFY(!client.hiddenEditorActions.contains(name));
        QCOMPARE(client.editorActionPriority.first(), name);
        QCOMPARE(preview->opacity(), shownOpacity);
    }
    pageItem->setSize(QSizeF(800, 600));
    for (const QString &name : {QStringLiteral("downloadProjectArchive"), QStringLiteral("editorSearch")}) {
        QVERIFY(QMetaObject::invokeMethod(settingsPage.data(), "toggleEditorAction", Q_ARG(QVariant, name)));
        QVERIFY(QMetaObject::invokeMethod(settingsPage.data(), "toggleEditorAction", Q_ARG(QVariant, name)));
        QVariant onToolbar;
        QVERIFY(QMetaObject::invokeMethod(page.data(), "editorActionOnToolbar",
                                          Q_RETURN_ARG(QVariant, onToolbar), Q_ARG(QVariant, name)));
        QVERIFY(onToolbar.toBool());
    }
    const QUrl iconUrl = icon->property("source").toUrl();
    const QImage aboutImage(iconUrl.toLocalFile());
    QVERIFY(!aboutImage.isNull());
    QCOMPARE(aboutImage.pixelColor(0, 0).alpha(), 0);
    QVERIFY(aboutImage.pixelColor(aboutImage.width() / 2, aboutImage.height() / 2).alpha() > 0);
    for (const QSizeF size : { QSizeF(360, 800), QSizeF(800, 360), QSizeF(1200, 600) }) {
        settingsItem->setSize(size);
        settingsWindow.resize(size.toSize());
        settingsWindow.contentItem()->setSize(size);
        QCoreApplication::processEvents();
        settingsRenderControl.polishItems();
        QCOMPARE(layoutOptions->width(), size.width());
        QVERIFY(focusedIllustration->width() > 0 && twoPaneIllustration->width() > 0);
        QVERIFY(focusedIllustration->height() > 0 && twoPaneIllustration->height() > 0);
        const int columns = layoutOptions->property("columns").toInt();
        if (size.width() == 360)
            QCOMPARE(columns, 1);
        if (size.width() == 1200)
            QCOMPARE(columns, 2);
        if (columns == 2) {
            QVERIFY(layoutSwitch->x() >= focusedLayout->x() + focusedLayout->width());
            QCOMPARE(layoutSwitch->y(), focusedLayout->y());
        } else {
            QCOMPARE(layoutSwitch->x(), focusedLayout->x());
            QVERIFY(layoutSwitch->y() >= focusedLayout->y() + focusedLayout->height());
        }
        if (size.width() == 360) {
            QQuickItem *preview = findVisualItem(actionPreview, QStringLiteral("preview-projectSharing"));
            QVERIFY(preview);
            const qreal center = actionPreview->property("contentX").toReal()
                    + preview->mapToItem(actionPreview, QPointF(preview->width() / 2, 0)).x();
            actionPreview->setProperty("contentX", center - preview->width() / 2);
            QCOMPARE(preview->opacity(), qreal(1));
            actionPreview->setProperty("contentX", center);
            QVERIFY(preview->opacity() > 0 && preview->opacity() < 1);
        }
        QVERIFY(layoutSwitch->width() <= size.width());
        QVERIFY(focusedLayout->width() <= size.width());
        QVERIFY(focusedTitle->width() > 0 && twoPaneTitle->width() > 0);
        QVERIFY(qAbs(actionPreviewFrame->x() * 2 + actionPreviewFrame->width() - size.width()) < 1.0);
        QVERIFY(actionPreviewFrame->width() <= size.width());
        const QPointF iconPos = icon->mapToItem(aboutHeader, QPointF());
        const QPointF descriptionPos = description->mapToItem(aboutHeader, QPointF());
        const QPointF versionPos = versionItem->mapToItem(aboutHeader, QPointF());
        QVERIFY(icon->width() > 0 && description->width() > 0);
        QVERIFY(iconPos.x() + icon->width() <= descriptionPos.x());
        QVERIFY(descriptionPos.x() + description->width() <= aboutHeader->width());
        QVERIFY(descriptionPos.y() + description->height() <= aboutHeader->height() + 0.1);
        QVERIFY(versionPos.y() >= 0);
        QVERIFY(flickable->property("contentHeight").toReal() > size.height());
        QVERIFY(flickable->setProperty("contentY", flickable->property("contentHeight").toReal() - size.height()));
        QVERIFY(flickable->property("contentY").toReal() > 0);
    }
    settingsItem->setSize(QSizeF(2000, 600));
    settingsWindow.resize(2000, 600);
    settingsWindow.contentItem()->setSize(QSizeF(2000, 600));
    QCoreApplication::processEvents();
    settingsRenderControl.polishItems();
    QVERIFY(!actionPreview->property("interactive").toBool());
    QCOMPARE(actionPreviewFrame->width(), actionPreview->property("contentWidth").toReal());
    QQuickItem *firstPreview = findVisualItem(actionPreview, QStringLiteral("preview-downloadProjectArchive"));
    QQuickItem *lastPreview = findVisualItem(actionPreview, QStringLiteral("preview-editorSettings"));
    QVERIFY(firstPreview && lastPreview);
    QVERIFY(firstPreview->mapToItem(actionPreview, QPointF()).x() >= 0);
    QVERIFY(lastPreview->mapToItem(actionPreview, QPointF()).x() + lastPreview->width() <= actionPreview->width());
    settingsItem->setVisible(false);
    QQmlComponent interactiveSettings(&engine);
    interactiveSettings.setData(R"(
        import QtQuick 2.0
        import Sailfish.Silica 1.0
        ApplicationWindow {
            initialPage: Component { SettingsPage {} }
            property var settingsPage: pageStack.currentPage
        }
    )", base);
    QScopedPointer<QObject> settingsRoot(interactiveSettings.create());
    QVERIFY2(settingsRoot, qPrintable(interactiveSettings.errorString()));
    QQuickItem *settingsRootItem = qobject_cast<QQuickItem *>(settingsRoot.data());
    QVERIFY(settingsRootItem);
    settingsRootItem->setParentItem(settingsWindow.contentItem());
    QObject *activeSettings = settingsRoot->property("settingsPage").value<QObject *>();
    QVERIFY(activeSettings);
    QQuickItem *activeFlickable = activeSettings->findChild<QQuickItem *>(QStringLiteral("settingsFlickable"));
    QQuickItem *activeContent = activeSettings->findChild<QQuickItem *>(QStringLiteral("settingsContent"));
    QQuickItem *activeFrame = activeSettings->findChild<QQuickItem *>(QStringLiteral("editorActionsPreviewFrame"));
    QQuickItem *activePreview = activeSettings->findChild<QQuickItem *>(QStringLiteral("editorActionsPreviewScroller"));
    QQuickItem *previous = activeSettings->findChild<QQuickItem *>(QStringLiteral("editorActionsPreviewPrevious"));
    QQuickItem *next = activeSettings->findChild<QQuickItem *>(QStringLiteral("editorActionsPreviewNext"));
    QVERIFY(activeFlickable && activeContent && activeFrame && activePreview && previous && next);
    for (const QSize size : {QSize(360, 800), QSize(800, 360)}) {
        settingsWindow.resize(size);
        settingsWindow.contentItem()->setSize(size);
        settingsRootItem->setSize(size);
        QTest::qWait(100);
        settingsRenderControl.polishItems();
        activeFlickable->setProperty("contentY", activeFrame->mapToItem(activeContent, QPointF()).y());
        activePreview->setProperty("contentX", activePreview->property("contentWidth").toReal() - activePreview->width());
        QCoreApplication::processEvents();
        settingsRenderControl.polishItems();
        for (int i = 0; i < 20 && previous->property("enabled").toBool(); ++i) {
            const qreal before = activePreview->property("contentX").toReal();
            const QPoint point = previous->mapToScene(QPointF(previous->width() / 2, previous->height() / 2)).toPoint();
            QTest::mouseClick(&settingsWindow, Qt::LeftButton, Qt::NoModifier, point);
            QCoreApplication::processEvents();
            QVERIFY(activePreview->property("contentX").toReal() < before);
        }
        QVERIFY(!previous->property("enabled").toBool());
        for (const QString &name : {QStringLiteral("downloadProjectArchive"), QStringLiteral("editorSearch")}) {
            QQuickItem *preview = findVisualItem(activePreview, QStringLiteral("preview-") + name);
            QVERIFY(preview);
            while (preview->mapToItem(activePreview, QPointF()).x() + preview->width() > activePreview->width()) {
                QVERIFY(next->property("enabled").toBool());
                const qreal before = activePreview->property("contentX").toReal();
                const QPoint point = next->mapToScene(QPointF(next->width() / 2, next->height() / 2)).toPoint();
                QTest::mouseClick(&settingsWindow, Qt::LeftButton, Qt::NoModifier, point);
                QCoreApplication::processEvents();
                QVERIFY(activePreview->property("contentX").toReal() > before);
            }
            const QPoint point = preview->mapToScene(QPointF(preview->width() / 2, preview->height() / 2)).toPoint();
            QTest::mouseClick(&settingsWindow, Qt::LeftButton, Qt::NoModifier, point);
            QCoreApplication::processEvents();
            QVERIFY(client.hiddenEditorActions.contains(name));
            QTest::mouseClick(&settingsWindow, Qt::LeftButton, Qt::NoModifier, point);
            QCoreApplication::processEvents();
            QVERIFY(!client.hiddenEditorActions.contains(name));
        }
    }
}

void AutoLoginTests::portraitPdfNavigation()
{
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    FakePdfClient client;
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick 2.0
        import Sailfish.Silica 1.0
        ApplicationWindow {
            width: 360; height: 800
            property var editorPage
            property var activePage: pageStack.currentPage
            initialPage: Component { Page {} }
            function openEditor() {
                editorPage = pageStack.push(Qt.resolvedUrl("EditorPage.qml"),
                    { projectId: "test", projectName: "Test project", largeScreen: false },
                    PageStackAction.Immediate)
            }
            function forward() { pageStack.navigateForward(PageStackAction.Immediate) }
            function back() { pageStack.navigateBack(PageStackAction.Immediate) }
        }
    )", base);
    QScopedPointer<QObject> window(component.create());
    QVERIFY2(window, qPrintable(component.errorString()));
    QVERIFY(QMetaObject::invokeMethod(window.data(), "openEditor"));
    QObject *editorPage = window->property("editorPage").value<QObject *>();
    QVERIFY(editorPage);
    QTRY_VERIFY(editorPage->property("attachedPdfPage").value<QObject *>());
    QObject *pdfPage = editorPage->property("attachedPdfPage").value<QObject *>();
    QVERIFY(editorPage->property("forwardNavigation").toBool());
    QQuickItem *pdf = editorPage->findChild<QQuickItem *>(QStringLiteral("editorPdfPane"));
    QQuickItem *editorAppBar = editorPage->findChild<QQuickItem *>(QStringLiteral("editorAppBar"));
    QQuickItem *editorPdfPreview = editorPage->findChild<QQuickItem *>(
        QStringLiteral("editorPdfPreviewAction"));
    QQuickItem *editorCompile = editorPage->findChild<QQuickItem *>(QStringLiteral("saveAndCompile"));
    QQuickItem *editorOpenPdf = editorPage->findChild<QQuickItem *>(QStringLiteral("openCachedPdf"));
    QQuickItem *editorFiles = editorPage->findChild<QQuickItem *>(QStringLiteral("editorProjectFiles"));
    QQuickItem *editorMore = editorPage->findChild<QQuickItem *>(QStringLiteral("editorMoreActions"));
    QQuickItem *editorSpacer = editorPage->findChild<QQuickItem *>(
        QStringLiteral("editorRightActionsSpacer"));
    QQuickItem *pdfAppBar = pdfPage->findChild<QQuickItem *>(QStringLiteral("pdfPageAppBar"));
    QQuickItem *pdfPageCode = pdfPage->findChild<QQuickItem *>(QStringLiteral("pdfPageCode"));
    QQuickItem *pdfPageCodeGlyph = pdfPage->findChild<QQuickItem *>(
        QStringLiteral("pdfPageCodeGlyph"));
    QQuickItem *pdfPageCodeText = pdfPage->findChild<QQuickItem *>(
        QStringLiteral("pdfPageCodeText"));
    QQuickItem *pdfActionsSpacer = pdfPage->findChild<QQuickItem *>(
        QStringLiteral("pdfPageActionsSpacer"));
    QQuickItem *pdfCompile = pdfPage->findChild<QQuickItem *>(QStringLiteral("pdfPageCompile"));
    QQuickItem *pdfOpenExternal = pdfPage->findChild<QQuickItem *>(QStringLiteral("pdfPageOpenExternal"));
    QVERIFY(pdf);
    QVERIFY(editorAppBar && editorCompile && editorOpenPdf && editorFiles && editorMore && editorSpacer
            && editorPdfPreview);
    QVERIFY(pdfAppBar && pdfPageCode && pdfPageCodeGlyph && pdfPageCodeText && pdfActionsSpacer
            && pdfCompile && pdfOpenExternal);
    QVERIFY(!editorPage->property("wideTablet").toBool());
    QVERIFY(editorPdfPreview->property("visible").toBool());
    QCOMPARE(editorPage->property("editorToolbarRightMargin").toReal(),
             window->property("indicatorVisualWidth").toReal());
    QQuickItem *editorPageItem = qobject_cast<QQuickItem *>(editorPage);
    QQuickItem *pdfPageItem = qobject_cast<QQuickItem *>(pdfPage);
    QVERIFY(editorPageItem && pdfPageItem);
    QTRY_VERIFY(qAbs(editorPdfPreview->mapToItem(editorPageItem, QPointF()).x()
                     + editorPdfPreview->width() - editorPageItem->width()
                     + editorPage->property("editorToolbarRightMargin").toReal()) < 1);
    QCOMPARE(pdfAppBar->property("headerText").toString(), QString());
    QVERIFY(pdfPageCode->property("visible").toBool());
    QCOMPARE(pdfPageCodeGlyph->property("text").toString(), QStringLiteral("</>"));
    QCOMPARE(pdfPageCodeText->property("text").toString(), QStringLiteral("Code"));
    QVERIFY(editorFiles->property("visible").toBool());
    QVERIFY(editorMore->property("visible").toBool());
    QVERIFY(editorSpacer->property("visible").toBool());
    QVERIFY(editorPage->findChild<QObject *>(QStringLiteral("editorMorePopup")));
    QVERIFY(editorPage->findChild<QObject *>(QStringLiteral("moreKeyboardShortcuts")));
    QQuickItem *moreShortcutList = editorPage->findChild<QQuickItem *>(
        QStringLiteral("editorMoreShortcutList"));
    QVERIFY(moreShortcutList);
    QVERIFY(moreShortcutList->property("text").toString().contains(QStringLiteral("Ctrl+S")));
    QCOMPARE(pdf->parentItem(), pdfPage->property("contentHost").value<QQuickItem *>());
    QVERIFY(QMetaObject::invokeMethod(editorPdfPreview, "clicked"));
    QTRY_COMPARE(window->property("activePage").value<QObject *>(), pdfPage);
    QTRY_VERIFY(pdfPageCode->mapToItem(pdfPageItem, QPointF()).x()
                >= window->property("indicatorVisualWidth").toReal() - 1);
    QVERIFY(pdfAppBar->property("visible").toBool());
    QVERIFY(pdfCompile->property("visible").toBool());
    QVERIFY(pdfOpenExternal->property("visible").toBool());
    const QList<QQuickItem *> pdfAppBarItems = pdfCompile->parentItem()->childItems();
    QVERIFY(pdfAppBarItems.indexOf(pdfPageCode) < pdfAppBarItems.indexOf(pdfActionsSpacer));
    QVERIFY(pdfAppBarItems.indexOf(pdfActionsSpacer) < pdfAppBarItems.indexOf(pdfCompile));
    QVERIFY(pdfAppBarItems.indexOf(pdfCompile) < pdfAppBarItems.indexOf(pdfOpenExternal));
    QVERIFY(QMetaObject::invokeMethod(pdfPageCode, "clicked"));
    QTRY_COMPARE(window->property("activePage").value<QObject *>(), editorPage);
    QVERIFY(QMetaObject::invokeMethod(window.data(), "forward"));
    QTRY_COMPARE(window->property("activePage").value<QObject *>(), pdfPage);
    client.twoPaneLayout = true;
    emit client.twoPaneLayoutChanged();
    QCOMPARE(window->property("activePage").value<QObject *>(), pdfPage);
    QVERIFY(editorPage->property("attachedPdfPage").value<QObject *>());
    QVERIFY(!editorPdfPreview->property("visible").toBool());
    QCOMPARE(pdfAppBar->property("headerText").toString(), QStringLiteral("Test project"));
    QVERIFY(!pdfPageCode->property("visible").toBool());
    QVERIFY(editorPage->property("editorToolbarRightMargin").toReal() > 0);
    window->setProperty("width", 900);
    window->setProperty("height", 600);
    qobject_cast<QQuickItem *>(editorPage)->setSize(QSizeF(900, 600));
    editorPage->setProperty("largeScreen", true);
    QTRY_COMPARE(window->property("activePage").value<QObject *>(), editorPage);
    QTRY_VERIFY(!editorPage->property("attachedPdfPage").value<QObject *>());
    QVERIFY(editorPage->property("wideTablet").toBool());
    QTRY_VERIFY(!editorPage->property("forwardNavigation").toBool());
    QQuickItem *panes = editorPage->findChild<QQuickItem *>(QStringLiteral("editorPanes"));
    QVERIFY(pdf && panes);
    QCOMPARE(pdf->parentItem(), panes);

    window->setProperty("width", 600);
    window->setProperty("height", 800);
    qobject_cast<QQuickItem *>(editorPage)->setSize(QSizeF(600, 800));
    QTRY_VERIFY(editorPage->property("attachedPdfPage").value<QObject *>());
    QVERIFY(editorPage->property("forwardNavigation").toBool());
    QVERIFY(client.twoPaneLayout);
    QVERIFY(!editorPage->property("wideTablet").toBool());
    QVERIFY(editorMore->property("visible").toBool());

    window->setProperty("width", 900);
    window->setProperty("height", 600);
    qobject_cast<QQuickItem *>(editorPage)->setSize(QSizeF(900, 600));
    editorPage->setProperty("largeScreen", false);
    QVERIFY(!editorPage->property("wideTablet").toBool());
    QVERIFY(editorMore->property("visible").toBool());
    QTRY_VERIFY(!editorPage->property("attachedPdfPage").value<QObject *>());
    QCOMPARE(pdf->parentItem(), panes);
    client.twoPaneLayout = false;
    emit client.twoPaneLayoutChanged();
    QTRY_VERIFY(editorPage->property("attachedPdfPage").value<QObject *>());
    QVERIFY(editorPdfPreview->property("visible").toBool());
    QObject *landscapePhonePdfPage = editorPage->property("attachedPdfPage").value<QObject *>();
    pdfPageCode = landscapePhonePdfPage->findChild<QQuickItem *>(QStringLiteral("pdfPageCode"));
    pdfAppBar = landscapePhonePdfPage->findChild<QQuickItem *>(QStringLiteral("pdfPageAppBar"));
    QVERIFY(pdfPageCode && pdfAppBar);
    QVERIFY(pdfPageCode->property("visible").toBool());
    QCOMPARE(pdfAppBar->property("headerText").toString(), QString());
    QCOMPARE(editorPage->property("editorToolbarRightMargin").toReal(),
             window->property("indicatorVisualWidth").toReal());
    QTRY_VERIFY(qAbs(editorPdfPreview->mapToItem(editorPageItem, QPointF()).x()
                     + editorPdfPreview->width() - editorPageItem->width()
                     + editorPage->property("editorToolbarRightMargin").toReal()) < 1);
    editorPage->setProperty("largeScreen", true);
    QVERIFY(editorPage->property("wideTablet").toBool());
    QVERIFY(QMetaObject::invokeMethod(window.data(), "forward"));
    QTRY_COMPARE(window->property("activePage").value<QObject *>(), landscapePhonePdfPage);
    QQuickItem *landscapePhonePdfAppBar = landscapePhonePdfPage->findChild<QQuickItem *>(
        QStringLiteral("pdfPageAppBar"));
    QVERIFY(landscapePhonePdfAppBar);
    QVERIFY(landscapePhonePdfAppBar->property("visible").toBool());
    QTRY_VERIFY(pdfPageCode->mapToItem(qobject_cast<QQuickItem *>(landscapePhonePdfPage), QPointF()).x()
                >= window->property("indicatorVisualWidth").toReal() - 1);
    editorPage->setProperty("largeScreen", false);
    QVERIFY(QMetaObject::invokeMethod(window.data(), "back"));
    QTRY_COMPARE(window->property("activePage").value<QObject *>(), editorPage);

    window->setProperty("width", 360);
    window->setProperty("height", 800);
    qobject_cast<QQuickItem *>(editorPage)->setSize(QSizeF(360, 800));
    qobject_cast<QQuickItem *>(landscapePhonePdfPage)->setSize(QSizeF(360, 800));
    QVERIFY(!editorPage->property("wideTablet").toBool());
    QTRY_VERIFY(editorPage->property("forwardNavigation").toBool());
}

void AutoLoginTests::settingsPersistAcrossClients()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString oldOrg = QCoreApplication::organizationName();
    const QString oldApp = QCoreApplication::applicationName();
    const QSettings::Format oldFormat = QSettings::defaultFormat();
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    QCoreApplication::setOrganizationName(QStringLiteral("AbedulTest"));
    QCoreApplication::setApplicationName(QStringLiteral("SettingsTest"));
    {
        OverleafClient first;
        QCOMPARE(first.twoPaneLayout(), false);
        first.applyDefaultTwoPaneLayout(false);
        QCOMPARE(first.twoPaneLayout(), false);
        first.applyDefaultTwoPaneLayout(true);
        QCOMPARE(first.twoPaneLayout(), true);
        QVERIFY(!QSettings().contains(QStringLiteral("twoPaneLayout")));
        first.setTwoPaneLayout(true);
        first.setHiddenEditorActions({QStringLiteral("editorReverso"), QStringLiteral("editorSettings")});
        first.setEditorActionPriority({QStringLiteral("editorSearch"), QStringLiteral("downloadProjectArchive")});
        first.setPdfOnLeft(true);
        first.setEditorFontScale(130);
        for (int i = 0; i < 6; ++i)
            first.recordCompletionHintShown();
        OverleafClient second;
        second.applyDefaultTwoPaneLayout(false);
        QCOMPARE(second.twoPaneLayout(), true);
        QCOMPARE(second.hiddenEditorActions(), QStringList({QStringLiteral("editorReverso"),
                                                            QStringLiteral("editorSettings")}));
        QCOMPARE(second.editorActionPriority(), QStringList({QStringLiteral("editorSearch"),
                                                            QStringLiteral("downloadProjectArchive")}));
        QCOMPARE(second.pdfOnLeft(), true);
        QCOMPARE(second.editorFontScale(), 130);
        QCOMPARE(second.completionHintCount(), 5);
        second.setTwoPaneLayout(false);
        second.setHiddenEditorActions({QStringLiteral("editorSettings")});
        OverleafClient third;
        third.applyDefaultTwoPaneLayout(true);
        QCOMPARE(third.twoPaneLayout(), false);
        QCOMPARE(third.hiddenEditorActions(), QStringList({QStringLiteral("editorSettings")}));
        QCOMPARE(third.pdfOnLeft(), true);
    }
    QCoreApplication::setOrganizationName(oldOrg);
    QCoreApplication::setApplicationName(oldApp);
    QSettings::setDefaultFormat(oldFormat);
}

void AutoLoginTests::changesServerFromProjects_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<bool>("cached");
    for (const QSize &size : {QSize(600, 800), QSize(800, 600)}) {
        for (bool cached : {false, true}) {
            const QByteArray name = QByteArray::number(size.width())
                    + (cached ? "-cached" : "-online");
            QTest::newRow(name.constData()) << size << cached;
        }
    }
}

void AutoLoginTests::changesServerFromProjects()
{
    QFETCH(QSize, size);
    QFETCH(bool, cached);
    FakeProjectClient client;
    client.offline = cached;
    client.projectsCached = cached;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick 2.0
        import Sailfish.Silica 1.0
        ApplicationWindow {
            property var projectsPage
            property var activePage: pageStack.currentPage
            initialPage: Component { Page { objectName: "serverPage" } }
            function openProjects() {
                projectsPage = pageStack.push(Qt.resolvedUrl("ProjectsPage.qml"), {}, PageStackAction.Immediate)
            }
            function back() { pageStack.navigateBack(PageStackAction.Immediate) }
        }
    )", base);
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    window.resize(size);
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto *root = qobject_cast<QQuickItem *>(object.data());
    QVERIFY(root);
    root->setParentItem(window.contentItem());
    root->setSize(size);
    QObject *servers = root->property("activePage").value<QObject *>();
    QVERIFY(servers);
    QCOMPARE(servers->objectName(), QStringLiteral("serverPage"));
    QVERIFY(QMetaObject::invokeMethod(root, "openProjects"));
    QObject *page = root->property("projectsPage").value<QObject *>();
    QVERIFY(page);
    QTRY_COMPARE(root->property("activePage").value<QObject *>(), page);
    QVERIFY(page->property("backNavigation").toBool());
    QVERIFY(QMetaObject::invokeMethod(root, "back"));
    QTRY_COMPARE(root->property("activePage").value<QObject *>(), servers);
    QVERIFY(client.authenticated);
    QCOMPARE(client.userId, QStringLiteral("user"));
    QCOMPARE(client.offline, cached);

    QVERIFY(QMetaObject::invokeMethod(root, "openProjects"));
    page = root->property("projectsPage").value<QObject *>();
    QVERIFY(page);
    QTRY_COMPARE(root->property("activePage").value<QObject *>(), page);
    QObject *button = page->findChild<QObject *>(QStringLiteral("changeServer"));
    QVERIFY(button);
    void *mouseEvent = nullptr;
    QVERIFY(QMetaObject::invokeMethod(button, "clicked",
                                      QGenericArgument("QQuickMouseEvent*", &mouseEvent)));
    QTRY_COMPARE(root->property("activePage").value<QObject *>(), servers);
    QVERIFY(client.authenticated);
}

void AutoLoginTests::restoresLastProjectNavigation()
{
    FakeProjectClient client;
    client.offline = true;
    FakePageStack stack;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    QVERIFY(drafts.saveLastProject(client.server(), QStringLiteral("one")));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("pageStack"), &stack);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine, base.resolved(QUrl(QStringLiteral("ProjectsPage.qml"))));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    QScopedPointer<QObject> page(component.create());
    QVERIFY2(page, qPrintable(component.errorString()));
    QCOMPARE(page->property("lastProjectId").toString(), QStringLiteral("one"));
    QVERIFY(QMetaObject::invokeMethod(page.data(), "attachLastProject"));
    QCOMPARE(stack.attachedProperties.value(QStringLiteral("projectId")).toString(), QStringLiteral("one"));
    QVERIFY(stack.attachedProperties.value(QStringLiteral("deferOpen")).toBool());
    const QVariantMap other{{QStringLiteral("id"), QStringLiteral("two")},
                            {QStringLiteral("name"), QStringLiteral("Archived")}};
    QVERIFY(QMetaObject::invokeMethod(page.data(), "rememberProject", Q_ARG(QVariant, other)));
    QCOMPARE(drafts.loadLastProject(client.server()), QStringLiteral("two"));
    QCOMPARE(page->property("lastProjectId").toString(), QStringLiteral("two"));
    page->setProperty("lastProjectId", QStringLiteral("three"));
    stack.attachedProperties.clear();
    QVERIFY(QMetaObject::invokeMethod(page.data(), "attachLastProject"));
    QVERIFY(stack.attachedProperties.isEmpty());
}

void AutoLoginTests::projectForwardNavigationRequiresAttachedEditor()
{
    FakeProjectClient client;
    client.offline = true;
    client.projectsCached = true;
    QTemporaryDir directory;
    DraftStore drafts(directory.path());
    drafts.setAccount(client.server(), QStringLiteral("alice"));
    QVERIFY(drafts.loadLastProject(QStringLiteral("https://wrong.example")).isEmpty());
    QVERIFY(!drafts.error().isEmpty());
    drafts.setAccount(client.server(), QStringLiteral("bob"));
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("overleafClient"), &client);
    engine.rootContext()->setContextProperty(QStringLiteral("draftStore"), &drafts);
    const QUrl base = QUrl::fromLocalFile(QStringLiteral(AUTO_LOGIN_QML_PATH));
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick 2.0
        import Sailfish.Silica 1.0
        ApplicationWindow {
            property var projectsPage
            property var activePage: pageStack.currentPage
            initialPage: Component { Page { objectName: "serverPage" } }
            function openProjects() {
                projectsPage = pageStack.push(Qt.resolvedUrl("ProjectsPage.qml"), {}, PageStackAction.Immediate)
            }
            function forward() { pageStack.navigateForward(PageStackAction.Immediate) }
            function next() { return pageStack.nextPage(projectsPage) }
        }
    )", base);
    QScopedPointer<QObject> window(component.create());
    QVERIFY2(window, qPrintable(component.errorString()));
    QVERIFY(QMetaObject::invokeMethod(window.data(), "openProjects"));
    QObject *page = window->property("projectsPage").value<QObject *>();
    QVERIFY(page);
    QTRY_COMPARE(window->property("activePage").value<QObject *>(), page);
    QVERIFY(page->property("navigationError").toString().isEmpty());
    QVERIFY(!page->property("forwardNavigation").toBool());
    QVERIFY(QMetaObject::invokeMethod(window.data(), "forward"));
    QCOMPARE(window->property("activePage").value<QObject *>(), page);
    const QVariant project = QVariantMap{{QStringLiteral("id"), QStringLiteral("one")},
                                          {QStringLiteral("name"), QStringLiteral("Active")}};
    QVERIFY(QMetaObject::invokeMethod(page, "rememberProject", Q_ARG(QVariant, project)));
    QCOMPARE(drafts.loadLastProject(client.server()), QStringLiteral("one"));
    QVERIFY(QMetaObject::invokeMethod(page, "attachLastProject"));
    QTRY_VERIFY(page->property("forwardNavigation").toBool());
    QVariant next;
    QVERIFY(QMetaObject::invokeMethod(window.data(), "next", Q_RETURN_ARG(QVariant, next)));
    QObject *editor = next.value<QObject *>();
    QVERIFY(editor);
    QCOMPARE(editor->property("projectId").toString(), QStringLiteral("one"));
    QVERIFY(QMetaObject::invokeMethod(window.data(), "forward"));
    QTRY_COMPARE(window->property("activePage").value<QObject *>(), editor);
}

QTEST_MAIN(AutoLoginTests)
#include "autologin_tests.moc"
