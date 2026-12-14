#pragma once

#include <QAbstractSocket>
#include <QByteArray>
#include <QMainWindow>
#include <QSet>
#include <QStringList>

class ChatView;
class QComboBox;
class QFrame;
class QJsonObject;
class QJsonValue;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTcpSocket;
class QTimer;
class UserListWidget;

class ClientWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit ClientWindow(QWidget *parent = nullptr);
    ~ClientWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onConnectClicked();
    void onSocketConnected();
    void onSocketDisconnected();
    void onSocketError(QAbstractSocket::SocketError error);
    void onSocketReadyRead();
    void onSendClicked();
    void onRecipientChanged(int index);
    void onConnectTimeout();
    void onLeaveTimeout();

private:
    enum class LinkState { Disconnected, Connecting, Joining, Joined, Leaving };

    void buildUi();
    void setLinkState(LinkState state);
    void connectNow();
    void requestLeave();
    void failPending(const QString &notice, const QString &systemText);
    void finishDisconnected(const QString &notice, const QString &systemText,
                            const QString &level, bool addSystem);
    void clearSessionState();
    void handleObject(const QJsonObject &object);
    void setUserList(const QJsonValue &value);
    void updateRecipientCombo();
    void updateComposerHint();
    void sendObject(const QJsonObject &object);
    void showNotice(const QString &text, const QString &level);
    void clearNotice();
    void setPill(const QString &text, const QString &state);
    void repolish(QWidget *widget);

    QTcpSocket *m_socket = nullptr;
    QTimer *m_connectTimer = nullptr;
    QTimer *m_leaveTimer = nullptr;

    QLineEdit *m_hostEdit = nullptr;
    QSpinBox *m_portSpin = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QPushButton *m_connectButton = nullptr;
    QLabel *m_statusPill = nullptr;
    QFrame *m_noticeBar = nullptr;
    QLabel *m_noticeText = nullptr;
    UserListWidget *m_userList = nullptr;
    QLabel *m_userCountLabel = nullptr;
    ChatView *m_chatView = nullptr;
    QComboBox *m_recipientCombo = nullptr;
    QLineEdit *m_messageEdit = nullptr;
    QPushButton *m_sendButton = nullptr;
    QLabel *m_composerHint = nullptr;

    LinkState m_linkState = LinkState::Disconnected;
    QString m_joinName;
    QString m_serverAddress;
    quint16 m_serverPort = 6000;
    QByteArray m_buffer;
    QSet<qint64> m_seenSequences;
    QStringList m_users;
    QString m_lastSocketError;
    bool m_leftAcknowledged = false;
    bool m_serverStopReceived = false;
    bool m_leaveTimedOut = false;
};
