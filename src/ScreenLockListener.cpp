#include "ScreenLockListener.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>

namespace {

const QString Login1 = QStringLiteral("org.freedesktop.login1");

// Chemin D-Bus de la session logind de ce programme (vide si elle est introuvable).
QString sessionPath(const QDBusConnection& bus)
{
    QDBusInterface manager(Login1, QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"),
                           bus);
    if (!manager.isValid())
        return {};
    const QString id = qEnvironmentVariable("XDG_SESSION_ID");
    if (!id.isEmpty()) {
        const QDBusReply<QDBusObjectPath> reply = manager.call(QStringLiteral("GetSession"), id);
        if (reply.isValid())
            return reply.value().path();
    }
    const QDBusReply<QDBusObjectPath> byPid =
        manager.call(QStringLiteral("GetSessionByPID"), static_cast<quint32>(QCoreApplication::applicationPid()));
    if (byPid.isValid())
        return byPid.value().path();

    // Programme lancé hors de la session (service de l'utilisateur) : session graphique de l'utilisateur.
    QDBusInterface user(Login1, QStringLiteral("/org/freedesktop/login1/user/self"),
                        QStringLiteral("org.freedesktop.DBus.Properties"), bus);
    const QDBusReply<QDBusVariant> display =
        user.call(QStringLiteral("Get"), QStringLiteral("org.freedesktop.login1.User"), QStringLiteral("Display"));
    if (display.isValid()) {
        const auto arg = display.value().variant().value<QDBusArgument>();
        QString sessionId;
        QDBusObjectPath path;
        arg.beginStructure();
        arg >> sessionId >> path;
        arg.endStructure();
        if (path.path().size() > 1)
            return path.path();
    }
    return {};
}

} // namespace

ScreenLockListener::ScreenLockListener(QObject* parent)
    : QObject(parent)
{
    QDBusConnection system = QDBusConnection::systemBus();
    if (system.isConnected()) {
        system.connect(Login1, QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"),
                       QStringLiteral("PrepareForSleep"), this, SLOT(onPrepareForSleep(bool)));
        // Session introuvable : chemin vide, donc le verrouillage de n'importe quelle session (au pire,
        // la base est verrouillée une fois de trop).
        system.connect(Login1, sessionPath(system), QStringLiteral("org.freedesktop.login1.Session"), QStringLiteral("Lock"),
                       this, SLOT(onSessionLock()));
    }

    QDBusConnection session = QDBusConnection::sessionBus();
    if (session.isConnected()) {
        const std::pair<const char*, const char*> screenSavers[] = {
            {"org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver"},
            {"org.freedesktop.ScreenSaver", "/ScreenSaver"},
            {"org.gnome.ScreenSaver", "/org/gnome/ScreenSaver"},
            {"org.cinnamon.ScreenSaver", "/org/cinnamon/ScreenSaver"},
        };
        for (const auto& [interface, path] : screenSavers)
            session.connect(QString(), QString::fromLatin1(path), QString::fromLatin1(interface),
                            QStringLiteral("ActiveChanged"), this, SLOT(onScreenSaverActive(bool)));
    }
}

void ScreenLockListener::onPrepareForSleep(bool starting)
{
    if (starting) // true : l'ordinateur va se mettre en veille ; false : il se réveille
        emit lockRequested();
}

void ScreenLockListener::onSessionLock()
{
    emit lockRequested();
}

void ScreenLockListener::onScreenSaverActive(bool active)
{
    if (active)
        emit lockRequested();
}
