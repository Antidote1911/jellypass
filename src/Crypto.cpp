#include "Crypto.h"

#include <botan/aead.h>
#include <botan/exceptn.h>
#include <botan/kdf.h>
#include <botan/mem_ops.h>
#include <botan/pwdhash.h>
#include <botan/system_rng.h>

#include <span>

// Dérivation : Argon2id (version 0x13).
// Chiffrement (format 3) : cascade XChaCha20-Poly1305 → AES-256/GCM → Serpent-256/GCM, sous-clés
// HKDF-SHA-512 renouvelées à chaque enregistrement.
// Les formats 1 (XChaCha20-Poly1305 seul) et 2 (Serpent-256/GCM seul) ne sont plus que lus.

namespace crypto {

namespace {
constexpr int SaltBytes = 16;
constexpr int MacBytes = 16;
constexpr int FileSaltBytes = 32;

// Valeurs par défaut des nouvelles bases.
constexpr quint64 DefaultOps = 3;
constexpr quint64 DefaultMem = 1024ULL * 1024 * 1024; // 1 Gio
constexpr quint64 FallbackMinMem = 256ULL * 1024 * 1024;
constexpr quint32 DefaultParallelism = 4;

// Bornes acceptées pour les paramètres lus dans un fichier (évite un déni
// de service via un fichier forgé demandant des téraoctets de mémoire).
constexpr quint64 MinOps = 1;
constexpr quint64 MaxOps = 32;
constexpr quint64 MinMem = 8 * 1024;
constexpr quint64 MaxMem = 4ULL * 1024 * 1024 * 1024;
constexpr quint32 MinParallelism = 1;
constexpr quint32 MaxParallelism = 16;

struct Layer
{
    const char* aead;  // nom Botan
    int nonceBytes;
    const char* label; // contexte HKDF : sépare les sous-clés des couches
};

// De l'intérieur vers l'extérieur. Trois familles différentes : flux ARX, AES, Serpent.
constexpr Layer Cascade[] = {
    {"ChaCha20Poly1305", 24, "JellyPass v3 / couche 1 / XChaCha20-Poly1305"}, // nonce de 24 octets → XChaCha20
    {"AES-256/GCM", 12, "JellyPass v3 / couche 2 / AES-256-GCM"},
    {"Serpent/GCM", 12, "JellyPass v3 / couche 3 / Serpent-256-GCM"},
};
constexpr int CascadeLayers = static_cast<int>(std::size(Cascade));

Layer legacyLayer(LegacyCipher cipher)
{
    if (cipher == LegacyCipher::XChaCha20Poly1305)
        return {"ChaCha20Poly1305", 24, ""};
    return {"Serpent/GCM", 12, ""};
}

Botan::RandomNumberGenerator& rng()
{
    return Botan::system_rng();
}

const uint8_t* bytes(const QByteArray& b)
{
    return reinterpret_cast<const uint8_t*>(b.constData());
}

std::span<const uint8_t> span(const QByteArray& b)
{
    return {bytes(b), static_cast<size_t>(b.size())};
}

QByteArray toByteArray(const Botan::secure_vector<uint8_t>& v)
{
    return QByteArray(reinterpret_cast<const char*>(v.data()), static_cast<qsizetype>(v.size()));
}

// Clé (32 octets) suivie du nonce d'une couche, propres à cet enregistrement.
Botan::secure_vector<uint8_t> layerKeyAndNonce(const Layer& layer, const QByteArray& fileSalt, const SecureKey& masterKey)
{
    auto hkdf = Botan::KDF::create_or_throw("HKDF(SHA-512)");
    const std::string_view label(layer.label);
    return hkdf->derive_key<Botan::secure_vector<uint8_t>>(
        SecureKey::Size + static_cast<size_t>(layer.nonceBytes), std::span<const uint8_t>(masterKey.data(), SecureKey::Size),
        span(fileSalt), std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(label.data()), label.size()));
}

// Applique une couche sur place : chiffre et ajoute l'étiquette, ou vérifie et retire l'étiquette
// (lève Botan::Invalid_Authentication_Tag si elle est fausse).
void applyLayer(const Layer& layer, Botan::Cipher_Dir dir, const uint8_t* key, const uint8_t* nonce, const QByteArray& aad,
                Botan::secure_vector<uint8_t>& buffer)
{
    auto aead = Botan::AEAD_Mode::create_or_throw(layer.aead, dir);
    aead->set_key(key, SecureKey::Size);
    aead->set_associated_data(bytes(aad), static_cast<size_t>(aad.size()));
    aead->start(nonce, static_cast<size_t>(layer.nonceBytes));
    aead->finish(buffer);
}

bool validParams(const KdfParams& p)
{
    return p.salt.size() == SaltBytes && p.opsLimit >= MinOps && p.opsLimit <= MaxOps && p.memLimit >= MinMem
        && p.memLimit <= MaxMem && p.parallelism >= MinParallelism && p.parallelism <= MaxParallelism;
}
} // namespace

bool init()
{
    try {
        uint8_t probe[16];
        rng().randomize(probe, sizeof(probe));
        Botan::secure_scrub_memory(probe, sizeof(probe));
        for (const Layer& layer : Cascade) {
            if (!Botan::AEAD_Mode::create(layer.aead, Botan::Cipher_Dir::Encryption))
                return false;
        }
        return Botan::KDF::create("HKDF(SHA-512)") != nullptr && Botan::PasswordHashFamily::create("Argon2id") != nullptr;
    } catch (const std::exception&) {
        return false;
    }
}

int saltSize() { return SaltBytes; }
int macSize() { return MacBytes; }
int legacyNonceSize(LegacyCipher cipher) { return legacyLayer(cipher).nonceBytes; }
int fileSaltSize() { return FileSaltBytes; }
int cascadeOverhead() { return CascadeLayers * MacBytes; }

bool deriveKey(const QString& password, const KdfParams& p, SecureKey& out)
{
    if (!validParams(p))
        return false;

    QByteArray pw = password.toUtf8();
    bool ok = false;
    try {
        auto family = Botan::PasswordHashFamily::create_or_throw("Argon2id");
        // from_params(M en Kio, t, p)
        auto argon = family->from_params(static_cast<size_t>(p.memLimit / 1024), static_cast<size_t>(p.opsLimit),
                                         static_cast<size_t>(p.parallelism));
        argon->derive_key(out.data(), SecureKey::Size, pw.constData(), static_cast<size_t>(pw.size()), bytes(p.salt),
                          static_cast<size_t>(p.salt.size()));
        ok = true;
    } catch (const std::exception&) {
        ok = false; // mémoire insuffisante, paramètres refusés…
    }
    wipe(pw);
    return ok;
}

bool deriveNewKey(const QString& password, KdfParams& params, SecureKey& out)
{
    params.opsLimit = DefaultOps;
    params.parallelism = DefaultParallelism;
    params.salt = randomBytes(SaltBytes);
    for (quint64 mem = DefaultMem; mem >= FallbackMinMem; mem /= 2) {
        params.memLimit = mem;
        if (deriveKey(password, params, out))
            return true;
    }
    return false;
}

QByteArray sealCascade(const QByteArray& plain, const QByteArray& aad, const QByteArray& fileSalt,
                       const SecureKey& masterKey)
{
    if (fileSalt.size() != FileSaltBytes)
        throw Botan::Invalid_Argument("sealCascade: sel d'enregistrement invalide");
    Botan::secure_vector<uint8_t> buffer(bytes(plain), bytes(plain) + plain.size());
    for (const Layer& layer : Cascade) {
        const auto kn = layerKeyAndNonce(layer, fileSalt, masterKey);
        applyLayer(layer, Botan::Cipher_Dir::Encryption, kn.data(), kn.data() + SecureKey::Size, aad, buffer);
    }
    return toByteArray(buffer);
}

std::optional<QByteArray> openCascade(const QByteArray& data, const QByteArray& aad, const QByteArray& fileSalt,
                                      const SecureKey& masterKey)
{
    if (data.size() < cascadeOverhead() || fileSalt.size() != FileSaltBytes)
        return std::nullopt;
    try {
        Botan::secure_vector<uint8_t> buffer(bytes(data), bytes(data) + data.size());
        for (int i = CascadeLayers - 1; i >= 0; --i) {
            const Layer& layer = Cascade[i];
            const auto kn = layerKeyAndNonce(layer, fileSalt, masterKey);
            applyLayer(layer, Botan::Cipher_Dir::Decryption, kn.data(), kn.data() + SecureKey::Size, aad, buffer);
        }
        QByteArray plain = toByteArray(buffer);
        return plain;
    } catch (const std::exception&) {
        return std::nullopt; // mauvais mot de passe ou fichier modifié
    }
}

std::optional<QByteArray> decryptLegacy(LegacyCipher cipher, const QByteArray& data, const QByteArray& aad,
                                        const QByteArray& nonce, const SecureKey& masterKey)
{
    const Layer layer = legacyLayer(cipher);
    if (data.size() < MacBytes || nonce.size() != layer.nonceBytes)
        return std::nullopt;
    try {
        Botan::secure_vector<uint8_t> buffer(bytes(data), bytes(data) + data.size());
        applyLayer(layer, Botan::Cipher_Dir::Decryption, masterKey.data(), bytes(nonce), aad, buffer);
        return toByteArray(buffer);
    } catch (const std::exception&) {
        return std::nullopt; // mauvais mot de passe ou fichier modifié
    }
}

QByteArray randomBytes(int size)
{
    QByteArray out(size, Qt::Uninitialized);
    rng().randomize(reinterpret_cast<uint8_t*>(out.data()), static_cast<size_t>(out.size()));
    return out;
}

void wipe(QByteArray& data)
{
    if (!data.isEmpty())
        Botan::secure_scrub_memory(data.data(), static_cast<size_t>(data.size()));
    data.clear();
}

} // namespace crypto
