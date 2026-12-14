#include "userlistwidget.h"

#include <QColor>
#include <QHBoxLayout>
#include <QListWidgetItem>
#include <QSizePolicy>
#include <QVBoxLayout>

namespace {

QString avatarInitial(const QString &name)
{
    if (name.isEmpty())
        return QStringLiteral("?");
    if (name.at(0).unicode() >= 0x2E80)
        return name.right(1);
    return name.left(1).toUpper();
}

QString avatarColor(const QString &name)
{
    static const QStringList palette = {
        QStringLiteral("#2563EB"), QStringLiteral("#0D9488"),
        QStringLiteral("#D97706"), QStringLiteral("#7C3AED"),
        QStringLiteral("#DB2777"), QStringLiteral("#4F46E5"),
        QStringLiteral("#059669")
    };
    const uint hash = qHash(name);
    return palette.at(static_cast<int>(hash % static_cast<uint>(palette.size())));
}

} // namespace

UserListWidget::UserListWidget(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_stack = new QStackedWidget(this);
    layout->addWidget(m_stack);

    m_list = new QListWidget(m_stack);
    m_list->setObjectName(QStringLiteral("userList"));
    m_list->setSelectionMode(QAbstractItemView::NoSelection);
    m_list->setFocusPolicy(Qt::NoFocus);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setUniformItemSizes(true);
    m_list->setSpacing(0);
    m_list->setContextMenuPolicy(Qt::NoContextMenu);
    m_stack->addWidget(m_list);

    m_empty = new QLabel(m_stack);
    m_empty->setObjectName(QStringLiteral("userListEmpty"));
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    m_empty->setMinimumHeight(120);
    m_stack->addWidget(m_empty);

    showPlaceholder(QStringLiteral("暂无在线成员"));
}

QWidget *UserListWidget::createRow(const QString &name, const QString &self)
{
    auto *row = new QWidget(m_list);
    row->setObjectName(QStringLiteral("userRow"));
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(8, 5, 8, 5);
    layout->setSpacing(9);

    auto *avatar = new QLabel(avatarInitial(name), row);
    avatar->setAlignment(Qt::AlignCenter);
    avatar->setFixedSize(30, 30);
    avatar->setStyleSheet(QStringLiteral(
        "QLabel { background: %1; color: white; border-radius: 15px; "
        "font-weight: 700; font-size: 13px; }").arg(avatarColor(name)));
    layout->addWidget(avatar);

    auto *nameLabel = new QLabel(name, row);
    nameLabel->setObjectName(QStringLiteral("userName"));
    nameLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    layout->addWidget(nameLabel, 1);

    if (name == self) {
        auto *badge = new QLabel(QStringLiteral("我"), row);
        badge->setObjectName(QStringLiteral("selfBadge"));
        badge->setAlignment(Qt::AlignCenter);
        layout->addWidget(badge);
    }
    return row;
}

void UserListWidget::setUsers(const QStringList &users, const QString &self)
{
    m_users = users;
    m_list->clear();
    for (const QString &name : users) {
        auto *item = new QListWidgetItem(m_list);
        item->setSizeHint(QSize(0, 42));
        m_list->setItemWidget(item, createRow(name, self));
    }

    if (users.isEmpty())
        showPlaceholder(QStringLiteral("暂无在线成员"));
    else
        m_stack->setCurrentWidget(m_list);
}

void UserListWidget::showPlaceholder(const QString &text)
{
    m_empty->setText(text);
    m_stack->setCurrentWidget(m_empty);
}

void UserListWidget::clearUsers(const QString &placeholder)
{
    m_users.clear();
    m_list->clear();
    showPlaceholder(placeholder);
}

int UserListWidget::count() const
{
    return m_users.size();
}

QStringList UserListWidget::users() const
{
    return m_users;
}
