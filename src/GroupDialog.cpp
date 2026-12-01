#include "GroupDialog.h"

#include "IconPicker.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QVBoxLayout>

namespace {
const QString DefaultGroupIcon = QStringLiteral("folder");
}

QIcon GroupDialog::iconFor(const Group& group)
{
    return IconPicker::iconFor({group.icon, group.color, group.customIcon}, DefaultGroupIcon);
}

GroupDialog::GroupDialog(const Group& group, bool isNew, QWidget* parent)
    : QDialog(parent)
    , m_group(group)
{
    setWindowTitle(isNew ? tr("Nouveau groupe") : tr("Éditer le groupe"));
    setMinimumSize(600, 500);

    m_name = new QLineEdit(group.name, this);
    m_name->setPlaceholderText(tr("Nom du groupe"));
    auto* preview = new QLabel(this);
    preview->setFixedSize(48, 48);
    preview->setAlignment(Qt::AlignCenter);

    auto* nameRow = new QHBoxLayout;
    nameRow->addWidget(preview);
    nameRow->addWidget(m_name, 1);

    m_picker = new IconPicker({group.icon, group.color, group.customIcon}, DefaultGroupIcon, this);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &GroupDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(nameRow);
    layout->addWidget(m_picker, 1);
    layout->addWidget(buttons);

    auto refresh = [this, preview] {
        preview->setPixmap(IconPicker::iconFor(m_picker->choice(), DefaultGroupIcon).pixmap(40, 40));
    };
    connect(m_picker, &IconPicker::changed, this, refresh);
    connect(m_picker, &IconPicker::activated, this, &GroupDialog::accept);
    refresh();

    m_name->setFocus();
    m_name->selectAll();
}

Group GroupDialog::group() const
{
    Group g = m_group;
    const IconChoice c = m_picker->choice();
    g.icon = c.icon;
    g.color = c.color;
    g.customIcon = c.custom;
    return g;
}

void GroupDialog::accept()
{
    const QString name = m_name->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), tr("Le nom du groupe est obligatoire."));
        m_name->setFocus();
        return;
    }
    m_group.name = name;
    QDialog::accept();
}
