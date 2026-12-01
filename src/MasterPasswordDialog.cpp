#include "MasterPasswordDialog.h"

#include "PasswordField.h"
#include "generator/PasswordHealth.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
// En dessous de cette robustesse estimée (zxcvbn, en bits), un avertissement demande confirmation.
constexpr double WeakEntropyBits = 50.0;
} // namespace

MasterPasswordDialog::MasterPasswordDialog(const QString& title, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(title);
    setMinimumWidth(460);

    auto* intro = new QLabel(tr("Ce mot de passe chiffre toute la base. <b>S'il est perdu, les données sont "
                                "irrécupérables.</b>"),
                             this);
    intro->setWordWrap(true);

    m_first = new PasswordField(true, this);
    m_second = new PasswordField(false, this);
    m_message = new QLabel(this);

    auto* form = new QFormLayout;
    form->addRow(tr("Mot de passe maître :"), m_first);
    form->addRow(tr("Confirmation :"), m_second);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &MasterPasswordDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addLayout(form);
    layout->addWidget(m_message);
    layout->addWidget(buttons);

    connect(m_first, &PasswordField::textChanged, this, &MasterPasswordDialog::validate);
    connect(m_second, &PasswordField::textChanged, this, &MasterPasswordDialog::validate);
    // Le générateur remplit le premier champ : on recopie dans la confirmation.
    connect(m_first, &PasswordField::textChanged, this, [this](const QString& t) {
        if (m_first->lineEdit()->echoMode() == QLineEdit::Normal)
            m_second->setText(t);
    });
    validate();
}

QString MasterPasswordDialog::password() const
{
    return m_first->text();
}

void MasterPasswordDialog::validate()
{
    const QString a = m_first->text();
    if (a.isEmpty())
        m_message->setText(tr("Saisissez un mot de passe."));
    else if (a != m_second->text())
        m_message->setText(QStringLiteral("<span style='color:#c0392b'>%1</span>")
                               .arg(tr("Les deux mots de passe ne correspondent pas.")));
    else {
        // Robustesse estimée par zxcvbn (comme dans le générateur).
        const PasswordHealth health(a);
        const QString bits = QString::number(health.entropy(), 'f', 0);
        if (health.entropy() < WeakEntropyBits)
            m_message->setText(QStringLiteral("<span style='color:#e05a50'>%1</span>")
                                   .arg(tr("Mot de passe faible (environ %1 bits) : préférez une phrase de plusieurs "
                                           "mots ou le générateur.")
                                            .arg(bits)));
        else if (health.quality() == PasswordHealth::Quality::Weak)
            m_message->setText(QStringLiteral("<span style='color:#d68910'>%1</span>")
                                   .arg(tr("Robustesse moyenne (environ %1 bits).").arg(bits)));
        else
            m_message->setText(QStringLiteral("<span style='color:#5cb87e'>%1</span>")
                                   .arg(tr("Bonne robustesse (environ %1 bits).").arg(bits)));
    }
}

void MasterPasswordDialog::accept()
{
    if (m_first->text().isEmpty() || m_first->text() != m_second->text()) {
        QMessageBox::warning(this, windowTitle(), tr("Les mots de passe sont vides ou ne correspondent pas."));
        return;
    }
    // Mot de passe faible : avertissement, sans l'interdire.
    const PasswordHealth health(m_first->text());
    if (health.entropy() < WeakEntropyBits) {
        const auto answer = QMessageBox::warning(
            this, tr("Mot de passe maître faible"),
            tr("Ce mot de passe maître est faible (environ %1 bits) : s'il est deviné, toute la base est lisible, "
               "quel que soit le chiffrement.\n\nL'utiliser quand même ?")
                .arg(QString::number(health.entropy(), 'f', 0)),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes)
            return;
    }
    QDialog::accept();
}
