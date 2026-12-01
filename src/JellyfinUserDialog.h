#pragma once

#include "Database.h"
#include "IconPicker.h"
#include "JellyfinClient.h"

#include <QDialog>

class AttachmentsWidget;
class PasswordField;
class SeerrClient;
class QCheckBox;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QToolButton;

// Ajout / modification d'un utilisateur Jellyfin.
// À la validation, les changements sont d'abord appliqués sur le serveur
// (création du compte, pseudo, mot de passe, médiathèques) ; la boîte ne se
// ferme qu'une fois le serveur à jour.
class JellyfinUserDialog : public QDialog
{
    Q_OBJECT
public:
    JellyfinUserDialog(JellyfinClient* client, SeerrClient* seerr, const QMap<QString, QString>& knownLibraries, const JellyfinUser& user,
                       bool isNew, QWidget* parent = nullptr);

    JellyfinUser user() const { return m_result; }
    // Médiathèques lues sur le serveur (vide si non chargées).
    QList<JellyfinClient::Library> fetchedLibraries() const { return m_libraries; }

    void accept() override;
    void reject() override;

    // Icône d'un utilisateur (icône intégrée colorée, image personnalisée, ou silhouette par défaut).
    static QIcon iconFor(const JellyfinUser& user);

protected:
    // Fichiers déposés n'importe où dans la fenêtre → pièces jointes.
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void loadLibraries();
    void fillLibraryList(const QStringList& checkedIds);
    void updateServerStatus();
    JellyfinUser formUser() const;
    void syncNextStep();
    void fail(const QString& message);
    void finish();
    void setBusy(bool busy, const QString& message = {});

    JellyfinClient* m_client = nullptr;
    SeerrClient* m_seerr = nullptr;
    QMap<QString, QString> m_knownLibraries;
    QList<JellyfinClient::Library> m_libraries;
    bool m_librariesLoaded = false;
    bool m_isNew = false;
    bool m_busy = false;
    bool m_createdNow = false;
    bool m_policyApplied = false; // restrictions obligatoires envoyées au serveur
    bool m_seerrAttempted = false; // une seule tentative Jellyseerr par validation

    JellyfinUser m_original;    // valeurs de départ
    JellyfinUser m_serverState; // ce que l'on sait de l'état côté serveur
    JellyfinUser m_result;

    QToolButton* m_iconButton = nullptr;
    IconChoice m_iconChoice;
    QLineEdit* m_username = nullptr;
    QLineEdit* m_realName = nullptr;
    QLineEdit* m_email = nullptr;
    PasswordField* m_password = nullptr;
    QPlainTextEdit* m_notes = nullptr;
    QCheckBox* m_createOnServer = nullptr;
    QLabel* m_serverStatus = nullptr;
    QCheckBox* m_allLibraries = nullptr;
    QListWidget* m_libraryList = nullptr;
    QPushButton* m_reloadLibraries = nullptr;
    QLabel* m_libraryStatus = nullptr;
    QLabel* m_busyLabel = nullptr;
    AttachmentsWidget* m_attachments = nullptr;
    QDialogButtonBox* m_buttons = nullptr;
};
