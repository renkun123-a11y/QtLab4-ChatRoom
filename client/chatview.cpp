#include "chatview.h"

#include <QColor>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QShowEvent>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {

QString avatarInitial(const QString &name)
{
    if (name.isEmpty())
        return QStringLiteral("?");
    // 中文昵称取最后一个字，英文昵称取首字母，避免“小林/小陈/小周”三个头像一模一样。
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

QLabel *bubbleLabel(const QString &text, const QString &objectName, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(objectName);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

} // namespace

ChatView::ChatView(QWidget *parent)
    : QWidget(parent)
{
    auto *outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);
    outerLayout->setSpacing(0);

    m_stack = new QStackedWidget(this);
    outerLayout->addWidget(m_stack);

    m_emptyPage = new QWidget(m_stack);
    m_emptyPage->setObjectName(QStringLiteral("chatEmptyPage"));
    m_emptyPage->setAttribute(Qt::WA_StyledBackground, true);
    auto *emptyLayout = new QVBoxLayout(m_emptyPage);
    emptyLayout->setContentsMargins(20, 20, 20, 20);
    m_emptyLabel = new QLabel(QStringLiteral("连接并加入后，就可以开始聊天了。"), m_emptyPage);
    m_emptyLabel->setObjectName(QStringLiteral("emptyChat"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    emptyLayout->addStretch(1);
    emptyLayout->addWidget(m_emptyLabel);
    emptyLayout->addStretch(1);
    m_stack->addWidget(m_emptyPage);

    m_scroll = new QScrollArea(m_stack);
    m_scroll->setObjectName(QStringLiteral("chatScroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setStyleSheet(QStringLiteral("background: #FFFFFF;"));

    m_canvas = new QWidget(m_scroll);
    m_canvas->setObjectName(QStringLiteral("chatCanvas"));
    m_canvas->setAttribute(Qt::WA_StyledBackground, true);
    m_messageLayout = new QVBoxLayout(m_canvas);
    m_messageLayout->setContentsMargins(12, 10, 12, 10);
    m_messageLayout->setSpacing(9);
    m_messageLayout->setSizeConstraint(QLayout::SetMinAndMaxSize);
    m_messageLayout->addStretch(1);
    m_scroll->setWidget(m_canvas);
    m_stack->addWidget(m_scroll);

    m_stack->setCurrentWidget(m_emptyPage);
}

void ChatView::setEmptyText(const QString &text)
{
    m_emptyLabel->setText(text);
}

QWidget *ChatView::createMessageRow(const QString &sender, const QString &text,
                                    const QString &time, bool own, bool isPrivate,
                                    const QString &recipient)
{
    auto *row = new QWidget(m_canvas);
    row->setObjectName(QStringLiteral("messageRow"));
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(7);

    auto *bubble = new QFrame(row);
    bubble->setAttribute(Qt::WA_StyledBackground, true);
    bubble->setMaximumWidth(430);
    if (own) {
        // 使用独立的 objectName 而不是动态属性选择器：气泡背景和内部文字颜色
        // 都由聊天视图的样式表控制，避免局部内联样式覆盖标签背景导致文字“消失”。
        bubble->setObjectName(isPrivate ? QStringLiteral("bubbleMinePrivate")
                                        : QStringLiteral("bubbleMine"));
        bubble->setStyleSheet(isPrivate
            ? QStringLiteral("background-color: #B45309; border-radius: 12px;")
            : QStringLiteral("background-color: #2563EB; border-radius: 12px;"));
    } else {
        bubble->setObjectName(isPrivate ? QStringLiteral("bubblePrivate")
                                        : QStringLiteral("bubbleOther"));
    }
    auto *bubbleLayout = new QVBoxLayout(bubble);
    bubbleLayout->setContentsMargins(10, 7, 10, 8);
    bubbleLayout->setSpacing(2);

    QString metaText;
    if (isPrivate) {
        metaText = QStringLiteral("私聊 · %1 → %2").arg(sender, recipient);
        if (!time.isEmpty())
            metaText += QStringLiteral(" · ") + time;
    } else {
        metaText = (own ? QStringLiteral("我") : sender);
        if (!time.isEmpty())
            metaText += QStringLiteral(" · ") + time;
    }
    QLabel *meta = bubbleLabel(metaText, QStringLiteral("bubbleMeta"), bubble);
    QLabel *body = bubbleLabel(text, QStringLiteral("bubbleText"), bubble);
    if (own) {
        // 标签单独设置文字颜色并显式透明背景，防止父级内联背景样式影响 QLabel。
        meta->setStyleSheet(isPrivate
            ? QStringLiteral("background-color: transparent; color: #FDE68A;")
            : QStringLiteral("background-color: transparent; color: #DBEAFE;"));
        body->setStyleSheet(QStringLiteral(
            "background-color: transparent; color: #FFFFFF;"));
    }
    body->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bubbleLayout->addWidget(meta);
    bubbleLayout->addWidget(body);

    if (own) {
        layout->addStretch(1);
        layout->addWidget(bubble);
    } else {
        auto *avatar = new QLabel(avatarInitial(sender), row);
        avatar->setObjectName(QStringLiteral("chatAvatar"));
        avatar->setAlignment(Qt::AlignCenter);
        avatar->setFixedSize(28, 28);
        avatar->setStyleSheet(QStringLiteral(
            "QLabel { background: %1; color: white; border-radius: 14px; "
            "font-weight: 700; font-size: 12px; }").arg(avatarColor(sender)));
        layout->addWidget(avatar, 0, Qt::AlignTop);
        layout->addWidget(bubble);
        layout->addStretch(1);
    }
    return row;
}

void ChatView::addMessage(const QString &sender, const QString &text, const QString &time,
                          bool own, bool isPrivate, const QString &recipient)
{
    addEntry(createMessageRow(sender, text, time, own, isPrivate, recipient));
}

void ChatView::addSystem(const QString &text, bool alert)
{
    auto *row = new QWidget(m_canvas);
    row->setObjectName(QStringLiteral("messageRow"));
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *label = new QLabel(text, row);
    label->setObjectName(QStringLiteral("systemBubble"));
    label->setProperty("alert", alert ? QStringLiteral("true") : QStringLiteral("false"));
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignCenter);
    label->setMaximumWidth(460);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addStretch(1);
    layout->addWidget(label);
    layout->addStretch(1);
    addEntry(row);
}

void ChatView::addEntry(QWidget *entry)
{
    if (m_entries.size() >= 400) {
        QWidget *oldest = m_entries.takeFirst();
        m_messageLayout->removeWidget(oldest);
        oldest->hide();
        oldest->setParent(nullptr);
        oldest->deleteLater();
    }
    m_messageLayout->insertWidget(m_messageLayout->count() - 1, entry);
    m_entries.append(entry);
    m_stack->setCurrentWidget(m_scroll);
    scrollToBottom();
}

void ChatView::scrollToBottom()
{
    QTimer::singleShot(0, this, [this] {
        if (!m_scroll)
            return;
        m_scroll->ensureWidgetVisible(m_canvas);
        if (QScrollBar *bar = m_scroll->verticalScrollBar())
            bar->setValue(bar->maximum());
    });
}

void ChatView::clearMessages()
{
    for (QWidget *entry : m_entries) {
        m_messageLayout->removeWidget(entry);
        entry->hide();
        entry->setParent(nullptr);
        entry->deleteLater();
    }
    m_entries.clear();
    m_stack->setCurrentWidget(m_emptyPage);
}

int ChatView::messageCount() const
{
    return m_entries.size();
}

void ChatView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!m_entries.isEmpty())
        scrollToBottom();
}
