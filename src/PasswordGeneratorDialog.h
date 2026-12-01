#pragma once

#include <QDialog>

class PasswordGeneratorWidget;

// Boîte de dialogue autour du générateur de Shredder.
class PasswordGeneratorDialog : public QDialog
{
    Q_OBJECT
public:
    enum class Mode {
        FillField,  // remplit un champ mot de passe (le mot de passe est renvoyé par password())
        Standalone, // utilisation libre, sans base : le bouton principal copie dans le presse-papiers
    };

    explicit PasswordGeneratorDialog(QWidget* parent = nullptr, Mode mode = Mode::FillField);
    QString password() const { return m_password; }

private:
    PasswordGeneratorWidget* m_widget = nullptr;
    QString m_password;
};
