#pragma once

#include <QMainWindow>

class ChatServer;
class QLabel;
class QPushButton;
class QSpinBox;
class QTextEdit;
class QTimer;
class UserListWidget;

class ServerWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit ServerWindow(QWidget *parent = nullptr);
    ~ServerWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onStartClicked();
    void onStopClicked();
    void onLogMessage(const QString &line);
    void onOnlineUsersChanged(const QStringList &users);
    void onListeningChanged(bool listening, quint16 port);
    void updateStats();

private:
    void buildUi();
    void appendLogLine(const QString &line);
    void setPillState(const QString &text, const QString &state);
    void repolish(QWidget *widget);
    void clearLog();

    ChatServer *m_server = nullptr;
    QSpinBox *m_portSpin = nullptr;
    QPushButton *m_startButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QLabel *m_statePill = nullptr;
    QLabel *m_onlineBadge = nullptr;
    QLabel *m_userCountLabel = nullptr;
    QLabel *m_addressLabel = nullptr;
    QLabel *m_logPathLabel = nullptr;
    QLabel *m_statsLabel = nullptr;
    UserListWidget *m_userList = nullptr;
    QTextEdit *m_logView = nullptr;
    QTimer *m_statsTimer = nullptr;
};
