#pragma once

#include <QDialog>

class PasswordField;
class QLabel;

// Saisie (double) d'un nouveau mot de passe maître.
class MasterPasswordDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MasterPasswordDialog(const QString& title, QWidget* parent = nullptr);
    QString password() const;
    void accept() override;

private:
    void validate();

    PasswordField* m_first = nullptr;
    PasswordField* m_second = nullptr;
    QLabel* m_message = nullptr;
};
