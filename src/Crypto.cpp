#include "Crypto.h"

#include <botan/aead.h>
#include <botan/exceptn.h>
#include <botan/mem_ops.h>
#include <botan/pwdhash.h>
#include <botan/system_rng.h>

// Format conservé à l'identique de la version libsodium : Argon2id (version 0x13,
// parallélisme 1) et XChaCha20-Poly1305 « IETF » avec un nonce de 24 octets.
// Les bases existantes restent donc lisibles.

namespace crypto {

namespace {
constexpr int SaltBytes = 16;
constexpr int NonceBytes = 24; // nonce de 24 octets → Botan utilise XChaCha20-Poly1305
constexpr int MacBytes = 16;

// Valeurs par défaut (identiques à crypto_pwhash_*_MODERATE de libsodium).
constexpr quint64 DefaultOps = 3;
constexpr quint64 DefaultMem = 256ULL * 1024 * 1024; // 256 Mio

// Bornes acceptées pour les paramètres lus dans un fichier (évite un déni
// de service via un fichier forgé demandant des téraoctets de mémoire).
constexpr quint64 MinOps = 1;
constexpr quint64 MaxOps = 32;
constexpr quint64 MinMem = 8 * 1024;
constexpr quint64 MaxMem = 4ULL * 1024 * 1024 * 1024;

const char* const AeadName = "ChaCha20Poly1305";

Botan::RandomNumberGenerator& rng()
{
    return Botan::system_rng();
}

const uint8_t* bytes(const QByteArray& b)
{
    return reinterpret_cast<const uint8_t*>(b.constData());
}
} // namespace

bool init()
{
    try {
        uint8_t probe[16];
        rng().randomize(probe, sizeof(probe));
        Botan::secure_scrub_memory(probe, sizeof(probe));
        return Botan::AEAD_Mode::create(AeadName, Botan::Cipher_Dir::Encryption) != nullptr
            && Botan::PasswordHashFamily::create("Argon2id") != nullptr;
    } catch (const std::exception&) {
        return false;
    }
}

int saltSize() { return SaltBytes; }
int nonceSize() { return NonceBytes; }
int macSize() { return MacBytes; }

KdfParams newKdfParams()
{
    KdfParams p;
    p.opsLimit = DefaultOps;
    p.memLimit = DefaultMem;
    p.salt = randomBytes(SaltBytes);
    return p;
}

bool deriveKey(const QString& password, const KdfParams& p, SecureKey& out)
{
    if (p.salt.size() != SaltBytes)
        return false;
    if (p.opsLimit < MinOps || p.opsLimit > MaxOps || p.memLimit < MinMem || p.memLimit > MaxMem)
        return false;

    QByteArray pw = password.toUtf8();
    bool ok = false;
    try {
        auto family = Botan::PasswordHashFamily::create_or_throw("Argon2id");
        // from_params(M en Kio, t, p)
        auto argon = family->from_params(static_cast<size_t>(p.memLimit / 1024), static_cast<size_t>(p.opsLimit), 1);
        argon->derive_key(out.data(), SecureKey::Size, pw.constData(), static_cast<size_t>(pw.size()), bytes(p.salt),
                          static_cast<size_t>(p.salt.size()));
        ok = true;
    } catch (const std::exception&) {
        ok = false; // mémoire insuffisante, paramètres refusés…
    }
    wipe(pw);
    return ok;
}

QByteArray encrypt(const QByteArray& plain, const QByteArray& aad, const QByteArray& nonce, const SecureKey& key)
{
    auto aead = Botan::AEAD_Mode::create_or_throw(AeadName, Botan::Cipher_Dir::Encryption);
    aead->set_key(key.data(), SecureKey::Size);
    aead->set_associated_data(bytes(aad), static_cast<size_t>(aad.size()));
    aead->start(bytes(nonce), static_cast<size_t>(nonce.size()));

    Botan::secure_vector<uint8_t> buffer(bytes(plain), bytes(plain) + plain.size());
    aead->finish(buffer); // chiffre sur place et ajoute l'étiquette
    return QByteArray(reinterpret_cast<const char*>(buffer.data()), static_cast<qsizetype>(buffer.size()));
}

std::optional<QByteArray> decrypt(const QByteArray& cipher, const QByteArray& aad, const QByteArray& nonce,
                                  const SecureKey& key)
{
    if (cipher.size() < MacBytes || nonce.size() != NonceBytes)
        return std::nullopt;
    try {
        auto aead = Botan::AEAD_Mode::create_or_throw(AeadName, Botan::Cipher_Dir::Decryption);
        aead->set_key(key.data(), SecureKey::Size);
        aead->set_associated_data(bytes(aad), static_cast<size_t>(aad.size()));
        aead->start(bytes(nonce), static_cast<size_t>(nonce.size()));

        Botan::secure_vector<uint8_t> buffer(bytes(cipher), bytes(cipher) + cipher.size());
        aead->finish(buffer); // vérifie l'étiquette, lève une exception si invalide
        return QByteArray(reinterpret_cast<const char*>(buffer.data()), static_cast<qsizetype>(buffer.size()));
    } catch (const Botan::Invalid_Authentication_Tag&) {
        return std::nullopt; // mauvais mot de passe ou fichier modifié
    } catch (const std::exception&) {
        return std::nullopt;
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
