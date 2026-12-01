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

// Chiffrement authentifié (AEAD) de la base.
enum class Cipher {
    XChaCha20Poly1305, // format 1 : lu seulement, pour convertir les anciennes bases
    Serpent256Gcm,     // format 2 : Serpent (clé de 256 bits) en mode GCM, nonce de 96 bits
};

struct KdfParams
{
    quint64 opsLimit = 0; // Argon2id : nombre de passes (t)
    quint64 memLimit = 0; // Argon2id : mémoire en octets (M = memLimit / 1024 Kio)
    QByteArray salt;
};

// Vérifie que Botan et le générateur aléatoire du système sont disponibles.
bool init();

int saltSize();
int nonceSize(Cipher cipher);
int macSize();

// Paramètres Argon2id par défaut avec un sel aléatoire neuf.
KdfParams newKdfParams();

// Dérive une clé à partir du mot de passe maître (Argon2id, parallélisme 1).
bool deriveKey(const QString& password, const KdfParams& params, SecureKey& out);

// Chiffrement authentifié. `aad` est authentifié mais non chiffré.
// Sortie : texte chiffré suivi de l'étiquette d'authentification de 16 octets.
QByteArray encrypt(Cipher cipher, const QByteArray& plain, const QByteArray& aad, const QByteArray& nonce,
                   const SecureKey& key);
std::optional<QByteArray> decrypt(Cipher cipher, const QByteArray& data, const QByteArray& aad, const QByteArray& nonce,
                                  const SecureKey& key);

QByteArray randomBytes(int size);
void wipe(QByteArray& data);

} // namespace crypto
