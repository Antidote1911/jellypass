#include "PasswordField.h"

#include "PasswordGeneratorDialog.h"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QToolButton>

PasswordField::PasswordField(bool withGenerator, QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    m_edit = new QLineEdit(this);
    m_edit->setEchoMode(QLineEdit::Password);
    m_edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    layout->addWidget(m_edit, 1);

    m_reveal = new QToolButton(this);
    m_reveal->setCheckable(true);
    m_reveal->setIcon(QIcon::fromTheme(QStringLiteral("view-visible")));
    m_reveal->setText(tr("Afficher"));
    m_reveal->setToolTip(tr("Afficher / masquer le mot de passe"));
    layout->addWidget(m_reveal);
    connect(m_reveal, &QToolButton::toggled, this, [this](bool on) {
        m_edit->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        m_reveal->setIcon(QIcon::fromTheme(on ? QStringLiteral("view-hidden") : QStringLiteral("view-visible")));
    });

    if (withGenerator) {
        auto* gen = new QToolButton(this);
        gen->setIcon(QIcon::fromTheme(QStringLiteral("roll"), QIcon::fromTheme(QStringLiteral("view-refresh"))));
        gen->setText(tr("Générer"));
        gen->setToolTip(tr("Générer un mot de passe"));
        layout->addWidget(gen);
        connect(gen, &QToolButton::clicked, this, &PasswordField::openGenerator);
    }

    connect(m_edit, &QLineEdit::textChanged, this, &PasswordField::textChanged);
    connect(m_edit, &QLineEdit::returnPressed, this, &PasswordField::returnPressed);
}

QString PasswordField::text() const
{
    return m_edit->text();
}

void PasswordField::setText(const QString& text)
{
    m_edit->setText(text);
}

void PasswordField::setPlaceholderText(const QString& text)
{
    m_edit->setPlaceholderText(text);
}

void PasswordField::openGenerator()
{
    PasswordGeneratorDialog dlg(this);
    if (dlg.exec() == QDialog::Accepted) {
        m_edit->setText(dlg.password());
        m_reveal->setChecked(true);
    }
}
