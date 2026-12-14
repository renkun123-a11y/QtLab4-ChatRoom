#include "clientwindow.h"

#include "appinfo.h"
#include "chatview.h"
#include "protocol.h"
#include "userlistwidget.h"

#include <QCloseEvent>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyle>
#include <QStatusBar>
#include <QTcpSocket>
#include <QTimer>
#include <QVBoxLayout>

ClientWindow::ClientWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowIcon(QIcon(QStringLiteral(":/icons/app-client.png")));
    setWindowTitle(AppInfo::clientWindowTitle());
    resize(920, 736);
    setMinimumSize(470, 560);

    buildUi();

    m_socket = new QTcpSocket(this);
    m_connectTimer = new QTimer(this);
    m_connectTimer->setSingleShot(true);
    m_leaveTimer = new QTimer(this);
    m_leaveTimer->setSingleShot(true);

    connect(m_socket, &QTcpSocket::connected,
            this, &ClientWindow::onSocketConnected);
    connect(m_socket, &QTcpSocket::disconnected,
            this, &ClientWindow::onSocketDisconnected);
    connect(m_socket, &QTcpSocket::errorOccurred,
            this, &ClientWindow::onSocketError);
    connect(m_socket, &QTcpSocket::readyRead,
            this, &ClientWindow::onSocketReadyRead);
    connect(m_connectTimer, &QTimer::timeout,
            this, &ClientWindow::onConnectTimeout);
    connect(m_leaveTimer, &QTimer::timeout,
            this, &ClientWindow::onLeaveTimeout);

    connect(m_connectButton, &QPushButton::clicked,
            this, &ClientWindow::onConnectClicked);
    connect(m_sendButton, &QPushButton::clicked,
            this, &ClientWindow::onSendClicked);
    connect(m_messageEdit, &QLineEdit::returnPressed,
            this, &ClientWindow::onSendClicked);
    connect(m_recipientCombo, &QComboBox::currentIndexChanged,
            this, &ClientWindow::onRecipientChanged);
    connect(m_nameEdit, &QLineEdit::returnPressed, this, [this] {
        if (m_linkState == LinkState::Disconnected)
            connectNow();
    });
    connect(m_hostEdit, &QLineEdit::returnPressed, this, [this] {
        if (m_linkState == LinkState::Disconnected)
            connectNow();
    });

    m_chatView->setEmptyText(QStringLiteral("连接并加入后，就可以开始聊天了。"));
    updateRecipientCombo();
    setLinkState(LinkState::Disconnected);
}

ClientWindow::~ClientWindow() = default;

void ClientWindow::buildUi()
{
    auto *root = new QWidget(this);
    root->setObjectName(QStringLiteral("root"));
    root->setAttribute(Qt::WA_StyledBackground, true);
    setCentralWidget(root);

    auto *rootLayout = new QVBoxLayout(root);
    rootLayout->setContentsMargins(16, 12, 16, 10);
    rootLayout->setSpacing(9);

    auto *header = new QWidget(root);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(2, 0, 2, 0);
    headerLayout->setSpacing(10);

    auto *titleColumn = new QVBoxLayout;
    titleColumn->setSpacing(2);
    auto *title = new QLabel(QStringLiteral("多用户聊天室"), header);
    title->setObjectName(QStringLiteral("pageTitle"));
    auto *subtitle = new QLabel(QStringLiteral("QTcpSocket · JSON 协议 · 广播与私聊"), header);
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    titleColumn->addWidget(title);
    titleColumn->addWidget(subtitle);
    headerLayout->addLayout(titleColumn);
    headerLayout->addStretch(1);

    m_statusPill = new QLabel(QStringLiteral("未连接"), header);
    m_statusPill->setObjectName(QStringLiteral("statusPill"));
    m_statusPill->setProperty("state", QStringLiteral("idle"));
    headerLayout->addWidget(m_statusPill, 0, Qt::AlignVCenter);
    rootLayout->addWidget(header);

    // 连接卡片
    auto *connectCard = new QFrame(root);
    connectCard->setObjectName(QStringLiteral("card"));
    auto *connectLayout = new QVBoxLayout(connectCard);
    connectLayout->setContentsMargins(12, 9, 12, 10);
    connectLayout->setSpacing(7);

    auto *serverRow = new QHBoxLayout;
    serverRow->setSpacing(6);
    auto *serverLabel = new QLabel(QStringLiteral("服务器"), connectCard);
    serverLabel->setObjectName(QStringLiteral("fieldLabel"));
    serverLabel->setFixedWidth(40);
    m_hostEdit = new QLineEdit(QStringLiteral("127.0.0.1"), connectCard);
    m_hostEdit->setObjectName(QStringLiteral("hostEdit"));
    m_hostEdit->setPlaceholderText(QStringLiteral("127.0.0.1 或 localhost"));
    m_hostEdit->setToolTip(QStringLiteral("服务器 IP 地址或主机名"));
    auto *portLabel = new QLabel(QStringLiteral("端口"), connectCard);
    portLabel->setObjectName(QStringLiteral("fieldLabel"));
    m_portSpin = new QSpinBox(connectCard);
    m_portSpin->setObjectName(QStringLiteral("portSpin"));
    m_portSpin->setRange(1024, 65535);
    m_portSpin->setValue(6000);
    m_portSpin->setFixedWidth(76);
    serverRow->addWidget(serverLabel);
    serverRow->addWidget(m_hostEdit, 1);
    serverRow->addSpacing(2);
    serverRow->addWidget(portLabel);
    serverRow->addWidget(m_portSpin);
    connectLayout->addLayout(serverRow);

    auto *nameRow = new QHBoxLayout;
    nameRow->setSpacing(6);
    auto *nameLabel = new QLabel(QStringLiteral("昵称"), connectCard);
    nameLabel->setObjectName(QStringLiteral("fieldLabel"));
    nameLabel->setFixedWidth(40);
    m_nameEdit = new QLineEdit(connectCard);
    m_nameEdit->setObjectName(QStringLiteral("nameEdit"));
    m_nameEdit->setPlaceholderText(QStringLiteral("2–16 位中文 / 字母 / 数字 / 下划线"));
    m_nameEdit->setMaxLength(Protocol::kMaxNameChars);
    m_nameEdit->setToolTip(QStringLiteral("其他成员通过这个昵称找到你"));
    m_connectButton = new QPushButton(QStringLiteral("连接并加入"), connectCard);
    m_connectButton->setObjectName(QStringLiteral("connectButton"));
    m_connectButton->setCursor(Qt::PointingHandCursor);
    m_connectButton->setMinimumWidth(100);
    nameRow->addWidget(nameLabel);
    nameRow->addWidget(m_nameEdit, 1);
    nameRow->addSpacing(2);
    nameRow->addWidget(m_connectButton);
    connectLayout->addLayout(nameRow);
    rootLayout->addWidget(connectCard);

    // 状态提示条
    m_noticeBar = new QFrame(root);
    m_noticeBar->setObjectName(QStringLiteral("noticeBar"));
    m_noticeBar->setProperty("level", QStringLiteral("error"));
    auto *noticeLayout = new QHBoxLayout(m_noticeBar);
    noticeLayout->setContentsMargins(11, 7, 11, 7);
    m_noticeText = new QLabel(m_noticeBar);
    m_noticeText->setObjectName(QStringLiteral("noticeText"));
    m_noticeText->setWordWrap(true);
    noticeLayout->addWidget(m_noticeText);
    m_noticeBar->setVisible(false);
    rootLayout->addWidget(m_noticeBar);

    // 主体：在线成员 + 聊天室
    auto *body = new QHBoxLayout;
    body->setSpacing(10);

    auto *usersCard = new QFrame(root);
    usersCard->setObjectName(QStringLiteral("card"));
    usersCard->setFixedWidth(154);
    auto *usersLayout = new QVBoxLayout(usersCard);
    usersLayout->setContentsMargins(10, 10, 8, 9);
    usersLayout->setSpacing(6);
    auto *usersHeader = new QHBoxLayout;
    usersHeader->setSpacing(4);
    auto *usersTitle = new QLabel(QStringLiteral("在线成员"), usersCard);
    usersTitle->setObjectName(QStringLiteral("sectionTitle"));
    m_userCountLabel = new QLabel(QStringLiteral("0 人"), usersCard);
    m_userCountLabel->setObjectName(QStringLiteral("countChip"));
    usersHeader->addWidget(usersTitle);
    usersHeader->addStretch(1);
    usersHeader->addWidget(m_userCountLabel);
    usersLayout->addLayout(usersHeader);
    m_userList = new UserListWidget(usersCard);
    m_userList->showPlaceholder(QStringLiteral("连接后将显示在线成员"));
    usersLayout->addWidget(m_userList, 1);
    body->addWidget(usersCard, 0);

    auto *chatCard = new QFrame(root);
    chatCard->setObjectName(QStringLiteral("card"));
    auto *chatLayout = new QVBoxLayout(chatCard);
    chatLayout->setContentsMargins(10, 10, 10, 10);
    chatLayout->setSpacing(7);
    auto *chatHeader = new QHBoxLayout;
    chatHeader->setSpacing(6);
    auto *chatTitle = new QLabel(QStringLiteral("聊天室"), chatCard);
    chatTitle->setObjectName(QStringLiteral("sectionTitle"));
    auto *chatHint = new QLabel(QStringLiteral("JSON 实时转发"), chatCard);
    chatHint->setObjectName(QStringLiteral("hintLabel"));
    chatHeader->addWidget(chatTitle);
    chatHeader->addStretch(1);
    chatHeader->addWidget(chatHint);
    chatLayout->addLayout(chatHeader);

    m_chatView = new ChatView(chatCard);
    chatLayout->addWidget(m_chatView, 1);

    auto *toRow = new QHBoxLayout;
    toRow->setSpacing(6);
    auto *toLabel = new QLabel(QStringLiteral("发送给"), chatCard);
    toLabel->setObjectName(QStringLiteral("fieldLabel"));
    m_recipientCombo = new QComboBox(chatCard);
    m_recipientCombo->setObjectName(QStringLiteral("recipientCombo"));
    m_recipientCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_recipientCombo->setMinimumContentsLength(8);
    m_recipientCombo->setMaximumWidth(174);
    m_recipientCombo->setToolTip(QStringLiteral("选择“所有人”发送广播，选择成员发送私聊"));
    m_composerHint = new QLabel(chatCard);
    m_composerHint->setObjectName(QStringLiteral("hintLabel"));
    toRow->addWidget(toLabel);
    toRow->addWidget(m_recipientCombo);
    toRow->addStretch(1);
    toRow->addWidget(m_composerHint);
    chatLayout->addLayout(toRow);

    auto *sendRow = new QHBoxLayout;
    sendRow->setSpacing(6);
    m_messageEdit = new QLineEdit(chatCard);
    m_messageEdit->setObjectName(QStringLiteral("messageEdit"));
    m_messageEdit->setPlaceholderText(QStringLiteral("输入消息，Enter 发送"));
    m_messageEdit->setMaxLength(Protocol::kMaxMessageChars);
    m_messageEdit->setClearButtonEnabled(true);
    m_sendButton = new QPushButton(QStringLiteral("发送"), chatCard);
    m_sendButton->setObjectName(QStringLiteral("sendButton"));
    m_sendButton->setCursor(Qt::PointingHandCursor);
    m_sendButton->setMinimumWidth(56);
    sendRow->addWidget(m_messageEdit, 1);
    sendRow->addWidget(m_sendButton);
    chatLayout->addLayout(sendRow);

    body->addWidget(chatCard, 1);
    rootLayout->addLayout(body, 1);

    statusBar()->setSizeGripEnabled(false);
    auto *leftHint = new QLabel(QStringLiteral("Enter 发送"), this);
    leftHint->setObjectName(QStringLiteral("statusLabel"));
    statusBar()->addWidget(leftHint);
    auto *developer = new QLabel(
        QStringLiteral("%1 · %2 · %3")
            .arg(AppInfo::studentName(), AppInfo::studentId(), AppInfo::className()),
        this);
    developer->setObjectName(QStringLiteral("statusLabel"));
    statusBar()->addPermanentWidget(developer);
}

void ClientWindow::onConnectClicked()
{
    if (m_linkState == LinkState::Disconnected)
        connectNow();
    else if (m_linkState == LinkState::Joined)
        requestLeave();
}

void ClientWindow::connectNow()
{
    if (m_linkState != LinkState::Disconnected)
        return;

    const QString host = m_hostEdit->text().trimmed();
    const QString name = m_nameEdit->text().trimmed();
    if (host.isEmpty()) {
        showNotice(QStringLiteral("请输入服务器地址，例如 127.0.0.1。"), QStringLiteral("error"));
        m_hostEdit->setFocus();
        return;
    }
    if (host.contains(QStringLiteral("://")) || host.contains(QLatin1Char('/'))) {
        showNotice(QStringLiteral("服务器地址只填写 IP 或主机名，不要包含 http:// 或路径。"),
                   QStringLiteral("error"));
        m_hostEdit->setFocus();
        return;
    }
    if (!Protocol::isValidName(name)) {
        showNotice(QStringLiteral("昵称需为 2–%1 位中文、字母、数字或下划线，且不能使用“所有人”“系统”“服务器”。")
                       .arg(Protocol::kMaxNameChars),
                   QStringLiteral("error"));
        m_nameEdit->setFocus();
        return;
    }

    m_connectTimer->stop();
    m_leaveTimer->stop();
    m_socket->abort();
    m_joinName = name;
    m_serverAddress = host;
    m_serverPort = static_cast<quint16>(m_portSpin->value());
    m_buffer.clear();
    m_seenSequences.clear();
    m_users.clear();
    m_lastSocketError.clear();
    m_leftAcknowledged = false;
    m_serverStopReceived = false;
    m_leaveTimedOut = false;

    m_userList->showPlaceholder(QStringLiteral("连接后将显示在线成员"));
    m_userCountLabel->setText(QStringLiteral("0 人"));
    updateRecipientCombo();
    m_chatView->clearMessages();
    m_chatView->setEmptyText(QStringLiteral("正在连接服务器…"));
    clearNotice();
    setLinkState(LinkState::Connecting);
    m_connectTimer->start(5000);
    m_socket->connectToHost(host, m_serverPort);
}

void ClientWindow::onSocketConnected()
{
    if (m_linkState != LinkState::Connecting)
        return;
    setLinkState(LinkState::Joining);
    m_connectTimer->start(5000);
    QJsonObject join;
    join.insert(QStringLiteral("type"), QStringLiteral("join"));
    join.insert(QStringLiteral("name"), m_joinName);
    sendObject(join);
}

void ClientWindow::onSocketError(QAbstractSocket::SocketError)
{
    if (m_linkState == LinkState::Disconnected)
        return;

    const QString errorText = m_socket->errorString();
    if (m_linkState == LinkState::Connecting) {
        failPending(QStringLiteral("无法连接到 %1:%2：%3")
                        .arg(m_serverAddress)
                        .arg(m_serverPort)
                        .arg(errorText),
                    QStringLiteral("连接失败：%1").arg(errorText));
    } else if (m_linkState == LinkState::Joining) {
        failPending(QStringLiteral("加入聊天室失败：%1").arg(errorText),
                    QStringLiteral("加入失败：%1").arg(errorText));
    } else if (m_linkState == LinkState::Joined) {
        m_lastSocketError = errorText;
    }
}

void ClientWindow::failPending(const QString &notice, const QString &systemText)
{
    if (m_linkState != LinkState::Connecting && m_linkState != LinkState::Joining)
        return;
    finishDisconnected(notice, systemText, QStringLiteral("error"), true);
}

void ClientWindow::onSocketDisconnected()
{
    if (m_linkState == LinkState::Disconnected)
        return;

    const LinkState oldState = m_linkState;
    if (oldState == LinkState::Leaving) {
        finishDisconnected(QStringLiteral("已退出聊天室。"),
                           QStringLiteral("已退出聊天室。"),
                           QStringLiteral("info"), true);
        return;
    }
    if (m_serverStopReceived) {
        finishDisconnected(QStringLiteral("服务器已关闭，连接已断开。请等待服务器重新启动后再连接。"),
                           QString(), QStringLiteral("warning"), false);
        return;
    }
    if (oldState == LinkState::Connecting) {
        finishDisconnected(
            QStringLiteral("连接被关闭，未能连接到 %1:%2。")
                .arg(m_serverAddress)
                .arg(m_serverPort),
            QStringLiteral("连接已关闭。"), QStringLiteral("error"), true);
        return;
    }
    if (oldState == LinkState::Joining) {
        finishDisconnected(QStringLiteral("加入聊天室失败：连接已被服务器关闭。"),
                           QStringLiteral("加入失败：连接已被关闭。"),
                           QStringLiteral("error"), true);
        return;
    }

    const QString detail = m_lastSocketError.isEmpty()
        ? QStringLiteral("服务器可能已关闭或网络中断")
        : m_lastSocketError;
    finishDisconnected(QStringLiteral("与服务器的连接已断开。%1，请检查服务器状态后重新连接。").arg(detail),
                       QStringLiteral("连接已断开：%1").arg(detail),
                       QStringLiteral("error"), true);
}

void ClientWindow::finishDisconnected(const QString &notice, const QString &systemText,
                                       const QString &level, bool addSystem)
{
    m_connectTimer->stop();
    m_leaveTimer->stop();

    // 先切换状态，abort()/disconnectFromHost() 可能同步触发 disconnected，
    // 这样 onSocketDisconnected() 会直接返回，避免重复清理用户列表和重复提示。
    m_linkState = LinkState::Disconnected;
    if (m_socket->state() == QAbstractSocket::ConnectedState)
        m_socket->disconnectFromHost();
    else
        m_socket->abort();

    clearSessionState();
    setLinkState(LinkState::Disconnected);
    m_chatView->setEmptyText(QStringLiteral("连接并加入后，就可以开始聊天了。"));

    if (addSystem && !systemText.isEmpty())
        m_chatView->addSystem(systemText, level != QStringLiteral("info"));

    if (!notice.isEmpty()) {
        showNotice(notice, level);
        if (level == QStringLiteral("error"))
            setPill(QStringLiteral("连接失败"), QStringLiteral("error"));
        else if (level == QStringLiteral("warning"))
            setPill(QStringLiteral("连接已断开"), QStringLiteral("warning"));
    } else {
        clearNotice();
    }

    m_leftAcknowledged = false;
    m_serverStopReceived = false;
    m_leaveTimedOut = false;
    m_lastSocketError.clear();
    m_joinName.clear();
}

void ClientWindow::clearSessionState()
{
    m_buffer.clear();
    m_seenSequences.clear();
    m_users.clear();
    m_userList->showPlaceholder(QStringLiteral("连接后将显示在线成员"));
    m_userCountLabel->setText(QStringLiteral("0 人"));
    updateRecipientCombo();
    m_messageEdit->clear();
}

void ClientWindow::onConnectTimeout()
{
    if (m_linkState == LinkState::Connecting) {
        failPending(QStringLiteral("连接超时：5 秒内未能连接到 %1:%2。")
                        .arg(m_serverAddress)
                        .arg(m_serverPort),
                    QStringLiteral("连接超时，请确认服务器已启动并检查地址和端口。"));
    } else if (m_linkState == LinkState::Joining) {
        failPending(QStringLiteral("加入聊天室超时：服务器长时间没有返回 welcome。"),
                    QStringLiteral("加入超时，请稍后重试。"));
    }
}

void ClientWindow::requestLeave()
{
    if (m_linkState != LinkState::Joined)
        return;
    m_leftAcknowledged = false;
    m_leaveTimedOut = false;
    clearNotice();
    setLinkState(LinkState::Leaving);
    QJsonObject leave;
    leave.insert(QStringLiteral("type"), QStringLiteral("leave"));
    sendObject(leave);
    m_leaveTimer->start(1500);
}

void ClientWindow::onLeaveTimeout()
{
    if (m_linkState != LinkState::Leaving)
        return;
    m_leaveTimedOut = true;
    finishDisconnected(QStringLiteral("退出请求超时，已强制断开与服务器的连接。"),
                       QStringLiteral("退出请求超时，已断开连接。"),
                       QStringLiteral("warning"), true);
}

void ClientWindow::onSocketReadyRead()
{
    if (m_linkState == LinkState::Disconnected)
        return;

    m_buffer.append(m_socket->readAll());
    if (m_buffer.size() > Protocol::kMaxFrameBytes * 4) {
        finishDisconnected(QStringLiteral("收到的数据量异常，连接已断开。"),
                           QStringLiteral("数据异常，连接已断开。"),
                           QStringLiteral("error"), true);
        return;
    }

    QByteArray line;
    while (Protocol::takeLine(m_buffer, &line)) {
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        QJsonObject object;
        QString error;
        if (!Protocol::decodeLine(line, &object, &error)) {
            m_chatView->addSystem(QStringLiteral("收到无法解析的数据：%1").arg(error), true);
            continue;
        }
        handleObject(object);
        if (m_linkState == LinkState::Disconnected)
            return;
    }
}

void ClientWindow::handleObject(const QJsonObject &object)
{
    if (object.contains(QStringLiteral("seq"))) {
        bool ok = false;
        const qint64 sequence = object.value(QStringLiteral("seq")).toVariant().toLongLong(&ok);
        if (ok) {
            if (m_seenSequences.contains(sequence))
                return;
            m_seenSequences.insert(sequence);
        }
    }

    const QString type = object.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("welcome")) {
        if (m_linkState != LinkState::Joining)
            return;
        const QString name = object.value(QStringLiteral("name")).toString(m_joinName);
        if (!name.isEmpty())
            m_joinName = name;
        setUserList(object.value(QStringLiteral("users")));
        clearNotice();
        setLinkState(LinkState::Joined);
        m_chatView->setEmptyText(QStringLiteral("还没有消息，打个招呼吧。"));
        m_messageEdit->setFocus();
        return;
    }

    if (type == QStringLiteral("userlist")) {
        if (m_linkState == LinkState::Joining || m_linkState == LinkState::Joined)
            setUserList(object.value(QStringLiteral("users")));
        return;
    }

    if (type == QStringLiteral("system")) {
        if (m_linkState == LinkState::Joined)
            m_chatView->addSystem(object.value(QStringLiteral("text")).toString(),
                                  false);
        return;
    }

    if (type == QStringLiteral("chat")) {
        if (m_linkState != LinkState::Joined)
            return;
        const QString from = object.value(QStringLiteral("from")).toString();
        m_chatView->addMessage(from, object.value(QStringLiteral("text")).toString(),
                               object.value(QStringLiteral("ts")).toString(),
                               from == m_joinName, false);
        return;
    }

    if (type == QStringLiteral("private")) {
        if (m_linkState != LinkState::Joined)
            return;
        const QString from = object.value(QStringLiteral("from")).toString();
        m_chatView->addMessage(from, object.value(QStringLiteral("text")).toString(),
                               object.value(QStringLiteral("ts")).toString(),
                               from == m_joinName, true,
                               object.value(QStringLiteral("to")).toString());
        return;
    }

    if (type == QStringLiteral("left")) {
        if (m_linkState == LinkState::Leaving) {
            m_leftAcknowledged = true;
            m_leaveTimer->stop();
            m_socket->disconnectFromHost();
        }
        return;
    }

    if (type == QStringLiteral("server_stop")) {
        m_serverStopReceived = true;
        const QString text = object.value(QStringLiteral("text")).toString(
            QStringLiteral("服务器已停止。"));
        showNotice(text, QStringLiteral("warning"));
        m_chatView->addSystem(text, true);
        return;
    }

    if (type == QStringLiteral("error")) {
        const QString text = object.value(QStringLiteral("text")).toString(
            QStringLiteral("服务器返回了错误。"));
        if (m_linkState == LinkState::Joining) {
            failPending(QStringLiteral("加入聊天室失败：%1").arg(text),
                        QStringLiteral("加入失败：%1").arg(text));
        } else if (m_linkState == LinkState::Joined) {
            m_chatView->addSystem(QStringLiteral("发送失败：%1").arg(text), true);
        }
        return;
    }
}

void ClientWindow::setUserList(const QJsonValue &value)
{
    m_users.clear();
    const QJsonArray array = value.toArray();
    for (const QJsonValue &entry : array) {
        const QString name = entry.toString();
        if (!name.isEmpty() && !m_users.contains(name))
            m_users.append(name);
    }
    m_userList->setUsers(m_users, m_joinName);
    m_userCountLabel->setText(QStringLiteral("%1 人").arg(m_users.size()));
    updateRecipientCombo();
}

void ClientWindow::updateRecipientCombo()
{
    const QString selected = m_recipientCombo ? m_recipientCombo->currentData().toString()
                                              : QString();
    if (m_recipientCombo) {
        QSignalBlocker blocker(m_recipientCombo);
        m_recipientCombo->clear();
        m_recipientCombo->addItem(QStringLiteral("所有人（广播）"), QString());
        for (const QString &user : m_users) {
            if (user == m_joinName)
                continue;
            m_recipientCombo->addItem(QStringLiteral("私聊 · %1").arg(user), user);
        }
        const int selectedIndex = m_recipientCombo->findData(selected);
        m_recipientCombo->setCurrentIndex(selectedIndex >= 0 ? selectedIndex : 0);
        m_recipientCombo->setEnabled(m_linkState == LinkState::Joined);
    }
    updateComposerHint();
}

void ClientWindow::updateComposerHint()
{
    if (!m_composerHint || !m_recipientCombo)
        return;
    const bool privateMessage = !m_recipientCombo->currentData().toString().isEmpty();
    m_composerHint->setText(privateMessage ? QStringLiteral("仅收件人可见")
                                           : QStringLiteral("Enter 发送"));
    if (m_messageEdit) {
        m_messageEdit->setPlaceholderText(privateMessage
            ? QStringLiteral("输入私聊内容，Enter 发送")
            : QStringLiteral("输入消息，Enter 发送"));
    }
}

void ClientWindow::onRecipientChanged(int)
{
    updateComposerHint();
}

void ClientWindow::onSendClicked()
{
    if (m_linkState != LinkState::Joined)
        return;
    const QString text = Protocol::normalizeText(m_messageEdit->text());
    if (text.isEmpty())
        return;
    if (text.size() > Protocol::kMaxMessageChars) {
        m_chatView->addSystem(QStringLiteral("单条消息不能超过 %1 个字符。")
                                  .arg(Protocol::kMaxMessageChars), true);
        return;
    }

    const QString recipient = m_recipientCombo->currentData().toString();
    QJsonObject object;
    if (recipient.isEmpty()) {
        object.insert(QStringLiteral("type"), QStringLiteral("chat"));
    } else {
        object.insert(QStringLiteral("type"), QStringLiteral("private"));
        object.insert(QStringLiteral("to"), recipient);
    }
    object.insert(QStringLiteral("text"), text);
    sendObject(object);
    m_messageEdit->clear();
    m_messageEdit->setFocus();
}

void ClientWindow::sendObject(const QJsonObject &object)
{
    if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState)
        return;
    m_socket->write(Protocol::encodeLine(object));
}

void ClientWindow::setLinkState(LinkState state)
{
    m_linkState = state;
    const bool disconnected = (state == LinkState::Disconnected);
    const bool joined = (state == LinkState::Joined);

    m_hostEdit->setEnabled(disconnected);
    m_portSpin->setEnabled(disconnected);
    m_nameEdit->setEnabled(disconnected);
    m_connectButton->setEnabled(disconnected || joined);
    m_connectButton->setProperty("mode",
                                 joined ? QStringLiteral("danger") : QStringLiteral("primary"));
    repolish(m_connectButton);

    switch (state) {
    case LinkState::Disconnected:
        m_connectButton->setText(QStringLiteral("连接并加入"));
        setPill(QStringLiteral("未连接"), QStringLiteral("idle"));
        break;
    case LinkState::Connecting:
        m_connectButton->setText(QStringLiteral("连接中…"));
        setPill(QStringLiteral("连接中"), QStringLiteral("warning"));
        break;
    case LinkState::Joining:
        m_connectButton->setText(QStringLiteral("正在加入…"));
        setPill(QStringLiteral("正在加入"), QStringLiteral("warning"));
        break;
    case LinkState::Joined:
        m_connectButton->setText(QStringLiteral("退出聊天室"));
        setPill(QStringLiteral("已连接"), QStringLiteral("running"));
        break;
    case LinkState::Leaving:
        m_connectButton->setText(QStringLiteral("正在退出…"));
        setPill(QStringLiteral("正在退出"), QStringLiteral("warning"));
        break;
    }

    m_messageEdit->setEnabled(joined);
    m_sendButton->setEnabled(joined);
    m_recipientCombo->setEnabled(joined);
}

void ClientWindow::setPill(const QString &text, const QString &state)
{
    m_statusPill->setText(text);
    m_statusPill->setProperty("state", state);
    repolish(m_statusPill);
}

void ClientWindow::showNotice(const QString &text, const QString &level)
{
    m_noticeText->setText(text);
    m_noticeBar->setProperty("level", level);
    m_noticeBar->setVisible(!text.isEmpty());
    repolish(m_noticeBar);
}

void ClientWindow::clearNotice()
{
    m_noticeText->clear();
    m_noticeBar->setVisible(false);
}

void ClientWindow::repolish(QWidget *widget)
{
    if (!widget)
        return;
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

void ClientWindow::closeEvent(QCloseEvent *event)
{
    m_connectTimer->stop();
    m_leaveTimer->stop();
    if (m_linkState == LinkState::Joined) {
        QJsonObject leave;
        leave.insert(QStringLiteral("type"), QStringLiteral("leave"));
        m_socket->write(Protocol::encodeLine(leave));
        m_socket->flush();
        m_socket->waitForBytesWritten(200);
        m_socket->disconnectFromHost();
    } else if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->abort();
    }
    QMainWindow::closeEvent(event);
}
