#pragma once

#include <QMutex>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QWaitCondition>

// 把服务器日志异步写入文件：界面线程只入队，真正的磁盘写入在独立 QThread 中完成。
class LogWriter : public QThread
{
    Q_OBJECT

public:
    explicit LogWriter(const QString &filePath, QObject *parent = nullptr);
    ~LogWriter() override;

    void enqueue(const QString &line);
    void stopAndWait();
    QString filePath() const;

signals:
    void writeFailed(const QString &message);

protected:
    void run() override;

private:
    QString m_filePath;
    QMutex m_mutex;
    QWaitCondition m_condition;
    QStringList m_queue;
    bool m_stopRequested = false;
};
