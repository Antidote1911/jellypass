#include "Theme.h"

#include <QApplication>
#include <QFont>
#include <QPalette>
#include <QStyleFactory>

namespace theme {

namespace {

QString hex(const QColor& c)
{
    if (c.alpha() == 255)
        return c.name(QColor::HexRgb);
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

const char* kStyle = R"QSS(
* { outline: none; }
#PageTitle { font-size: 18px; font-weight: 700; }
QWidget { color: @text; background: transparent; selection-background-color: @accentSoft; selection-color: @text; }
QMainWindow, QDialog { background: @window; }
QMainWindow::separator { background: @border; width: 3px; height: 3px; }
QMainWindow::separator:hover { background: @accent; }

/* ---- Barre de menus ---- */
QMenuBar { background: @window; border-bottom: 1px solid @border; padding: 2px 6px; }
QMenuBar::item { padding: 4px 10px; border-radius: 4px; color: @textDim; }
QMenuBar::item:selected { background: @raised; color: @text; }
QMenuBar::item:disabled { color: @textFaint; }
QMenu { background: @panelAlt; border: 1px solid @border; border-radius: 6px; padding: 5px; }
QMenu::item { padding: 6px 28px 6px 14px; border-radius: 4px; }
QMenu::item:selected { background: transparent; color: @accent; }
QMenu::item:disabled { color: @textFaint; }
QMenu::separator { height: 1px; background: @borderSoft; margin: 5px 8px; }
QMenu::icon { padding-left: 6px; }

/* ---- Barre d'outils ---- */
QToolBar { background: @window; border: none; border-bottom: 1px solid @border; padding: 3px 6px; spacing: 2px; }
QToolBar::separator { background: @borderSoft; width: 1px; margin: 6px 6px; }
QToolBar QToolButton { color: @textDim; padding: 4px 6px; }
QToolBar QToolButton:hover { color: @text; }
QToolBar QToolButton:disabled { color: @textFaint; }

/* ---- Boutons ---- */
QToolButton { background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 3px; }
QToolButton:hover { background: @raised; }
QToolButton:pressed { background: @border; }
QToolButton:checked { background: @accentSoft; border-color: @accent; }
QPushButton { background: @raised; border: 1px solid @border; border-radius: 4px; padding: 5px 14px; }
QPushButton:hover { background: #3d3d43; }
QPushButton:pressed { background: @header; }
QPushButton:default { border-color: @accent; }
QPushButton:disabled { color: @textFaint; background: @header; }

/* ---- Cases à cocher : coche orange, case non remplie ---- */
QCheckBox, QRadioButton { spacing: 8px; }
QCheckBox:disabled, QRadioButton:disabled { color: @textFaint; }
QCheckBox::indicator, QGroupBox::indicator, QAbstractItemView::indicator { width: 14px; height: 14px; border-radius: 3px; border: 1px solid @borderSoft; background: @window; }
QCheckBox::indicator:checked, QGroupBox::indicator:checked, QAbstractItemView::indicator:checked { image: url(:/style/check.svg); }
QCheckBox::indicator:checked:disabled, QGroupBox::indicator:checked:disabled, QAbstractItemView::indicator:checked:disabled { image: url(:/style/check-disabled.svg); }
QCheckBox::indicator:hover { border-color: @accent; }
QMenu::indicator { width: 14px; height: 14px; margin-left: 6px; }
QMenu::indicator:checked { image: url(:/style/check.svg); }

/* ---- Champs ---- */
QLineEdit, QSpinBox, QComboBox { background: @window; border: 1px solid @border; border-radius: 4px; padding: 4px 6px; selection-background-color: @accent; selection-color: #141416; }
QLineEdit:focus, QSpinBox:focus, QComboBox:focus { border-color: @accent; }
QLineEdit:disabled, QSpinBox:disabled, QComboBox:disabled { color: @textFaint; }
QSpinBox::up-button, QSpinBox::down-button { width: 0; border: none; }
QComboBox { padding-right: 22px; }
QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; border: none; width: 20px; }
QComboBox::down-arrow { image: url(:/style/chevron-down.svg); width: 12px; height: 12px; }
QComboBox::down-arrow:hover, QComboBox::down-arrow:on { image: url(:/style/chevron-down-hover.svg); }
QComboBox::down-arrow:disabled { image: url(:/style/chevron-down-disabled.svg); }
QComboBox QAbstractItemView { background: @panelAlt; border: 1px solid @border; selection-background-color: transparent; selection-color: @accent; }
QPlainTextEdit, QTextEdit { background: @window; border: 1px solid @border; border-radius: 4px; selection-background-color: @accent; selection-color: #141416; }
QPlainTextEdit:focus, QTextEdit:focus { border-color: @accent; }

/* ---- Tables, arbres et listes ---- */
QTableView, QTreeView, QListView { background: @panel; alternate-background-color: @panelAlt; border: none; gridline-color: transparent; }
QTableView::item { padding: 0 8px; border: none; }
/* Élément sélectionné : pas de surlignage, texte en couleur d'accent */
QAbstractItemView { selection-background-color: transparent; selection-color: @accent; }
QTableView::item:selected, QTreeView::item:selected, QListView::item:selected { background: transparent; color: @accent; }
QHeaderView { background: @header; }
QHeaderView::section { background: @header; color: @textDim; border: none; border-right: 1px solid @border; border-bottom: 1px solid @border; padding: 5px 8px; font-weight: 600; }
QHeaderView::section:hover { color: @text; }
QTableCornerButton::section { background: @header; border: none; }
QTextBrowser { background: @panel; border: none; }

/* ---- Groupes et onglets ---- */
QGroupBox { border: 1px solid @borderSoft; border-radius: 6px; margin-top: 14px; padding: 10px 8px 8px 8px; }
QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: @textDim; font-weight: 600; }
QTabWidget::pane { background: @panel; border: 1px solid @border; border-radius: 4px; top: -1px; }
QTabBar::tab { background: transparent; color: @textFaint; border: none; border-bottom: 2px solid transparent; padding: 5px 12px; margin-right: 2px; }
QTabBar::tab:hover { color: @text; }
QTabBar::tab:selected { color: @text; border-bottom-color: @accent; }

/* ---- Barres de défilement fines ---- */
QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px; }
QScrollBar::handle { background: #3a3a40; border-radius: 3px; min-height: 30px; min-width: 30px; }
QScrollBar::handle:hover { background: #4a4a52; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

QProgressBar { background: @window; border: 1px solid @border; border-radius: 3px; text-align: center; }
QProgressBar::chunk { background: @accent; border-radius: 2px; }
QSplitter::handle { background: @border; }
QStatusBar { background: @window; color: @textFaint; border-top: 1px solid @border; }
QStatusBar QLabel { color: @textFaint; padding: 0 8px; }
QStatusBar::item { border: none; }
QToolTip { background: @panelAlt; color: @text; border: 1px solid @border; padding: 4px 8px; border-radius: 4px; }
)QSS";

QString styleSheet()
{
    QString s = QString::fromUtf8(kStyle);
    const std::pair<const char*, QColor> tokens[] = {
        {"@accentSoft", AccentSoft}, {"@borderSoft", BorderSoft}, {"@panelAlt", PanelAlt},
        {"@textFaint", TextFaint},   {"@textDim", TextDim},       {"@window", Window},
        {"@panel", Panel},           {"@header", Header},         {"@raised", Raised},
        {"@border", Border},         {"@text", Text},             {"@accent", Accent},
        {"@bad", Bad},
    };
    for (const auto& [tok, color] : tokens)
        s.replace(QLatin1String(tok), hex(color));
    return s;
}

} // namespace

void apply(QApplication& app)
{
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette pal;
    pal.setColor(QPalette::Window, Window);
    pal.setColor(QPalette::WindowText, Text);
    pal.setColor(QPalette::Base, Panel);
    pal.setColor(QPalette::AlternateBase, PanelAlt);
    pal.setColor(QPalette::Text, Text);
    pal.setColor(QPalette::Button, Raised);
    pal.setColor(QPalette::ButtonText, Text);
    pal.setColor(QPalette::Highlight, Accent);
    pal.setColor(QPalette::HighlightedText, QColor(0x14, 0x14, 0x16));
    pal.setColor(QPalette::ToolTipBase, PanelAlt);
    pal.setColor(QPalette::ToolTipText, Text);
    pal.setColor(QPalette::PlaceholderText, TextFaint);
    pal.setColor(QPalette::Link, Accent);
    pal.setColor(QPalette::Mid, Border);
    pal.setColor(QPalette::Dark, Border);
    pal.setColor(QPalette::Shadow, Border);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        pal.setColor(QPalette::Disabled, role, TextFaint);
    app.setPalette(pal);

    app.setStyleSheet(styleSheet());

    // Police après la feuille de style, et aussi pour les classes auxquelles le thème de la plateforme
    // (GTK, KDE…) donne sa propre police : setStyleSheet() rétablit ces polices, que la feuille de style
    // applique ensuite à l'affichage (libellés des fenêtres dans la police système, 11 pt au lieu de 12 px).
    QFont f;
    f.setFamilies({QStringLiteral("Inter"), QStringLiteral("Noto Sans"), QStringLiteral("DejaVu Sans")});
    f.setPixelSize(12);
    f.setHintingPreference(QFont::PreferNoHinting);
    app.setFont(f);
    for (const char* cls : {"QLabel", "QPushButton", "QToolButton", "QCheckBox", "QRadioButton", "QComboBox",
                            "QAbstractItemView", "QListView", "QTreeView", "QTableView", "QHeaderView", "QMenu",
                            "QMenuBar", "QMessageBox", "QTipLabel", "QStatusBar", "QGroupBox", "QTabBar",
                            "QLineEdit", "QTextEdit", "QPlainTextEdit", "QSpinBox", "QToolBar", "QDockWidget",
                            "QMdiSubWindowTitleBar", "QComboMenuItem", "QComboLineEdit"})
        app.setFont(f, cls);
}

} // namespace theme
