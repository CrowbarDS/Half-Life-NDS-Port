// hlds-convert-gui: the hub. See Hub.hpp.

#include <clocale>
#include <cstdio>
#include <cstring>

#include <QApplication>
#include <QSslSocket>

#include "Common.hpp"
#include "Hub.hpp"
#include "InstallWorker.hpp"
#include "hlds/Converter.hpp"

int main(int argc, char *argv[])
{
    // (Started again by the installer to convert one map: no window.)
    if (argc > 1 && std::strcmp(argv[1], InstallWorker::kCookOne) == 0)
        return InstallWorker::cookOneMain(argc, argv);
    QApplication app(argc, argv);
    // (Qt took the system's locale for the C library: numbers with a '.'.)
    std::setlocale(LC_NUMERIC, "C");
    // Where QSettings keeps the folder last used, and the cache goes.
    QApplication::setOrganizationName(QStringLiteral("hlds"));
    QApplication::setApplicationName(QStringLiteral("hlds-convert"));
    QApplication::setApplicationVersion(QString::fromLatin1(hlds::kConverterVersion));
    QApplication::setApplicationDisplayName(QString::fromLatin1(common::kProgramName));
    // (The desktop file it is started from, on Linux: a Wayland desktop
    // finds its name and icon by it.)
    QGuiApplication::setDesktopFileName(QStringLiteral("hlds-convert-gui"));

    // (Asked once the window system is up: so it also says the program and
    // what it was packaged with run on this system.)
    if (QApplication::arguments().contains(QStringLiteral("--version")))
    {
        std::printf("hlds-convert-gui %s\n", hlds::kConverterVersion);
        // (And whether what it was packaged with lets it ask the Internet.)
        std::printf("TLS: %s\n", QSslSocket::supportsSsl() ? qPrintable(QSslSocket::sslLibraryVersionString()) : "none");
        return 0;
    }

    common::applyTheme(app);
    Hub window;
    window.show();
    return app.exec();
}
