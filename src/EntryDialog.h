#pragma once

#include "Database.h"

#include <QDialog>
#include <QIcon>

class AttachmentsWidget;
class PasswordField;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QToolButton;

class EntryDialog : public QDialog
{
    Q_OBJECT
public:
    EntryDialog(const PasswordEntry& entry, const QList<Group>& groups, bool isNew, QWidget* parent = nullptr);
    PasswordEntry entry() const;
    void accept() override;

    // Icône d'une entrée (icône intégrée colorée, image personnalisée, ou clé par défaut).
    static QIcon iconFor(const PasswordEntry& entry);

protected:
    // Fichiers déposés n'importe où dans la fenêtre → pièces jointes.
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    PasswordEntry m_entry;

    QToolButton* m_iconButton = nullptr;
    QLineEdit* m_title = nullptr;
    QComboBox* m_group = nullptr;
    QLineEdit* m_username = nullptr;
    PasswordField* m_password = nullptr;
    QLineEdit* m_url = nullptr;
    QPlainTextEdit* m_notes = nullptr;
    AttachmentsWidget* m_attachments = nullptr;
};
