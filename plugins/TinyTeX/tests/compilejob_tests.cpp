#include "compilejob.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

class CompileJobTests : public QObject
{
    Q_OBJECT

private:
    QString fakeEngine(const QByteArray &body);
    QTemporaryDir m_directory;

private slots:
    void successReturnsPdf();
    void failuresReturnDiagnostics();
    void isolatedTexConfigSearchPath();
    void rejectsInvalidOutput();
    void timeoutKillsEngine();
    void outputIsBounded();
    void identifiesMissingPackageFile();
    void identifiesMissingType1Font();
    void syncOutput();
    void realTex();
    void realTexDisablesShellEscape();
    void realTexRestrictsAbsoluteInput();
    void realTexOuterSandboxSeesReadableFiles();
};

void CompileJobTests::syncOutput()
{
    const QList<QPair<QByteArray, bool>> cases{
        {QByteArrayLiteral("test \"$1\" = -synctex=1 || exit 95\n"
                           "printf 'SyncTeX Version:1\\n' | /usr/bin/gzip -c > \"$out/abedul.synctex.gz\"\n"), true},
        {QByteArrayLiteral("printf 'SyncTeX Version:1\\n' | /usr/bin/gzip -c > \"$out/abedul.synctex(busy)\"\n"), true},
        {QByteArrayLiteral(":\n"), false},
        {QByteArrayLiteral("printf 'not gzip' > \"$out/abedul.synctex.gz\"\n"), false},
        {QByteArrayLiteral("printf 'SyncTeX Version:1\\n' | /usr/bin/gzip -c > \"$out/abedul.synctex.gz\"\n"
                           "/usr/bin/truncate -s 12 \"$out/abedul.synctex.gz\"\n"), false},
        {QByteArrayLiteral("/usr/bin/truncate -s 8388609 \"$out/abedul.synctex.gz\"\n"), false},
        {QByteArrayLiteral("/bin/dd if=/dev/zero bs=1048576 count=65 2>/dev/null | "
                           "/usr/bin/gzip -c > \"$out/abedul.synctex.gz\"\n"), false},
        {QByteArrayLiteral("/bin/ln -s /etc/passwd \"$out/abedul.synctex.gz\"\n"), false},
        {QByteArrayLiteral("/bin/ln -s /etc/passwd \"$out/abedul.synctex(busy)\"\n"), false}
    };
    for (const auto &test : cases) {
        const QString engine = fakeEngine(test.first + QByteArrayLiteral("printf '%%PDF-1.4\\n' > \"$out/abedul.pdf\"\n"));
        QVERIFY(!engine.isEmpty());
        CompileJob job;
        QSignalSpy spy(&job, &CompileJob::finished);
        job.start(engine, QStringLiteral("main.tex"),
                  {{QStringLiteral("main.tex"), QByteArray("source")}}, 5000, true);
        QVERIFY(spy.count() || spy.wait(5000));
        QVERIFY(spy.takeFirst().at(0).toBool());
        QCOMPARE(!job.syncData().isEmpty(), test.second);
        QCOMPARE(!job.syncSourceDirectory().isEmpty(), test.second);
        QCOMPARE(job.syncError().isEmpty(), test.second);
    }
}

QString CompileJobTests::fakeEngine(const QByteArray &body)
{
    const QString path = m_directory.path() + QStringLiteral("/engine");
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return QString();
    const QByteArray script = QByteArrayLiteral(
        "#!/bin/sh\n"
        "out=''\n"
        "for arg in \"$@\"; do case \"$arg\" in -output-directory=*) out=${arg#*=};; esac; done\n"
        "test -n \"$out\" || exit 99\n"
        "test \"$openin_any\" = p || exit 98\n"
        "test \"$openout_any\" = p || exit 97\n") + body;
    if (file.write(script) != script.size() || !file.flush()
            || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return QString();
    return path;
}

void CompileJobTests::successReturnsPdf()
{
    const QString engine = fakeEngine(QByteArrayLiteral(
        "test -f chapter/part.tex || exit 96\n"
        "printf '%%PDF-1.4\\n' > \"$out/abedul.pdf\"\n"
        "printf 'compiled'\n"));
    QVERIFY(!engine.isEmpty());
    CompileJob job;
    QSignalSpy spy(&job, &CompileJob::finished);
    job.start(engine, QStringLiteral("main.tex"),
              {{QStringLiteral("main.tex"), QByteArray("main")},
               {QStringLiteral("chapter/part.tex"), QByteArray("part")}});
    QVERIFY(spy.count() || spy.wait(5000));
    QCOMPARE(spy.count(), 1);
    const QList<QVariant> result = spy.takeFirst();
    QVERIFY(result.at(0).toBool());
    QVERIFY(result.at(1).toByteArray().startsWith("%PDF-"));
    QCOMPARE(result.at(2).toString(), QStringLiteral("compiled"));
    QVERIFY(result.at(3).toString().isEmpty());
}

void CompileJobTests::failuresReturnDiagnostics()
{
    const QString engine = fakeEngine(QByteArrayLiteral("printf 'missing package'; exit 1\n"));
    QVERIFY(!engine.isEmpty());
    CompileJob job;
    QSignalSpy spy(&job, &CompileJob::finished);
    job.start(engine, QStringLiteral("main.tex"), {{QStringLiteral("main.tex"), QByteArray()}});
    QVERIFY(spy.count() || spy.wait(5000));
    const QList<QVariant> result = spy.takeFirst();
    QVERIFY(!result.at(0).toBool());
    QVERIFY(result.at(1).toByteArray().isEmpty());
    QCOMPARE(result.at(2).toString(), QStringLiteral("missing package"));
    QVERIFY(result.at(3).toString().contains(QStringLiteral("exit code 1")));

    CompileJob missing;
    QSignalSpy missingSpy(&missing, &CompileJob::finished);
    missing.start(QStringLiteral("/nonexistent/engine"), QStringLiteral("main.tex"),
                  {{QStringLiteral("main.tex"), QByteArray()}});
    QCOMPARE(missingSpy.count(), 1);
    QVERIFY(missingSpy.takeFirst().at(3).toString().contains(QStringLiteral("unavailable")));

    CompileJob noSandbox;
    QSignalSpy sandboxSpy(&noSandbox, &CompileJob::finished);
    noSandbox.startIsolated(QString(), QString(), QString(), engine, QStringLiteral("main.tex"),
                            {{QStringLiteral("main.tex"), QByteArray()}});
    QCOMPARE(sandboxSpy.count(), 1);
    QVERIFY(sandboxSpy.takeFirst().at(3).toString().contains(QStringLiteral("sandbox")));
}

void CompileJobTests::isolatedTexConfigSearchPath()
{
    const QString runtimeRoot = QDir(m_directory.path()).filePath(QStringLiteral("runtime"));
    const QString texRoot = QDir(m_directory.path()).filePath(QStringLiteral("tex"));
    QVERIFY(QDir().mkpath(runtimeRoot));
    QVERIFY(QDir().mkpath(texRoot));

    const auto writeExecutable = [](const QString &path, const QByteArray &contents) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
                && file.write(contents) == contents.size()
                && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    };
    const QString launcher = QDir(runtimeRoot).filePath(QStringLiteral("launcher"));
    const QString engine = QDir(runtimeRoot).filePath(QStringLiteral("pdflatex"));
    QVERIFY(writeExecutable(launcher, QByteArrayLiteral(
        "#!/bin/sh\n"
        "runtime=$1; tex=$2; work=$3; engine=$4\n"
        "expected=\"$tex:$tex/texmf-dist/web2c\"\n"
        "test \"$TEXMFCNF\" = \"$expected\" || { printf 'wrong TEXMFCNF: %s\\n' \"$TEXMFCNF\"; exit 94; }\n"
        "printf 'TEXMFCNF_OK\\n'\n"
        "shift 4\n"
        "exec \"$engine\" \"$@\"\n")));
    QVERIFY(writeExecutable(engine, QByteArrayLiteral(
        "#!/bin/sh\n"
        "out=''\n"
        "for arg in \"$@\"; do case \"$arg\" in -output-directory=*) out=${arg#*=};; esac; done\n"
        "test -n \"$out\" || exit 99\n"
        "printf '%%PDF-1.4\\n' > \"$out/abedul.pdf\"\n")));

    CompileJob job;
    QSignalSpy spy(&job, &CompileJob::finished);
    job.startIsolated(launcher, runtimeRoot, texRoot, engine, QStringLiteral("main.tex"),
                      {{QStringLiteral("main.tex"), QByteArray("source")}});
    QVERIFY(spy.count() || spy.wait(5000));
    const QList<QVariant> result = spy.takeFirst();
    QVERIFY2(result.at(0).toBool(), qPrintable(result.at(3).toString()));
    QVERIFY(result.at(1).toByteArray().startsWith("%PDF-"));
    QVERIFY(result.at(2).toString().contains(QStringLiteral("TEXMFCNF_OK")));
}

void CompileJobTests::rejectsInvalidOutput()
{
    const QList<QPair<QByteArray, QString>> scenarios{
        {QByteArrayLiteral("exit 0\n"), QStringLiteral("readable PDF")},
        {QByteArrayLiteral("printf 'not a pdf' > \"$out/abedul.pdf\"\n"),
         QStringLiteral("not a PDF")},
        {QByteArrayLiteral("printf '%%PDF-' > \"$out/abedul.pdf\"\n"
                           "/usr/bin/truncate -s 16777217 \"$out/abedul.pdf\"\n"),
         QStringLiteral("output limit")}
    };
    for (const auto &scenario : scenarios) {
        const QString engine = fakeEngine(scenario.first);
        QVERIFY(!engine.isEmpty());
        CompileJob job;
        QSignalSpy spy(&job, &CompileJob::finished);
        job.start(engine, QStringLiteral("main.tex"), {{QStringLiteral("main.tex"), QByteArray()}});
        QVERIFY(spy.count() || spy.wait(5000));
        const QList<QVariant> result = spy.takeFirst();
        QVERIFY(!result.at(0).toBool());
        QVERIFY(result.at(1).toByteArray().isEmpty());
        QVERIFY2(result.at(3).toString().contains(scenario.second), qPrintable(result.at(3).toString()));
    }
}

void CompileJobTests::timeoutKillsEngine()
{
    const QString engine = fakeEngine(QByteArrayLiteral("exec /bin/sleep 5\n"));
    QVERIFY(!engine.isEmpty());
    CompileJob job;
    QSignalSpy spy(&job, &CompileJob::finished);
    job.start(engine, QStringLiteral("main.tex"), {{QStringLiteral("main.tex"), QByteArray()}}, 100);
    QVERIFY(spy.count() || spy.wait(5000));
    const QList<QVariant> result = spy.takeFirst();
    QVERIFY(!result.at(0).toBool());
    QVERIFY(result.at(3).toString().contains(QStringLiteral("timed out")));
    QCOMPARE(spy.count(), 0);
}

void CompileJobTests::outputIsBounded()
{
    const QString engine = fakeEngine(QByteArrayLiteral(
        "i=0\n"
        "while test \"$i\" -lt 5000; do printf 'abcdefghijklmnop'; i=$((i + 1)); done\n"
        "printf 'tail beyond limit'\n"
        "printf '%%PDF-1.4\\n' > \"$out/abedul.pdf\"\n"));
    QVERIFY(!engine.isEmpty());
    CompileJob job;
    QSignalSpy spy(&job, &CompileJob::finished);
    job.start(engine, QStringLiteral("main.tex"), {{QStringLiteral("main.tex"), QByteArray()}});
    QVERIFY(spy.count() || spy.wait(5000));
    const QList<QVariant> result = spy.takeFirst();
    QVERIFY(result.at(0).toBool());
    QVERIFY(result.at(2).toString().toUtf8().size() <= 64 * 1024);
    QVERIFY(result.at(2).toString().contains(QStringLiteral("[log truncated]")));
}

void CompileJobTests::identifiesMissingPackageFile()
{
    const QList<QPair<QByteArray, QString>> scenarios{
        {QByteArrayLiteral("printf \"main.tex:3: LaTeX Error: File 'braket.sty' not found.\\n\"; exit 1\n"),
         QStringLiteral("braket.sty")},
        {QByteArrayLiteral("printf \"! LaTeX Error: File 'article.cls' not found.\\n\"; exit 1\n"),
         QStringLiteral("article.cls")},
        {QByteArrayLiteral("printf \"! LaTeX Error: File '../private.sty' not found.\\n\"; exit 1\n"),
         QString()},
        {QByteArrayLiteral("printf \"! LaTeX Error: File 'chapter.tex' not found.\\n\"; exit 1\n"),
         QString()},
        {QByteArrayLiteral("printf \"File 'braket.sty' not found.\\n\"; exit 1\n"),
         QString()},
        {QByteArrayLiteral("i=0; while test \"$i\" -lt 5000; do printf 'abcdefghijklmnop'; i=$((i + 1)); done\n"
                           "printf \"\\n! LaTeX Error: File 'fancyhdr.sty' not found.\\n\"; exit 1\n"),
         QStringLiteral("fancyhdr.sty")}
    };
    for (const auto &scenario : scenarios) {
        const QString engine = fakeEngine(scenario.first);
        QVERIFY(!engine.isEmpty());
        CompileJob job;
        QSignalSpy spy(&job, &CompileJob::finished);
        job.start(engine, QStringLiteral("main.tex"), {{QStringLiteral("main.tex"), QByteArray()}});
        QVERIFY(spy.count() || spy.wait(5000));
        QVERIFY(!spy.takeFirst().at(0).toBool());
        QCOMPARE(job.missingPackageFile(), scenario.second);
    }
}

void CompileJobTests::identifiesMissingType1Font()
{
    const QList<QPair<QByteArray, QString>> scenarios{
        {QByteArrayLiteral("printf '!pdfTeX error: pdflatex (file sfrm1000.pfb): cannot open Type 1 font file for reading\\n'; exit 1\n"),
         QStringLiteral("sfrm1000.pfb")},
        {QByteArrayLiteral("printf '!pdfTeX error: pdflatex (file isflb8.pfb): cannot open Type 1 font file for reading\\n'; exit 1\n"),
         QStringLiteral("isflb8.pfb")},
        {QByteArrayLiteral("printf '!pdfTeX error: pdflatex (file ../secret.pfb): cannot open Type 1 font file\\n'; exit 1\n"),
         QString()},
        {QByteArrayLiteral("printf '!pdfTeX error: pdflatex (file cmr10.pfb): other error\\n'; exit 1\n"),
         QString()},
        {QByteArrayLiteral("printf 'ordinary message: sfrm1000.pfb missing\\n'; exit 1\n"),
         QString()}
    };
    for (const auto &scenario : scenarios) {
        const QString engine = fakeEngine(scenario.first);
        QVERIFY(!engine.isEmpty());
        CompileJob job;
        QSignalSpy spy(&job, &CompileJob::finished);
        job.start(engine, QStringLiteral("main.tex"), {{QStringLiteral("main.tex"), QByteArray()}});
        QVERIFY(spy.count() || spy.wait(5000));
        QVERIFY(!spy.takeFirst().at(0).toBool());
        QCOMPARE(job.missingType1Font(), scenario.second);
    }
}

void CompileJobTests::realTex()
{
    const QString engine = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_PDFLATEX"));
    const QString sandbox = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_SANDBOX"));
    const QString runtimeRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_RUNTIMEROOT"));
    const QString texRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_TEXROOT"));
    if (engine.isEmpty() || sandbox.isEmpty() || runtimeRoot.isEmpty() || texRoot.isEmpty())
        QSKIP("No isolated TeX engine selected");
    const QList<QPair<QByteArray, bool>> cases{
        {QByteArrayLiteral("\\documentclass{article}\n\\begin{document}\nHello\n\\end{document}\n"), true},
        {QByteArrayLiteral("\\documentclass{article}\n\\begin{document}\n\\undefinedcommand\n\\end{document}\n"), false}
    };
    for (const auto &testCase : cases) {
        CompileJob job;
        QSignalSpy spy(&job, &CompileJob::finished);
        job.startIsolated(sandbox, runtimeRoot, texRoot, engine, QStringLiteral("main.tex"),
                          {{QStringLiteral("main.tex"), testCase.first}});
        QVERIFY(spy.count() || spy.wait(30000));
        const QList<QVariant> result = spy.takeFirst();
        QCOMPARE(result.at(0).toBool(), testCase.second);
        if (testCase.second)
            QVERIFY(result.at(1).toByteArray().startsWith("%PDF-"));
        else {
            QVERIFY(result.at(1).toByteArray().isEmpty());
            QVERIFY(result.at(2).toString().contains(QStringLiteral("Undefined control sequence")));
        }
    }
}

void CompileJobTests::realTexDisablesShellEscape()
{
    const QString engine = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_PDFLATEX"));
    const QString sandbox = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_SANDBOX"));
    const QString runtimeRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_RUNTIMEROOT"));
    const QString texRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_TEXROOT"));
    if (engine.isEmpty() || sandbox.isEmpty() || runtimeRoot.isEmpty() || texRoot.isEmpty())
        QSKIP("No isolated TeX engine selected");
    const QString marker = m_directory.path() + QStringLiteral("/shell-marker");
    const QByteArray source = QByteArrayLiteral(
        "\\documentclass{article}\n\\begin{document}\n\\immediate\\write18{/bin/touch ")
            + marker.toUtf8() + QByteArrayLiteral("}\nHello\n\\end{document}\n");
    CompileJob job;
    QSignalSpy spy(&job, &CompileJob::finished);
    job.startIsolated(sandbox, runtimeRoot, texRoot, engine, QStringLiteral("main.tex"),
                      {{QStringLiteral("main.tex"), source}});
    QVERIFY(spy.count() || spy.wait(30000));
    const QList<QVariant> result = spy.takeFirst();
    QVERIFY2(result.at(0).toBool(), qPrintable(result.at(3).toString() + result.at(2).toString()));
    QVERIFY(!QFileInfo::exists(marker));
}

void CompileJobTests::realTexRestrictsAbsoluteInput()
{
    const QString engine = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_PDFLATEX"));
    const QString sandbox = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_SANDBOX"));
    const QString runtimeRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_RUNTIMEROOT"));
    const QString texRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_TEXROOT"));
    if (engine.isEmpty() || sandbox.isEmpty() || runtimeRoot.isEmpty() || texRoot.isEmpty())
        QSKIP("No isolated TeX engine selected");
    const QString secretPath = m_directory.path() + QStringLiteral("/private.tex");
    QFile secret(secretPath);
    QVERIFY(secret.open(QIODevice::WriteOnly));
    QVERIFY(secret.write("\\errmessage{ABEDUL_PRIVATE_INPUT}\n") > 0);
    secret.close();
    const QByteArray source = QByteArrayLiteral("\\documentclass{article}\n\\begin{document}\n\\input{")
            + secretPath.toUtf8() + QByteArrayLiteral("}\n\\end{document}\n");
    CompileJob job;
    QSignalSpy spy(&job, &CompileJob::finished);
    job.startIsolated(sandbox, runtimeRoot, texRoot, engine, QStringLiteral("main.tex"),
                      {{QStringLiteral("main.tex"), source}});
    QVERIFY(spy.count() || spy.wait(30000));
    const QList<QVariant> result = spy.takeFirst();
    QVERIFY(!result.at(0).toBool());
    QVERIFY(!result.at(2).toString().contains(QStringLiteral("ABEDUL_PRIVATE_INPUT")));
}

void CompileJobTests::realTexOuterSandboxSeesReadableFiles()
{
    const QString engine = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_PDFLATEX"));
    const QString sandbox = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_OUTER_SANDBOX"));
    const QString runtimeRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_RUNTIMEROOT"));
    const QString texRoot = QString::fromLocal8Bit(qgetenv("ABEDUL_TEST_TEXROOT"));
    if (engine.isEmpty() || sandbox.isEmpty() || runtimeRoot.isEmpty() || texRoot.isEmpty())
        QSKIP("No outer-sandbox TeX engine selected");
    const QString path = m_directory.path() + QStringLiteral("/other-project.tex");
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write("\\errmessage{ABEDUL_OTHER_PROJECT}\n") > 0);
    file.close();
    const QByteArray source = QByteArrayLiteral("\\documentclass{article}\n\\begin{document}\n\\input{")
            + path.toUtf8() + QByteArrayLiteral("}\n\\end{document}\n");
    CompileJob job;
    QSignalSpy spy(&job, &CompileJob::finished);
    job.startIsolated(sandbox, runtimeRoot, texRoot, engine, QStringLiteral("main.tex"),
                      {{QStringLiteral("main.tex"), source}});
    QVERIFY(spy.count() || spy.wait(30000));
    const QList<QVariant> result = spy.takeFirst();
    QVERIFY(!result.at(0).toBool());
    QVERIFY(result.at(2).toString().contains(QStringLiteral("ABEDUL_OTHER_PROJECT")));
}

QTEST_GUILESS_MAIN(CompileJobTests)
#include "compilejob_tests.moc"
