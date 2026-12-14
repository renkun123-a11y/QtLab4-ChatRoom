#include "protocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QTime>

namespace {

const QStringList &reservedNames()
{
    static const QStringList names = {
        QStringLiteral("所有人"),
        QStringLiteral("系统"),
        QStringLiteral("服务器")
    };
    return names;
}

QJsonArray toArray(const QStringList &users)
{
    QJsonArray array;
    for (const QString &user : users)
        array.append(user);
    return array;
}

} // namespace

namespace Protocol {

bool isValidName(const QString &rawName)
{
    const QString name = rawName.trimmed();
    if (name.isEmpty() || name.size() < 2 || name.size() > kMaxNameChars)
        return false;
    if (name != rawName)
        return false;
    if (reservedNames().contains(name, Qt::CaseInsensitive))
        return false;

    for (const QChar ch : name) {
        if (ch == QLatin1Char('_'))
            continue;
        if (!ch.isLetterOrNumber())
            return false;
    }
    return true;
}

QString normalizeText(const QString &text)
{
    QString result;
    result.reserve(text.size());
    bool pendingSpace = false;
    for (const QChar ch : text) {
        if (ch.isSpace()) {
            pendingSpace = !result.isEmpty();
            continue;
        }
        if (pendingSpace) {
            result.append(QLatin1Char(' '));
            pendingSpace = false;
        }
        result.append(ch);
    }
    return result;
}

bool isValidText(const QString &text, QString *errorCode, QString *errorText)
{
    if (text.trimmed().isEmpty()) {
        if (errorCode)
            *errorCode = QStringLiteral("empty_text");
        if (errorText)
            *errorText = QStringLiteral("消息内容不能为空。");
        return false;
    }
    if (text.size() > kMaxMessageChars) {
        if (errorCode)
            *errorCode = QStringLiteral("text_too_long");
        if (errorText)
            *errorText = QStringLiteral("单条消息不能超过 %1 个字符。").arg(kMaxMessageChars);
        return false;
    }
    return true;
}

bool decodeLine(const QByteArray &line, QJsonObject *object, QString *error)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(line, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (error)
            *error = QStringLiteral("JSON 解析失败：%1").arg(parseError.errorString());
        return false;
    }
    if (!document.isObject()) {
        if (error)
            *error = QStringLiteral("JSON 顶层必须是对象。");
        return false;
    }
    if (object)
        *object = document.object();
    return true;
}

ClientMessage parseClientMessage(const QByteArray &frame)
{
    ClientMessage message;
    QJsonObject object;
    QString error;
    if (!decodeLine(frame, &object, &error)) {
        message.errorCode = QStringLiteral("invalid_json");
        message.errorText = error;
        return message;
    }

    message.type = object.value(QStringLiteral("type")).toString().trimmed().toLower();
    if (message.type.isEmpty()) {
        message.errorCode = QStringLiteral("missing_type");
        message.errorText = QStringLiteral("缺少消息类型 type。");
        return message;
    }

    if (message.type == QStringLiteral("join")) {
        const QString rawName = object.value(QStringLiteral("name")).toString();
        const QString name = rawName.trimmed();
        if (!isValidName(rawName)) {
            message.errorCode = QStringLiteral("invalid_name");
            message.errorText =
                QStringLiteral("昵称需为 2–%1 位中文、字母、数字或下划线，且不能使用保留名称。")
                    .arg(kMaxNameChars);
            return message;
        }
        message.name = name;
        message.ok = true;
        return message;
    }

    if (message.type == QStringLiteral("chat")) {
        const QString rawText = object.value(QStringLiteral("text")).toString();
        const QString text = normalizeText(rawText);
        if (!isValidText(text, &message.errorCode, &message.errorText))
            return message;
        message.text = text;
        message.ok = true;
        return message;
    }

    if (message.type == QStringLiteral("private")) {
        const QString rawTo = object.value(QStringLiteral("to")).toString();
        const QString to = rawTo.trimmed();
        if (!isValidName(rawTo)) {
            message.errorCode = QStringLiteral("invalid_recipient");
            message.errorText = QStringLiteral("收件人昵称不合法。");
            return message;
        }
        const QString rawText = object.value(QStringLiteral("text")).toString();
        const QString text = normalizeText(rawText);
        if (!isValidText(text, &message.errorCode, &message.errorText))
            return message;
        message.to = to;
        message.text = text;
        message.ok = true;
        return message;
    }

    if (message.type == QStringLiteral("leave")) {
        message.ok = true;
        return message;
    }

    message.errorCode = QStringLiteral("invalid_type");
    message.errorText = QStringLiteral("未知的消息类型：%1").arg(message.type);
    return message;
}

QByteArray encodeLine(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact) + '\n';
}

bool takeLine(QByteArray &buffer, QByteArray *line)
{
    const int newline = buffer.indexOf('\n');
    if (newline < 0)
        return false;
    QByteArray current = buffer.left(newline);
    buffer.remove(0, newline + 1);
    if (current.endsWith('\r'))
        current.chop(1);
    if (line)
        *line = current;
    return true;
}

QJsonObject makeError(const QString &text, const QString &code)
{
    QJsonObject object;
    object.insert(QStringLiteral("type"), QStringLiteral("error"));
    object.insert(QStringLiteral("text"), text);
    if (!code.isEmpty())
        object.insert(QStringLiteral("code"), code);
    object.insert(QStringLiteral("ts"), timeStamp());
    return object;
}

QJsonObject makeSystem(const QString &text, quint64 sequence, const QString &kind)
{
    QJsonObject object;
    object.insert(QStringLiteral("type"), QStringLiteral("system"));
    object.insert(QStringLiteral("text"), text);
    object.insert(QStringLiteral("ts"), timeStamp());
    object.insert(QStringLiteral("seq"), QJsonValue(static_cast<qint64>(sequence)));
    if (!kind.isEmpty())
        object.insert(QStringLiteral("kind"), kind);
    return object;
}

QJsonObject makeUserList(const QStringList &users)
{
    QJsonObject object;
    object.insert(QStringLiteral("type"), QStringLiteral("userlist"));
    object.insert(QStringLiteral("users"), toArray(users));
    object.insert(QStringLiteral("count"), users.size());
    return object;
}

QJsonObject makeWelcome(const QString &name, const QStringList &users)
{
    QJsonObject object;
    object.insert(QStringLiteral("type"), QStringLiteral("welcome"));
    object.insert(QStringLiteral("name"), name);
    object.insert(QStringLiteral("users"), toArray(users));
    object.insert(QStringLiteral("count"), users.size());
    object.insert(QStringLiteral("text"), QStringLiteral("已加入聊天室。"));
    object.insert(QStringLiteral("ts"), timeStamp());
    return object;
}

QString timeStamp()
{
    return QTime::currentTime().toString(QStringLiteral("HH:mm:ss"));
}

} // namespace Protocol
