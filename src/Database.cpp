#include "Database.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScopeGuard>

#include <exception>

// Format de fichier (.jpdb) :
//   "JPDB" | version u16 | fils u16 | opsLimit u64 | memLimit u64 | sel | sel d'enregistrement | texte chiffré
// L'en-tête complet est utilisé comme données associées (AAD) : toute
// modification de l'en-tête invalide l'authentification.
//   version 3 : cascade XChaCha20-Poly1305 → AES-256/GCM → Serpent-256/GCM ; « fils » est le
//               parallélisme d'Argon2id ; le sel d'enregistrement (32 octets) est neuf à chaque écriture
//   version 2 : Serpent-256/GCM seul ; « fils » vaut 0 (1 fil) ; nonce de 12 octets à la place du sel
//               d'enregistrement
//   version 1 : XChaCha20-Poly1305 seul, nonce de 24 octets
// Les versions 1 et 2 sont lues seulement, et converties à l'ouverture.

namespace {

constexpr char Magic[] = "JPDB";
constexpr quint16 FormatVersion = 3;

QString tr(const char* s)
{
    return QCoreApplication::translate("Database", s);
}

crypto::LegacyCipher legacyCipher(quint16 version)
{
    return version == 1 ? crypto::LegacyCipher::XChaCha20Poly1305 : crypto::LegacyCipher::Serpent256Gcm;
}

// Taille du dernier champ de l'en-tête : sel d'enregistrement (version 3) ou nonce (versions 1 et 2).
int tailSize(quint16 version)
{
    return version == FormatVersion ? crypto::fileSaltSize() : crypto::legacyNonceSize(legacyCipher(version));
}

int headerSize(quint16 version)
{
    return 4 + 2 + 2 + 8 + 8 + crypto::saltSize() + tailSize(version);
}

QByteArray buildHeader(const crypto::KdfParams& p, const QByteArray& fileSalt)
{
    QByteArray header;
    QDataStream ds(&header, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::BigEndian);
    ds.writeRawData(Magic, 4);
    ds << FormatVersion << static_cast<quint16>(p.parallelism) << p.opsLimit << p.memLimit;
    ds.writeRawData(p.salt.constData(), static_cast<int>(p.salt.size()));
    ds.writeRawData(fileSalt.constData(), static_cast<int>(fileSalt.size()));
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
    db->m_key = std::make_unique<SecureKey>();
    if (!crypto::deriveNewKey(masterPassword, db->m_params, *db->m_key)) {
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

    if (!db->write(*db, error))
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
    if (version < 1 || version > FormatVersion) {
        if (error) *error = tr("Version de format non prise en charge (%1).").arg(version);
        return nullptr;
    }
    const int hSize = headerSize(version);
    if (data.size() < hSize + crypto::macSize()) {
        if (error) *error = tr("Ce fichier n'est pas une base JellyPass valide.");
        return nullptr;
    }

    const QByteArray header = data.left(hSize);
    QDataStream ds(header);
    ds.setByteOrder(QDataStream::BigEndian);
    ds.skipRawData(6);
    quint16 threads = 0;
    crypto::KdfParams params;
    ds >> threads >> params.opsLimit >> params.memLimit;
    params.parallelism = version == FormatVersion ? threads : 1; // champ réservé (0) avant la version 3
    params.salt.resize(crypto::saltSize());
    ds.readRawData(params.salt.data(), crypto::saltSize());
    QByteArray tail(tailSize(version), Qt::Uninitialized); // sel d'enregistrement, ou nonce (versions 1 et 2)
    ds.readRawData(tail.data(), static_cast<int>(tail.size()));

    std::unique_ptr<Database> db(new Database);
    db->m_path = path;
    db->m_params = params;
    db->m_key = std::make_unique<SecureKey>();
    if (!crypto::deriveKey(masterPassword, params, *db->m_key)) {
        if (error) *error = tr("Paramètres de dérivation invalides ou mémoire insuffisante.");
        return nullptr;
    }

    auto plain = version == FormatVersion
                     ? crypto::openCascade(data.mid(hSize), header, tail, *db->m_key)
                     : crypto::decryptLegacy(legacyCipher(version), data.mid(hSize), header, tail, *db->m_key);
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

    if (version != FormatVersion && !db->upgradeFromLegacy(version, masterPassword, error))
        return nullptr;
    return db;
}

// Conversion d'une base d'un ancien format (1 : XChaCha20-Poly1305, 2 : Serpent-256) au format
// actuel : le fichier d'origine est d'abord copié à côté (« .v1-xchacha20.bak » ou « .v2-serpent.bak »,
// toujours chiffré par le même mot de passe), puis la base est réécrite avec un nouveau sel, donc une
// nouvelle clé maîtresse (jamais la même clé pour deux formats). En cas d'échec, le fichier d'origine
// reste intact.
bool Database::upgradeFromLegacy(quint16 version, const QString& masterPassword, QString* error)
{
    const QString backup = m_path + (version == 1 ? QStringLiteral(".v1-xchacha20.bak") : QStringLiteral(".v2-serpent.bak"));
    if (!QFile::exists(backup) && !QFile::copy(m_path, backup)) {
        if (error) *error = tr("Conversion de la base impossible : la copie de sauvegarde « %1 » n'a pas pu être créée.")
                                .arg(backup);
        return false;
    }
    QFile::setPermissions(backup, QFileDevice::ReadOwner | QFileDevice::WriteOwner);

    crypto::KdfParams params;
    auto key = std::make_unique<SecureKey>();
    if (!crypto::deriveNewKey(masterPassword, params, *key)) {
        if (error) *error = tr("Conversion de la base impossible : la dérivation de la clé a échoué.");
        return false;
    }
    m_params = params;
    m_key = std::move(key);
    QString saveError;
    if (!write(*this, &saveError)) {
        if (error) *error = tr("Conversion de la base impossible : %1").arg(saveError);
        return false;
    }
    m_upgradeBackup = backup;
    return true;
}

bool Database::saveChanges(const DatabaseData& data, QString* error)
{
    if (!write(data, error))
        return false;
    DatabaseData::operator=(data);
    return true;
}

bool Database::write(const DatabaseData& data, QString* error) const
{
    // Sel neuf à chaque enregistrement : les sous-clés et les nonces de la cascade en dépendent.
    QByteArray header;
    QByteArray cipher;
    try {
        const QByteArray fileSalt = crypto::randomBytes(crypto::fileSaltSize());
        header = buildHeader(m_params, fileSalt);
        QByteArray plain = data.toJson();
        const auto wipe = qScopeGuard([&plain] { crypto::wipe(plain); });
        cipher = crypto::sealCascade(plain, header, fileSalt, *m_key);
    } catch (const std::exception&) {
        if (error) *error = tr("Impossible de préparer la base chiffrée pour l'enregistrement.");
        return false;
    }

    // Écriture atomique : le fichier n'est remplacé qu'une fois entièrement écrit.
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = tr("Impossible d'écrire « %1 » : %2").arg(m_path, file.errorString());
        return false;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (file.write(header) != header.size() || file.write(cipher) != cipher.size()) {
        if (error) *error = tr("Échec de l'enregistrement : %1").arg(file.errorString());
        return false;
    }
    if (!file.commit()) {
        if (error) *error = tr("Échec de l'enregistrement : %1").arg(file.errorString());
        return false;
    }
    return true;
}

bool Database::changeMasterPassword(const QString& newPassword, QString* error)
{
    crypto::KdfParams params;
    auto key = std::make_unique<SecureKey>();
    if (!crypto::deriveNewKey(newPassword, params, *key)) {
        if (error) *error = tr("La dérivation de la clé a échoué.");
        return false;
    }
    auto oldParams = m_params;
    auto oldKey = std::move(m_key);
    m_params = params;
    m_key = std::move(key);
    if (!write(*this, error)) {
        m_params = oldParams;
        m_key = std::move(oldKey);
        return false;
    }
    return true;
}

PasswordEntry* DatabaseData::findEntry(const QUuid& id)
{
    for (auto& e : entries)
        if (e.id == id) return &e;
    return nullptr;
}

JellyfinUser* DatabaseData::findJellyfinUser(const QUuid& id)
{
    for (auto& u : jellyfinUsers)
        if (u.id == id) return &u;
    return nullptr;
}

Group* DatabaseData::findGroup(const QUuid& id)
{
    for (auto& g : groups)
        if (g.id == id) return &g;
    return nullptr;
}

Group* DatabaseData::recycleBin(bool create)
{
    if (Group* g = findGroup(recycleBinId); g && !recycleBinId.isNull())
        return g;
    if (!create)
        return nullptr;
    recycleBinId = QUuid::createUuid();
    groups.append({recycleBinId, QStringLiteral("Corbeille"), QStringLiteral("trash-2"), {}, {}});
    return &groups.last();
}

QByteArray DatabaseData::toJson() const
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
