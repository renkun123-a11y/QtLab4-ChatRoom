#include "appinfo.h"

namespace AppInfo {

QString appName()
{
    return QStringLiteral("多用户聊天室");
}

QString studentName()
{
    return QStringLiteral("张梓鸿");
}

QString studentId()
{
    return QStringLiteral("2024414300227");
}

QString className()
{
    return QStringLiteral("24软卓2班");
}

QString developerInfo()
{
    return QStringLiteral("开发者 %1（%2） | %3")
        .arg(studentName(), studentId(), className());
}

QString serverWindowTitle()
{
    return QStringLiteral("%1 - 服务器 - %2 %3")
        .arg(appName(), studentName(), studentId());
}

QString clientWindowTitle()
{
    return QStringLiteral("%1 - 客户端 - %2 %3")
        .arg(appName(), studentName(), studentId());
}

} // namespace AppInfo
