#pragma once

#include <QByteArray>
#include <QString>

#include <botan/secmem.h>

#include <cstddef>
#include <optional>

// Clé symétrique en mémoire protégée par Botan (secure_vector : allocateur
// verrouillé en RAM quand c'est possible, contenu effacé à la libération).
class SecureKey
{
public:
    static constexpr std::size_t Size = 32;

    SecureKey()
        : m_data(Size)
    {
    }
    SecureKey(const SecureKey&) = delete;
    SecureKey& operator=(const SecureKey&) = delete;

    unsigned char* data() { return m_data.data(); }
    const unsigned char* data() const { return m_data.data(); }

private:
    Botan::secure_vector<uint8_t> m_data;
};

namespace crypto {

// Anciens chiffrements, lus seulement pour convertir les bases des formats 1 et 2.
enum class LegacyCipher {
    XChaCha20Poly1305, // format 1, nonce de 24 octets
    Serpent256Gcm,     // format 2, nonce de 12 octets
};

struct KdfParams
{
    quint64 opsLimit = 0;    // Argon2id : nombre de passes (t)
    quint64 memLimit = 0;    // Argon2id : mémoire en octets (M = memLimit / 1024 Kio)
    quint32 parallelism = 1; // Argon2id : nombre de fils (p) ; 1 dans les formats 1 et 2
    QByteArray salt;
};

// Vérifie que Botan, ses algorithmes et le générateur aléatoire du système sont disponibles.
bool init();

int saltSize();
int macSize();
int legacyNonceSize(LegacyCipher cipher);
int fileSaltSize();    // sel tiré à chaque enregistrement (format 3)
int cascadeOverhead(); // octets ajoutés par la cascade (trois étiquettes d'authentification)

// Dérive la clé maîtresse à partir du mot de passe maître (Argon2id) avec les paramètres donnés.
bool deriveKey(const QString& password, const KdfParams& params, SecureKey& out);

// Nouvelle clé maîtresse : sel aléatoire neuf et paramètres par défaut (1 Gio, 3 passes, 4 fils).
// Si la mémoire manque, la quantité est réduite de moitié jusqu'à 256 Mio. `params` reçoit les
// paramètres réellement utilisés, à écrire dans l'en-tête.
bool deriveNewKey(const QString& password, KdfParams& params, SecureKey& out);

// Cascade triple de chiffrements authentifiés (format 3), de l'intérieur vers l'extérieur :
// XChaCha20-Poly1305, AES-256/GCM, Serpent-256/GCM. Chaque couche a sa propre clé et son propre
// nonce, dérivés de la clé maîtresse et de `fileSalt` par HKDF-SHA-512 : un sel neuf à chaque
// enregistrement donne des sous-clés neuves, donc jamais deux fois le même couple clé/nonce.
// `aad` (l'en-tête) est authentifié par chaque couche.
QByteArray sealCascade(const QByteArray& plain, const QByteArray& aad, const QByteArray& fileSalt,
                       const SecureKey& masterKey);
std::optional<QByteArray> openCascade(const QByteArray& data, const QByteArray& aad, const QByteArray& fileSalt,
                                      const SecureKey& masterKey);

// Déchiffrement d'une base au format 1 ou 2 (un seul chiffrement, clé maîtresse utilisée directement).
std::optional<QByteArray> decryptLegacy(LegacyCipher cipher, const QByteArray& data, const QByteArray& aad,
                                        const QByteArray& nonce, const SecureKey& masterKey);

QByteArray randomBytes(int size);
void wipe(QByteArray& data);

} // namespace crypto
