#include "PasswordGeneratorDialog.h"

#include "generator/PasswordGeneratorWidget.h"

#include <QVBoxLayout>

PasswordGeneratorDialog::PasswordGeneratorDialog(QWidget* parent, Mode mode)
    : QDialog(parent)
    , m_widget(new PasswordGeneratorWidget(this))
{
    setWindowTitle(tr("Générateur de mot de passe"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_widget);

    if (mode == Mode::Standalone) {
        // Pas de champ à remplir : on copie (effacement automatique après 20 s).
        m_widget->setButtonTexts(tr("Copier et fermer"), tr("Fermer"));
        connect(m_widget, &PasswordGeneratorWidget::appliedPassword, this, [this] {
            m_widget->copyPassword();
            accept();
        });
    } else {
        connect(m_widget, &PasswordGeneratorWidget::appliedPassword, this, [this](const QString& pw) {
            m_password = pw;
            accept();
        });
    }
    connect(m_widget, &PasswordGeneratorWidget::closed, this, &QDialog::reject);
}
