#include "Database.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

// Format de fichier (.jpdb) :
//   "JPDB" | version u16 | réservé u16 | opsLimit u64 | memLimit u64 | sel | nonce | texte chiffré
// L'en-tête complet est utilisé comme données associées (AAD) : toute
// modification de l'en-tête invalide l'authentification.
//   version 1 : XChaCha20-Poly1305, nonce de 24 octets (lue seulement, convertie à l'ouverture)
//   version 2 : Serpent-256/GCM, nonce de 12 octets

namespace {

constexpr char Magic[] = "JPDB";
constexpr quint16 LegacyFormatVersion = 1; // XChaCha20-Poly1305
constexpr quint16 FormatVersion = 2;       // Serpent-256/GCM
constexpr crypto::Cipher FormatCipher = crypto::Cipher::Serpent256Gcm;

crypto::Cipher cipherFor(quint16 version)
{
    return version == LegacyFormatVersion ? crypto::Cipher::XChaCha20Poly1305 : crypto::Cipher::Serpent256Gcm;
}

QString tr(const char* s)
{
    return QCoreApplication::translate("Database", s);
}

int headerSize(crypto::Cipher cipher)
{
    return 4 + 2 + 2 + 8 + 8 + crypto::saltSize() + crypto::nonceSize(cipher);
}

QByteArray buildHeader(const crypto::KdfParams& p, const QByteArray& nonce)
{
    QByteArray header;
    QDataStream ds(&header, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::BigEndian);
    ds.writeRawData(Magic, 4);
    ds << FormatVersion << quint16(0) << p.opsLimit << p.memLimit;
    ds.writeRawData(p.salt.constData(), static_cast<int>(p.salt.size()));
    ds.writeRawData(nonce.constData(), static_cast<int>(nonce.size()));
    return header;
}

QString dateToString(const QDateTime& d)
{
    return d.toUTC().toString(Qt::ISODateWithMs);
}

QDateTime dateFromJson(const QJsonValue& v)
{
    QDateTime d = QDateTime::fromString(v.toString(), Qt::ISODateWithMs);
    return d.isValid() ? d.toLocalTime() : QDateTime::currentDateTime();
}

QJsonArray toArray(const QStringList& list)
{
    QJsonArray a;
    for (const auto& s : list)
        a.append(s);
    return a;
}

QStringList fromArray(const QJsonValue& v)
{
    QStringList out;
    for (const auto& item : v.toArray())
        out << item.toString();
    return out;
}

QJsonArray attachmentsToJson(const QList<Attachment>& list)
{
    QJsonArray a;
    for (const auto& att : list)
        a.append(QJsonObject{{"name", att.name}, {"data", QString::fromLatin1(att.data.toBase64())}});
    return a;
}

QList<Attachment> attachmentsFromJson(const QJsonValue& v)
{
    QList<Attachment> out;
    for (const auto& item : v.toArray()) {
        const auto o = item.toObject();
        out.append({o.value("name").toString(), QByteArray::fromBase64(o.value("data").toString().toLatin1())});
    }
    return out;
}

} // namespace

std::unique_ptr<Database> Database::create(const QString& path, const QString& masterPassword, QString* error)
{
    std::unique_ptr<Database> db(new Database);
    db->m_path = path;
    db->m_params = crypto::newKdfParams();
    db->m_key = std::make_unique<SecureKey>();
    if (!crypto::deriveKey(masterPassword, db->m_params, *db->m_key)) {
        if (error) *error = tr("La dérivation de la clé a échoué (mémoire insuffisante ?).");
        return nullptr;
    }

    const std::pair<const char*, const char*> defaults[] = {
        {"Général", "folder"},
        {"Internet", "globe"},
        {"E-mail", "mail"},
        {"Banque", "landmark"},
    };
    for (const auto& [name, icon] : defaults)
        db->groups.append({QUuid::createUuid(), QString::fromUtf8(name), QString::fromLatin1(icon), {}, {}});

    if (!db->save(error))
        return nullptr;
    return db;
}

std::unique_ptr<Database> Database::open(const QString& path, const QString& masterPassword, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = tr("Impossible d'ouvrir le fichier : %1").arg(file.errorString());
        return nullptr;
    }
    QByteArray data = file.readAll();
    file.close();

    if (data.size() < 6 || !data.startsWith(Magic)) {
        if (error) *error = tr("Ce fichier n'est pas une base JellyPass valide.");
        return nullptr;
    }
    const quint16 version = static_cast<quint16>((static_cast<uchar>(data.at(4)) << 8) | static_cast<uchar>(data.at(5)));
    if (version != FormatVersion && version != LegacyFormatVersion) {
        if (error) *error = tr("Version de format non prise en charge (%1).").arg(version);
        return nullptr;
    }
    const crypto::Cipher cipher = cipherFor(version);
    const int hSize = headerSize(cipher);
    if (data.size() < hSize + crypto::macSize()) {
        if (error) *error = tr("Ce fichier n'est pas une base JellyPass valide.");
        return nullptr;
    }

    const QByteArray header = data.left(hSize);
    QDataStream ds(header);
    ds.setByteOrder(QDataStream::BigEndian);
    ds.skipRawData(6);
    quint16 reserved = 0;
    crypto::KdfParams params;
    ds >> reserved >> params.opsLimit >> params.memLimit;
    params.salt.resize(crypto::saltSize());
    ds.readRawData(params.salt.data(), crypto::saltSize());
    QByteArray nonce(crypto::nonceSize(cipher), Qt::Uninitialized);
    ds.readRawData(nonce.data(), crypto::nonceSize(cipher));

    std::unique_ptr<Database> db(new Database);
    db->m_path = path;
    db->m_params = params;
    db->m_key = std::make_unique<SecureKey>();
    if (!crypto::deriveKey(masterPassword, params, *db->m_key)) {
        if (error) *error = tr("Paramètres de dérivation invalides ou mémoire insuffisante.");
        return nullptr;
    }

    auto plain = crypto::decrypt(cipher, data.mid(hSize), header, nonce, *db->m_key);
    if (!plain) {
        if (error) *error = tr("Mot de passe maître incorrect ou fichier corrompu.");
        return nullptr;
    }
    const bool ok = db->fromJson(*plain);
    crypto::wipe(*plain);
    if (!ok) {
        if (error) *error = tr("Le contenu de la base est illisible.");
        return nullptr;
    }

    if (version == LegacyFormatVersion && !db->upgradeFromLegacy(masterPassword, error))
        return nullptr;
    return db;
}

// Conversion d'une base au format 1 (XChaCha20-Poly1305) en Serpent-256 : le fichier d'origine est
// d'abord copié à côté (« .v1-xchacha20.bak », toujours chiffré par le même mot de passe), puis
// la base est réécrite avec un nouveau sel, donc une nouvelle clé (jamais la même clé pour les
// deux algorithmes). En cas d'échec, le fichier d'origine reste intact.
bool Database::upgradeFromLegacy(const QString& masterPassword, QString* error)
{
    const QString backup = m_path + QStringLiteral(".v1-xchacha20.bak");
    if (!QFile::exists(backup) && !QFile::copy(m_path, backup)) {
        if (error) *error = tr("Conversion en Serpent-256 impossible : la copie de sauvegarde « %1 » n'a pas pu être créée.")
                                .arg(backup);
        return false;
    }
    QFile::setPermissions(backup, QFileDevice::ReadOwner | QFileDevice::WriteOwner);

    auto params = crypto::newKdfParams();
    auto key = std::make_unique<SecureKey>();
    if (!crypto::deriveKey(masterPassword, params, *key)) {
        if (error) *error = tr("Conversion en Serpent-256 impossible : la dérivation de la clé a échoué.");
        return false;
    }
    m_params = params;
    m_key = std::move(key);
    QString saveError;
    if (!save(&saveError)) {
        if (error) *error = tr("Conversion en Serpent-256 impossible : %1").arg(saveError);
        return false;
    }
    m_upgradeBackup = backup;
    return true;
}

bool Database::save(QString* error)
{
    const QByteArray nonce = crypto::randomBytes(crypto::nonceSize(FormatCipher));
    const QByteArray header = buildHeader(m_params, nonce);
    QByteArray plain = toJson();
    const QByteArray cipher = crypto::encrypt(FormatCipher, plain, header, nonce, *m_key);
    crypto::wipe(plain);

    // Écriture atomique : le fichier n'est remplacé qu'une fois entièrement écrit.
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = tr("Impossible d'écrire « %1 » : %2").arg(m_path, file.errorString());
        return false;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.write(header);
    file.write(cipher);
    if (!file.commit()) {
        if (error) *error = tr("Échec de l'enregistrement : %1").arg(file.errorString());
        return false;
    }
    return true;
}

bool Database::changeMasterPassword(const QString& newPassword, QString* error)
{
    auto params = crypto::newKdfParams();
    auto key = std::make_unique<SecureKey>();
    if (!crypto::deriveKey(newPassword, params, *key)) {
        if (error) *error = tr("La dérivation de la clé a échoué.");
        return false;
    }
    auto oldParams = m_params;
    auto oldKey = std::move(m_key);
    m_params = params;
    m_key = std::move(key);
    if (!save(error)) {
        m_params = oldParams;
        m_key = std::move(oldKey);
        return false;
    }
    return true;
}

PasswordEntry* Database::findEntry(const QUuid& id)
{
    for (auto& e : entries)
        if (e.id == id) return &e;
    return nullptr;
}

JellyfinUser* Database::findJellyfinUser(const QUuid& id)
{
    for (auto& u : jellyfinUsers)
        if (u.id == id) return &u;
    return nullptr;
}

Group* Database::findGroup(const QUuid& id)
{
    for (auto& g : groups)
        if (g.id == id) return &g;
    return nullptr;
}

Group* Database::recycleBin(bool create)
{
    if (Group* g = findGroup(recycleBinId); g && !recycleBinId.isNull())
        return g;
    if (!create)
        return nullptr;
    recycleBinId = QUuid::createUuid();
    groups.append({recycleBinId, QStringLiteral("Corbeille"), QStringLiteral("trash-2"), {}, {}});
    return &groups.last();
}

QByteArray Database::toJson() const
{
    QJsonArray jGroups;
    for (const auto& g : groups)
        jGroups.append(QJsonObject{
            {"id", g.id.toString(QUuid::WithoutBraces)},
            {"name", g.name},
            {"icon", g.icon},
            {"color", g.color},
            {"customIcon", QString::fromLatin1(g.customIcon.toBase64())},
        });

    QJsonArray jEntries;
    for (const auto& e : entries) {
        jEntries.append(QJsonObject{
            {"id", e.id.toString(QUuid::WithoutBraces)},
            {"group", e.groupId.toString(QUuid::WithoutBraces)},
            {"title", e.title},
            {"username", e.username},
            {"password", e.password},
            {"url", e.url},
            {"notes", e.notes},
            {"attachments", attachmentsToJson(e.attachments)},
            {"icon", e.icon},
            {"color", e.color},
            {"customIcon", QString::fromLatin1(e.customIcon.toBase64())},
            {"created", dateToString(e.created)},
            {"modified", dateToString(e.modified)},
        });
    }

    QJsonArray jUsers;
    for (const auto& u : jellyfinUsers) {
        jUsers.append(QJsonObject{
            {"id", u.id.toString(QUuid::WithoutBraces)},
            {"serverId", u.serverId},
            {"username", u.username},
            {"realName", u.realName},
            {"email", u.email},
            {"password", u.password},
            {"notes", u.notes},
            {"allLibraries", u.allLibraries},
            {"libraryIds", toArray(u.libraryIds)},
            {"seerrEmail", u.seerrEmail},
            {"attachments", attachmentsToJson(u.attachments)},
            {"icon", u.icon},
            {"color", u.color},
            {"customIcon", QString::fromLatin1(u.customIcon.toBase64())},
            {"created", dateToString(u.created)},
            {"modified", dateToString(u.modified)},
        });
    }

    QJsonObject jLibraries;
    for (auto it = jellyfin.libraries.cbegin(); it != jellyfin.libraries.cend(); ++it)
        jLibraries.insert(it.key(), it.value());

    QJsonObject root{
        {"format", 1},
        {"groups", jGroups},
        {"recycleBin", recycleBinId.isNull() ? QString() : recycleBinId.toString(QUuid::WithoutBraces)},
        {"entries", jEntries},
        {"jellyfin",
         QJsonObject{
             {"serverUrl", jellyfin.serverUrl},
             {"apiKey", jellyfin.apiKey},
             {"seerrUrl", jellyfin.seerrUrl},
             {"seerrApiKey", jellyfin.seerrApiKey},
             {"libraries", jLibraries},
             {"users", jUsers},
         }},
    };
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

bool Database::fromJson(const QByteArray& json)
{
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject root = doc.object();

    groups.clear();
    for (const auto& v : root.value("groups").toArray()) {
        const auto o = v.toObject();
        groups.append({QUuid::fromString(o.value("id").toString()), o.value("name").toString(),
                       o.value("icon").toString(), o.value("color").toString(),
                       QByteArray::fromBase64(o.value("customIcon").toString().toLatin1())});
    }
    if (groups.isEmpty())
        groups.append({QUuid::createUuid(), QStringLiteral("Général"), QStringLiteral("folder"), {}, {}});

    recycleBinId = QUuid::fromString(root.value("recycleBin").toString());
    if (!findGroup(recycleBinId))
        recycleBinId = QUuid();

    entries.clear();
    for (const auto& v : root.value("entries").toArray()) {
        const auto o = v.toObject();
        PasswordEntry e;
        e.id = QUuid::fromString(o.value("id").toString());
        e.groupId = QUuid::fromString(o.value("group").toString());
        e.title = o.value("title").toString();
        e.username = o.value("username").toString();
        e.password = o.value("password").toString();
        e.url = o.value("url").toString();
        e.notes = o.value("notes").toString();
        e.attachments = attachmentsFromJson(o.value("attachments"));
        e.icon = o.value("icon").toString();
        e.color = o.value("color").toString();
        e.customIcon = QByteArray::fromBase64(o.value("customIcon").toString().toLatin1());
        e.created = dateFromJson(o.value("created"));
        e.modified = dateFromJson(o.value("modified"));
        if (!findGroup(e.groupId))
            e.groupId = groups.first().id;
        entries.append(e);
    }

    const QJsonObject jf = root.value("jellyfin").toObject();
    jellyfin.serverUrl = jf.value("serverUrl").toString();
    jellyfin.apiKey = jf.value("apiKey").toString();
    jellyfin.seerrUrl = jf.value("seerrUrl").toString();
    jellyfin.seerrApiKey = jf.value("seerrApiKey").toString();
    jellyfin.libraries.clear();
    const QJsonObject libs = jf.value("libraries").toObject();
    for (auto it = libs.begin(); it != libs.end(); ++it)
        jellyfin.libraries.insert(it.key(), it.value().toString());

    jellyfinUsers.clear();
    for (const auto& v : jf.value("users").toArray()) {
        const auto o = v.toObject();
        JellyfinUser u;
        u.id = QUuid::fromString(o.value("id").toString());
        u.serverId = o.value("serverId").toString();
        u.username = o.value("username").toString();
        u.realName = o.value("realName").toString();
        u.email = o.value("email").toString();
        u.password = o.value("password").toString();
        u.notes = o.value("notes").toString();
        u.allLibraries = o.value("allLibraries").toBool(true);
        u.libraryIds = fromArray(o.value("libraryIds"));
        u.seerrEmail = o.value("seerrEmail").toString();
        u.attachments = attachmentsFromJson(o.value("attachments"));
        u.icon = o.value("icon").toString();
        u.color = o.value("color").toString();
        u.customIcon = QByteArray::fromBase64(o.value("customIcon").toString().toLatin1());
        u.created = dateFromJson(o.value("created"));
        u.modified = dateFromJson(o.value("modified"));
        jellyfinUsers.append(u);
    }
    return true;
}
