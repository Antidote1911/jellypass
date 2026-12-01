#include "EntryDialog.h"

#include "AttachmentsWidget.h"
#include "GroupDialog.h"
#include "IconPicker.h"
#include "PasswordField.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QToolButton>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QVBoxLayout>

namespace {
const QString DefaultEntryIcon = QStringLiteral("key-round");
}

QIcon EntryDialog::iconFor(const PasswordEntry& entry)
{
    return IconPicker::iconFor({entry.icon, entry.color, entry.customIcon}, DefaultEntryIcon);
}

EntryDialog::EntryDialog(const PasswordEntry& entry, const QList<Group>& groups, bool isNew, QWidget* parent)
    : QDialog(parent)
    , m_entry(entry)
{
    setWindowTitle(isNew ? tr("Nouvelle entrée") : tr("Modifier l'entrée"));
    setMinimumWidth(560);
    setAcceptDrops(true);

    m_title = new QLineEdit(entry.title, this);
    // Bouton d'icône à gauche du titre : ouvre le sélecteur d'icônes.
    m_iconButton = new QToolButton(this);
    m_iconButton->setIconSize(QSize(24, 24));
    m_iconButton->setToolTip(tr("Choisir l'icône de l'entrée"));
    m_iconButton->setAutoRaise(true);
    m_iconButton->setIcon(iconFor(m_entry));
    connect(m_iconButton, &QToolButton::clicked, this, [this] {
        IconPickerDialog dlg({m_entry.icon, m_entry.color, m_entry.customIcon}, DefaultEntryIcon,
                             tr("Icône de l'entrée"), this);
        if (dlg.exec() != QDialog::Accepted)
            return;
        const IconChoice c = dlg.choice();
        m_entry.icon = c.icon;
        m_entry.color = c.color;
        m_entry.customIcon = c.custom;
        m_iconButton->setIcon(iconFor(m_entry));
    });
    auto* titleRow = new QHBoxLayout;
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->addWidget(m_iconButton);
    titleRow->addWidget(m_title, 1);
    m_group = new QComboBox(this);
    for (const auto& g : groups) {
        m_group->addItem(GroupDialog::iconFor(g), g.name, g.id);
        if (g.id == entry.groupId)
            m_group->setCurrentIndex(m_group->count() - 1);
    }
    m_username = new QLineEdit(entry.username, this);
    m_password = new PasswordField(true, this);
    m_password->setText(entry.password);
    m_url = new QLineEdit(entry.url, this);
    m_url->setPlaceholderText(QStringLiteral("https://"));
    m_notes = new QPlainTextEdit(entry.notes, this);
    m_notes->setTabChangesFocus(true);
    m_attachments = new AttachmentsWidget(entry.attachments, this);

    auto* form = new QFormLayout;
    form->addRow(tr("Titre :"), titleRow);
    form->addRow(tr("Groupe :"), m_group);
    form->addRow(tr("Identifiant :"), m_username);
    form->addRow(tr("Mot de passe :"), m_password);
    form->addRow(tr("URL :"), m_url);
    form->addRow(tr("Notes :"), m_notes);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &EntryDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_attachments);
    layout->addWidget(buttons);
    m_title->setFocus();
}

PasswordEntry EntryDialog::entry() const
{
    return m_entry;
}

void EntryDialog::accept()
{
    if (m_title->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, windowTitle(), tr("Le titre est obligatoire."));
        m_title->setFocus();
        return;
    }
    m_entry.title = m_title->text().trimmed();
    m_entry.groupId = m_group->currentData().toUuid();
    m_entry.username = m_username->text();
    m_entry.password = m_password->text();
    m_entry.url = m_url->text().trimmed();
    m_entry.notes = m_notes->toPlainText();
    m_entry.attachments = m_attachments->attachments();
    m_entry.modified = QDateTime::currentDateTime();
    QDialog::accept();
}

void EntryDialog::dragEnterEvent(QDragEnterEvent* event)
{
    if (AttachmentsWidget::hasFiles(event->mimeData()))
        event->acceptProposedAction();
}

void EntryDialog::dropEvent(QDropEvent* event)
{
    if (AttachmentsWidget::hasFiles(event->mimeData())) {
        event->acceptProposedAction();
        m_attachments->dropFiles(event->mimeData());
    }
}
