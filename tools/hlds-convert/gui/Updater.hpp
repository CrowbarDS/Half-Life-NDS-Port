#pragma once

// The hub's own new versions: whether there is one (GitHub is asked once a
// day at the most), and putting it in, where this program can -- the Windows
// setup, and the AppImage. Nothing is put in unless the player says so.

#include <QObject>
#include <QStringList>
#include <QUrl>

#include <functional>

class QTimer;

class Updater : public QObject
{
    Q_OBJECT
public:
    /// How this program got onto this computer.
    enum class Kind
    {
        Setup,     ///< Windows, by its setup: the new one's is run
        Portable,  ///< Windows, a folder unpacked: the setup is offered
        AppImage,  ///< the file is replaced
        Elsewhere, ///< a package, or an app put somewhere: the page is shown
    };
    enum class State
    {
        Idle,
        Asking,
        Fetching,
        Waiting, ///< fetched: it goes in once the hub is done with a card
        Failed,
    };

    explicit Updater(QObject *parent = nullptr);

    /// Told apart by where the program is.
    Kind kind() const { return kind_; }
    State state() const { return state_; }
    /// The version that is out, if it is newer than this one.
    QString newer() const;
    /// Asked since the program began, and answered.
    bool answered() const { return answered_; }
    /// Thousandths fetched; -1: not known.
    int permille() const { return permille_; }
    const QString &why() const { return why_; }

    static bool wanted();
    static void setWanted(bool wanted);
    /// Asks, if the player lets it and a day has gone by.
    void daily();
    void check();
    /// Fetches the new version, checks it and puts it in: the program then
    /// ends, and the new one starts.
    void update();
    void stop();
    /// What the hub is doing that must be done first.
    std::function<bool()> busy;

    static QUrl downloadPage();
    /// What is new in newer().
    QUrl notes() const;

    /// (hlds-install-check: another place to ask, another program to replace,
    /// and what is started in place of the real one.)
    void setSource(const QUrl &latest) { latest_ = latest; }
    void setInstalled(Kind kind, const QString &package, const QString &file, const QString &folder);
    std::function<bool(const QString &program, const QStringList &arguments)> start;

signals:
    void changed();
    /// The new version has been started: this one ends.
    void replaced();

private:
    struct Latest
    {
        QString tag;
        QUrl sums, file;
    };
    void ask(std::function<void(const Latest &)> then);
    void fetchFile(const Latest &latest, const QByteArray &sums);
    void putIn();
    void turn(State state, const QString &why = {});

    Kind kind_ = Kind::Elsewhere;
    QString package_; ///< the release's file for this program: "windows-x64-setup.exe"
    QString appImage_;
    QString folder_; ///< where a setup is fetched to
    QString fetched_;
    QUrl latest_;
    State state_ = State::Idle;
    bool answered_ = false;
    int permille_ = -1;
    QString why_;
    std::function<void()> stop_;
    int turn_ = 0; ///< raised by stop(): what was asked for before it is dropped
};
