#pragma once

#include <QWidget>

class QLineEdit;
class QToolButton;

// Champ mot de passe avec bouton « afficher » et générateur optionnel.
class PasswordField : public QWidget
{
    Q_OBJECT
public:
    explicit PasswordField(bool withGenerator = true, QWidget* parent = nullptr);

    QString text() const;
    void setText(const QString& text);
    void setPlaceholderText(const QString& text);
    QLineEdit* lineEdit() const { return m_edit; }

signals:
    void textChanged(const QString& text);
    void returnPressed();

private:
    void openGenerator();

    QLineEdit* m_edit = nullptr;
    QToolButton* m_reveal = nullptr;
};
