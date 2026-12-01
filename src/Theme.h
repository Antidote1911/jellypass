#pragma once

#include <QColor>

class QApplication;

// Thème sombre repris de hydra64 (gris graphite neutres, accent orange, façon DaVinci Resolve) :
// style Fusion, palette et feuille de style appliqués à toute l'application.
namespace theme {

inline const QColor Window{0x18, 0x18, 0x1a};
inline const QColor Panel{0x21, 0x21, 0x24};
inline const QColor PanelAlt{0x26, 0x26, 0x29};
inline const QColor Header{0x2a, 0x2a, 0x2e};
inline const QColor Raised{0x33, 0x33, 0x38};
inline const QColor Border{0x0e, 0x0e, 0x10};
inline const QColor BorderSoft{0x36, 0x36, 0x3b};
inline const QColor Text{0xd6, 0xd6, 0xda};
inline const QColor TextDim{0x8e, 0x8e, 0x96};
inline const QColor TextFaint{0x5c, 0x5c, 0x64};
inline const QColor Accent{0xe6, 0x8a, 0x35};
inline const QColor AccentSoft{0xe6, 0x8a, 0x35, 0x40};
inline const QColor Bad{0xe0, 0x5a, 0x50};

void apply(QApplication& app);

} // namespace theme
