#include "openrequestqueue.h"

void OpenRequestQueue::enqueue(const QString &uri)
{
    m_requests.append(uri);
    emit pendingChanged();
}

void OpenRequestQueue::setServiceError(const QString &error)
{
    if (m_serviceError == error)
        return;
    m_serviceError = error;
    emit serviceErrorChanged();
}

QString OpenRequestQueue::take()
{
    if (m_requests.isEmpty())
        return QString();
    const QString result = m_requests.takeFirst();
    emit pendingChanged();
    return result;
}
