#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

class PythonClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    explicit PythonClient(const QString &manifestPath, QObject *parent = nullptr);
    bool busy() const { return m_busy; }
    Q_INVOKABLE void run(const QString &source);
    Q_INVOKABLE void invalidate();

signals:
    void busyChanged();
    void finished(const QString &standardOutput, const QString &standardError,
                  const QString &error, const QStringList &plots, bool executed);

private:
    void callRun(const QString &source, quint64 generation, bool withPlots);
    void finish(quint64 generation, const QString &out, const QString &err, const QString &error,
                const QStringList &plots = QStringList(), bool executed = false);
    QString m_manifestPath;
    quint64 m_generation = 0;
    bool m_busy = false;
};
