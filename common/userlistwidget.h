#pragma once

#include <QLabel>
#include <QListWidget>
#include <QStackedWidget>
#include <QStringList>
#include <QWidget>

class UserListWidget : public QWidget
{
    Q_OBJECT

public:
    explicit UserListWidget(QWidget *parent = nullptr);

    void setUsers(const QStringList &users, const QString &self = QString());
    void showPlaceholder(const QString &text);
    void clearUsers(const QString &placeholder = QStringLiteral("暂无在线成员"));

    int count() const;
    QStringList users() const;

private:
    QWidget *createRow(const QString &name, const QString &self);

    QStackedWidget *m_stack = nullptr;
    QListWidget *m_list = nullptr;
    QLabel *m_empty = nullptr;
    QStringList m_users;
};
