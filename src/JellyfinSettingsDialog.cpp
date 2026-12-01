#include "JellyfinSettingsDialog.h"

#include "JellyfinClient.h"
#include "PasswordField.h"
#include "SeerrClient.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
QString okText(const QString& s)
{
    return QStringLiteral("<span style='color:#1e8449'>✓ %1</span>").arg(s);
}
QString errText(const QString& s)
{
    return QStringLiteral("<span style='color:#c0392b'>✗ %1</span>").arg(s.toHtmlEscaped());
}
} // namespace

JellyfinSettingsDialog::JellyfinSettingsDialog(const JellyfinConfig& config, QWidget* parent)
    : QDialog(parent)
    , m_config(config)
    , m_testJellyfin(new JellyfinClient(this))
    , m_testSeerr(new SeerrClient(this))
{
    setWindowTitle(tr("Serveurs Jellyfin / Jellyseerr"));
    setMinimumWidth(560);

    // --- Jellyfin ------------------------------------------------------------
    auto* jfBox = new QGroupBox(tr("Jellyfin"), this);
    auto* jfHelp = new QLabel(tr("Clé API : <i>Tableau de bord → Clés API → +</i>."), jfBox);
    m_url = new QLineEdit(config.serverUrl, jfBox);
    m_url->setPlaceholderText(QStringLiteral("http://192.168.1.10:8096"));
    m_apiKey = new PasswordField(false, jfBox);
    m_apiKey->setText(config.apiKey);
    m_test = new QPushButton(QIcon::fromTheme(QStringLiteral("network-connect")), tr("Tester"), jfBox);
    m_status = new QLabel(jfBox);
    m_status->setWordWrap(true);

    auto* jfForm = new QFormLayout(jfBox);
    jfForm->addRow(jfHelp);
    jfForm->addRow(tr("Adresse :"), m_url);
    jfForm->addRow(tr("Clé API :"), m_apiKey);
    jfForm->addRow(m_test, m_status);

    // --- Jellyseerr ----------------------------------------------------------
    auto* seerrBox = new QGroupBox(tr("Jellyseerr (optionnel)"), this);
    auto* seerrHelp = new QLabel(tr("Après la création d'un compte Jellyfin, l'utilisateur est importé dans "
                                    "Jellyseerr avec son e-mail.<br>Clé API : <i>Paramètres → Général → "
                                    "Clé API</i>."),
                                 seerrBox);
    seerrHelp->setWordWrap(true);
    m_seerrUrl = new QLineEdit(config.seerrUrl, seerrBox);
    m_seerrUrl->setPlaceholderText(QStringLiteral("http://192.168.1.10:5055"));
    m_seerrKey = new PasswordField(false, seerrBox);
    m_seerrKey->setText(config.seerrApiKey);
    m_seerrKey->setPlaceholderText(tr("Laisser vide pour désactiver"));
    m_seerrTest = new QPushButton(QIcon::fromTheme(QStringLiteral("network-connect")), tr("Tester"), seerrBox);
    m_seerrStatus = new QLabel(seerrBox);
    m_seerrStatus->setWordWrap(true);

    auto* seerrForm = new QFormLayout(seerrBox);
    seerrForm->addRow(seerrHelp);
    seerrForm->addRow(tr("Adresse :"), m_seerrUrl);
    seerrForm->addRow(tr("Clé API :"), m_seerrKey);
    seerrForm->addRow(m_seerrTest, m_seerrStatus);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(jfBox);
    layout->addWidget(seerrBox);
    layout->addStretch();
    layout->addWidget(buttons);

    connect(m_test, &QPushButton::clicked, this, &JellyfinSettingsDialog::testJellyfin);
    connect(m_seerrTest, &QPushButton::clicked, this, &JellyfinSettingsDialog::testSeerr);
}

JellyfinConfig JellyfinSettingsDialog::config() const
{
    JellyfinConfig c = m_config;
    c.serverUrl = JellyfinClient::normalizeUrl(m_url->text());
    c.apiKey = m_apiKey->text().trimmed();
    c.seerrApiKey = m_seerrKey->text().trimmed();
    c.seerrUrl = c.seerrApiKey.isEmpty() ? QString() : JellyfinClient::normalizeUrl(m_seerrUrl->text());
    return c;
}

void JellyfinSettingsDialog::testJellyfin()
{
    m_testJellyfin->setServer(m_url->text(), m_apiKey->text());
    if (!m_testJellyfin->isConfigured()) {
        m_status->setText(tr("Renseignez l'adresse et la clé API."));
        return;
    }
    m_test->setEnabled(false);
    m_status->setText(tr("Connexion…"));

    QPointer<JellyfinSettingsDialog> self(this);
    m_testJellyfin->systemInfo([this, self](bool ok, const QJsonDocument& doc, const QString& err) {
        if (!self) return;
        if (!ok) {
            m_test->setEnabled(true);
            m_status->setText(errText(err));
            return;
        }
        const QString name = doc.object().value("ServerName").toString();
        const QString version = doc.object().value("Version").toString();
        // /Users nécessite les droits administrateur : on vérifie donc aussi la clé.
        m_testJellyfin->users([this, self, name, version](bool ok, const QJsonDocument& users, const QString& err) {
            if (!self) return;
            m_test->setEnabled(true);
            if (!ok) {
                m_status->setText(errText(err));
                return;
            }
            m_status->setText(okText(tr("« %1 » (Jellyfin %2) — %3 utilisateur(s).")
                                         .arg(name.toHtmlEscaped(), version.toHtmlEscaped())
                                         .arg(users.array().size())));
        });
    });
}

void JellyfinSettingsDialog::testSeerr()
{
    m_testSeerr->setServer(m_seerrUrl->text(), m_seerrKey->text());
    if (!m_testSeerr->isConfigured()) {
        m_seerrStatus->setText(tr("Renseignez l'adresse et la clé API."));
        return;
    }
    m_seerrTest->setEnabled(false);
    m_seerrStatus->setText(tr("Connexion…"));

    QPointer<JellyfinSettingsDialog> self(this);
    m_testSeerr->me([this, self](bool ok, const QJsonDocument& doc, const QString& err) {
        if (!self) return;
        m_seerrTest->setEnabled(true);
        if (!ok) {
            m_seerrStatus->setText(errText(err));
            return;
        }
        const QJsonObject me = doc.object();
        QString who = me.value("displayName").toString();
        if (who.isEmpty()) who = me.value("username").toString();
        if (who.isEmpty()) who = me.value("email").toString();
        m_seerrStatus->setText(okText(tr("Connecté (clé de %1).").arg(who.toHtmlEscaped())));
    });
}
