#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace Protocol {

inline constexpr int kMaxFrameBytes = 64 * 1024;
inline constexpr int kMaxMessageChars = 500;
inline constexpr int kMaxNameChars = 16;

struct ClientMessage {
    bool ok = false;
    QString type;
    QString name;
    QString to;
    QString text;
    QString errorCode;
    QString errorText;
};

bool isValidName(const QString &name);
QString normalizeText(const QString &text);
bool isValidText(const QString &text, QString *errorCode = nullptr,
                 QString *errorText = nullptr);

ClientMessage parseClientMessage(const QByteArray &frame);
bool decodeLine(const QByteArray &line, QJsonObject *object, QString *error = nullptr);

QByteArray encodeLine(const QJsonObject &object);
bool takeLine(QByteArray &buffer, QByteArray *line);

QJsonObject makeError(const QString &text, const QString &code = QString());
QJsonObject makeSystem(const QString &text, quint64 sequence,
                       const QString &kind = QString());
QJsonObject makeUserList(const QStringList &users);
QJsonObject makeWelcome(const QString &name, const QStringList &users);

QString timeStamp();

} // namespace Protocol
