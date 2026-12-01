#include "MasterPasswordDialog.h"

#include "PasswordField.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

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
    else if (a.size() < 12)
        m_message->setText(QStringLiteral("<span style='color:#d68910'>%1</span>")
                               .arg(tr("Mot de passe court : 12 caractères ou plus recommandés.")));
    else
        m_message->setText(QStringLiteral("<span style='color:#1e8449'>%1</span>").arg(tr("OK")));
}

void MasterPasswordDialog::accept()
{
    if (m_first->text().isEmpty() || m_first->text() != m_second->text()) {
        QMessageBox::warning(this, windowTitle(), tr("Les mots de passe sont vides ou ne correspondent pas."));
        return;
    }
    QDialog::accept();
}
