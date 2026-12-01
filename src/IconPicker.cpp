#include "IconPicker.h"

#include "GroupIcons.h"

#include <QBuffer>
#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

constexpr int IconNameRole = Qt::UserRole;
constexpr int CustomIconSize = 64; // les images personnalisées sont réduites à 64×64

// Pastille de couleur pour les boutons de choix de couleur.
QIcon swatch(const QString& color, const QColor& textColor)
{
    QPixmap pm(20, 20);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    if (color.isEmpty()) {
        // « Automatique » : moitié couleur du texte, moitié fond
        p.setPen(QPen(textColor, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(2, 2, 16, 16));
        p.setBrush(textColor);
        p.drawPie(QRectF(2, 2, 16, 16), 90 * 16, 180 * 16);
    } else {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor::fromString(color));
        p.drawEllipse(QRectF(2, 2, 16, 16));
    }
    return QIcon(pm);
}

} // namespace

QIcon IconPicker::iconFor(const IconChoice& choice, const QString& defaultIcon)
{
    if (!choice.custom.isEmpty()) {
        QPixmap pm;
        if (pm.loadFromData(choice.custom))
            return QIcon(pm);
    }
    const QString name = choice.icon.isEmpty() ? defaultIcon : GroupIcons::migrateLegacyName(choice.icon);
    return GroupIcons::icon(name, choice.color);
}

IconPicker::IconPicker(const IconChoice& choice, const QString& defaultIcon, QWidget* parent)
    : QWidget(parent)
    , m_choice(choice)
    , m_defaultIcon(defaultIcon)
{
    // Anciens noms d'icônes du thème → icônes intégrées ; icône vide → icône par défaut.
    if (m_choice.custom.isEmpty())
        m_choice.icon = m_choice.icon.isEmpty() ? defaultIcon : GroupIcons::migrateLegacyName(m_choice.icon);

    // --- Couleurs -----------------------------------------------------------
    auto* colorRow = new QHBoxLayout;
    colorRow->addWidget(new QLabel(tr("Couleur :"), this));
    m_colorButtons = new QButtonGroup(this);
    m_colorButtons->setExclusive(true);
    const QColor text = palette().color(QPalette::WindowText);
    int id = 0;
    for (const auto& c : GroupIcons::colors()) {
        auto* b = new QToolButton(this);
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setIcon(swatch(c.value, text));
        b->setIconSize(QSize(20, 20));
        b->setToolTip(c.label);
        b->setProperty("color", c.value);
        if (c.value.compare(m_choice.color, Qt::CaseInsensitive) == 0)
            b->setChecked(true);
        m_colorButtons->addButton(b, id++);
        colorRow->addWidget(b);
    }
    if (!m_colorButtons->checkedButton())
        m_colorButtons->button(0)->setChecked(true);
    colorRow->addStretch();

    // --- Grille d'icônes ------------------------------------------------------
    m_icons = new QListWidget(this);
    m_icons->setViewMode(QListView::IconMode);
    m_icons->setIconSize(QSize(28, 28));
    m_icons->setGridSize(QSize(96, 70));
    m_icons->setResizeMode(QListView::Adjust);
    m_icons->setMovement(QListView::Static);
    m_icons->setWordWrap(true);
    m_icons->setSpacing(2);
    for (const auto& info : GroupIcons::icons()) {
        auto* item = new QListWidgetItem(info.label, m_icons);
        item->setData(IconNameRole, info.name);
        item->setToolTip(info.label);
    }

    m_info = new QLabel(this);
    auto* customButton = new QPushButton(QIcon::fromTheme(QStringLiteral("insert-image")), tr("Image personnalisée…"), this);
    auto* bottomRow = new QHBoxLayout;
    bottomRow->addWidget(customButton);
    bottomRow->addWidget(m_info, 1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(colorRow);
    layout->addWidget(m_icons, 1);
    layout->addLayout(bottomRow);

    connect(m_icons, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (!item)
            return;
        m_choice.icon = item->data(IconNameRole).toString();
        m_choice.custom.clear();
        updateInfo();
        emit changed();
    });
    connect(m_icons, &QListWidget::itemDoubleClicked, this, &IconPicker::activated);
    connect(m_colorButtons, &QButtonGroup::buttonClicked, this, [this](QAbstractButton* b) {
        m_choice.color = b->property("color").toString();
        recolorGrid();
        emit changed();
    });
    connect(customButton, &QPushButton::clicked, this, &IconPicker::chooseCustomImage);

    recolorGrid();
    if (m_choice.custom.isEmpty()) {
        for (int i = 0; i < m_icons->count(); ++i)
            if (m_icons->item(i)->data(IconNameRole).toString() == m_choice.icon)
                m_icons->setCurrentRow(i);
    }
    if (m_icons->currentItem())
        m_icons->scrollToItem(m_icons->currentItem());
    updateInfo();
}

void IconPicker::recolorGrid()
{
    for (int i = 0; i < m_icons->count(); ++i) {
        auto* item = m_icons->item(i);
        item->setIcon(GroupIcons::icon(item->data(IconNameRole).toString(), m_choice.color));
    }
}

void IconPicker::chooseCustomImage()
{
    QStringList patterns;
    for (const QByteArray& fmt : QImageReader::supportedImageFormats())
        patterns << QStringLiteral("*.") + QString::fromLatin1(fmt);
    const QString path = QFileDialog::getOpenFileName(this, tr("Choisir une image"), QDir::homePath(),
                                                      tr("Images (%1)").arg(patterns.join(QLatin1Char(' '))));
    if (path.isEmpty())
        return;

    QImageReader reader(path);
    reader.setAutoTransform(true);
    if (reader.supportsOption(QImageIOHandler::ScaledSize) && reader.size().isValid())
        reader.setScaledSize(reader.size().scaled(CustomIconSize, CustomIconSize, Qt::KeepAspectRatio));
    QImage image = reader.read();
    if (image.isNull()) {
        QMessageBox::warning(this, tr("Image personnalisée"), tr("Image illisible : %1").arg(reader.errorString()));
        return;
    }
    image = image.scaled(CustomIconSize, CustomIconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");

    m_choice.custom = png;
    {
        const QSignalBlocker blocker(m_icons);
        m_icons->setCurrentItem(nullptr);
    }
    updateInfo();
    emit changed();
}

void IconPicker::updateInfo()
{
    m_info->setText(m_choice.custom.isEmpty()
                        ? QString()
                        : tr("<i>Image personnalisée — cliquez une icône pour revenir aux icônes intégrées.</i>"));
}

// ---------------------------------------------------------------------------

IconPickerDialog::IconPickerDialog(const IconChoice& choice, const QString& defaultIcon, const QString& title,
                                   QWidget* parent)
    : QDialog(parent)
    , m_picker(new IconPicker(choice, defaultIcon, this))
{
    setWindowTitle(title);
    setMinimumSize(600, 480);

    auto* preview = new QLabel(this);
    preview->setFixedSize(48, 48);
    preview->setAlignment(Qt::AlignCenter);
    auto* header = new QHBoxLayout;
    header->addWidget(preview);
    header->addWidget(new QLabel(tr("<b>%1</b>").arg(title.toHtmlEscaped()), this), 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(header);
    layout->addWidget(m_picker, 1);
    layout->addWidget(buttons);

    auto refresh = [this, preview, defaultIcon] {
        preview->setPixmap(IconPicker::iconFor(m_picker->choice(), defaultIcon).pixmap(40, 40));
    };
    connect(m_picker, &IconPicker::changed, this, refresh);
    connect(m_picker, &IconPicker::activated, this, &QDialog::accept);
    refresh();
}
