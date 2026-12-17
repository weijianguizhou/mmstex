#include "app/MainWindow.h"

#include <QApplication>
#include <QCoreApplication>
#include <QStringList>

int main(int argc, char *argv[])
{
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

    QApplication application(argc, argv);
    QApplication::setApplicationName(QStringLiteral("MMSTex"));
    QApplication::setOrganizationName(QStringLiteral("MMSTex"));
    QApplication::setApplicationVersion(QStringLiteral(MMSTEX_VERSION));

    MainWindow window;
    window.show();

    // Paths passed on the command line are opened as tabs. With no files, start
    // with one clean untitled document.
    int opened = 0;
    const QStringList arguments = QCoreApplication::arguments();
    for (int i = 1; i < arguments.size(); ++i) {
        if (!arguments.at(i).startsWith(QLatin1Char('-'))) {
            if (window.openFile(arguments.at(i)))
                ++opened;
        }
    }
    if (opened == 0)
        window.newFile();

    return application.exec();
}

