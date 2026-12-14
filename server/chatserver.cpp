#include "chatserver.h"

#include "logwriter.h"
#include "protocol.h"

#include <QAbstractSocket>
#include <QAtomicInt>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <QThread>
#include <QTimer>
#include <QTcpSocket>

namespace {

constexpr int kPoolThreads = 4;
constexpr int kMaxConnections = 64;
constexpr int kMaxQueuedFrames = 256;
constexpr int kMaxBufferedBytes = Protocol::kMaxFrameBytes * 2;

thread_local int tl_workerIndex = 0;

QString workerLabel()
{
    if (tl_workerIndex == 0) {
        static QAtomicInt counter(0);
        tl_workerIndex = counter.fetchAndAddOrdered(1) + 1;
    }
    return QStringLiteral("T%1").arg(tl_workerIndex);
}

} // namespace

struct ChatServer::ParseResult
{
    bool ok = false;
    QString type;
    QString name;
    QString to;
    QString text;
    QString errorCode;
    QString errorText;
    QString worker;
    double elapsedMs = 0.0;
    quint64 sequence = 0;
};

struct ChatServer::Session
{
    struct QueuedFrame
    {
        quint64 sequence = 0;
        QByteArray bytes;
    };

    int id = 0;
    QTcpSocket *socket = nullptr;
    QString peer;
    QString username;
    QString lastError;
    QByteArray buffer;
    QQueue<QueuedFrame> frames;
    QMap<quint64, ParseResult> outOfOrderResults;
    quint64 nextInputSequence = 1;
    quint64 nextApplySequence = 1;
    bool joined = false;
    bool retryScheduled = false;
    bool closing = false;          // 主动退出/服务器停止：用户列表已经处理完毕
    bool shutdownRequested = false; // 协议错误：停止解析，断开后仍要做用户清理
};

// 线程池里的任务只做无共享状态的 JSON 解析、校验和字段整理。
// QTcpSocket 始终留在主线程，跨线程结果通过 queued invocation 回到主线程。
class ChatServer::ParseTask : public QRunnable
{
public:
    ParseTask(ChatServer *server, int sessionId, quint64 sequence,
              const QByteArray &frame)
        : m_server(server)
        , m_sessionId(sessionId)
        , m_sequence(sequence)
        , m_frame(frame)
    {
    }

    void run() override
    {
        ParseResult result;
        result.worker = workerLabel();

        QElapsedTimer timer;
        timer.start();
        const Protocol::ClientMessage message = Protocol::parseClientMessage(m_frame);
        result.elapsedMs = static_cast<double>(timer.nsecsElapsed()) / 1000000.0;
        result.ok = message.ok;
        result.type = message.type;
        result.name = message.name;
        result.to = message.to;
        result.text = message.text;
        result.errorCode = message.errorCode;
        result.errorText = message.errorText;
        result.sequence = m_sequence;

        const QPointer<ChatServer> guard(m_server);
        QMetaObject::invokeMethod(m_server, [guard, sessionId = m_sessionId, result] {
            if (guard)
                guard->handleParseResult(sessionId, result);
        }, Qt::QueuedConnection);
    }

private:
    ChatServer *m_server = nullptr;
    int m_sessionId = 0;
    quint64 m_sequence = 0;
    QByteArray m_frame;
};

ChatServer::ChatServer(const QString &logFilePath, QObject *parent)
    : QObject(parent)
    , m_server(new QTcpServer(this))
{
    if (!logFilePath.isEmpty())
        m_writer = std::make_unique<LogWriter>(logFilePath);
    m_pool.setMaxThreadCount(kPoolThreads);
    m_pool.setExpiryTimeout(30000);

    connect(m_server, &QTcpServer::newConnection,
            this, &ChatServer::onNewConnection);
    if (m_writer) {
        connect(m_writer.get(), &LogWriter::writeFailed,
                this, [this](const QString &message) {
                    logInfo(QStringLiteral("错误"), message);
                });
    }
}

ChatServer::~ChatServer()
{
    if (m_server && m_server->isListening())
        m_server->close();

    for (Session *session : m_sessions) {
        if (session->socket) {
            session->socket->disconnect(this);
            session->socket->abort();
            session->socket->deleteLater();
        }
        delete session;
    }
    m_sessions.clear();
    m_onlineUsers.clear();

    m_pool.clear();
    m_pool.waitForDone();

    if (m_writer) {
        m_writer->stopAndWait();
        m_writer.reset();
    }
}

QString ChatServer::logFilePath() const
{
    return m_writer ? m_writer->filePath() : QString();
}

void ChatServer::logInfo(const QString &category, const QString &detail)
{
    const QString line = QStringLiteral("[%1] [%2] %3")
                             .arg(Protocol::timeStamp(), category, detail);
    emit logMessage(line);
    if (m_writer)
        m_writer->enqueue(line);
}

bool ChatServer::start(quint16 port, QString *errorMessage)
{
    if (m_listening) {
        if (errorMessage)
            *errorMessage = QStringLiteral("服务器已经在运行。");
        return false;
    }

    purgeClosingSessions();
    if (!m_server->listen(QHostAddress::LocalHost, port)) {
        const QString message = m_server->errorString();
        if (errorMessage)
            *errorMessage = message;
        logInfo(QStringLiteral("错误"),
                QStringLiteral("无法监听 127.0.0.1:%1：%2").arg(port).arg(message));
        emit listeningChanged(false, 0);
        return false;
    }

    m_listening = true;
    m_port = m_server->serverPort();
    logInfo(QStringLiteral("监听"),
            QStringLiteral("服务器已启动，监听 127.0.0.1:%1；解析线程池 %2 线程，任务许可证 %3 个")
                .arg(m_port)
                .arg(kPoolThreads)
                .arg(m_taskBudget.available()));
    emit listeningChanged(true, m_port);
    emit statsChanged();
    return true;
}

void ChatServer::stop()
{
    if (!m_listening)
        return;

    m_listening = false;
    if (m_server->isListening())
        m_server->close();

    QJsonObject stopObject;
    stopObject.insert(QStringLiteral("type"), QStringLiteral("server_stop"));
    stopObject.insert(QStringLiteral("text"),
                      QStringLiteral("服务器已停止，本次连接即将关闭。"));
    stopObject.insert(QStringLiteral("ts"), Protocol::timeStamp());
    const QByteArray stopFrame = Protocol::encodeLine(stopObject);

    // 先统一标记 closing 并收集 socket，再逐个写入和断开。
    // QHash 遍历过程中不能触发 disconnected 回调，否则迭代器会失效，
    // 导致停止服务器时漏发 server_stop（多客户端测试实际踩到过这个问题）。
    QList<QPointer<QTcpSocket>> sockets;
    for (Session *session : m_sessions) {
        if (session->closing)
            continue;
        session->closing = true;
        session->joined = false;
        session->username.clear();
        session->frames.clear();
        if (session->socket)
            sockets.append(session->socket);
    }

    int notified = 0;
    for (const QPointer<QTcpSocket> &socket : sockets) {
        if (socket && socket->state() == QAbstractSocket::ConnectedState) {
            socket->write(stopFrame);
            socket->flush();
            ++notified;
        }
    }
    for (const QPointer<QTcpSocket> &socket : sockets) {
        if (socket && socket->state() != QAbstractSocket::UnconnectedState)
            socket->disconnectFromHost();
    }

    m_onlineUsers.clear();
    logInfo(QStringLiteral("停止"),
            QStringLiteral("服务器停止监听，已向 %1 个连接发送关闭通知，在线用户已清空")
                .arg(notified));
    emit onlineUsersChanged(m_onlineUsers);
    emit listeningChanged(false, 0);
    emit statsChanged();

    // 正常情况下客户端收到通知后会立即断开；留一个兜底定时器回收异常滞留的会话。
    QTimer::singleShot(1500, this, &ChatServer::purgeClosingSessions);
}

void ChatServer::purgeClosingSessions()
{
    const QList<int> ids = m_sessions.keys();
    for (int id : ids) {
        Session *session = m_sessions.value(id);
        if (!session || !session->closing)
            continue;
        if (session->socket
            && session->socket->state() != QAbstractSocket::UnconnectedState) {
            session->socket->disconnect(this);
            session->socket->abort();
        }
        if (session->socket)
            session->socket->deleteLater();
        m_sessions.remove(id);
        delete session;
    }
    emit statsChanged();
}

bool ChatServer::isListening() const
{
    return m_listening;
}

quint16 ChatServer::serverPort() const
{
    return m_port;
}

QStringList ChatServer::onlineUsers() const
{
    return m_onlineUsers;
}

int ChatServer::activeConnectionCount() const
{
    int count = 0;
    for (Session *session : m_sessions) {
        if (!session->closing && !session->shutdownRequested)
            ++count;
    }
    return count;
}

int ChatServer::pendingTaskCount() const
{
    return m_pendingTasks;
}

int ChatServer::processedMessageCount() const
{
    return m_processedMessages;
}

int ChatServer::activeThreadCount() const
{
    return m_pool.activeThreadCount();
}

int ChatServer::threadCount() const
{
    return kPoolThreads;
}

int ChatServer::budgetAvailable() const
{
    return m_taskBudget.available();
}

void ChatServer::onNewConnection()
{
    while (m_server->hasPendingConnections()) {
        QTcpSocket *socket = m_server->nextPendingConnection();
        if (!socket)
            continue;
        socket->setParent(this);

        if (activeConnectionCount() >= kMaxConnections) {
            socket->write(Protocol::encodeLine(
                Protocol::makeError(QStringLiteral("聊天室连接数已达上限，请稍后再试。"),
                                    QStringLiteral("server_full"))));
            socket->flush();
            socket->disconnectFromHost();
            socket->deleteLater();
            logInfo(QStringLiteral("警告"), QStringLiteral("连接数超过上限，拒绝新连接"));
            continue;
        }

        auto *session = new Session;
        session->id = ++m_nextSessionId;
        session->socket = socket;
        session->peer = QStringLiteral("%1:%2")
                            .arg(socket->peerAddress().toString())
                            .arg(socket->peerPort());
        m_sessions.insert(session->id, session);

        const int sessionId = session->id;
        connect(socket, &QTcpSocket::readyRead, this,
                [this, sessionId] { onReadyRead(sessionId); });
        connect(socket, &QTcpSocket::disconnected, this,
                [this, sessionId] { onDisconnected(sessionId); });
        connect(socket, &QTcpSocket::errorOccurred, this,
                [this, sessionId](QAbstractSocket::SocketError) { onSocketError(sessionId); });

        logInfo(QStringLiteral("连接"),
                QStringLiteral("#%1 已接受来自 %2 的连接").arg(sessionId).arg(session->peer));
    }
    emit statsChanged();
}

void ChatServer::onReadyRead(int sessionId)
{
    Session *session = m_sessions.value(sessionId);
    if (!session)
        return;
    if (session->closing || session->shutdownRequested) {
        session->socket->readAll();
        return;
    }

    session->buffer.append(session->socket->readAll());
    if (session->buffer.size() > kMaxBufferedBytes) {
        closeForProtocolError(sessionId, QStringLiteral("frame_too_large"),
                              QStringLiteral("单条数据过长，连接已断开。"));
        return;
    }

    QByteArray line;
    while (Protocol::takeLine(session->buffer, &line)) {
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        if (line.size() > Protocol::kMaxFrameBytes) {
            closeForProtocolError(sessionId, QStringLiteral("frame_too_large"),
                                  QStringLiteral("单条消息超过 64 KB，连接已断开。"));
            return;
        }
        if (session->frames.size() >= kMaxQueuedFrames) {
            closeForProtocolError(sessionId, QStringLiteral("queue_overflow"),
                                  QStringLiteral("发送过快，服务器队列已满，连接已断开。"));
            return;
        }
        Session::QueuedFrame frame;
        frame.sequence = session->nextInputSequence++;
        frame.bytes = line;
        session->frames.enqueue(frame);
    }
    dispatchFrames(sessionId);
}

void ChatServer::onSocketError(int sessionId)
{
    Session *session = m_sessions.value(sessionId);
    if (!session || !session->socket)
        return;
    session->lastError = session->socket->errorString();
}

void ChatServer::onDisconnected(int sessionId)
{
    Session *session = m_sessions.take(sessionId);
    if (!session)
        return;

    if (session->socket) {
        session->socket->disconnect(this);
        session->socket->deleteLater();
    }

    if (!session->closing && session->joined) {
        removeUserAndNotify(session, true,
                            session->lastError.isEmpty()
                                ? QStringLiteral("连接被远端关闭")
                                : session->lastError);
    } else if (!session->closing && !session->joined) {
        logInfo(QStringLiteral("会话"),
                QStringLiteral("#%1 在加入聊天室前关闭了连接").arg(sessionId));
    }

    delete session;
    emit statsChanged();
}

void ChatServer::removeUserAndNotify(Session *session, bool abnormal,
                                     const QString &reasonText)
{
    const QString name = session->username;
    const int sessionId = session->id;
    session->joined = false;
    session->username.clear();
    m_onlineUsers.removeAll(name);

    logInfo(abnormal ? QStringLiteral("异常") : QStringLiteral("退出"),
            QStringLiteral("%1（#%2）%3，已清理会话并广播用户列表，剩余 %4 人%5")
                .arg(name)
                .arg(sessionId)
                .arg(abnormal ? QStringLiteral("的连接异常断开") : QStringLiteral("退出聊天室"))
                .arg(m_onlineUsers.size())
                .arg(reasonText.isEmpty()
                         ? QString()
                         : QStringLiteral("（%1）").arg(reasonText)));

    broadcastUserList();
    broadcastSystem(abnormal
                        ? QStringLiteral("%1 已断开连接").arg(name)
                        : QStringLiteral("%1 已退出聊天室").arg(name),
                    QStringLiteral("leave"));
    emit onlineUsersChanged(m_onlineUsers);
    emit statsChanged();
}

void ChatServer::dispatchFrames(int sessionId)
{
    Session *session = m_sessions.value(sessionId);
    if (!session || session->frames.isEmpty() || session->closing
        || session->shutdownRequested) {
        return;
    }

    while (!session->frames.isEmpty()) {
        if (!m_taskBudget.tryAcquire(1)) {
            if (!session->retryScheduled) {
                session->retryScheduled = true;
                QTimer::singleShot(20, this, [this, sessionId] {
                    if (Session *pending = m_sessions.value(sessionId)) {
                        pending->retryScheduled = false;
                        dispatchFrames(sessionId);
                    }
                });
            }
            emit statsChanged();
            return;
        }

        const Session::QueuedFrame frame = session->frames.dequeue();
        ++m_pendingTasks;
        auto *task = new ParseTask(this, sessionId, frame.sequence, frame.bytes);
        m_pool.start(task);
    }
    emit statsChanged();
}

void ChatServer::handleParseResult(int sessionId, const ParseResult &result)
{
    Session *session = m_sessions.value(sessionId);

    m_taskBudget.release(1);
    m_pendingTasks = qMax(0, m_pendingTasks - 1);

    if (!session) {
        emit statsChanged();
        return;
    }

    if (session->closing || session->shutdownRequested) {
        emit statsChanged();
        return;
    }

    // 线程池中的任务可能乱序完成；按会话内序号重新排序，保证 join/chat/leave
    // 的语义顺序与客户端发送顺序一致。
    if (result.sequence >= session->nextApplySequence)
        session->outOfOrderResults.insert(result.sequence, result);

    while (true) {
        // applyLeave() 可能在 disconnectFromHost() 中同步触发 onDisconnected()
        // 并删除 Session，因此每一轮都从 m_sessions 重新取指针，不能跨回调持有。
        Session *currentSession = m_sessions.value(sessionId);
        if (!currentSession || currentSession->closing || currentSession->shutdownRequested)
            break;
        const auto current = currentSession->outOfOrderResults.find(
            currentSession->nextApplySequence);
        if (current == currentSession->outOfOrderResults.end())
            break;
        const ParseResult ordered = current.value();
        currentSession->outOfOrderResults.erase(current);
        ++currentSession->nextApplySequence;
        applyParseResult(sessionId, ordered);
    }

    dispatchFrames(sessionId);
    emit statsChanged();
}

void ChatServer::applyParseResult(int sessionId, const ParseResult &result)
{
    Session *session = m_sessions.value(sessionId);
    if (!session || session->closing || session->shutdownRequested)
        return;

    ++m_processedMessages;

    if (!result.ok) {
        logInfo(QStringLiteral("解析"),
                QStringLiteral("#%1 解析失败（%2），工作线程 %3，耗时 %4 ms")
                    .arg(sessionId)
                    .arg(result.errorCode)
                    .arg(result.worker)
                    .arg(result.elapsedMs, 0, 'f', 2));
        sendError(sessionId, result.errorText, result.errorCode);
        return;
    }

    logInfo(QStringLiteral("解析"),
            QStringLiteral("#%1 %2 · %3 · 工作线程 %4 · 耗时 %5 ms")
                .arg(QStringLiteral("%1").arg(sessionId))
                .arg(sessionLabel(session))
                .arg(result.type)
                .arg(result.worker)
                .arg(result.elapsedMs, 0, 'f', 2));

    if (result.type == QStringLiteral("join")) {
        applyJoin(sessionId, result.name);
    } else if (result.type == QStringLiteral("chat")) {
        applyChat(sessionId, result.text);
    } else if (result.type == QStringLiteral("private")) {
        applyPrivate(sessionId, result.to, result.text);
    } else if (result.type == QStringLiteral("leave")) {
        applyLeave(sessionId);
    }
}

void ChatServer::applyJoin(int sessionId, const QString &name)
{
    Session *session = m_sessions.value(sessionId);
    if (!session || session->closing)
        return;

    if (session->joined) {
        sendError(sessionId, QStringLiteral("当前连接已经加入聊天室，不能重复加入。"),
                  QStringLiteral("already_joined"));
        return;
    }

    for (const QString &online : m_onlineUsers) {
        if (online.compare(name, Qt::CaseInsensitive) == 0) {
            sendError(sessionId,
                      QStringLiteral("昵称“%1”已被占用，请更换后重新连接。").arg(name),
                      QStringLiteral("name_taken"));
            logInfo(QStringLiteral("警告"),
                    QStringLiteral("#%1 尝试使用已被占用的昵称“%2”").arg(sessionId).arg(name));
            return;
        }
    }

    session->username = name;
    session->joined = true;
    m_onlineUsers.append(name);

    sendJson(sessionId, Protocol::makeWelcome(name, m_onlineUsers));
    broadcastUserList(sessionId);
    broadcastSystem(QStringLiteral("欢迎 %1 加入聊天室，当前在线 %2 人")
                        .arg(name)
                        .arg(m_onlineUsers.size()),
                    QStringLiteral("join"));

    logInfo(QStringLiteral("加入"),
            QStringLiteral("用户 %1（#%2）上线，当前在线 %3 人：%4")
                .arg(name)
                .arg(sessionId)
                .arg(m_onlineUsers.size())
                .arg(m_onlineUsers.join(QStringLiteral("、"))));
    emit onlineUsersChanged(m_onlineUsers);
}

void ChatServer::applyChat(int sessionId, const QString &text)
{
    Session *session = m_sessions.value(sessionId);
    if (!session || session->closing)
        return;
    if (!session->joined) {
        sendError(sessionId, QStringLiteral("请先加入聊天室，再发送消息。"),
                  QStringLiteral("not_joined"));
        return;
    }

    const quint64 sequence = nextSequence();
    QJsonObject object;
    object.insert(QStringLiteral("type"), QStringLiteral("chat"));
    object.insert(QStringLiteral("from"), session->username);
    object.insert(QStringLiteral("text"), text);
    object.insert(QStringLiteral("ts"), Protocol::timeStamp());
    object.insert(QStringLiteral("seq"), QJsonValue(static_cast<qint64>(sequence)));

    const int delivered = broadcastFrame(object);
    logInfo(QStringLiteral("广播"),
            QStringLiteral("第 %1 号消息 %2 广播“%3”，送达 %4 个在线会话")
                .arg(sequence)
                .arg(session->username, quoteForLog(text))
                .arg(delivered));
}

void ChatServer::applyPrivate(int sessionId, const QString &to, const QString &text)
{
    Session *sender = m_sessions.value(sessionId);
    if (!sender || sender->closing)
        return;
    if (!sender->joined) {
        sendError(sessionId, QStringLiteral("请先加入聊天室，再发送私聊消息。"),
                  QStringLiteral("not_joined"));
        return;
    }

    Session *recipient = nullptr;
    for (Session *session : m_sessions) {
        if (session->joined && !session->closing
            && session->username.compare(to, Qt::CaseInsensitive) == 0) {
            recipient = session;
            break;
        }
    }

    if (!recipient) {
        sendError(sessionId,
                  QStringLiteral("用户“%1”当前不在线，私聊消息未发送。").arg(to),
                  QStringLiteral("user_not_found"));
        return;
    }
    if (recipient == sender) {
        sendError(sessionId, QStringLiteral("不能给自己发送私聊消息。"),
                  QStringLiteral("private_to_self"));
        return;
    }

    const quint64 sequence = nextSequence();
    QJsonObject object;
    object.insert(QStringLiteral("type"), QStringLiteral("private"));
    object.insert(QStringLiteral("from"), sender->username);
    object.insert(QStringLiteral("to"), recipient->username);
    object.insert(QStringLiteral("text"), text);
    object.insert(QStringLiteral("ts"), Protocol::timeStamp());
    object.insert(QStringLiteral("seq"), QJsonValue(static_cast<qint64>(sequence)));

    sendJson(sessionId, object);
    sendJson(recipient->id, object);

    logInfo(QStringLiteral("私聊"),
            QStringLiteral("第 %1 号私聊 %2 → %3 “%4”，已转发给发送者与收件人")
                .arg(sequence)
                .arg(sender->username, recipient->username, quoteForLog(text)));
}

void ChatServer::applyLeave(int sessionId)
{
    Session *session = m_sessions.value(sessionId);
    if (!session || session->closing)
        return;

    session->closing = true;
    const QString name = session->username;
    if (!session->joined || name.isEmpty()) {
        sendJson(sessionId, QJsonObject{{QStringLiteral("type"), QStringLiteral("left")}});
        session->socket->flush();
        session->socket->disconnectFromHost();
        return;
    }

    session->joined = false;
    session->username.clear();
    session->frames.clear();
    m_onlineUsers.removeAll(name);

    sendJson(sessionId, QJsonObject{{QStringLiteral("type"), QStringLiteral("left")}});
    broadcastUserList();
    broadcastSystem(QStringLiteral("%1 已退出聊天室").arg(name), QStringLiteral("leave"));
    logInfo(QStringLiteral("退出"),
            QStringLiteral("%1（#%2）主动退出，剩余 %3 人：%4")
                .arg(name)
                .arg(sessionId)
                .arg(m_onlineUsers.size())
                .arg(m_onlineUsers.isEmpty()
                         ? QStringLiteral("无")
                         : m_onlineUsers.join(QStringLiteral("、"))));
    emit onlineUsersChanged(m_onlineUsers);
    emit statsChanged();

    session->socket->flush();
    session->socket->disconnectFromHost();
}

QString ChatServer::sessionLabel(const Session *session) const
{
    if (!session)
        return QStringLiteral("未知会话");
    if (!session->username.isEmpty())
        return session->username;
    return QStringLiteral("未加入");
}

QString ChatServer::quoteForLog(const QString &text, int limit) const
{
    QString result = text;
    result.replace(QLatin1Char('\n'), QLatin1Char(' '));
    if (result.size() > limit)
        result = result.left(limit) + QStringLiteral("…");
    return result;
}

bool ChatServer::sendJson(int sessionId, const QJsonObject &object)
{
    Session *session = m_sessions.value(sessionId);
    if (!session || !session->socket)
        return false;
    if (session->socket->state() != QAbstractSocket::ConnectedState)
        return false;
    const QByteArray frame = Protocol::encodeLine(object);
    return session->socket->write(frame) == frame.size();
}

void ChatServer::sendError(int sessionId, const QString &text, const QString &code)
{
    if (!sendJson(sessionId, Protocol::makeError(text, code)))
        return;

    // 与用户输入有关的错误也写入服务端日志，方便对照客户端提示检查。
    logInfo(QStringLiteral("警告"),
            QStringLiteral("#%1 返回错误（%2）：%3").arg(sessionId).arg(code, text));
}

int ChatServer::broadcastFrame(const QJsonObject &object, int excludedSessionId)
{
    const QByteArray frame = Protocol::encodeLine(object);
    int delivered = 0;
    for (Session *session : m_sessions) {
        if (!session->joined || session->closing
            || session->shutdownRequested || session->id == excludedSessionId) {
            continue;
        }
        if (session->socket
            && session->socket->state() == QAbstractSocket::ConnectedState
            && session->socket->write(frame) == frame.size()) {
            ++delivered;
        }
    }
    return delivered;
}

int ChatServer::broadcastSystem(const QString &text, const QString &kind)
{
    return broadcastFrame(Protocol::makeSystem(text, nextSequence(), kind));
}

int ChatServer::broadcastUserList(int excludedSessionId)
{
    return broadcastFrame(Protocol::makeUserList(m_onlineUsers), excludedSessionId);
}

void ChatServer::closeForProtocolError(int sessionId, const QString &errorCode,
                                       const QString &errorText)
{
    Session *session = m_sessions.value(sessionId);
    if (!session || session->closing)
        return;
    logInfo(QStringLiteral("警告"),
            QStringLiteral("#%1 协议错误（%2）：%3，主动断开该连接")
                .arg(sessionId).arg(errorCode, errorText));
    session->shutdownRequested = true;
    session->frames.clear();
    session->buffer.clear();
    sendError(sessionId, errorText, errorCode);
    if (session->socket) {
        session->socket->flush();
        session->socket->disconnectFromHost();
    }
}

quint64 ChatServer::nextSequence()
{
    return m_nextSequence++;
}
