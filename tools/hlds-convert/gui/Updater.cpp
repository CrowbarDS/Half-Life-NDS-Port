#include "Updater.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>

#include <filesystem>

#include "Common.hpp"
#include "Fetch.hpp"
#include "Release.hpp"
#include "hlds/Converter.hpp"

using namespace common;

namespace
{
    constexpr qint64 kDay = 24 * 60 * 60;
    constexpr qint64 kMostFile = 512 * 1024 * 1024;
    constexpr const char *kReleases = "https://github.com/CrowbarDS/Half-Life-NDS-Port/releases";
    const QString kWanted = QStringLiteral("updates/look"), kAsked = QStringLiteral("updates/asked"), kNewest = QStringLiteral("updates/newest");

    /// This program's processor, as the releases' files name it.
    QString processor(bool windows)
    {
        const QString arch = QSysInfo::buildCpuArchitecture();
        if (arch == QLatin1String("x86_64"))
            return windows ? QStringLiteral("x64") : arch;
        return arch == QLatin1String("i386") ? QStringLiteral("x86") : arch;
    }
}

Updater::Updater(QObject *parent) : QObject(parent), latest_(QStringLiteral("https://api.github.com/repos/CrowbarDS/Half-Life-NDS-Port/releases/latest"))
{
    start = [](const QString &program, const QStringList &arguments) { return QProcess::startDetached(program, arguments); };
#ifdef Q_OS_WIN
    package_ = QStringLiteral("windows-%1-setup.exe").arg(processor(true));
    folder_ = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/update");
    // (Inno Setup's uninstaller, beside what it put there.)
    kind_ = QFileInfo::exists(QCoreApplication::applicationDirPath() + QStringLiteral("/unins000.exe")) ? Kind::Setup : Kind::Portable;
    // The setup this version came by, if it did.
    QDir(folder_).removeRecursively();
#elif defined(Q_OS_LINUX)
    // (Both are also in the environment of whatever an AppImage of another
    // program starts: only if this program is the one inside.)
    const QString image = QString::fromLocal8Bit(qgetenv("APPIMAGE")), inside = QString::fromLocal8Bit(qgetenv("APPDIR"));
    if (!image.isEmpty() && !inside.isEmpty() &&
        QCoreApplication::applicationFilePath().startsWith(QFileInfo(inside).canonicalFilePath() + QLatin1Char('/')) && QFileInfo(image).isFile())
    {
        kind_ = Kind::AppImage;
        package_ = QStringLiteral("linux-%1.AppImage").arg(processor(false));
        appImage_ = QFileInfo(image).canonicalFilePath();
    }
#endif
    auto *timer = new QTimer(this);
    timer->setInterval(60 * 60 * 1000);
    connect(timer, &QTimer::timeout, this, &Updater::daily);
    timer->start();
}

void Updater::setInstalled(Kind kind, const QString &package, const QString &file, const QString &folder)
{
    kind_ = kind;
    package_ = package;
    appImage_ = file;
    folder_ = folder;
}

QString Updater::newer() const
{
    const QString tag = QSettings().value(kNewest).toString();
    return hlds::install::compareVersions(hlds::kConverterVersion, tag.toStdString()) < 0 ? tag : QString();
}

bool Updater::wanted() { return QSettings().value(kWanted, true).toBool(); }
void Updater::setWanted(bool wanted) { QSettings().setValue(kWanted, wanted); }

QUrl Updater::downloadPage() { return QUrl(QStringLiteral("https://crowbards.github.io/Half-Life-NDS-Port/download.html")); }
QUrl Updater::notes() const { return QUrl(QLatin1String(kReleases) + QStringLiteral("/tag/") + newer()); }

void Updater::turn(State state, const QString &why)
{
    state_ = state;
    why_ = why;
    emit changed();
}

void Updater::daily()
{
    const qint64 now = QDateTime::currentSecsSinceEpoch(), asked = QSettings().value(kAsked, 0).toLongLong();
    // (A clock put back would otherwise have it wait for years.)
    if (wanted() && fetch::possible() && (state_ == State::Idle || state_ == State::Failed) && (now - asked >= kDay || asked > now))
        check();
}

void Updater::ask(std::function<void(const Latest &)> then)
{
    fetch::get(this, latest_, 1024 * 1024, [this, mine = turn_, then = std::move(then)](const fetch::Answer &answer)
               {
                   if (mine != turn_)
                       return;
                   const QJsonObject release = QJsonDocument::fromJson(answer.bytes).object();
                   Latest latest;
                   latest.tag = release.value(QLatin1String("tag_name")).toString();
                   const QString file = QString::fromStdString(hlds::install::releaseFile(latest.tag.toStdString(), package_.toStdString()));
                   if (!answer.ok || file.isEmpty())
                   {
                       turn(State::Failed, answer.ok ? QStringLiteral("GitHub's answer was not understood.")
                                                     : QStringLiteral("GitHub could not be asked: %1.").arg(answer.why));
                       return;
                   }
                   for (const QJsonValue &one : release.value(QLatin1String("assets")).toArray())
                   {
                       const QString name = one.toObject().value(QLatin1String("name")).toString();
                       const QUrl url(one.toObject().value(QLatin1String("browser_download_url")).toString());
                       if (name == file)
                           latest.file = url;
                       else if (name == QLatin1String("SHA256SUMS.txt"))
                           latest.sums = url;
                   }
                   QSettings().setValue(kAsked, QDateTime::currentSecsSinceEpoch());
                   QSettings().setValue(kNewest, latest.tag);
                   answered_ = true;
                   then(latest);
               });
}

void Updater::check()
{
    if (state_ != State::Idle && state_ != State::Failed)
        return;
    turn(State::Asking);
    ask([this](const Latest &) { turn(State::Idle); });
}

void Updater::update()
{
    if (state_ == State::Waiting)
    {
        putIn();
        return;
    }
    if (kind_ == Kind::Elsewhere || (state_ != State::Idle && state_ != State::Failed))
        return;
    permille_ = -1;
    turn(State::Fetching);
    // (Asked again: the release may not be the one it was when it was found.)
    ask([this](const Latest &latest)
        {
            if (newer().isEmpty())
            {
                turn(State::Idle);
                return;
            }
            if (!latest.file.isValid() || !latest.sums.isValid())
            {
                turn(State::Failed, QStringLiteral("%1 has no file for this computer yet.").arg(latest.tag));
                return;
            }
            fetch::get(this, latest.sums, 64 * 1024, [this, mine = turn_, latest](const fetch::Answer &answer)
                       {
                           if (mine != turn_)
                               return;
                           if (!answer.ok)
                               turn(State::Failed, QStringLiteral("It could not be downloaded: %1.").arg(answer.why));
                           else
                               fetchFile(latest, answer.bytes);
                       });
        });
}

void Updater::fetchFile(const Latest &latest, const QByteArray &sums)
{
    const std::string name = hlds::install::releaseFile(latest.tag.toStdString(), package_.toStdString());
    const QByteArray sum = QByteArray::fromStdString(hlds::install::sumOf(sums.toStdString(), name));
    if (sum.isEmpty())
    {
        turn(State::Failed, QStringLiteral("%1 does not say what its file must be.").arg(latest.tag));
        return;
    }
    // (An AppImage beside the one it replaces: on the same disk, so that
    // putting it in is one step, all or nothing.)
    if (kind_ != Kind::AppImage)
        QDir().mkpath(folder_);
    fetched_ = kind_ == Kind::AppImage ? appImage_ + QStringLiteral(".new") : folder_ + QLatin1Char('/') + QString::fromStdString(name);
    stop_ = fetch::toFile(
        this, latest.file, fetched_, kMostFile,
        [this, mine = turn_](int permille)
        {
            if (mine != turn_ || permille == permille_)
                return;
            permille_ = permille;
            emit changed();
        },
        [this, mine = turn_, sum](const fetch::Answer &answer)
        {
            if (mine != turn_)
                return;
            if (!answer.ok)
                turn(State::Failed, QStringLiteral("It could not be downloaded: %1.").arg(answer.why));
            else if (answer.bytes != sum)
            {
                QFile::remove(fetched_);
                turn(State::Failed, QStringLiteral("What was downloaded is damaged: nothing was changed."));
            }
            else
                putIn();
        });
}

void Updater::putIn()
{
    if (busy && busy())
    {
        turn(State::Waiting);
        return;
    }
    QStringList arguments;
    QString program = fetched_;
    if (kind_ == Kind::AppImage)
    {
        const std::filesystem::path from = fetched_.toStdWString(), to = appImage_.toStdWString();
        std::error_code ec;
        const std::filesystem::perms was = std::filesystem::status(to, ec).permissions();
        if (!ec)
            std::filesystem::permissions(from, was | std::filesystem::perms::owner_exec, ec);
        if (!ec)
            std::filesystem::rename(from, to, ec);
        if (ec)
        {
            QFile::remove(fetched_);
            turn(State::Failed, QStringLiteral("%1 could not be replaced: %2.").arg(appImage_, QString::fromLocal8Bit(ec.message().c_str())));
            return;
        }
        program = appImage_;
    }
    else if (kind_ == Kind::Setup)
        // (tools/package/windows/hlds-convert.iss: no questions, and the hub
        // opened again after.)
        arguments << QStringLiteral("/SILENT") << QStringLiteral("/SUPPRESSMSGBOXES") << QStringLiteral("/NORESTART") << QStringLiteral("/hubupdate=yes");
    if (!start(program, arguments))
    {
        turn(State::Failed, kind_ == Kind::AppImage ? QStringLiteral("The new version is in place, but did not start: open it again yourself.")
                                                    : QStringLiteral("The new version's setup did not start."));
        return;
    }
    turn(State::Idle);
    emit replaced();
}

void Updater::stop()
{
    if (state_ != State::Fetching)
        return;
    ++turn_;
    if (stop_)
        stop_();
    stop_ = nullptr;
    turn(State::Idle);
}
