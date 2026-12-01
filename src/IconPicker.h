#pragma once

#include <QDialog>
#include <QIcon>
#include <QWidget>

class QButtonGroup;
class QLabel;
class QListWidget;

// Icône choisie : icône intégrée (Lucide) + couleur, ou image personnalisée (prioritaire).
struct IconChoice
{
    QString icon;     // nom de l'icône intégrée ; vide = icône par défaut
    QString color;    // "#rrggbb" ; vide = couleur du texte
    QByteArray custom; // image PNG personnalisée
};

// Sélecteur d'icône : rangée de couleurs, grille d'icônes intégrées, image personnalisée.
// Utilisé pour les groupes et pour les entrées.
class IconPicker : public QWidget
{
    Q_OBJECT
public:
    IconPicker(const IconChoice& choice, const QString& defaultIcon, QWidget* parent = nullptr);
    IconChoice choice() const { return m_choice; }

    // Icône à afficher (image personnalisée > icône intégrée colorée > icône par défaut).
    static QIcon iconFor(const IconChoice& choice, const QString& defaultIcon);

signals:
    void changed();
    void activated(); // double-clic sur une icône

private:
    void chooseCustomImage();
    void recolorGrid();
    void updateInfo();

    IconChoice m_choice;
    QString m_defaultIcon;
    QListWidget* m_icons = nullptr;
    QButtonGroup* m_colorButtons = nullptr;
    QLabel* m_info = nullptr;
};

// Boîte de dialogue autonome autour d'IconPicker (avec aperçu).
class IconPickerDialog : public QDialog
{
    Q_OBJECT
public:
    IconPickerDialog(const IconChoice& choice, const QString& defaultIcon, const QString& title,
                     QWidget* parent = nullptr);
    IconChoice choice() const { return m_picker->choice(); }

private:
    IconPicker* m_picker = nullptr;
};
