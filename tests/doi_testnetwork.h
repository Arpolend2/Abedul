#pragma once

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <cstring>

struct DoiTestResponse {
    QByteArray body = "@article{Doe2024,title={A {nested} title},author={Doe, Jane},year={2024}}";
    int status = 200;
    QUrl redirect;
    int delay = 0;
    QNetworkReply::NetworkError error = QNetworkReply::NoError;
};

class DoiTestReply : public QNetworkReply
{
public:
    DoiTestReply(const QNetworkRequest &request, const DoiTestResponse &response, int *aborted, QObject *parent)
        : QNetworkReply(parent), m_response(response), m_aborted(aborted)
    {
        setRequest(request);
        setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, response.status);
        if (!response.redirect.isEmpty())
            setAttribute(QNetworkRequest::RedirectionTargetAttribute, response.redirect);
        if (response.error != QNetworkReply::NoError)
            setError(response.error, QStringLiteral("test network error"));
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        if (response.delay >= 0)
            QTimer::singleShot(response.delay, this, [this]() { complete(); });
    }
    void complete() {
        if (m_done)
            return;
        m_done = true;
        setFinished(true);
        emit readyRead();
        emit finished();
    }
    void abort() override {
        if (m_done)
            return;
        ++*m_aborted;
        m_done = true;
        setError(QNetworkReply::OperationCanceledError, QStringLiteral("cancelled"));
        setFinished(true);
        emit finished();
    }
    qint64 bytesAvailable() const override {
        return m_response.body.size() - m_offset + QNetworkReply::bytesAvailable();
    }
protected:
    qint64 readData(char *data, qint64 maxSize) override {
        const qint64 count = qMin(maxSize, qint64(m_response.body.size()) - m_offset);
        if (count <= 0)
            return -1;
        std::memcpy(data, m_response.body.constData() + m_offset, size_t(count));
        m_offset += count;
        return count;
    }
private:
    DoiTestResponse m_response;
    int *m_aborted;
    qint64 m_offset = 0;
    bool m_done = false;
};

class DoiTestNetwork : public QNetworkAccessManager
{
public:
    QList<DoiTestResponse> responses;
    QList<QNetworkRequest> requests;
    int aborted = 0;
protected:
    QNetworkReply *createRequest(Operation operation, const QNetworkRequest &request, QIODevice *) override {
        Q_ASSERT(operation == GetOperation);
        requests.append(request);
        const auto response = responses.isEmpty() ? DoiTestResponse() : responses.takeFirst();
        return new DoiTestReply(request, response, &aborted, this);
    }
};
