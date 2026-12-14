#include "logwriter.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutexLocker>
#include <QStringConverter>
#include <QTextStream>

LogWriter::LogWriter(const QString &filePath, QObject *parent)
    : QThread(parent)
    , m_filePath(filePath)
{
    if (!m_filePath.isEmpty()) {
        const QFileInfo info(m_filePath);
        QDir().mkpath(info.absolutePath());
        start();
    }
}

LogWriter::~LogWriter()
{
    stopAndWait();
}

QString LogWriter::filePath() const
{
    return m_filePath;
}

void LogWriter::enqueue(const QString &line)
{
    if (m_filePath.isEmpty())
        return;
    QMutexLocker locker(&m_mutex);
    if (m_stopRequested)
        return;
    m_queue.append(line);
    m_condition.wakeOne();
}

void LogWriter::stopAndWait()
{
    if (!isRunning())
        return;
    {
        QMutexLocker locker(&m_mutex);
        m_stopRequested = true;
        m_condition.wakeAll();
    }
    wait();
}

void LogWriter::run()
{
    QFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        emit writeFailed(QStringLiteral("无法打开日志文件：%1").arg(m_filePath));
        return;
    }

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream << QStringLiteral("========== 服务器日志会话 %1 ==========\n")
                  .arg(QDateTime::currentDateTime().toString(
                      QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    stream.flush();

    for (;;) {
        QStringList batch;
        {
            QMutexLocker locker(&m_mutex);
            while (m_queue.isEmpty() && !m_stopRequested)
                m_condition.wait(&m_mutex);
            if (m_queue.isEmpty() && m_stopRequested)
                break;
            batch.swap(m_queue);
        }
        for (const QString &line : batch)
            stream << line << '\n';
        stream.flush();
    }
    file.close();
}
