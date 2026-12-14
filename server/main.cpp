#include "serverwindow.h"

#include <QApplication>
#include <QFile>
#include <QFont>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setStyle(QStringLiteral("Fusion"));
    app.setApplicationName(QStringLiteral("QtLab4ChatServer"));
    app.setOrganizationName(QStringLiteral("DGUT"));

    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPointSize(9);
    app.setFont(font);

    QFile styleFile(QStringLiteral(":/chat.qss"));
    if (styleFile.open(QIODevice::ReadOnly | QIODevice::Text))
        app.setStyleSheet(QString::fromUtf8(styleFile.readAll()));

    ServerWindow window;
    window.show();
    return app.exec();
}
