#pragma once

#include <QColor>
#include <QIcon>
#include <QList>
#include <QString>

// Icônes de groupes intégrées au programme (Lucide, licence ISC) : SVG au trait,
// recolorés à la volée. Indépendantes du thème d'icônes du système.
namespace GroupIcons {

struct IconInfo
{
    QString name;  // nom du fichier (sans .svg)
    QString label; // libellé affiché
};

struct ColorInfo
{
    QString value; // "#rrggbb", ou vide = couleur du texte (suit le thème clair/sombre)
    QString label;
};

const QList<IconInfo>& icons();
const QList<ColorInfo>& colors();

bool exists(const QString& name);

// Icône colorée. `color` vide → couleur du texte de la palette.
QIcon icon(const QString& name, const QString& color = {});

// Convertit les anciens noms d'icônes du thème (versions précédentes) en icônes intégrées.
QString migrateLegacyName(const QString& themeName);

} // namespace GroupIcons
