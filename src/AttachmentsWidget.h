#pragma once

#include "Database.h"

#include <QGroupBox>

class QLabel;
class QListWidget;
class QMimeData;
class QPushButton;

// Section « Pièces jointes » réutilisable (entrées et utilisateurs Jellyfin) :
// ajout (bouton ou glisser-déposer), ouverture, enregistrement, renommage, suppression.
class AttachmentsWidget : public QGroupBox
{
    Q_OBJECT
public:
    explicit AttachmentsWidget(const QList<Attachment>& attachments, QWidget* parent = nullptr);

    QList<Attachment> attachments() const { return m_attachments; }
    void addFiles(const QStringList& paths);

    // À appeler depuis les événements de glisser-déposer de la fenêtre parente,
    // pour accepter des fichiers déposés n'importe où dans la fenêtre.
    static bool hasFiles(const QMimeData* mime);
    void dropFiles(const QMimeData* mime);

signals:
    void countChanged(int count);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void chooseFiles();
    void openAttachment();
    void saveAttachment();
    void renameAttachment();
    void removeAttachment();
    void refresh();
    int current() const;

    QList<Attachment> m_attachments;
    QListWidget* m_list = nullptr;
    QLabel* m_info = nullptr;
    QPushButton* m_openButton = nullptr;
    QPushButton* m_saveButton = nullptr;
    QPushButton* m_renameButton = nullptr;
    QPushButton* m_removeButton = nullptr;
};
