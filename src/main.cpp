#include "Crypto.h"
#include "MainWindow.h"
#include "Theme.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QLibraryInfo>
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

    MainWindow window;
    if (!parser.positionalArguments().isEmpty())
        window.openPath(parser.positionalArguments().constFirst());
    window.show();
    return app.exec();
}
