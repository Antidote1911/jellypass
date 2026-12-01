#include "GroupIcons.h"

#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QSvgRenderer>

namespace GroupIcons {

const QList<IconInfo>& icons()
{
    static const QList<IconInfo> list = {
        {"folder", QStringLiteral("Dossier")},
        {"folder-lock", QStringLiteral("Dossier privé")},
        {"folder-heart", QStringLiteral("Dossier favori")},
        {"house", QStringLiteral("Maison")},
        {"globe", QStringLiteral("Internet")},
        {"mail", QStringLiteral("E-mail")},
        {"message-circle", QStringLiteral("Messagerie")},
        {"landmark", QStringLiteral("Banque")},
        {"wallet", QStringLiteral("Portefeuille")},
        {"credit-card", QStringLiteral("Carte")},
        {"piggy-bank", QStringLiteral("Épargne")},
        {"receipt", QStringLiteral("Factures")},
        {"chart-line", QStringLiteral("Finances")},
        {"bitcoin", QStringLiteral("Crypto")},
        {"shopping-cart", QStringLiteral("Achats")},
        {"shopping-bag", QStringLiteral("Boutiques")},
        {"gift", QStringLiteral("Cadeaux")},
        {"briefcase", QStringLiteral("Travail")},
        {"building-2", QStringLiteral("Entreprise")},
        {"graduation-cap", QStringLiteral("Études")},
        {"book-open", QStringLiteral("Lecture")},
        {"newspaper", QStringLiteral("Presse")},
        {"file-text", QStringLiteral("Administratif")},
        {"calendar", QStringLiteral("Agenda")},
        {"heart-pulse", QStringLiteral("Santé")},
        {"stethoscope", QStringLiteral("Médecin")},
        {"pill", QStringLiteral("Pharmacie")},
        {"plane", QStringLiteral("Voyages")},
        {"car", QStringLiteral("Voiture")},
        {"train-front", QStringLiteral("Transports")},
        {"map-pin", QStringLiteral("Lieux")},
        {"utensils", QStringLiteral("Restaurants")},
        {"coffee", QStringLiteral("Loisirs")},
        {"gamepad-2", QStringLiteral("Jeux")},
        {"film", QStringLiteral("Films")},
        {"clapperboard", QStringLiteral("Streaming")},
        {"jellyfin", QStringLiteral("Jellyfin")}, // logo officiel, en couleurs (non recoloré)
        {"tv", QStringLiteral("Télévision")},
        {"music", QStringLiteral("Musique")},
        {"headphones", QStringLiteral("Audio")},
        {"image", QStringLiteral("Images")},
        {"camera", QStringLiteral("Photo")},
        {"video", QStringLiteral("Vidéo")},
        {"code", QStringLiteral("Développement")},
        {"terminal", QStringLiteral("Terminal")},
        {"server", QStringLiteral("Serveur")},
        {"database", QStringLiteral("Base de données")},
        {"cloud", QStringLiteral("Cloud")},
        {"wifi", QStringLiteral("Wi-Fi")},
        {"network", QStringLiteral("Réseau")},
        {"router", QStringLiteral("Box / routeur")},
        {"monitor", QStringLiteral("Ordinateur")},
        {"laptop", QStringLiteral("Portable")},
        {"smartphone", QStringLiteral("Smartphone")},
        {"phone", QStringLiteral("Téléphone")},
        {"printer", QStringLiteral("Imprimante")},
        {"hard-drive", QStringLiteral("Disque")},
        {"key-round", QStringLiteral("Clés")},
        {"lock", QStringLiteral("Cadenas")},
        {"shield", QStringLiteral("Sécurité")},
        {"shield-check", QStringLiteral("Protégé")},
        {"user", QStringLiteral("Personnel")},
        {"users", QStringLiteral("Famille")},
        {"baby", QStringLiteral("Enfants")},
        {"dog", QStringLiteral("Animaux")},
        {"zap", QStringLiteral("Électricité")},
        {"droplet", QStringLiteral("Eau")},
        {"flame", QStringLiteral("Gaz / chauffage")},
        {"wrench", QStringLiteral("Bricolage")},
        {"settings", QStringLiteral("Paramètres")},
        {"star", QStringLiteral("Étoile")},
        {"heart", QStringLiteral("Cœur")},
        {"bookmark", QStringLiteral("Marque-page")},
        {"tag", QStringLiteral("Étiquette")},
        {"circle-help", QStringLiteral("Divers")},
    };
    return list;
}

const QList<ColorInfo>& colors()
{
    static const QList<ColorInfo> list = {
        {QString(), QStringLiteral("Automatique (couleur du texte)")},
        {QStringLiteral("#e74c3c"), QStringLiteral("Rouge")},
        {QStringLiteral("#e67e22"), QStringLiteral("Orange")},
        {QStringLiteral("#f1c40f"), QStringLiteral("Jaune")},
        {QStringLiteral("#27ae60"), QStringLiteral("Vert")},
        {QStringLiteral("#16a085"), QStringLiteral("Turquoise")},
        {QStringLiteral("#3498db"), QStringLiteral("Bleu")},
        {QStringLiteral("#9b59b6"), QStringLiteral("Violet")},
        {QStringLiteral("#e84393"), QStringLiteral("Rose")},
        {QStringLiteral("#7f8c8d"), QStringLiteral("Gris")},
    };
    return list;
}

bool exists(const QString& name)
{
    return !name.isEmpty() && QFile::exists(QStringLiteral(":/groups/%1.svg").arg(name));
}

QIcon icon(const QString& name, const QString& color)
{
    const QString file = exists(name) ? name : QStringLiteral("folder");
    const QColor c = QColor::isValidColorName(color) ? QColor::fromString(color)
                                                     : QGuiApplication::palette().color(QPalette::WindowText);

    static QHash<QString, QIcon> cache;
    const QString key = file + QLatin1Char('|') + c.name();
    if (const auto it = cache.constFind(key); it != cache.cend())
        return *it;

    QFile f(QStringLiteral(":/groups/%1.svg").arg(file));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QByteArray svg = f.readAll();
    svg.replace("currentColor", c.name().toLatin1());

    QSvgRenderer renderer(svg);
    QIcon result;
    // Plusieurs tailles nettes (et leurs équivalents HiDPI) plutôt qu'une mise à l'échelle floue.
    // Version « désactivée » dessinée à part, très estompée : le grisé automatique de Qt est à peine
    // visible sur des icônes au trait d'une seule couleur (barre d'outils).
    for (int size : {16, 22, 24, 32, 48, 64, 96}) {
        for (const QIcon::Mode mode : {QIcon::Normal, QIcon::Disabled}) {
            QPixmap pm(size, size);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            if (mode == QIcon::Disabled)
                p.setOpacity(0.25);
            renderer.render(&p, QRectF(0, 0, size, size));
            p.end();
            result.addPixmap(pm, mode);
        }
    }
    cache.insert(key, result);
    return result;
}

QString migrateLegacyName(const QString& themeName)
{
    static const QHash<QString, QString> map = {
        {"folder", "folder"},
        {"internet-web-browser", "globe"},
        {"internet-mail", "mail"},
        {"mail-message", "message-circle"},
        {"view-bank-account", "landmark"},
        {"wallet-open", "wallet"},
        {"office-chart-line", "chart-line"},
        {"x-office-calendar", "calendar"},
        {"x-office-document", "file-text"},
        {"applications-games", "gamepad-2"},
        {"input-gaming", "gamepad-2"},
        {"network-server", "server"},
        {"network-wireless", "wifi"},
        {"computer", "monitor"},
        {"smartphone", "smartphone"},
        {"phone", "phone"},
        {"dialog-password", "key-round"},
        {"security-high", "shield"},
        {"system-users", "users"},
        {"user-home", "house"},
    };
    if (exists(themeName))
        return themeName;
    return map.value(themeName, QStringLiteral("folder"));
}

} // namespace GroupIcons
