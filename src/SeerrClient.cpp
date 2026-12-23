#include "SeerrClient.h"

#include "JellyfinClient.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

namespace {
constexpr int TimeoutMs = 20000; // l'import interroge Jellyfin : un peu plus long
}

SeerrClient::SeerrClient(QObject* parent)
    : QObject(parent)
{
}

void SeerrClient::setServer(const QString& url, const QString& apiKey)
{
    ++m_session;
    m_base = JellyfinClient::normalizeUrl(url);
    m_apiKey = apiKey.trimmed();
}

void SeerrClient::send(const QByteArray& verb, const QString& path, const QJsonDocument& body, Callback cb)
{
    if (!isConfigured()) {
        cb(false, {}, tr("Jellyseerr n'est pas configuré."));
        return;
    }

    QNetworkRequest req(QUrl(m_base + QStringLiteral("/api/v1") + path));
    req.setTransferTimeout(TimeoutMs);
    req.setRawHeader("Accept", "application/json");
    req.setRawHeader("X-Api-Key", m_apiKey.toUtf8());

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
            // Jellyseerr renvoie généralement {"message": "..."}.
            const QString serverMsg = QJsonDocument::fromJson(data).object().value("message").toString();
            if (status == 401 || status == 403)
                msg = tr("Clé API Jellyseerr refusée (HTTP %1).").arg(status);
            else if (status > 0)
                msg = tr("Erreur Jellyseerr HTTP %1 : %2")
                          .arg(status)
                          .arg(serverMsg.isEmpty() ? QString::fromUtf8(data.left(300)).trimmed() : serverMsg);
            else
                msg = reply->errorString();
            cb(false, QJsonDocument(QJsonObject{{"status", status}}), msg);
            return;
        }

        QJsonDocument doc;
        if (!data.isEmpty()) {
            QJsonParseError err{};
            doc = QJsonDocument::fromJson(data, &err);
            if (err.error != QJsonParseError::NoError) {
                cb(false, {}, tr("Réponse de Jellyseerr illisible."));
                return;
            }
        }
        cb(true, doc, {});
    });
}

void SeerrClient::me(Callback cb)
{
    send("GET", QStringLiteral("/auth/me"), {}, std::move(cb));
}

void SeerrClient::ensureUserEmail(const QString& jellyfinUserId, const QString& email, Callback cb)
{
    send("GET", QStringLiteral("/user/jellyfin/%1").arg(jellyfinUserId), {},
         [this, jellyfinUserId, email, cb](bool ok, const QJsonDocument& doc, const QString& err) {
             if (ok) {
                 setEmail(doc.object().value("id").toInt(), email, cb);
                 return;
             }
             if (doc.object().value("status").toInt() != 404) {
                 cb(false, doc, err);
                 return;
             }
             // Pas encore dans Jellyseerr : import depuis Jellyfin.
             const QJsonObject body{{"jellyfinUserIds", QJsonArray{jellyfinUserId}}};
             send("POST", QStringLiteral("/user/import-from-jellyfin"), QJsonDocument(body),
                  [this, jellyfinUserId, email, cb](bool ok, const QJsonDocument& doc, const QString& err) {
                      if (!ok) {
                          cb(false, doc, tr("Import dans Jellyseerr impossible : %1").arg(err));
                          return;
                      }
                      int id = 0;
                      for (const auto& v : doc.array())
                          if (JellyfinClient::normalizeId(v.toObject().value("jellyfinUserId").toString())
                                  == jellyfinUserId
                              || doc.array().size() == 1)
                              id = v.toObject().value("id").toInt();
                      if (id > 0) {
                          setEmail(id, email, cb);
                          return;
                      }
                      // Réponse sans l'utilisateur : on le recherche à nouveau.
                      send("GET", QStringLiteral("/user/jellyfin/%1").arg(jellyfinUserId), {},
                           [this, email, cb](bool ok, const QJsonDocument& doc, const QString& err) {
                               if (!ok) {
                                   cb(false, doc, tr("Utilisateur introuvable dans Jellyseerr après import : %1").arg(err));
                                   return;
                               }
                               setEmail(doc.object().value("id").toInt(), email, cb);
                           });
                  });
         });
}

void SeerrClient::allUsers(UsersCallback cb)
{
    fetchUsersPage(0, {}, std::move(cb));
}

void SeerrClient::fetchUsersPage(int skip, QJsonArray acc, UsersCallback cb)
{
    constexpr int PageSize = 100;
    send("GET", QStringLiteral("/user?take=%1&skip=%2&sort=created").arg(PageSize).arg(skip), {},
         [this, skip, acc, cb](bool ok, const QJsonDocument& doc, const QString& err) mutable {
             if (!ok) {
                 cb(false, {}, err);
                 return;
             }
             const QJsonArray page = doc.object().value("results").toArray();
             for (const auto& v : page)
                 acc.append(v);
             const int total = doc.object().value("pageInfo").toObject().value("results").toInt();
             // Garde-fou : on s'arrête sur une page vide même si le total est incohérent.
             if (page.isEmpty() || acc.size() >= total || skip > 100000) {
                 cb(true, acc, {});
                 return;
             }
             fetchUsersPage(skip + PageSize, acc, cb);
         });
}

void SeerrClient::deleteByJellyfinId(const QString& jellyfinUserId, Callback cb)
{
    send("GET", QStringLiteral("/user/jellyfin/%1").arg(jellyfinUserId), {},
         [this, cb](bool ok, const QJsonDocument& doc, const QString& err) {
             if (!ok) {
                 if (doc.object().value("status").toInt() == 404)
                     cb(true, {}, {}); // jamais importé dans Jellyseerr
                 else
                     cb(false, doc, err);
                 return;
             }
             const int id = doc.object().value("id").toInt();
             if (id <= 0) {
                 cb(false, {}, tr("Identifiant Jellyseerr invalide."));
                 return;
             }
             send("DELETE", QStringLiteral("/user/%1").arg(id), {}, cb);
         });
}

void SeerrClient::setEmail(int seerrUserId, const QString& email, Callback cb)
{
    if (seerrUserId <= 0) {
        cb(false, {}, tr("Identifiant Jellyseerr invalide."));
        return;
    }
    const QString path = QStringLiteral("/user/%1/settings/main").arg(seerrUserId);
    // On relit les réglages existants pour ne modifier que l'e-mail.
    send("GET", path, {}, [this, path, email, cb](bool ok, const QJsonDocument& doc, const QString& err) {
        if (!ok) {
            cb(false, doc, err);
            return;
        }
        QJsonObject settings = doc.object();
        settings["email"] = email;
        send("POST", path, QJsonDocument(settings), cb);
    });
}
