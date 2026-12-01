#include "AttachmentsWidget.h"

#include "AttachmentFiles.h"

#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QMimeDatabase>
#include <QPushButton>
#include <QSaveFile>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace {
// Au-delà, on prévient : la base entière est réécrite à chaque enregistrement.
constexpr qint64 LargeFileBytes = 20LL * 1024 * 1024;
} // namespace

AttachmentsWidget::AttachmentsWidget(const QList<Attachment>& attachments, QWidget* parent)
    : QGroupBox(tr("Pièces jointes"), parent)
    , m_attachments(attachments)
{
    setAcceptDrops(true);

    m_list = new QListWidget(this);
    m_list->setMinimumHeight(80);
    m_info = new QLabel(this);
    m_info->setWordWrap(true);

    auto* addButton = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), tr("Ajouter…"), this);
    m_openButton = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open")), tr("Ouvrir"), this);
    m_saveButton = new QPushButton(QIcon::fromTheme(QStringLiteral("document-save-as")), tr("Enregistrer sous…"), this);
    m_renameButton = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-rename")), tr("Renommer…"), this);
    m_removeButton = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-delete")), tr("Supprimer"), this);

    auto* buttons = new QVBoxLayout;
    for (auto* b : {addButton, m_openButton, m_saveButton, m_renameButton, m_removeButton})
        buttons->addWidget(b);
    buttons->addStretch();

    auto* row = new QHBoxLayout;
    row->addWidget(m_list, 1);
    row->addLayout(buttons);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(row);
    layout->addWidget(m_info);

    connect(addButton, &QPushButton::clicked, this, &AttachmentsWidget::chooseFiles);
    connect(m_openButton, &QPushButton::clicked, this, &AttachmentsWidget::openAttachment);
    connect(m_saveButton, &QPushButton::clicked, this, &AttachmentsWidget::saveAttachment);
    connect(m_renameButton, &QPushButton::clicked, this, &AttachmentsWidget::renameAttachment);
    connect(m_removeButton, &QPushButton::clicked, this, &AttachmentsWidget::removeAttachment);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &AttachmentsWidget::openAttachment);
    connect(m_list, &QListWidget::currentRowChanged, this, [this] { refresh(); });

    refresh();
}

int AttachmentsWidget::current() const
{
    const int row = m_list->currentRow();
    return (row >= 0 && row < m_attachments.size()) ? row : -1;
}

void AttachmentsWidget::refresh()
{
    const int keep = m_list->currentRow();
    const QSignalBlocker blocker(m_list);
    m_list->clear();

    QMimeDatabase mimeDb;
    qint64 total = 0;
    for (const auto& a : m_attachments) {
        const QMimeType type = mimeDb.mimeTypeForFileNameAndData(a.name, a.data);
        m_list->addItem(new QListWidgetItem(
            QIcon::fromTheme(type.iconName(), QIcon::fromTheme(QStringLiteral("text-x-generic"))),
            QStringLiteral("%1  (%2)").arg(a.name, AttachmentFiles::formatSize(a.data.size()))));
        total += a.data.size();
    }
    if (!m_attachments.isEmpty())
        m_list->setCurrentRow(std::clamp(keep, 0, static_cast<int>(m_attachments.size()) - 1));

    const bool selected = current() >= 0;
    m_openButton->setEnabled(selected);
    m_saveButton->setEnabled(selected);
    m_renameButton->setEnabled(selected);
    m_removeButton->setEnabled(selected);

    emit countChanged(static_cast<int>(m_attachments.size()));
    m_info->setText(m_attachments.isEmpty()
                        ? tr("<i>Aucune pièce jointe. Glissez des fichiers ici ou cliquez sur « Ajouter… ».</i>")
                        : tr("%n fichier(s), %1 au total — stockés chiffrés dans la base.", nullptr,
                             static_cast<int>(m_attachments.size()))
                              .arg(AttachmentFiles::formatSize(total)));
}

void AttachmentsWidget::chooseFiles()
{
    addFiles(QFileDialog::getOpenFileNames(this, tr("Joindre des fichiers"), QDir::homePath()));
}

void AttachmentsWidget::addFiles(const QStringList& paths)
{
    int added = 0;
    for (const QString& path : paths) {
        QFileInfo info(path);
        if (!info.isFile())
            continue;
        if (info.size() > LargeFileBytes) {
            const auto answer = QMessageBox::question(
                this, tr("Fichier volumineux"),
                tr("« %1 » fait %2. La base est entièrement réécrite à chaque enregistrement : les gros "
                   "fichiers la ralentissent. Joindre quand même ?")
                    .arg(info.fileName(), AttachmentFiles::formatSize(info.size())));
            if (answer != QMessageBox::Yes)
                continue;
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, tr("Pièce jointe"),
                                 tr("Impossible de lire « %1 » : %2").arg(info.fileName(), file.errorString()));
            continue;
        }

        // Nom déjà présent : on le remplace (après confirmation) plutôt que de dupliquer.
        const QString name = info.fileName();
        const auto it = std::find_if(m_attachments.begin(), m_attachments.end(),
                                     [&name](const Attachment& a) { return a.name == name; });
        if (it != m_attachments.end()) {
            if (QMessageBox::question(this, tr("Pièce jointe"), tr("« %1 » est déjà jointe. La remplacer ?").arg(name))
                != QMessageBox::Yes)
                continue;
            it->data = file.readAll();
        } else {
            m_attachments.append({name, file.readAll()});
        }
        ++added;
    }
    if (added > 0) {
        refresh();
        m_list->setCurrentRow(static_cast<int>(m_attachments.size()) - 1);
    }
}

void AttachmentsWidget::openAttachment()
{
    const int i = current();
    if (i < 0)
        return;
    QString error;
    const QString path = AttachmentFiles::writeTemporary(m_attachments[i].name, m_attachments[i].data, &error);
    if (path.isEmpty()) {
        QMessageBox::warning(this, tr("Pièce jointe"), tr("Impossible d'ouvrir le fichier : %1").arg(error));
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        QMessageBox::warning(this, tr("Pièce jointe"), tr("Aucune application ne sait ouvrir ce fichier."));
}

void AttachmentsWidget::saveAttachment()
{
    const int i = current();
    if (i < 0)
        return;
    const QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer la pièce jointe"),
                                                      QDir::homePath() + QLatin1Char('/') + m_attachments[i].name);
    if (path.isEmpty())
        return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(m_attachments[i].data) != m_attachments[i].data.size()
        || !file.commit()) {
        QMessageBox::warning(this, tr("Pièce jointe"), tr("Échec de l'enregistrement : %1").arg(file.errorString()));
    }
}

void AttachmentsWidget::renameAttachment()
{
    const int i = current();
    if (i < 0)
        return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Renommer"), tr("Nouveau nom :"), QLineEdit::Normal,
                                               m_attachments[i].name, &ok)
                             .trimmed();
    if (!ok || QFileInfo(name).fileName().isEmpty())
        return;
    m_attachments[i].name = QFileInfo(name).fileName();
    refresh();
}

void AttachmentsWidget::removeAttachment()
{
    const int i = current();
    if (i < 0)
        return;
    if (QMessageBox::question(this, tr("Supprimer"), tr("Retirer « %1 » ?").arg(m_attachments[i].name))
        != QMessageBox::Yes)
        return;
    m_attachments.removeAt(i);
    refresh();
}

bool AttachmentsWidget::hasFiles(const QMimeData* mime)
{
    if (!mime || !mime->hasUrls())
        return false;
    const auto urls = mime->urls();
    return std::any_of(urls.begin(), urls.end(), [](const QUrl& u) { return u.isLocalFile(); });
}

void AttachmentsWidget::dropFiles(const QMimeData* mime)
{
    QStringList paths;
    for (const QUrl& url : mime->urls())
        if (url.isLocalFile())
            paths << url.toLocalFile();
    addFiles(paths);
}

void AttachmentsWidget::dragEnterEvent(QDragEnterEvent* event)
{
    if (hasFiles(event->mimeData()))
        event->acceptProposedAction();
}

void AttachmentsWidget::dropEvent(QDropEvent* event)
{
    if (hasFiles(event->mimeData())) {
        event->acceptProposedAction();
        dropFiles(event->mimeData());
    }
}
