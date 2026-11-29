// hlds-convert-gui: the installer. See Installer.hpp.

#include <cstdio>

#include <QApplication>

#include "Installer.hpp"
#include "hlds/Converter.hpp"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    // Where QSettings keeps the folder last used, and the cache goes.
    QApplication::setOrganizationName(QStringLiteral("hlds"));
    QApplication::setApplicationName(QStringLiteral("hlds-convert"));
    QApplication::setApplicationVersion(QString::fromLatin1(hlds::kConverterVersion));
    // (The desktop file it is started from, on Linux: a Wayland desktop
    // finds its name and icon by it.)
    QGuiApplication::setDesktopFileName(QStringLiteral("hlds-convert-gui"));

    // (Asked once the window system is up: so it also says the program and
    // what it was packaged with run on this system.)
    if (QApplication::arguments().contains(QStringLiteral("--version")))
    {
        std::printf("hlds-convert-gui %s\n", hlds::kConverterVersion);
        return 0;
    }

    Installer window;
    window.show();
    return app.exec();
}
