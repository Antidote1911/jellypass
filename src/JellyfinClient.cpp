#include "JellyfinClient.h"

#include <QJsonArray>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

namespace {
constexpr int TimeoutMs = 15000;
}

JellyfinClient::JellyfinClient(QObject* parent)
    : QObject(parent)
{
}

void JellyfinClient::setServer(const QString& url, const QString& apiKey)
{
    ++m_session;
    m_base = normalizeUrl(url);
    m_apiKey = apiKey.trimmed();
}

QString JellyfinClient::normalizeUrl(QString url)
{
    url = url.trimmed();
    if (url.isEmpty())
        return {};
    if (!url.contains(QLatin1String("://")))
        url.prepend(QLatin1String("http://"));
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    return url;
}

QString JellyfinClient::normalizeId(QString id)
{
    return id.remove(QLatin1Char('-')).remove(QLatin1Char('{')).remove(QLatin1Char('}')).toLower();
}

void JellyfinClient::send(const QByteArray& verb, const QString& path, const QJsonDocument& body, Callback cb)
{
    if (!isConfigured()) {
        cb(false, {}, tr("Le serveur Jellyfin n'est pas configuré."));
        return;
    }

    QNetworkRequest req(QUrl(m_base + path));
    req.setTransferTimeout(TimeoutMs);
    req.setRawHeader("Accept", "application/json");
    const QString auth = QStringLiteral(R"(MediaBrowser Client="JellyPass", Device="Desktop", DeviceId="jellypass-desktop", Version="%1", Token="%2")")
                             .arg(QStringLiteral(JELLYPASS_VERSION), m_apiKey);
    req.setRawHeader("Authorization", auth.toUtf8());

    QByteArray payload;
    if (!body.isNull()) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        payload = body.toJson(QJsonDocument::Compact);
    }

    QNetworkReply* reply = m_nam.sendCustomRequest(req, verb, payload);
    connect(reply, &QNetworkReply::finished, this, [this, reply, session = m_session, cb = std::move(cb)] {
        reply->deleteLater();
        if (session != m_session)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray data = reply->readAll();

        if (reply->error() != QNetworkReply::NoError || status >= 400) {
            QString msg;
            if (status == 401)
                msg = tr("Clé API refusée (HTTP 401).");
            else if (status == 403)
                msg = tr("Accès interdit (HTTP 403) : la clé API doit avoir les droits administrateur.");
            else if (status > 0)
                msg = tr("Erreur HTTP %1 : %2").arg(status).arg(QString::fromUtf8(data.left(400)).trimmed());
            else
                msg = reply->errorString();
            QJsonObject meta{{"status", status}};
            cb(false, QJsonDocument(meta), msg);
            return;
        }

        QJsonDocument doc;
        if (!data.isEmpty()) {
            QJsonParseError err{};
            doc = QJsonDocument::fromJson(data, &err);
            if (err.error != QJsonParseError::NoError) {
                cb(false, {}, tr("Réponse du serveur illisible."));
                return;
            }
        }
        cb(true, doc, {});
    });
}

void JellyfinClient::sendWithFallback(const QByteArray& verb, QStringList paths, const QJsonDocument& body, Callback cb)
{
    const QString path = paths.takeFirst();
    send(verb, path, body, [this, verb, paths, body, cb](bool ok, const QJsonDocument& doc, const QString& err) {
        const int status = doc.object().value("status").toInt();
        if (!ok && (status == 404 || status == 405) && !paths.isEmpty()) {
            sendWithFallback(verb, paths, body, cb);
            return;
        }
        cb(ok, doc, err);
    });
}

void JellyfinClient::systemInfo(Callback cb)
{
    send("GET", QStringLiteral("/System/Info"), {}, std::move(cb));
}

void JellyfinClient::libraries(LibrariesCallback cb)
{
    send("GET", QStringLiteral("/Library/MediaFolders?isHidden=false"), {},
         [cb = std::move(cb)](bool ok, const QJsonDocument& doc, const QString& err) {
             if (!ok) {
                 cb(false, {}, err);
                 return;
             }
             QList<Library> libs;
             for (const auto& v : doc.object().value("Items").toArray()) {
                 const auto o = v.toObject();
                 libs.append({normalizeId(o.value("Id").toString()), o.value("Name").toString(),
                              o.value("CollectionType").toString()});
             }
             std::sort(libs.begin(), libs.end(), [](const Library& a, const Library& b) {
                 return QString::localeAwareCompare(a.name, b.name) < 0;
             });
             cb(true, libs, {});
         });
}

void JellyfinClient::users(Callback cb)
{
    send("GET", QStringLiteral("/Users"), {}, std::move(cb));
}

void JellyfinClient::user(const QString& userId, Callback cb)
{
    send("GET", QStringLiteral("/Users/%1").arg(userId), {}, std::move(cb));
}

void JellyfinClient::createUser(const QString& name, const QString& password, Callback cb)
{
    const QJsonObject body{{"Name", name}, {"Password", password}};
    send("POST", QStringLiteral("/Users/New"), QJsonDocument(body), std::move(cb));
}

void JellyfinClient::renameUser(const QString& userId, const QString& newName, Callback cb)
{
    user(userId, [this, userId, newName, cb](bool ok, const QJsonDocument& doc, const QString& err) {
        if (!ok) {
            cb(false, doc, err);
            return;
        }
        QJsonObject dto = doc.object();
        dto["Name"] = newName;
        sendWithFallback("POST",
                         {QStringLiteral("/Users?userId=%1").arg(userId), QStringLiteral("/Users/%1").arg(userId)},
                         QJsonDocument(dto), cb);
    });
}

void JellyfinClient::setPassword(const QString& userId, const QString& password, Callback cb)
{
    // Avec une clé API (rôle administrateur), le mot de passe actuel n'est pas exigé.
    const QJsonObject body{{"CurrentPw", ""}, {"NewPw", password}, {"ResetPassword", false}};
    sendWithFallback("POST",
                     {QStringLiteral("/Users/Password?userId=%1").arg(userId),
                      QStringLiteral("/Users/%1/Password").arg(userId)},
                     QJsonDocument(body), std::move(cb));
}

void JellyfinClient::applyMandatoryRestrictions(QJsonObject& policy)
{
    // Restrictions imposées à tous les comptes gérés par JellyPass.
    policy["EnableLiveTvAccess"] = false;        // « Autoriser l'accès à la TV en direct »
    policy["EnableLiveTvManagement"] = false;    // « Autoriser la gestion de la TV en direct »
    policy["SyncPlayAccess"] = QStringLiteral("None"); // SyncPlay : aucun accès
    policy["EnableSharedDeviceControl"] = false; // « Contrôle à distance des appareils partagés »
}

bool JellyfinClient::needsMandatoryRestrictions(const QJsonObject& policy)
{
    return policy.value("EnableLiveTvAccess").toBool(true) || policy.value("EnableLiveTvManagement").toBool(true)
        || policy.value("SyncPlayAccess").toString() != QLatin1String("None")
        || policy.value("EnableSharedDeviceControl").toBool(true);
}

void JellyfinClient::updatePolicy(const QString& userId, const QJsonObject& policy, Callback cb)
{
    send("POST", QStringLiteral("/Users/%1/Policy").arg(userId), QJsonDocument(policy), std::move(cb));
}

void JellyfinClient::setLibraryAccess(const QString& userId, bool allLibraries, const QStringList& libraryIds,
                                      Callback cb)
{
    // Le serveur exige la politique complète : on la relit, on la modifie, on la renvoie.
    user(userId, [this, userId, allLibraries, libraryIds, cb](bool ok, const QJsonDocument& doc, const QString& err) {
        if (!ok) {
            cb(false, doc, err);
            return;
        }
        QJsonObject policy = doc.object().value("Policy").toObject();
        if (policy.isEmpty()) {
            cb(false, {}, tr("Le serveur n'a pas renvoyé la politique de l'utilisateur."));
            return;
        }
        QJsonArray folders;
        if (!allLibraries)
            for (const auto& id : libraryIds)
                folders.append(id);
        policy["EnableAllFolders"] = allLibraries;
        policy["EnabledFolders"] = folders;
        applyMandatoryRestrictions(policy);
        send("POST", QStringLiteral("/Users/%1/Policy").arg(userId), QJsonDocument(policy), cb);
    });
}

void JellyfinClient::deleteUser(const QString& userId, Callback cb)
{
    send("DELETE", QStringLiteral("/Users/%1").arg(userId), {}, std::move(cb));
}
