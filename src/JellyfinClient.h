#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

// Client minimal de l'API REST Jellyfin, authentifié par clé API
// (Tableau de bord → Clés API). Toutes les opérations sont asynchrones.
class JellyfinClient : public QObject
{
    Q_OBJECT
public:
    struct Library
    {
        QString id;
        QString name;
        QString type;
    };

    using Callback = std::function<void(bool ok, const QJsonDocument& reply, const QString& error)>;
    using LibrariesCallback = std::function<void(bool ok, const QList<Library>& libraries, const QString& error)>;

    explicit JellyfinClient(QObject* parent = nullptr);

    void setServer(const QString& url, const QString& apiKey);
    bool isConfigured() const { return !m_base.isEmpty() && !m_apiKey.isEmpty(); }
    QString baseUrl() const { return m_base; }

    static QString normalizeUrl(QString url);
    static QString normalizeId(QString id);

    void systemInfo(Callback cb);
    void libraries(LibrariesCallback cb);
    void users(Callback cb);
    void user(const QString& userId, Callback cb);
    void createUser(const QString& name, const QString& password, Callback cb);
    void renameUser(const QString& userId, const QString& newName, Callback cb);
    void setPassword(const QString& userId, const QString& password, Callback cb);
    // Met à jour les médiathèques ET applique toujours les restrictions obligatoires
    // (TV en direct, SyncPlay, contrôle des appareils partagés désactivés).
    void setLibraryAccess(const QString& userId, bool allLibraries, const QStringList& libraryIds, Callback cb);
    static void applyMandatoryRestrictions(QJsonObject& policy);
    static bool needsMandatoryRestrictions(const QJsonObject& policy);
    // Envoie une politique complète telle quelle.
    void updatePolicy(const QString& userId, const QJsonObject& policy, Callback cb);
    void deleteUser(const QString& userId, Callback cb);

private:
    void send(const QByteArray& verb, const QString& path, const QJsonDocument& body, Callback cb);
    // Essaie les chemins dans l'ordre : utile pour les points d'accès renommés
    // entre versions de Jellyfin (404/405 → chemin suivant).
    void sendWithFallback(const QByteArray& verb, QStringList paths, const QJsonDocument& body, Callback cb);

    quint64 m_session = 0;
    QNetworkAccessManager m_nam;
    QString m_base;
    QString m_apiKey;
};
