#pragma once

#include "Crypto.h"

#include <QDateTime>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <memory>

struct Group
{
    QUuid id;
    QString name;
    QString icon;          // icône intégrée (Lucide), ex. "landmark" ; vide = dossier
    QString color;         // couleur de l'icône "#rrggbb" (vide = couleur du texte)
    QByteArray customIcon; // image personnalisée (PNG), prioritaire sur `icon`
};

struct Attachment
{
    QString name;    // nom de fichier d'origine
    QByteArray data; // contenu (chiffré avec le reste de la base sur le disque)
};

struct PasswordEntry
{
    QUuid id;
    QUuid groupId;
    QString title;
    QString username;
    QString password;
    QString url;
    QString notes;
    QList<Attachment> attachments;
    QString icon;          // icône intégrée (Lucide) ; vide = clé par défaut
    QString color;         // couleur de l'icône "#rrggbb" (vide = couleur du texte)
    QByteArray customIcon; // image personnalisée (PNG), prioritaire sur `icon`
    QDateTime created;
    QDateTime modified;
};

struct JellyfinUser
{
    QUuid id;
    QString serverId;      // identifiant de l'utilisateur côté Jellyfin (vide = non lié)
    QString username;      // pseudo (nom de connexion Jellyfin)
    QString realName;
    QString email;
    QString password;
    QString notes;
    bool allLibraries = true;
    QStringList libraryIds;
    QString seerrEmail;    // dernier e-mail envoyé à Jellyseerr (pour ne renvoyer qu'en cas de changement)
    QList<Attachment> attachments;
    QString icon;          // icône intégrée (Lucide) ; vide = silhouette par défaut
    QString color;         // couleur de l'icône "#rrggbb" (vide = couleur du texte)
    QByteArray customIcon; // image personnalisée (PNG), prioritaire sur `icon`
    QDateTime created;
    QDateTime modified;
};

struct JellyfinConfig
{
    QString serverUrl;
    QString apiKey;
    QString seerrUrl;      // Jellyseerr (optionnel)
    QString seerrApiKey;
    QMap<QString, QString> libraries; // cache id -> nom, pour l'affichage hors ligne
};

// Les modifications sont préparées sur une copie implicitement partagée des données Qt.
struct DatabaseData
{
    PasswordEntry* findEntry(const QUuid& id);
    JellyfinUser* findJellyfinUser(const QUuid& id);
    Group* findGroup(const QUuid& id);

    // Corbeille : groupe spécial créé au premier envoi (null si pas encore créée).
    Group* recycleBin(bool create);
    bool isRecycleBin(const QUuid& groupId) const { return !recycleBinId.isNull() && groupId == recycleBinId; }

    QList<Group> groups;
    QList<PasswordEntry> entries;
    QList<JellyfinUser> jellyfinUsers;
    JellyfinConfig jellyfin;
    QUuid recycleBinId;

private:
    friend class Database;
    QByteArray toJson() const;
};

class Database : public DatabaseData
{
public:
    static std::unique_ptr<Database> create(const QString& path, const QString& masterPassword, QString* error);
    static std::unique_ptr<Database> open(const QString& path, const QString& masterPassword, QString* error);

    bool saveChanges(const DatabaseData& data, QString* error);
    bool changeMasterPassword(const QString& newPassword, QString* error);

    QString path() const { return m_path; }
    // Copie de sauvegarde laissée par la conversion d'une base d'un ancien format lors de son ouverture
    // (vide si la base n'a pas été convertie).
    QString upgradeBackup() const { return m_upgradeBackup; }

private:
    Database() = default;
    bool write(const DatabaseData& data, QString* error) const;
    bool fromJson(const QByteArray& json);

    QString m_path;
    bool upgradeFromLegacy(quint16 version, const QString& masterPassword, QString* error);

    crypto::KdfParams m_params;
    QString m_upgradeBackup;
    std::unique_ptr<SecureKey> m_key;
};
