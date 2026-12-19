#include "app/MainWindow.h"
#include "app/Theme.h"

#include <QApplication>
#include <QCoreApplication>
#include <QIcon>
#include <QStringList>

int main(int argc, char *argv[])
{
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);

    QApplication application(argc, argv);
    QApplication::setApplicationName(QStringLiteral("MMSTex"));
    QApplication::setOrganizationName(QStringLiteral("MMSTex"));
    QApplication::setApplicationVersion(QStringLiteral(MMSTEX_VERSION));
    application.setWindowIcon(QIcon(QStringLiteral(":/icons/app.png")));
    mmstex::theme::apply(application);

    MainWindow window;
    window.show();

    // Paths passed on the command line are opened as tabs. A bare integer or
    // --line N is used by external viewers for inverse SyncTeX search, e.g.
    // "MMSTex.exe "%f" %l". With no files, start with one untitled document.
    int targetLine = 0;
    QStringList paths;
    const QStringList arguments = QCoreApplication::arguments();
    for (int i = 1; i < arguments.size(); ++i) {
        const QString argument = arguments.at(i);
        if (argument == QLatin1String("--line") && i + 1 < arguments.size()) {
            targetLine = arguments.at(++i).toInt();
            continue;
        }
        if (argument.startsWith(QLatin1String("--line="))) {
            targetLine = argument.mid(7).toInt();
            continue;
        }
        if (argument.startsWith(QLatin1Char('-')))
            continue;
        bool isNumber = false;
        const int number = argument.toInt(&isNumber);
        if (isNumber) {
            if (targetLine == 0)
                targetLine = number;
            continue;
        }
        paths << argument;
    }

    int opened = 0;
    QString firstOpened;
    for (const QString &path : paths) {
        if (window.openFile(path)) {
            if (opened == 0)
                firstOpened = path;
            ++opened;
        }
    }
    if (opened > 0 && targetLine > 0)
        window.openFileAtLine(firstOpened, targetLine);
    if (opened == 0)
        window.newFile();

    return application.exec();
}
