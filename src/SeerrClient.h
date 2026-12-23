#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>

#include <functional>

// Client minimal de l'API Jellyseerr (/api/v1), authentifié par clé API
// (Jellyseerr : Paramètres → Général → Clé API).
class SeerrClient : public QObject
{
    Q_OBJECT
public:
    using Callback = std::function<void(bool ok, const QJsonDocument& reply, const QString& error)>;

    explicit SeerrClient(QObject* parent = nullptr);

    void setServer(const QString& url, const QString& apiKey);
    bool isConfigured() const { return !m_base.isEmpty() && !m_apiKey.isEmpty(); }
    QString baseUrl() const { return m_base; }

    // Vérifie la clé : renvoie l'utilisateur associé à la clé (l'administrateur).
    void me(Callback cb);

    // Garantit que l'utilisateur Jellyfin existe dans Jellyseerr (import si
    // nécessaire, sans qu'il ait à s'y connecter) puis y renseigne son e-mail.
    void ensureUserEmail(const QString& jellyfinUserId, const QString& email, Callback cb);

    // Supprime l'utilisateur Jellyseerr lié à ce compte Jellyfin. Réussit aussi
    // s'il n'a jamais été importé dans Jellyseerr (rien à supprimer).
    void deleteByJellyfinId(const QString& jellyfinUserId, Callback cb);

    // Lit tous les utilisateurs Jellyseerr (pagination gérée).
    using UsersCallback = std::function<void(bool ok, const QJsonArray& users, const QString& error)>;
    void allUsers(UsersCallback cb);

private:
    void fetchUsersPage(int skip, QJsonArray acc, UsersCallback cb);
    void send(const QByteArray& verb, const QString& path, const QJsonDocument& body, Callback cb);
    void setEmail(int seerrUserId, const QString& email, Callback cb);

    quint64 m_session = 0;
    QNetworkAccessManager m_nam;
    QString m_base;
    QString m_apiKey;
};
