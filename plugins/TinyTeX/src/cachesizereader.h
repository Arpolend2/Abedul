#pragma once

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QObject>
#include <QScopedPointer>
#include <QTimer>
#include <functional>
#include <limits>

class CacheSizeReader
{
public:
    explicit CacheSizeReader(QObject *owner) : m_owner(owner) {}

    void start(const QString &path, const QString &ignoredName,
               const std::function<void(qint64)> &done)
    {
        ++m_generation;
        m_iterator.reset();
        m_total = 0;
        m_ignoredName = ignoredName;
        m_done = done;
        const QFileInfo root(path);
        if (!root.isAbsolute() || root.isSymLink()
                || (root.exists() && (!root.isDir() || !root.isReadable()))) {
            done(-1);
            return;
        }
        if (!root.exists()) {
            done(0);
            return;
        }
        m_iterator.reset(new QDirIterator(path, QDir::AllEntries | QDir::Hidden | QDir::System
                                         | QDir::NoDotAndDotDot, QDirIterator::Subdirectories));
        schedule(m_generation);
    }

private:
    void schedule(int generation)
    {
        QTimer::singleShot(0, m_owner, [this, generation]() {
            if (generation != m_generation)
                return;
            for (int i = 0; i < 128 && m_iterator->hasNext(); ++i) {
                m_iterator->next();
                const QFileInfo entry = m_iterator->fileInfo();
                if (entry.isSymLink() || (!entry.isFile() && !entry.isDir())
                        || (entry.isDir() && !entry.isReadable())) {
                    finish(-1);
                    return;
                }
                if (entry.isFile() && entry.fileName() != m_ignoredName) {
                    if (entry.size() < 0 || entry.size() > std::numeric_limits<qint64>::max() - m_total) {
                        finish(-1);
                        return;
                    }
                    m_total += entry.size();
                }
            }
            if (m_iterator->hasNext())
                schedule(generation);
            else
                finish(m_total);
        });
    }

    void finish(qint64 size)
    {
        m_iterator.reset();
        m_done(size);
    }

    QObject *m_owner;
    QScopedPointer<QDirIterator> m_iterator;
    std::function<void(qint64)> m_done;
    QString m_ignoredName;
    qint64 m_total = 0;
    int m_generation = 0;
};
