#pragma once

#include "Database.h"

#include <QDialog>
#include <QIcon>

class IconPicker;
class QLabel;
class QLineEdit;

// Création / édition d'un groupe : nom et icône (intégrée + couleur, ou image personnalisée).
class GroupDialog : public QDialog
{
    Q_OBJECT
public:
    GroupDialog(const Group& group, bool isNew, QWidget* parent = nullptr);
    Group group() const;
    void accept() override;

    static QIcon iconFor(const Group& group);

private:
    Group m_group;
    QLineEdit* m_name = nullptr;
    IconPicker* m_picker = nullptr;
};
