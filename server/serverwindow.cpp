#include "serverwindow.h"

#include "appinfo.h"
#include "chatserver.h"
#include "userlistwidget.h"

#include <QCloseEvent>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QStyle>
#include <QStatusBar>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>

namespace {

QColor colorForCategory(const QString &category)
{
    if (category == QStringLiteral("解析"))
        return QColor(QStringLiteral("#93C5FD"));
    if (category == QStringLiteral("加入"))
        return QColor(QStringLiteral("#86EFAC"));
    if (category == QStringLiteral("退出"))
        return QColor(QStringLiteral("#A7F3D0"));
    if (category == QStringLiteral("异常") || category == QStringLiteral("错误"))
        return QColor(QStringLiteral("#FCA5A5"));
    if (category == QStringLiteral("警告"))
        return QColor(QStringLiteral("#FCD34D"));
    if (category == QStringLiteral("广播") || category == QStringLiteral("私聊"))
        return QColor(QStringLiteral("#C4B5FD"));
    if (category == QStringLiteral("监听") || category == QStringLiteral("停止"))
        return QColor(QStringLiteral("#67E8F9"));
    if (category == QStringLiteral("连接") || category == QStringLiteral("会话"))
        return QColor(QStringLiteral("#CBD5E1"));
    return QColor(QStringLiteral("#E2E8F0"));
}

QString categoryOfLine(const QString &line)
{
    // [HH:mm:ss] [类别] 内容
    const int firstClose = line.indexOf(QLatin1Char(']'));
    if (firstClose < 0)
        return QString();
    const int open = line.indexOf(QLatin1Char('['), firstClose + 1);
    if (open < 0)
        return QString();
    const int close = line.indexOf(QLatin1Char(']'), open + 1);
    if (close < 0)
        return QString();
    return line.mid(open + 1, close - open - 1);
}

} // namespace

ServerWindow::ServerWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_server(new ChatServer(
          QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("chat-server.log")),
          this))
{
    setWindowIcon(QIcon(QStringLiteral(":/icons/app-server.png")));
    setWindowTitle(AppInfo::serverWindowTitle());
    resize(1180, 744);
    setMinimumSize(960, 620);

    buildUi();

    connect(m_server, &ChatServer::logMessage,
            this, &ServerWindow::onLogMessage);
    connect(m_server, &ChatServer::onlineUsersChanged,
            this, &ServerWindow::onOnlineUsersChanged);
    connect(m_server, &ChatServer::listeningChanged,
            this, &ServerWindow::onListeningChanged);
    connect(m_server, &ChatServer::statsChanged,
            this, &ServerWindow::updateStats);
    connect(m_startButton, &QPushButton::clicked,
            this, &ServerWindow::onStartClicked);
    connect(m_stopButton, &QPushButton::clicked,
            this, &ServerWindow::onStopClicked);

    m_statsTimer = new QTimer(this);
    m_statsTimer->setInterval(300);
    connect(m_statsTimer, &QTimer::timeout, this, &ServerWindow::updateStats);
    m_statsTimer->start();

    onOnlineUsersChanged(QStringList());
    m_server->logInfo(
        QStringLiteral("就绪"),
        QStringLiteral("Qt %1，界面已加载，等待启动服务器；解析线程池 %2 线程，任务许可证 %3 个")
            .arg(QString::fromLatin1(QT_VERSION_STR))
            .arg(m_server->threadCount())
            .arg(m_server->budgetAvailable()));
}

ServerWindow::~ServerWindow() = default;

void ServerWindow::buildUi()
{
    auto *root = new QWidget(this);
    root->setObjectName(QStringLiteral("root"));
    setCentralWidget(root);

    auto *rootLayout = new QVBoxLayout(root);
    rootLayout->setContentsMargins(20, 16, 20, 14);
    rootLayout->setSpacing(12);

    // 标题
    auto *header = new QWidget(root);
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(2, 0, 2, 0);
    headerLayout->setSpacing(12);

    auto *titleColumn = new QVBoxLayout;
    titleColumn->setSpacing(3);
    auto *title = new QLabel(QStringLiteral("多用户聊天室 · 服务器"), header);
    title->setObjectName(QStringLiteral("pageTitle"));
    auto *subtitle = new QLabel(
        QStringLiteral("QTcpServer 会话管理 · QThreadPool 异步解析 · JSON 行协议"), header);
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    titleColumn->addWidget(title);
    titleColumn->addWidget(subtitle);
    headerLayout->addLayout(titleColumn);
    headerLayout->addStretch(1);

    m_onlineBadge = new QLabel(QStringLiteral("在线 0 人"), header);
    m_onlineBadge->setObjectName(QStringLiteral("onlineBadge"));
    m_onlineBadge->setProperty("state", QStringLiteral("idle"));
    headerLayout->addWidget(m_onlineBadge, 0, Qt::AlignVCenter);
    rootLayout->addWidget(header);

    // 服务控制卡片
    auto *controlCard = new QFrame(root);
    controlCard->setObjectName(QStringLiteral("card"));
    auto *controlLayout = new QVBoxLayout(controlCard);
    controlLayout->setContentsMargins(16, 12, 16, 12);
    controlLayout->setSpacing(9);

    auto *controlHeader = new QHBoxLayout;
    controlHeader->setSpacing(8);
    auto *controlTitle = new QLabel(QStringLiteral("服务控制"), controlCard);
    controlTitle->setObjectName(QStringLiteral("sectionTitle"));
    controlHeader->addWidget(controlTitle);
    controlHeader->addStretch(1);
    m_statePill = new QLabel(QStringLiteral("未启动"), controlCard);
    m_statePill->setObjectName(QStringLiteral("statusPill"));
    m_statePill->setProperty("state", QStringLiteral("idle"));
    controlHeader->addWidget(m_statePill);
    controlLayout->addLayout(controlHeader);

    auto *controlRow = new QHBoxLayout;
    controlRow->setSpacing(8);
    auto *portLabel = new QLabel(QStringLiteral("监听端口"), controlCard);
    portLabel->setObjectName(QStringLiteral("mutedLabel"));
    m_portSpin = new QSpinBox(controlCard);
    m_portSpin->setObjectName(QStringLiteral("portSpin"));
    m_portSpin->setRange(1024, 65535);
    m_portSpin->setValue(6000);
    m_portSpin->setFixedWidth(92);
    m_portSpin->setToolTip(QStringLiteral("服务器监听的本机端口，修改后需重新启动"));
    m_startButton = new QPushButton(QStringLiteral("启动服务器"), controlCard);
    m_startButton->setObjectName(QStringLiteral("primaryButton"));
    m_startButton->setMinimumWidth(106);
    m_stopButton = new QPushButton(QStringLiteral("停止服务器"), controlCard);
    m_stopButton->setObjectName(QStringLiteral("dangerButton"));
    m_stopButton->setMinimumWidth(106);
    m_stopButton->setEnabled(false);

    controlRow->addWidget(portLabel);
    controlRow->addWidget(m_portSpin);
    controlRow->addSpacing(4);
    controlRow->addWidget(m_startButton);
    controlRow->addWidget(m_stopButton);
    controlRow->addStretch(1);
    m_statsLabel = new QLabel(controlCard);
    m_statsLabel->setObjectName(QStringLiteral("hintLabel"));
    controlRow->addWidget(m_statsLabel);
    controlLayout->addLayout(controlRow);

    auto *infoRow = new QHBoxLayout;
    infoRow->setSpacing(14);
    m_addressLabel = new QLabel(QStringLiteral("监听地址：未启动"), controlCard);
    m_addressLabel->setObjectName(QStringLiteral("hintLabel"));
    m_logPathLabel = new QLabel(
        QStringLiteral("文件日志：%1")
            .arg(QFileInfo(m_server->logFilePath()).fileName()),
        controlCard);
    m_logPathLabel->setObjectName(QStringLiteral("hintLabel"));
    m_logPathLabel->setToolTip(m_server->logFilePath());
    infoRow->addWidget(m_addressLabel);
    infoRow->addWidget(m_logPathLabel);
    infoRow->addStretch(1);
    controlLayout->addLayout(infoRow);
    rootLayout->addWidget(controlCard);

    // 主体：在线成员 + 运行日志
    auto *body = new QHBoxLayout;
    body->setSpacing(12);

    auto *usersCard = new QFrame(root);
    usersCard->setObjectName(QStringLiteral("card"));
    usersCard->setMinimumWidth(252);
    usersCard->setMaximumWidth(286);
    auto *usersLayout = new QVBoxLayout(usersCard);
    usersLayout->setContentsMargins(12, 12, 12, 10);
    usersLayout->setSpacing(8);
    auto *usersHeader = new QHBoxLayout;
    usersHeader->setSpacing(6);
    auto *usersTitle = new QLabel(QStringLiteral("在线成员"), usersCard);
    usersTitle->setObjectName(QStringLiteral("sectionTitle"));
    m_userCountLabel = new QLabel(QStringLiteral("0 人"), usersCard);
    m_userCountLabel->setObjectName(QStringLiteral("countChip"));
    usersHeader->addWidget(usersTitle);
    usersHeader->addStretch(1);
    usersHeader->addWidget(m_userCountLabel);
    usersLayout->addLayout(usersHeader);

    m_userList = new UserListWidget(usersCard);
    m_userList->showPlaceholder(QStringLiteral("暂无在线成员"));
    usersLayout->addWidget(m_userList, 1);

    auto *usersHint = new QLabel(QStringLiteral("按加入顺序显示，异常断开也会同步移除"), usersCard);
    usersHint->setObjectName(QStringLiteral("hintLabel"));
    usersHint->setWordWrap(true);
    usersLayout->addWidget(usersHint);
    body->addWidget(usersCard, 0);

    auto *logCard = new QFrame(root);
    logCard->setObjectName(QStringLiteral("card"));
    auto *logLayout = new QVBoxLayout(logCard);
    logLayout->setContentsMargins(12, 12, 12, 10);
    logLayout->setSpacing(8);
    auto *logHeader = new QHBoxLayout;
    logHeader->setSpacing(8);
    auto *logTitle = new QLabel(QStringLiteral("运行日志"), logCard);
    logTitle->setObjectName(QStringLiteral("sectionTitle"));
    auto *logHint = new QLabel(QStringLiteral("实时接收 · 网络事件 / JSON 解析 / 线程池"), logCard);
    logHint->setObjectName(QStringLiteral("hintLabel"));
    auto *clearButton = new QPushButton(QStringLiteral("清空显示"), logCard);
    clearButton->setObjectName(QStringLiteral("ghostButton"));
    clearButton->setCursor(Qt::PointingHandCursor);
    logHeader->addWidget(logTitle);
    logHeader->addWidget(logHint);
    logHeader->addStretch(1);
    logHeader->addWidget(clearButton);
    logLayout->addLayout(logHeader);

    m_logView = new QTextEdit(logCard);
    m_logView->setObjectName(QStringLiteral("serverLog"));
    m_logView->setReadOnly(true);
    m_logView->setAcceptRichText(false);
    m_logView->setFrameShape(QFrame::NoFrame);
    m_logView->setLineWrapMode(QTextEdit::WidgetWidth);
    m_logView->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_logView->document()->setDocumentMargin(12);
    logLayout->addWidget(m_logView, 1);
    body->addWidget(logCard, 1);

    rootLayout->addLayout(body, 1);

    connect(clearButton, &QPushButton::clicked, this, &ServerWindow::clearLog);

    statusBar()->setSizeGripEnabled(false);
    auto *leftInfo = new QLabel(
        QStringLiteral("本地监听 127.0.0.1 · 最多 64 个连接 · 线程池 4 线程"), this);
    leftInfo->setObjectName(QStringLiteral("statusLabel"));
    statusBar()->addWidget(leftInfo);
    auto *developer = new QLabel(AppInfo::developerInfo(), this);
    developer->setObjectName(QStringLiteral("statusLabel"));
    statusBar()->addPermanentWidget(developer);
}

void ServerWindow::onStartClicked()
{
    if (m_server->isListening())
        return;
    QString error;
    if (!m_server->start(static_cast<quint16>(m_portSpin->value()), &error)) {
        QMessageBox::warning(this, QStringLiteral("服务器启动失败"),
                             QStringLiteral("无法在端口 %1 启动服务器：\n%2\n\n"
                                            "请检查端口是否被其他程序占用，或更换端口后重试。")
                                 .arg(m_portSpin->value())
                                 .arg(error));
    }
}

void ServerWindow::onStopClicked()
{
    if (!m_server->isListening())
        return;
    m_server->stop();
}

void ServerWindow::onListeningChanged(bool listening, quint16 port)
{
    m_portSpin->setEnabled(!listening);
    m_startButton->setEnabled(!listening);
    m_stopButton->setEnabled(listening);
    m_startButton->setText(listening ? QStringLiteral("服务器运行中")
                                     : QStringLiteral("启动服务器"));

    if (listening) {
        setPillState(QStringLiteral("监听中"), QStringLiteral("running"));
        m_addressLabel->setText(QStringLiteral("监听地址：127.0.0.1:%1").arg(port));
        m_onlineBadge->setText(QStringLiteral("在线 %1 人").arg(m_userList->count()));
    } else {
        setPillState(QStringLiteral("未启动"), QStringLiteral("idle"));
        m_addressLabel->setText(QStringLiteral("监听地址：未启动"));
    }
}

void ServerWindow::onOnlineUsersChanged(const QStringList &users)
{
    m_userList->setUsers(users);
    m_userCountLabel->setText(QStringLiteral("%1 人").arg(users.size()));
    m_onlineBadge->setText(QStringLiteral("在线 %1 人").arg(users.size()));
    m_onlineBadge->setProperty("state", users.isEmpty() ? QStringLiteral("idle")
                                                        : QStringLiteral("running"));
    repolish(m_onlineBadge);
}

void ServerWindow::updateStats()
{
    if (!m_statsLabel)
        return;
    m_statsLabel->setText(
        QStringLiteral("解析线程池 %1 线程 · 活跃 %2 · 待处理 %3 · 已处理 %4 条")
            .arg(m_server->threadCount())
            .arg(m_server->activeThreadCount())
            .arg(m_server->pendingTaskCount())
            .arg(m_server->processedMessageCount()));
}

void ServerWindow::onLogMessage(const QString &line)
{
    appendLogLine(line);
}

void ServerWindow::appendLogLine(const QString &line)
{
    if (!m_logView)
        return;

    const QString category = categoryOfLine(line);
    QTextCharFormat format;
    format.setForeground(colorForCategory(category));
    if (category == QStringLiteral("监听") || category == QStringLiteral("停止")
        || category == QStringLiteral("错误")) {
        format.setFontWeight(QFont::DemiBold);
    }

    QTextCursor cursor(m_logView->document());
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(line + QLatin1Char('\n'), format);

    QTextDocument *document = m_logView->document();
    if (document->blockCount() > 2000) {
        QTextCursor trim(document);
        trim.movePosition(QTextCursor::Start);
        trim.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor, 500);
        trim.removeSelectedText();
    }
    m_logView->verticalScrollBar()->setValue(m_logView->verticalScrollBar()->maximum());
}

void ServerWindow::clearLog()
{
    m_logView->clear();
}

void ServerWindow::setPillState(const QString &text, const QString &state)
{
    m_statePill->setText(text);
    m_statePill->setProperty("state", state);
    repolish(m_statePill);
}

void ServerWindow::repolish(QWidget *widget)
{
    if (!widget)
        return;
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

void ServerWindow::closeEvent(QCloseEvent *event)
{
    if (m_server->isListening())
        m_server->stop();
    QMainWindow::closeEvent(event);
}
