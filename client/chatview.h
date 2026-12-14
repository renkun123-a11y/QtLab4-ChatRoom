#pragma once

#include <QList>
#include <QWidget>

class QLabel;
class QScrollArea;
class QShowEvent;
class QStackedWidget;
class QVBoxLayout;

class ChatView : public QWidget
{
public:
    explicit ChatView(QWidget *parent = nullptr);

    void setEmptyText(const QString &text);
    void addMessage(const QString &sender, const QString &text, const QString &time,
                    bool own, bool isPrivate = false,
                    const QString &recipient = QString());
    void addSystem(const QString &text, bool alert = false);
    void clearMessages();
    int messageCount() const;

protected:
    void showEvent(QShowEvent *event) override;

private:
    QWidget *createMessageRow(const QString &sender, const QString &text,
                              const QString &time, bool own, bool isPrivate,
                              const QString &recipient);
    void addEntry(QWidget *entry);
    void scrollToBottom();

    QStackedWidget *m_stack = nullptr;
    QWidget *m_emptyPage = nullptr;
    QLabel *m_emptyLabel = nullptr;
    QScrollArea *m_scroll = nullptr;
    QWidget *m_canvas = nullptr;
    QVBoxLayout *m_messageLayout = nullptr;
    QList<QWidget *> m_entries;
};
