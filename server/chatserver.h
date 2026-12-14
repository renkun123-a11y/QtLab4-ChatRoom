#pragma once

#include <QHash>
#include <QObject>
#include <QQueue>
#include <QSemaphore>
#include <QStringList>
#include <QThreadPool>
#include <QTcpServer>

#include <memory>

class QJsonObject;
class LogWriter;
class QTcpSocket;

class ChatServer : public QObject
{
    Q_OBJECT

public:
    explicit ChatServer(const QString &logFilePath = QString(),
                        QObject *parent = nullptr);
    ~ChatServer() override;

    bool start(quint16 port, QString *errorMessage = nullptr);
    void stop();

    bool isListening() const;
    quint16 serverPort() const;
    QStringList onlineUsers() const;

    int activeConnectionCount() const;
    int pendingTaskCount() const;
    int processedMessageCount() const;
    int activeThreadCount() const;
    int threadCount() const;
    int budgetAvailable() const;
    QString logFilePath() const;

    // 供界面记录不属于某次网络事件的本地提示，同时写入文件日志。
    void logInfo(const QString &category, const QString &detail);

signals:
    void logMessage(const QString &line);
    void onlineUsersChanged(const QStringList &users);
    void listeningChanged(bool listening, quint16 port);
    void statsChanged();

private slots:
    void onNewConnection();
    void onReadyRead(int sessionId);
    void onDisconnected(int sessionId);
    void onSocketError(int sessionId);

private:
    struct Session;
    struct ParseResult;
    class ParseTask;

    void dispatchFrames(int sessionId);
    void handleParseResult(int sessionId, const ParseResult &result);
    void applyParseResult(int sessionId, const ParseResult &result);

    void applyJoin(int sessionId, const QString &name);
    void applyChat(int sessionId, const QString &text);
    void applyPrivate(int sessionId, const QString &to, const QString &text);
    void applyLeave(int sessionId);

    bool sendJson(int sessionId, const QJsonObject &object);
    void sendError(int sessionId, const QString &text, const QString &code);
    int broadcastFrame(const QJsonObject &object, int excludedSessionId = -1);
    int broadcastSystem(const QString &text, const QString &kind = QString());
    int broadcastUserList(int excludedSessionId = -1);
    void closeForProtocolError(int sessionId, const QString &errorCode,
                               const QString &errorText);
    void purgeClosingSessions();
    void removeUserAndNotify(Session *session, bool abnormal,
                             const QString &reasonText);
    quint64 nextSequence();

    QString quoteForLog(const QString &text, int limit = 36) const;
    QString sessionLabel(const Session *session) const;

    std::unique_ptr<LogWriter> m_writer;
    QTcpServer *m_server = nullptr;
    QHash<int, Session *> m_sessions;
    QStringList m_onlineUsers;
    QThreadPool m_pool;
    QSemaphore m_taskBudget{128};

    int m_nextSessionId = 0;
    quint64 m_nextSequence = 1;
    int m_pendingTasks = 0;
    int m_processedMessages = 0;
    bool m_listening = false;
    quint16 m_port = 0;
};
