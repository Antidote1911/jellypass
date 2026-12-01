#include "JellyfinUserDialog.h"

#include "AttachmentsWidget.h"
#include "IconPicker.h"
#include "PasswordField.h"
#include "SeerrClient.h"

#include <QCheckBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QTabWidget>
#include <QToolButton>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>

namespace {
constexpr int IdRole = Qt::UserRole;
const QString DefaultUserIcon = QStringLiteral("jellyfin"); // logo Jellyfin par défaut

QStringList sorted(QStringList l)
{
    l.sort();
    return l;
}
} // namespace

QIcon JellyfinUserDialog::iconFor(const JellyfinUser& user)
{
    return IconPicker::iconFor({user.icon, user.color, user.customIcon}, DefaultUserIcon);
}

JellyfinUserDialog::JellyfinUserDialog(JellyfinClient* client, SeerrClient* seerr, const QMap<QString, QString>& knownLibraries,
                                       const JellyfinUser& user, bool isNew, QWidget* parent)
    : QDialog(parent)
    , m_client(client)
    , m_seerr(seerr)
    , m_knownLibraries(knownLibraries)
    , m_isNew(isNew)
    , m_original(user)
    , m_serverState(user)
    , m_result(user)
{
    m_iconChoice = {user.icon, user.color, user.customIcon};
    setWindowTitle(isNew ? tr("Nouvel utilisateur Jellyfin") : tr("Modifier l'utilisateur Jellyfin"));
    setMinimumSize(620, 560);

    // --- Identité -----------------------------------------------------------
    // Bouton d'icône à gauche du pseudo : ouvre le sélecteur d'icônes.
    m_iconButton = new QToolButton(this);
    m_iconButton->setIconSize(QSize(24, 24));
    m_iconButton->setAutoRaise(true);
    m_iconButton->setToolTip(tr("Choisir l'icône de l'utilisateur"));
    m_iconButton->setIcon(iconFor(user));
    connect(m_iconButton, &QToolButton::clicked, this, [this] {
        IconPickerDialog dlg(m_iconChoice, DefaultUserIcon, tr("Icône de l'utilisateur"), this);
        if (dlg.exec() != QDialog::Accepted)
            return;
        m_iconChoice = dlg.choice();
        m_iconButton->setIcon(IconPicker::iconFor(m_iconChoice, DefaultUserIcon));
    });
    m_username = new QLineEdit(user.username, this);
    m_username->setPlaceholderText(tr("Nom de connexion sur Jellyfin"));
    // Jellyfin accepte lettres, chiffres et quelques symboles dans les noms.
    m_username->setValidator(
        new QRegularExpressionValidator(QRegularExpression(QStringLiteral(R"([\w\-'._@+ ]{0,64})")), this));
    m_realName = new QLineEdit(user.realName, this);
    m_email = new QLineEdit(user.email, this);
    m_email->setPlaceholderText(QStringLiteral("nom@exemple.fr"));
    m_password = new PasswordField(true, this);
    m_password->setText(user.password);
    m_notes = new QPlainTextEdit(user.notes, this);
    m_notes->setTabChangesFocus(true);
    m_notes->setMaximumHeight(90);

    auto* form = new QFormLayout;
    auto* pseudoRow = new QHBoxLayout;
    pseudoRow->setContentsMargins(0, 0, 0, 0);
    pseudoRow->addWidget(m_iconButton);
    pseudoRow->addWidget(m_username, 1);
    form->addRow(tr("Identifiant :"), pseudoRow);
    form->addRow(tr("Nom réel :"), m_realName);
    form->addRow(tr("E-mail :"), m_email);
    form->addRow(tr("Mot de passe :"), m_password);
    form->addRow(tr("Notes :"), m_notes);

    // --- Serveur ------------------------------------------------------------
    m_createOnServer = new QCheckBox(tr("Créer le compte sur le serveur Jellyfin"), this);
    m_createOnServer->setChecked(isNew && m_client->isConfigured());
    m_serverStatus = new QLabel(this);
    m_serverStatus->setWordWrap(true);

    // --- Médiathèques -------------------------------------------------------
    auto* libBox = new QGroupBox(tr("Médiathèques accessibles"), this);
    m_allLibraries = new QCheckBox(tr("Accès à toutes les médiathèques (y compris les futures)"), libBox);
    m_allLibraries->setChecked(user.allLibraries);
    m_libraryList = new QListWidget(libBox);
    m_reloadLibraries = new QPushButton(QIcon::fromTheme(QStringLiteral("view-refresh")), tr("Recharger"), libBox);
    m_libraryStatus = new QLabel(libBox);
    m_libraryStatus->setWordWrap(true);

    auto* libButtons = new QHBoxLayout;
    libButtons->addWidget(m_libraryStatus, 1);
    libButtons->addWidget(m_reloadLibraries);
    auto* libLayout = new QVBoxLayout(libBox);
    libLayout->addWidget(m_allLibraries);
    libLayout->addWidget(m_libraryList, 1);
    libLayout->addLayout(libButtons);
    auto* restrictions = new QLabel(tr("<small>🔒 Toujours appliqué sur le serveur : TV en direct désactivée, "
                                       "SyncPlay désactivé, contrôle à distance des appareils partagés "
                                       "désactivé.</small>"),
                                    libBox);
    restrictions->setWordWrap(true);
    libLayout->addWidget(restrictions);

    m_busyLabel = new QLabel(this);
    m_busyLabel->setVisible(false);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &JellyfinUserDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &JellyfinUserDialog::reject);

    // Médiathèques et pièces jointes en onglets
    m_attachments = new AttachmentsWidget(user.attachments, this);
    m_attachments->setFlat(true);
    m_attachments->setTitle({});
    auto* tabs = new QTabWidget(this);
    tabs->addTab(libBox, QIcon::fromTheme(QStringLiteral("folder-videos")), tr("Médiathèques"));
    tabs->addTab(m_attachments, QIcon::fromTheme(QStringLiteral("mail-attachment")),
                 user.attachments.isEmpty() ? tr("Pièces jointes")
                                            : tr("Pièces jointes (%1)").arg(user.attachments.size()));
    connect(m_attachments, &AttachmentsWidget::countChanged, tabs, [tabs](int n) {
        tabs->setTabText(1, n == 0 ? tr("Pièces jointes") : tr("Pièces jointes (%1)").arg(n));
    });
    libBox->setFlat(true);
    libBox->setTitle(tr("Médiathèques accessibles"));
    setAcceptDrops(true);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_createOnServer);
    layout->addWidget(m_serverStatus);
    layout->addWidget(tabs, 1);
    layout->addWidget(m_busyLabel);
    layout->addWidget(m_buttons);

    connect(m_allLibraries, &QCheckBox::toggled, m_libraryList, [this](bool all) {
        m_libraryList->setEnabled(!all && m_librariesLoaded);
    });
    connect(m_reloadLibraries, &QPushButton::clicked, this, &JellyfinUserDialog::loadLibraries);
    connect(m_createOnServer, &QCheckBox::toggled, this, &JellyfinUserDialog::updateServerStatus);

    fillLibraryList(user.libraryIds);
    updateServerStatus();
    loadLibraries();
    m_username->setFocus();
}

void JellyfinUserDialog::updateServerStatus()
{
    const bool linked = !m_serverState.serverId.isEmpty();
    m_createOnServer->setVisible(!linked);
    if (!m_client->isConfigured()) {
        m_createOnServer->setEnabled(false);
        m_serverStatus->setText(tr("<i>Serveur Jellyfin non configuré (menu Jellyfin → Configurer les serveurs) : "
                                   "l'utilisateur ne sera enregistré que localement.</i>"));
    } else if (linked) {
        m_serverStatus->setText(tr("Compte lié au serveur <b>%1</b> (id <code>%2</code>). Les modifications de "
                                   "l'identifiant, du mot de passe et des médiathèques y seront appliquées.")
                                    .arg(m_client->baseUrl().toHtmlEscaped(), m_serverState.serverId));
    } else if (m_createOnServer->isChecked()) {
        m_serverStatus->setText(tr("Le compte sera créé sur <b>%1</b>.").arg(m_client->baseUrl().toHtmlEscaped()));
    } else {
        m_serverStatus->setText(tr("<i>Utilisateur enregistré localement uniquement.</i>"));
    }
    if (m_seerr->isConfigured() && m_client->isConfigured() && (linked || m_createOnServer->isChecked()))
        m_serverStatus->setText(m_serverStatus->text() + QStringLiteral("<br>")
                                + tr("Si un e-mail est saisi, l'utilisateur sera importé dans Jellyseerr (%1) avec "
                                     "cet e-mail.").arg(m_seerr->baseUrl().toHtmlEscaped()));
}

void JellyfinUserDialog::loadLibraries()
{
    if (!m_client->isConfigured()) {
        m_libraryStatus->setText(tr("Serveur non configuré : liste issue du cache local."));
        m_reloadLibraries->setEnabled(false);
        m_libraryList->setEnabled(false);
        return;
    }
    m_reloadLibraries->setEnabled(false);
    m_libraryStatus->setText(tr("Chargement des médiathèques…"));

    QPointer<JellyfinUserDialog> self(this);
    m_client->libraries([this, self](bool ok, const QList<JellyfinClient::Library>& libs, const QString& err) {
        if (!self) return;
        m_reloadLibraries->setEnabled(true);
        if (!ok) {
            m_libraryStatus->setText(
                QStringLiteral("<span style='color:#c0392b'>%1</span>").arg(err.toHtmlEscaped()));
            return;
        }
        // Conserver les cases déjà cochées par l'utilisateur lors d'un rechargement.
        const QStringList checked = m_librariesLoaded ? formUser().libraryIds : m_original.libraryIds;
        m_libraries = libs;
        m_librariesLoaded = true;
        for (const auto& l : libs)
            m_knownLibraries.insert(l.id, l.name);
        fillLibraryList(checked);
        m_libraryStatus->setText(tr("%n médiathèque(s) sur le serveur.", nullptr, static_cast<int>(libs.size())));
    });
}

void JellyfinUserDialog::fillLibraryList(const QStringList& checkedIds)
{
    m_libraryList->clear();

    auto addItem = [this, &checkedIds](const QString& id, const QString& name, const QString& type) {
        QString icon = QStringLiteral("folder-videos");
        if (type == QLatin1String("music")) icon = QStringLiteral("folder-music");
        else if (type == QLatin1String("books")) icon = QStringLiteral("folder-documents");
        else if (type == QLatin1String("homevideos") || type == QLatin1String("photos")) icon = QStringLiteral("folder-pictures");
        auto* item = new QListWidgetItem(QIcon::fromTheme(icon, QIcon::fromTheme(QStringLiteral("folder"))), name);
        item->setData(IdRole, id);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(checkedIds.contains(id) ? Qt::Checked : Qt::Unchecked);
        m_libraryList->addItem(item);
    };

    if (m_librariesLoaded) {
        for (const auto& l : m_libraries)
            addItem(l.id, l.name, l.type);
    } else {
        // Hors ligne : on affiche ce qu'on connaît (cache), en lecture seule.
        for (auto it = m_knownLibraries.cbegin(); it != m_knownLibraries.cend(); ++it)
            addItem(it.key(), it.value(), {});
        for (const auto& id : checkedIds)
            if (!m_knownLibraries.contains(id))
                addItem(id, tr("(médiathèque inconnue %1)").arg(id.left(8)), {});
    }
    m_libraryList->setEnabled(m_librariesLoaded && !m_allLibraries->isChecked());
}

JellyfinUser JellyfinUserDialog::formUser() const
{
    JellyfinUser u = m_original;
    u.serverId = m_serverState.serverId;
    u.username = m_username->text().trimmed();
    u.realName = m_realName->text().trimmed();
    u.email = m_email->text().trimmed();
    u.password = m_password->text();
    u.notes = m_notes->toPlainText();
    u.attachments = m_attachments->attachments();
    u.icon = m_iconChoice.icon;
    u.color = m_iconChoice.color;
    u.customIcon = m_iconChoice.custom;
    u.allLibraries = m_allLibraries->isChecked();
    if (m_librariesLoaded) {
        u.libraryIds.clear();
        for (int i = 0; i < m_libraryList->count(); ++i) {
            const auto* item = m_libraryList->item(i);
            if (item->checkState() == Qt::Checked)
                u.libraryIds << item->data(IdRole).toString();
        }
    }
    u.modified = QDateTime::currentDateTime();
    return u;
}

void JellyfinUserDialog::setBusy(bool busy, const QString& message)
{
    m_busy = busy;
    for (auto* w : findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        if (w != m_busyLabel)
            w->setEnabled(!busy);
    m_busyLabel->setVisible(busy);
    m_busyLabel->setText(QStringLiteral("⏳ ") + message);
    if (!busy)
        m_libraryList->setEnabled(m_librariesLoaded && !m_allLibraries->isChecked());
}

void JellyfinUserDialog::fail(const QString& message)
{
    setBusy(false);
    updateServerStatus();
    QMessageBox::critical(this, tr("Erreur Jellyfin"), message);
}

void JellyfinUserDialog::accept()
{
    if (m_busy)
        return;
    m_seerrAttempted = false;

    const JellyfinUser f = formUser();
    if (f.username.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), tr("L'identifiant est obligatoire."));
        m_username->setFocus();
        return;
    }
    if (!f.allLibraries && m_librariesLoaded && f.libraryIds.isEmpty()) {
        const auto answer = QMessageBox::question(
            this, windowTitle(), tr("Aucune médiathèque n'est cochée : l'utilisateur ne verra aucun contenu. "
                                    "Continuer ?"));
        if (answer != QMessageBox::Yes)
            return;
    }

    const bool linked = !m_serverState.serverId.isEmpty();
    const bool wantCreate = !linked && m_createOnServer->isChecked() && m_createOnServer->isEnabled();

    if (linked && !m_client->isConfigured()) {
        const auto answer = QMessageBox::question(
            this, windowTitle(), tr("Le serveur n'est pas configuré : les modifications ne seront enregistrées "
                                    "que localement. Continuer ?"));
        if (answer != QMessageBox::Yes)
            return;
        finish();
        return;
    }
    if (!linked && !wantCreate) {
        finish();
        return;
    }

    if (wantCreate) {
        setBusy(true, tr("Création du compte « %1 » sur le serveur…").arg(f.username));
        QPointer<JellyfinUserDialog> self(this);
        m_client->createUser(f.username, f.password, [this, self, f](bool ok, const QJsonDocument& doc,
                                                                     const QString& err) {
            if (!self) return;
            if (!ok) {
                fail(tr("La création du compte a échoué :\n%1").arg(err));
                return;
            }
            const QJsonObject dto = doc.object();
            const QJsonObject policy = dto.value("Policy").toObject();
            m_serverState.serverId = JellyfinClient::normalizeId(dto.value("Id").toString());
            m_serverState.username = dto.value("Name").toString(f.username);
            m_serverState.password = f.password;
            m_serverState.allLibraries = policy.value("EnableAllFolders").toBool(true);
            m_serverState.libraryIds.clear();
            for (const auto& v : policy.value("EnabledFolders").toArray())
                m_serverState.libraryIds << JellyfinClient::normalizeId(v.toString());
            m_createdNow = true;
            syncNextStep();
        });
        return;
    }

    setBusy(true, tr("Mise à jour du serveur…"));
    syncNextStep();
}

// Applique une à une les différences entre le formulaire et l'état connu du
// serveur. Chaque étape réussie met à jour m_serverState puis relance la suite,
// si bien qu'une nouvelle tentative après erreur reprend là où on s'était arrêté.
void JellyfinUserDialog::syncNextStep()
{
    const JellyfinUser f = formUser();
    const QString id = m_serverState.serverId;
    QPointer<JellyfinUserDialog> self(this);

    if (f.username != m_serverState.username) {
        setBusy(true, tr("Changement de l'identifiant…"));
        m_client->renameUser(id, f.username, [this, self, f](bool ok, const QJsonDocument&, const QString& err) {
            if (!self) return;
            if (!ok) return fail(tr("Impossible de renommer l'utilisateur :\n%1").arg(err));
            m_serverState.username = f.username;
            syncNextStep();
        });
        return;
    }

    if (f.password != m_serverState.password) {
        setBusy(true, tr("Changement du mot de passe…"));
        m_client->setPassword(id, f.password, [this, self, f](bool ok, const QJsonDocument&, const QString& err) {
            if (!self) return;
            if (!ok) return fail(tr("Impossible de changer le mot de passe :\n%1").arg(err));
            m_serverState.password = f.password;
            syncNextStep();
        });
        return;
    }

    const bool libsChanged = f.allLibraries != m_serverState.allLibraries
        || (!f.allLibraries && sorted(f.libraryIds) != sorted(m_serverState.libraryIds));
    // La politique est toujours renvoyée une fois par enregistrement, afin d'imposer
    // les restrictions obligatoires même si les médiathèques n'ont pas changé.
    if (!m_policyApplied || (m_librariesLoaded && libsChanged)) {
        // Sans liste des médiathèques, on conserve l'accès actuellement connu.
        const bool all = m_librariesLoaded ? f.allLibraries : m_serverState.allLibraries;
        const QStringList ids = m_librariesLoaded ? f.libraryIds : m_serverState.libraryIds;
        setBusy(true, tr("Application des droits et restrictions…"));
        m_client->setLibraryAccess(id, all, ids,
                                   [this, self, all, ids](bool ok, const QJsonDocument&, const QString& err) {
                                       if (!self) return;
                                       if (!ok) return fail(tr("Impossible d'appliquer les droits de l'utilisateur :\n%1").arg(err));
                                       m_serverState.allLibraries = all;
                                       m_serverState.libraryIds = ids;
                                       m_policyApplied = true;
                                       syncNextStep();
                                   });
        return;
    }

    // Jellyseerr : import de l'utilisateur et e-mail. Un échec n'annule pas le compte
    // Jellyfin ; il sera retenté au prochain enregistrement de cet utilisateur.
    const bool needSeerr = m_seerr->isConfigured() && !id.isEmpty() && !f.email.isEmpty()
        && f.email != m_serverState.seerrEmail;
    if (needSeerr && !m_seerrAttempted) {
        m_seerrAttempted = true;
        setBusy(true, tr("Jellyseerr : import de l'utilisateur et e-mail…"));
        m_seerr->ensureUserEmail(id, f.email, [this, self, f](bool ok, const QJsonDocument&, const QString& err) {
            if (!self) return;
            if (ok) {
                m_serverState.seerrEmail = f.email;
            } else {
                setBusy(false);
                QMessageBox::warning(this, tr("Jellyseerr"),
                                     tr("Le compte Jellyfin est à jour, mais Jellyseerr n'a pas pu être mis à "
                                        "jour :\n%1\n\nNouvelle tentative au prochain enregistrement de cet "
                                        "utilisateur.").arg(err));
            }
            syncNextStep();
        });
        return;
    }

    setBusy(false);
    finish();
}

void JellyfinUserDialog::finish()
{
    m_result = formUser();
    m_result.seerrEmail = m_serverState.seerrEmail;
    // Si les médiathèques n'ont pas pu être lues, on garde l'état connu du serveur.
    if (!m_librariesLoaded && !m_serverState.serverId.isEmpty()) {
        m_result.allLibraries = m_serverState.allLibraries;
        m_result.libraryIds = m_serverState.libraryIds;
    }
    QDialog::accept();
}

void JellyfinUserDialog::reject()
{
    if (m_busy)
        return;
    if (m_createdNow) {
        // Le compte existe désormais sur le serveur : on ne doit pas le perdre.
        QMessageBox::information(this, windowTitle(),
                                 tr("Le compte a déjà été créé sur le serveur : il est conservé dans la base avec "
                                    "l'état actuellement appliqué sur le serveur."));
        m_result = formUser();
        m_result.username = m_serverState.username;
        m_result.password = m_serverState.password;
        m_result.seerrEmail = m_serverState.seerrEmail;
        m_result.allLibraries = m_serverState.allLibraries;
        m_result.libraryIds = m_serverState.libraryIds;
        QDialog::accept();
        return;
    }
    QDialog::reject();
}

void JellyfinUserDialog::dragEnterEvent(QDragEnterEvent* event)
{
    if (!m_busy && AttachmentsWidget::hasFiles(event->mimeData()))
        event->acceptProposedAction();
}

void JellyfinUserDialog::dropEvent(QDropEvent* event)
{
    if (!m_busy && AttachmentsWidget::hasFiles(event->mimeData())) {
        event->acceptProposedAction();
        m_attachments->dropFiles(event->mimeData());
    }
}
