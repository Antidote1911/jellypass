#include "Crypto.h"
#include "MainWindow.h"
#include "Theme.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QLibraryInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QFileInfo>
#include <QLocale>
#include <QTranslator>
#include <QMessageBox>

#ifdef Q_OS_LINUX
#include <sys/prctl.h>
#include <sys/resource.h>
#endif

int main(int argc, char* argv[])
{
#ifdef Q_OS_LINUX
    // Pas de vidage mémoire (core dump) ni de ptrace par d'autres processus :
    // la mémoire contient les secrets déchiffrés.
    const rlimit noCore{0, 0};
    setrlimit(RLIMIT_CORE, &noCore);
    prctl(PR_SET_DUMPABLE, 0);
#endif

    QApplication app(argc, argv);
    theme::apply(app); // thème sombre (celui de hydra64)
    QApplication::setApplicationName(QStringLiteral("JellyPass"));
    QApplication::setOrganizationName(QStringLiteral("JellyPass"));
    QApplication::setApplicationVersion(QStringLiteral(JELLYPASS_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("jellypass"));
    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("jellypass"), QIcon(QStringLiteral(":/app/jellypass.svg"))));

    // Boutons et boîtes standard de Qt (OK, Annuler, Oui, Non…) dans la langue du système.
    QTranslator qtTranslator;
    if (qtTranslator.load(QLocale(), QStringLiteral("qtbase"), QStringLiteral("_"),
                          QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        QApplication::installTranslator(&qtTranslator);

    if (!crypto::init()) {
        QMessageBox::critical(nullptr, QStringLiteral("JellyPass"),
                              QObject::tr("Impossible d'initialiser Botan (générateur aléatoire du système indisponible)."));
        return 1;
    }

    QCommandLineParser parser;
    parser.setApplicationDescription(QObject::tr("Gestionnaire de mots de passe et d'utilisateurs Jellyfin"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("base"), QObject::tr("Fichier .jpdb à ouvrir"));
    parser.process(app);

    const QString requested = parser.positionalArguments().isEmpty()
                                  ? QString()
                                  : QFileInfo(parser.positionalArguments().constFirst()).absoluteFilePath();

    // Instance unique : si JellyPass tourne déjà (peut-être caché dans la zone de notification), on lui
    // demande d'afficher sa fenêtre, et d'ouvrir la base passée en argument, puis on s'arrête là.
    // Socket dans le dossier privé de l'utilisateur ($XDG_RUNTIME_DIR), accessible à lui seul.
    QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtimeDir.isEmpty())
        runtimeDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    const QString socketName = runtimeDir + QStringLiteral("/jellypass.sock");
    {
        QLocalSocket probe;
        probe.connectToServer(socketName);
        if (probe.waitForConnected(500)) {
            probe.write(requested.toUtf8());
            probe.waitForBytesWritten(1000);
            probe.disconnectFromServer();
            return 0;
        }
    }

    // Fermer la fenêtre peut seulement la cacher : c'est MainWindow qui décide de quitter.
    QApplication::setQuitOnLastWindowClosed(false);

    MainWindow window;
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(socketName); // socket laissée par une instance qui s'est mal terminée
    server.listen(socketName);
    QObject::connect(&server, &QLocalServer::newConnection, &window, [&server, &window] {
        while (QLocalSocket* client = server.nextPendingConnection()) {
            const auto handle = [client, &window] {
                window.activateFromOtherInstance(QString::fromUtf8(client->readAll()));
                client->deleteLater();
            };
            if (client->state() == QLocalSocket::UnconnectedState)
                handle(); // l'autre instance a déjà tout envoyé et s'est déconnectée
            else
                QObject::connect(client, &QLocalSocket::disconnected, &window, handle);
        }
    });

    if (!requested.isEmpty())
        window.openPath(requested);
    window.show();
    return app.exec();
}
