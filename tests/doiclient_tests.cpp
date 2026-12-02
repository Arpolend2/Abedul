#include <QtTest>
#include "doiclient.h"
#include "doi_testnetwork.h"

class DoiClientTests : public QObject
{
    Q_OBJECT
private slots:
    void normalization();
    void formattingAndKeys();
    void cursorContext();
    void redirectsAndCache();
    void failures();
    void cancellation();
    void timeout();
    void liveLookup();
};

void DoiClientTests::normalization()
{
    DoiClient client;
    const QString expected = QStringLiteral("10.1234/Abc(2)");
    for (const QString &input : {expected, QStringLiteral(" doi:10.1234/Abc(2) "),
             QStringLiteral("DOI: 10.1234/Abc(2)"),
             QStringLiteral("https://doi.org/10.1234/Abc%282%29"),
             QStringLiteral("https://dx.doi.org/10.1234/Abc(2)")})
        QCOMPARE(client.normalizedDoi(input), expected);
    QCOMPARE(client.normalizedDoi(QStringLiteral("https://doi.org/10.1234/a%23b%3Fc")),
             QStringLiteral("10.1234/a#b?c"));
    for (const QString &input : {QStringLiteral(""), QStringLiteral("10.12/short"), QStringLiteral("10.1234/"),
             QStringLiteral("10.1234/has space"), QStringLiteral("10.1234/line\nbreak"),
             QStringLiteral("https://evil.test/10.1234/test"), QStringLiteral("https://doi.org.evil.test/10.1234/test"),
             QStringLiteral("https://user@doi.org/10.1234/test"), QStringLiteral("https://doi.org/10.1234/test?q=x"),
             QStringLiteral("https://doi.org/10.1234/test#part"), QStringLiteral("http://doi.org/10.1234/test"),
             QStringLiteral("10.1234/") + QString(2048, QLatin1Char('a'))})
        QVERIFY2(client.normalizedDoi(input).isEmpty(), qPrintable(input));
}

void DoiClientTests::formattingAndKeys()
{
    DoiClient client;
    const QString source = QStringLiteral("@Article(Doe2024,title={A {nested,\n title}},"
        "author=\"Doe, {Jane}\",month=jan # {uary},year=2024,)");
    const auto formatted = client.prepareInsertion(source, QString(), 0);
    QCOMPARE(formatted.value(QStringLiteral("text")).toString(),
             QStringLiteral("@Article{Doe2024,\n  title = {A {nested, title}},\n  author = \"Doe, {Jane}\","
                 "\n  month = jan # {uary},\n  year = 2024\n}\n"));
    QVERIFY(!formatted.value(QStringLiteral("renamed")).toBool());
    QCOMPARE(client.preview(source), QStringLiteral("Doe, Jane - 2024 - A nested, title"));
    const QString document = QStringLiteral("% @article{Doe2024_3,title={not an entry}}\n"
        "@article{doe2024,title={@article{Doe2024_3,title={nested}}}}\n"
        "@article{Doe2024_2,title={Previous}}\n");
    const auto renamed = client.prepareInsertion(source, document, document.size());
    QCOMPARE(renamed.value(QStringLiteral("key")).toString(), QStringLiteral("Doe2024_3"));
    QVERIFY(renamed.value(QStringLiteral("renamed")).toBool());
    QVERIFY(renamed.value(QStringLiteral("text")).toString().startsWith(QStringLiteral("\n@Article{Doe2024_3,")));
    const auto middle = client.prepareInsertion(source, QStringLiteral("before\n\nafter"), 8);
    QVERIFY(middle.value(QStringLiteral("text")).toString().endsWith(QStringLiteral("}\n\n")));
    for (const QString &invalid : {QStringLiteral("<html>error</html>"), QStringLiteral("@article{x,title={broken}"),
             QStringLiteral("@article{x,title=\"broken}"), QStringLiteral("@article{x,title=<>}"),
             QStringLiteral("@article{x,title={one},title={two}}"), QStringLiteral("@preamble{x,title={x}}"),
             QStringLiteral("@article{x,title={x}} @book{y,title={y}}"), QStringLiteral("@article{x,}")})
        QVERIFY2(client.prepareInsertion(invalid, QString(), 0).isEmpty(), qPrintable(invalid));
}

void DoiClientTests::cursorContext()
{
    DoiClient client;
    for (const QString &text : {QStringLiteral("10.1234/test"), QStringLiteral("\n  doi:10.1234/test"),
             QStringLiteral("@article{x,title={Text (ok)}}\n\nhttps://doi.org/10.1234/test"),
             QStringLiteral("% ignored { \" (\n10.1234/test")}) {
        const auto candidate = client.doiAtCursor(text, text.size());
        QCOMPARE(candidate.value(QStringLiteral("doi")).toString(), QStringLiteral("10.1234/test"));
        QCOMPARE(candidate.value(QStringLiteral("end")).toInt(), text.size());
    }
    for (const QString &text : {QStringLiteral("@article{x,\n10.1234/test"),
             QStringLiteral("@article(x,\n10.1234/test"), QStringLiteral("doi = {10.1234/test"),
             QStringLiteral("% 10.1234/test"), QStringLiteral("word 10.1234/test"),
             QStringLiteral("10.1234/test "), QStringLiteral("@comment{unfinished\n10.1234/test")})
        QVERIFY2(client.doiAtCursor(text, text.size()).isEmpty(), qPrintable(text));
    QVERIFY(client.doiAtCursor(QStringLiteral("10.1234/test rest"), 12).isEmpty());
}

void DoiClientTests::redirectsAndCache()
{
    DoiTestNetwork network;
    DoiTestResponse redirect;
    redirect.status = 302;
    redirect.redirect = QUrl(QStringLiteral("https://publisher.test/bibtex"));
    network.responses << redirect << DoiTestResponse();
    DoiClient client(nullptr, &network);
    client.request(QStringLiteral("10.1234/redirect?#"));
    QVERIFY(client.busy());
    QTRY_VERIFY(!client.busy());
    QVERIFY2(client.error().isEmpty(), qPrintable(client.error()));
    QCOMPARE(network.requests.size(), 2);
    QCOMPARE(network.requests.first().url().toEncoded(), QByteArray("https://doi.org/10.1234/redirect%3F%23"));
    for (const auto &request : network.requests)
        QCOMPARE(request.rawHeader("Accept"), QByteArray("application/x-bibtex; charset=utf-8"));
    const QString entry = client.bibtex();
    client.request(QStringLiteral("doi:10.1234/redirect?#"));
    QVERIFY(!client.busy());
    QCOMPARE(client.bibtex(), entry);
    QCOMPARE(network.requests.size(), 2);
    DoiClient otherEditor(nullptr, &network);
    otherEditor.request(QStringLiteral("https://doi.org/10.1234/redirect%3F%23"));
    QCOMPARE(otherEditor.bibtex(), entry);
    QCOMPARE(network.requests.size(), 2);
}

void DoiClientTests::failures()
{
    for (int scenario = 0; scenario < 7; ++scenario) {
        DoiTestNetwork network;
        DoiTestResponse response;
        if (scenario == 0) response.status = 404;
        if (scenario == 1) response.status = 503;
        if (scenario == 2) { response.status = 0; response.error = QNetworkReply::HostNotFoundError; }
        if (scenario == 3) response.body = "<html>not bibtex</html>";
        if (scenario == 4) response.body = QByteArray(1024 * 1024 + 1, 'x');
        if (scenario == 5) { response.status = 302; response.redirect = QUrl(QStringLiteral("http://unsafe.test/")); }
        if (scenario == 6) { response.status = 302; response.redirect = QUrl(QStringLiteral("https://loop.test/")); }
        for (int i = 0; i < (scenario == 6 ? 6 : 1); ++i)
            network.responses << response;
        DoiClient client(nullptr, &network);
        client.request(QStringLiteral("10.1234/failure%1").arg(scenario));
        QTRY_VERIFY(!client.busy());
        QVERIFY2(!client.error().isEmpty(), qPrintable(QString::number(scenario)));
        QVERIFY(client.bibtex().isEmpty());
        if (scenario == 0) QCOMPARE(client.error(), QStringLiteral("DOI not found."));
        if (scenario == 2) QVERIFY(client.error().contains(QStringLiteral("connect")));
        if (scenario == 4) QVERIFY(client.error().contains(QStringLiteral("too large")));
        if (scenario == 6) QCOMPARE(network.requests.size(), 6);
    }
}

void DoiClientTests::cancellation()
{
    DoiTestNetwork network;
    DoiTestResponse held;
    held.delay = -1;
    network.responses << held << DoiTestResponse();
    DoiClient client(nullptr, &network);
    client.request(QStringLiteral("10.1234/cancel-first"));
    client.request(QStringLiteral("10.1234/cancel-second"));
    QTRY_VERIFY(!client.busy());
    QCOMPARE(network.aborted, 1);
    QVERIFY(!client.bibtex().isEmpty());
    client.request(QStringLiteral("invalid"));
    QVERIFY(!client.error().isEmpty());
    QVERIFY(client.bibtex().isEmpty());
}

void DoiClientTests::timeout()
{
    DoiTestNetwork network;
    DoiTestResponse held;
    held.delay = -1;
    network.responses << held;
    DoiClient client(nullptr, &network);
    QElapsedTimer elapsed;
    elapsed.start();
    client.request(QStringLiteral("10.1234/timeout"));
    while (client.busy() && elapsed.elapsed() < 17000)
        QTest::qWait(50);
    QVERIFY(!client.busy());
    QVERIFY(elapsed.elapsed() >= 14000 && elapsed.elapsed() <= 17000);
    QVERIFY(client.error().contains(QStringLiteral("timed out")));
    QCOMPARE(network.aborted, 1);
}

void DoiClientTests::liveLookup()
{
    if (qgetenv("ABEDUL_LIVE_DOI").isEmpty())
        QSKIP("Set ABEDUL_LIVE_DOI=1 to contact doi.org.");
    DoiClient client;
    QElapsedTimer elapsed;
    elapsed.start();
    client.request(QStringLiteral("10.1038/nphys1170"));
    while (client.busy() && elapsed.elapsed() < 17000)
        QTest::qWait(50);
    QVERIFY2(!client.busy() && client.error().isEmpty(), qPrintable(client.error()));
    QVERIFY(client.bibtex().startsWith(QLatin1Char('@')));
    qInfo("DOI lookup completed in %lld ms", elapsed.elapsed());
}

QTEST_GUILESS_MAIN(DoiClientTests)
#include "doiclient_tests.moc"
