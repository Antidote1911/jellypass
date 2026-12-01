#pragma once

#include <QByteArray>
#include <QString>

// Fichiers temporaires pour ouvrir une pièce jointe dans une application externe.
// Ils sont écrits dans le répertoire d'exécution de l'utilisateur
// ($XDG_RUNTIME_DIR, un tmpfs en mémoire), dans un dossier privé (0700),
// et supprimés au verrouillage de la base et à la fermeture du programme.
namespace AttachmentFiles {

// Écrit le contenu et renvoie le chemin du fichier, ou une chaîne vide en cas d'erreur.
QString writeTemporary(const QString& name, const QByteArray& data, QString* error);

// Supprime tous les fichiers temporaires créés jusqu'ici.
void cleanup();

QString formatSize(qint64 bytes);

} // namespace AttachmentFiles
