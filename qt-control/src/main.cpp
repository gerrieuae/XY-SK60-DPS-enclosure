#include <QApplication>
#include <QIcon>

#include "mainWindow.h"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    QIcon appIcon;
    for (int size : {16, 24, 32, 48, 64, 128, 256})
    {
        appIcon.addFile(QStringLiteral(":/icons/icon-%1.png").arg(size), QSize(size, size));
    }
    app.setWindowIcon(appIcon);

    MainWindow window;
    window.show();

    return app.exec();
}
