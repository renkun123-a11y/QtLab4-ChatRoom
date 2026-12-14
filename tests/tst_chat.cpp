#include "chatserver.h"
#include "protocol.h"

#include <QtTest>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSet>
#include <QTcpSocket>
#include <QThread>

#include <functional>

namespace {

QStringList usersOf(const QJsonObject &object)
{
    QStringList users;
    const QJsonArray array = object.value(QStringLiteral("users")).toArray();
    for (const QJsonValue &value : array)
        users.append(value.toString());
    return users;
}

void pumpEvents(int milliseconds = 80)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < milliseconds) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(2);
    }
}

} // namespace

class TestClient : public QObject
{
    Q_OBJECT

public:
    explicit TestClient(QObject *parent = nullptr)
        : QObject(parent)
    {
        connect(&socket, &QTcpSocket::readyRead,
                this, &TestClient::onReadyRead);
    }

    ~TestClient() override
    {
        socket.abort();
    }

    QTcpSocket socket;
    QByteArray buffer;
    QList<QJsonObject> inbox;

    void send(const QJsonObject &object)
    {
        socket.write(Protocol::encodeLine(object));
    }

    void sendRaw(const QByteArray &bytes)
    {
        socket.write(bytes);
    }

    bool connectSocket(quint16 port, int timeoutMs = 3000)
    {
        socket.connectToHost(QHostAddress::LocalHost, port);
        return socket.waitForConnected(timeoutMs);
    }

    bool join(quint16 port, const QString &name, int timeoutMs = 3000)
    {
        if (!connectSocket(port, timeoutMs))
            return false;
        socket.write(Protocol::encodeLine(
            QJsonObject{{QStringLiteral("type"), QStringLiteral("join")},
                        {QStringLiteral("name"), name}}));
        return waitFor([this] {
            return !ofType(QStringLiteral("welcome")).isEmpty();
        }, timeoutMs);
    }

    bool waitFor(const std::function<bool()> &predicate, int timeoutMs = 3000)
    {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < timeoutMs) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            if (predicate())
                return true;
            QThread::msleep(2);
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        return predicate();
    }

    QList<QJsonObject> ofType(const QString &type) const
    {
        QList<QJsonObject> result;
        for (const QJsonObject &object : inbox) {
            if (object.value(QStringLiteral("type")).toString() == type)
                result.append(object);
        }
        return result;
    }

    int countType(const QString &type) const
    {
        return ofType(type).size();
    }

    QJsonObject lastOfType(const QString &type) const
    {
        const QList<QJsonObject> objects = ofType(type);
        return objects.isEmpty() ? QJsonObject() : objects.last();
    }

    bool waitForType(const QString &type, int timeoutMs = 3000)
    {
        return waitFor([this, type] { return countType(type) > 0; }, timeoutMs);
    }

    bool waitForUserList(const QStringList &expected, int timeoutMs = 3000)
    {
        return waitFor([this, expected] {
            const QList<QJsonObject> lists = ofType(QStringLiteral("userlist"));
            return !lists.isEmpty() && usersOf(lists.last()) == expected;
        }, timeoutMs);
    }

    bool waitForSystemContaining(const QString &needle, int timeoutMs = 3000)
    {
        return waitFor([this, needle] {
            const QList<QJsonObject> systems = ofType(QStringLiteral("system"));
            for (const QJsonObject &system : systems) {
                if (system.value(QStringLiteral("text")).toString().contains(needle))
                    return true;
            }
            return false;
        }, timeoutMs);
    }

private slots:
    void onReadyRead()
    {
        buffer.append(socket.readAll());
        QByteArray line;
        while (Protocol::takeLine(buffer, &line)) {
            if (line.trimmed().isEmpty())
                continue;
            QJsonObject object;
            QString error;
            if (Protocol::decodeLine(line, &object, &error))
                inbox.append(object);
        }
    }
};

class ChatTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        qInfo() << "ChatTests: starting local ChatServer on an ephemeral port";
    }

    void init()
    {
        m_server = new ChatServer(QString(), this);
        QString error;
        QVERIFY2(m_server->start(0, &error), qPrintable(error));
        m_port = m_server->serverPort();
        QVERIFY(m_port > 0);
    }

    void cleanup()
    {
        delete m_server;
        m_server = nullptr;
        QCoreApplication::processEvents();
    }

    void protocolValidatesFrames()
    {
        using namespace Protocol;
        QVERIFY(isValidName(QStringLiteral("小林")));
        QVERIFY(isValidName(QStringLiteral("Alice_01")));
        QVERIFY(!isValidName(QStringLiteral("a")));
        QVERIFY(!isValidName(QStringLiteral(" 小林")));
        QVERIFY(!isValidName(QStringLiteral("系统")));
        QVERIFY(!isValidName(QStringLiteral("all space")));
        QVERIFY(!isValidName(QString(17, QLatin1Char('a'))));

        QCOMPARE(normalizeText(QStringLiteral("  a\r\nb\nc  ")),
                 QStringLiteral("a b c"));

        ClientMessage chat = parseClientMessage(
            QByteArrayLiteral("{\"type\":\"chat\",\"text\":\" 你好 \n 世界 \"}"));
        QVERIFY(chat.ok);
        QCOMPARE(chat.type, QStringLiteral("chat"));
        QCOMPARE(chat.text, QStringLiteral("你好 世界"));

        QVERIFY(!parseClientMessage(QByteArrayLiteral("not json")).ok);
        QCOMPARE(parseClientMessage(QByteArrayLiteral("not json")).errorCode,
                 QStringLiteral("invalid_json"));
        QVERIFY(!parseClientMessage(QByteArrayLiteral("{\"type\":\"unknown\"}")).ok);
        QCOMPARE(parseClientMessage(QByteArrayLiteral(
                     "{\"type\":\"chat\",\"text\":\"\"}")).errorCode,
                 QStringLiteral("empty_text"));

        QJsonObject longChat{{QStringLiteral("type"), QStringLiteral("chat")},
                             {QStringLiteral("text"), QString(kMaxMessageChars + 1, QLatin1Char('x'))}};
        QCOMPARE(parseClientMessage(QJsonDocument(longChat).toJson(QJsonDocument::Compact)).errorCode,
                 QStringLiteral("text_too_long"));

        QByteArray frames = Protocol::encodeLine(
            QJsonObject{{QStringLiteral("type"), QStringLiteral("chat")},
                        {QStringLiteral("text"), QStringLiteral("第一行")}});
        frames += Protocol::encodeLine(
            QJsonObject{{QStringLiteral("type"), QStringLiteral("chat")},
                        {QStringLiteral("text"), QStringLiteral("第二行")}});
        QByteArray line;
        QVERIFY(Protocol::takeLine(frames, &line));
        QCOMPARE(parseClientMessage(line).text, QStringLiteral("第一行"));
        QVERIFY(Protocol::takeLine(frames, &line));
        QCOMPARE(parseClientMessage(line).text, QStringLiteral("第二行"));
        QVERIFY(!Protocol::takeLine(frames, &line));
    }

    void invalidJsonReturnsErrorAndConnectionKeepsWorking()
    {
        TestClient client;
        QVERIFY(client.join(m_port, QStringLiteral("小林")));
        client.inbox.clear();

        client.sendRaw("this-is-not-json\n");
        QVERIFY(client.waitForType(QStringLiteral("error")));
        QCOMPARE(client.lastOfType(QStringLiteral("error")).value(QStringLiteral("code")).toString(),
                 QStringLiteral("invalid_json"));
        QCOMPARE(client.lastOfType(QStringLiteral("error")).value(QStringLiteral("text")).toString().isEmpty(),
                 false);
        QCOMPARE(m_server->onlineUsers().size(), 1);

        client.inbox.clear();
        client.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("chat")},
                                {QStringLiteral("text"), QStringLiteral("仍可发送")}});
        QVERIFY(client.waitForType(QStringLiteral("chat")));
        QCOMPARE(client.lastOfType(QStringLiteral("chat")).value(QStringLiteral("text")).toString(),
                 QStringLiteral("仍可发送"));
    }

    void threeClientsJoinAndBroadcastExactlyOnce()
    {
        TestClient alice;
        TestClient bob;
        TestClient carol;
        QVERIFY(alice.join(m_port, QStringLiteral("小林")));
        QVERIFY(bob.join(m_port, QStringLiteral("小陈")));
        QVERIFY(carol.join(m_port, QStringLiteral("小周")));

        const QStringList allUsers = {QStringLiteral("小林"), QStringLiteral("小陈"), QStringLiteral("小周")};
        QCOMPARE(usersOf(alice.lastOfType(QStringLiteral("welcome"))),
                 QStringList{QStringLiteral("小林")});
        QCOMPARE(usersOf(bob.lastOfType(QStringLiteral("welcome"))),
                 (QStringList{QStringLiteral("小林"), QStringLiteral("小陈")}));
        QCOMPARE(usersOf(carol.lastOfType(QStringLiteral("welcome"))), allUsers);
        QVERIFY(alice.waitForUserList(allUsers));
        QVERIFY(bob.waitForUserList(allUsers));
        QCOMPARE(m_server->onlineUsers(), allUsers);

        alice.inbox.clear();
        bob.inbox.clear();
        carol.inbox.clear();
        alice.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("chat")},
                               {QStringLiteral("text"), QStringLiteral("大家好，我是小林")}});

        QVERIFY(alice.waitFor([this, &alice, &bob, &carol] {
            return alice.countType(QStringLiteral("chat")) == 1
                && bob.countType(QStringLiteral("chat")) == 1
                && carol.countType(QStringLiteral("chat")) == 1;
        }));
        pumpEvents(120);
        QCOMPARE(alice.countType(QStringLiteral("chat")), 1);
        QCOMPARE(bob.countType(QStringLiteral("chat")), 1);
        QCOMPARE(carol.countType(QStringLiteral("chat")), 1);
        for (TestClient *client : {&alice, &bob, &carol}) {
            const QJsonObject chat = client->lastOfType(QStringLiteral("chat"));
            QCOMPARE(chat.value(QStringLiteral("from")).toString(), QStringLiteral("小林"));
            QCOMPARE(chat.value(QStringLiteral("text")).toString(), QStringLiteral("大家好，我是小林"));
            QVERIFY(chat.value(QStringLiteral("seq")).toVariant().toLongLong() > 0);
        }
    }

    void privateMessageReachesOnlySenderAndRecipient()
    {
        TestClient alice;
        TestClient bob;
        TestClient carol;
        QVERIFY(alice.join(m_port, QStringLiteral("小林")));
        QVERIFY(bob.join(m_port, QStringLiteral("小陈")));
        QVERIFY(carol.join(m_port, QStringLiteral("小周")));
        alice.inbox.clear();
        bob.inbox.clear();
        carol.inbox.clear();

        bob.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("private")},
                             {QStringLiteral("to"), QStringLiteral("小周")},
                             {QStringLiteral("text"), QStringLiteral("只告诉小周")}});
        QVERIFY(bob.waitForType(QStringLiteral("private")));
        QVERIFY(carol.waitForType(QStringLiteral("private")));
        pumpEvents(150);
        QCOMPARE(alice.countType(QStringLiteral("private")), 0);
        QCOMPARE(bob.countType(QStringLiteral("private")), 1);
        QCOMPARE(carol.countType(QStringLiteral("private")), 1);

        const QJsonObject senderCopy = bob.lastOfType(QStringLiteral("private"));
        const QJsonObject recipientCopy = carol.lastOfType(QStringLiteral("private"));
        QCOMPARE(senderCopy.value(QStringLiteral("from")).toString(), QStringLiteral("小陈"));
        QCOMPARE(senderCopy.value(QStringLiteral("to")).toString(), QStringLiteral("小周"));
        QCOMPARE(recipientCopy.value(QStringLiteral("text")).toString(), QStringLiteral("只告诉小周"));
        QCOMPARE(recipientCopy.value(QStringLiteral("seq")).toVariant().toLongLong(),
                 senderCopy.value(QStringLiteral("seq")).toVariant().toLongLong());

        bob.inbox.clear();
        bob.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("private")},
                             {QStringLiteral("to"), QStringLiteral("不存在")},
                             {QStringLiteral("text"), QStringLiteral("发不出去")}});
        QVERIFY(bob.waitForType(QStringLiteral("error")));
        QCOMPARE(bob.lastOfType(QStringLiteral("error")).value(QStringLiteral("code")).toString(),
                 QStringLiteral("user_not_found"));

        bob.inbox.clear();
        bob.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("private")},
                             {QStringLiteral("to"), QStringLiteral("小陈")},
                             {QStringLiteral("text"), QStringLiteral("自己")}});
        QVERIFY(bob.waitForType(QStringLiteral("error")));
        QCOMPARE(bob.lastOfType(QStringLiteral("error")).value(QStringLiteral("code")).toString(),
                 QStringLiteral("private_to_self"));
        QCOMPARE(alice.countType(QStringLiteral("private")), 0);
    }

    void normalLeaveBroadcastsUserList()
    {
        TestClient alice;
        TestClient bob;
        TestClient carol;
        QVERIFY(alice.join(m_port, QStringLiteral("小林")));
        QVERIFY(bob.join(m_port, QStringLiteral("小陈")));
        QVERIFY(carol.join(m_port, QStringLiteral("小周")));
        QVERIFY(alice.waitForUserList({QStringLiteral("小林"), QStringLiteral("小陈"), QStringLiteral("小周")}));
        alice.inbox.clear();
        bob.inbox.clear();
        carol.inbox.clear();

        bob.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("leave")}});
        QVERIFY(bob.waitForType(QStringLiteral("left")));
        QVERIFY(alice.waitForUserList({QStringLiteral("小林"), QStringLiteral("小周")}));
        QVERIFY(carol.waitForUserList({QStringLiteral("小林"), QStringLiteral("小周")}));
        QVERIFY(alice.waitForSystemContaining(QStringLiteral("小陈 已退出聊天室")));
        QVERIFY(carol.waitForSystemContaining(QStringLiteral("小陈 已退出聊天室")));
        QCOMPARE(m_server->onlineUsers(),
                 QStringList({QStringLiteral("小林"), QStringLiteral("小周")}));
        QVERIFY(m_server->isListening());
        QVERIFY(bob.waitFor([&bob] {
            return bob.socket.state() == QAbstractSocket::UnconnectedState;
        }));
    }

    void abruptDisconnectKeepsServerAliveAndReusable()
    {
        TestClient alice;
        TestClient bob;
        TestClient carol;
        QVERIFY(alice.join(m_port, QStringLiteral("小林")));
        QVERIFY(bob.join(m_port, QStringLiteral("小陈")));
        QVERIFY(carol.join(m_port, QStringLiteral("小周")));
        QVERIFY(alice.waitForUserList({QStringLiteral("小林"), QStringLiteral("小陈"), QStringLiteral("小周")}));
        alice.inbox.clear();
        carol.inbox.clear();

        bob.socket.abort();
        QVERIFY(alice.waitForUserList({QStringLiteral("小林"), QStringLiteral("小周")}));
        QVERIFY(carol.waitForUserList({QStringLiteral("小林"), QStringLiteral("小周")}));
        QVERIFY(alice.waitForSystemContaining(QStringLiteral("小陈 已断开连接")));
        QCOMPARE(m_server->onlineUsers(),
                 QStringList({QStringLiteral("小林"), QStringLiteral("小周")}));
        QVERIFY(m_server->isListening());

        TestClient dave;
        QVERIFY(dave.join(m_port, QStringLiteral("小何")));
        QVERIFY(alice.waitForUserList({QStringLiteral("小林"), QStringLiteral("小周"), QStringLiteral("小何")}));
        QCOMPARE(m_server->onlineUsers().size(), 3);
        QCOMPARE(m_server->activeConnectionCount(), 3);
    }

    void duplicateNicknameIsRejectedWithoutChangingUserList()
    {
        TestClient alice;
        QVERIFY(alice.join(m_port, QStringLiteral("小林")));
        alice.inbox.clear();

        TestClient duplicated;
        QVERIFY(duplicated.connectSocket(m_port));
        duplicated.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("join")},
                                    {QStringLiteral("name"), QStringLiteral("小林")}});
        QVERIFY(duplicated.waitForType(QStringLiteral("error")));
        QCOMPARE(duplicated.lastOfType(QStringLiteral("error")).value(QStringLiteral("code")).toString(),
                 QStringLiteral("name_taken"));
        QCOMPARE(m_server->onlineUsers(), QStringList{QStringLiteral("小林")});
        pumpEvents(100);
        QCOMPARE(alice.countType(QStringLiteral("userlist")), 0);

        // 同一个连接可以用新昵称继续加入，服务器没有因为一次失败的 join 而崩溃。
        duplicated.inbox.clear();
        duplicated.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("join")},
                                    {QStringLiteral("name"), QStringLiteral("新昵称")}});
        QVERIFY(duplicated.waitForType(QStringLiteral("welcome")));
        QCOMPARE(m_server->onlineUsers(),
                 QStringList({QStringLiteral("小林"), QStringLiteral("新昵称")}));
    }

    void rapidMessagesAreDeliveredOnceWithoutLoss()
    {
        TestClient alice;
        TestClient bob;
        TestClient carol;
        QVERIFY(alice.join(m_port, QStringLiteral("小林")));
        QVERIFY(bob.join(m_port, QStringLiteral("小陈")));
        QVERIFY(carol.join(m_port, QStringLiteral("小周")));
        QVERIFY(alice.waitForUserList({QStringLiteral("小林"), QStringLiteral("小陈"), QStringLiteral("小周")}));
        QVERIFY(bob.waitForUserList({QStringLiteral("小林"), QStringLiteral("小陈"), QStringLiteral("小周")}));
        QCOMPARE(usersOf(carol.lastOfType(QStringLiteral("welcome"))),
                 (QStringList{QStringLiteral("小林"), QStringLiteral("小陈"), QStringLiteral("小周")}));
        alice.inbox.clear();
        bob.inbox.clear();
        carol.inbox.clear();

        constexpr int kPerClient = 40;
        QMap<QString, QStringList> expectedTexts;
        for (int index = 0; index < kPerClient; ++index) {
            for (auto [client, name] : {std::pair<TestClient *, QString>{&alice, QStringLiteral("小林")},
                                        {&bob, QStringLiteral("小陈")},
                                        {&carol, QStringLiteral("小周")}}) {
                const QString text = QStringLiteral("并发消息-%1-%2")
                                         .arg(name)
                                         .arg(index + 1, 2, 10, QLatin1Char('0'));
                expectedTexts[name].append(text);
                client->send(QJsonObject{{QStringLiteral("type"), QStringLiteral("chat")},
                                         {QStringLiteral("text"), text}});
            }
        }

        const int expectedTotal = kPerClient * 3;
        QVERIFY2(alice.waitFor([&] {
            return alice.countType(QStringLiteral("chat")) == expectedTotal
                && bob.countType(QStringLiteral("chat")) == expectedTotal
                && carol.countType(QStringLiteral("chat")) == expectedTotal;
        }, 20000), "120 条广播消息未在 20 秒内全部送达");
        pumpEvents(150);

        QSet<qint64> sequences;
        QSet<QString> texts;
        for (const TestClient *client : {&alice, &bob, &carol}) {
            QCOMPARE(client->countType(QStringLiteral("chat")), expectedTotal);
            for (const QJsonObject &object : client->ofType(QStringLiteral("chat"))) {
                const qint64 seq = object.value(QStringLiteral("seq")).toVariant().toLongLong();
                QVERIFY(seq > 0);
                sequences.insert(seq);
                texts.insert(object.value(QStringLiteral("text")).toString());
            }
        }
        QCOMPARE(sequences.size(), expectedTotal);
        QCOMPARE(texts.size(), expectedTotal);

        // 每个发送者自己的消息顺序必须保持不变。
        for (const QString &name : {QStringLiteral("小林"), QStringLiteral("小陈"), QStringLiteral("小周")}) {
            QStringList receivedForSender;
            for (const QJsonObject &object : alice.ofType(QStringLiteral("chat"))) {
                if (object.value(QStringLiteral("from")).toString() == name)
                    receivedForSender.append(object.value(QStringLiteral("text")).toString());
            }
            QCOMPARE(receivedForSender, expectedTexts.value(name));
        }
    }

    void serverStopNotifiesClientsAndAllowsReconnect()
    {
        TestClient alice;
        TestClient bob;
        QVERIFY(alice.join(m_port, QStringLiteral("小林")));
        QVERIFY(bob.join(m_port, QStringLiteral("小陈")));
        QVERIFY(alice.waitForUserList({QStringLiteral("小林"), QStringLiteral("小陈")}));
        alice.inbox.clear();
        bob.inbox.clear();

        const quint16 stoppedPort = m_port;
        m_server->stop();
        QVERIFY(alice.waitForType(QStringLiteral("server_stop")));
        QVERIFY(bob.waitForType(QStringLiteral("server_stop")));
        QVERIFY(!m_server->isListening());
        QCOMPARE(m_server->onlineUsers(), QStringList());
        QVERIFY(alice.waitFor([&alice] {
            return alice.socket.state() == QAbstractSocket::UnconnectedState;
        }));
        QVERIFY(bob.waitFor([&bob] {
            return bob.socket.state() == QAbstractSocket::UnconnectedState;
        }));

        QTcpSocket refused;
        refused.connectToHost(QHostAddress::LocalHost, stoppedPort);
        QVERIFY(!refused.waitForConnected(1000));

        QString error;
        QVERIFY2(m_server->start(stoppedPort, &error), qPrintable(error));
        TestClient carol;
        QVERIFY(carol.join(stoppedPort, QStringLiteral("小周")));
        QVERIFY(carol.waitForType(QStringLiteral("welcome")));
        QCOMPARE(m_server->onlineUsers(), QStringList{QStringLiteral("小周")});
        QVERIFY(m_server->isListening());
    }

    void threadPoolAndSemaphoreMetricsAreBounded()
    {
        QCOMPARE(m_server->threadCount(), 4);
        QVERIFY(m_server->budgetAvailable() > 0);
        QVERIFY(m_server->budgetAvailable() <= 128);
        QCOMPARE(m_server->pendingTaskCount(), 0);
        TestClient client;
        QVERIFY(client.join(m_port, QStringLiteral("小林")));
        QVERIFY(client.waitForType(QStringLiteral("welcome")));
        QVERIFY(client.waitForType(QStringLiteral("system")));
        QVERIFY(m_server->processedMessageCount() >= 1);
        QVERIFY(m_server->pendingTaskCount() >= 0);
    }

private:
    ChatServer *m_server = nullptr;
    quint16 m_port = 0;
};

QTEST_GUILESS_MAIN(ChatTests)

#include "tst_chat.moc"
