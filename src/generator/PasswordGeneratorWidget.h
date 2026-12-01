/*
 *  Copyright (C) 2013 Felix Geyer <debfx@fobos.de>
 *  Copyright (C) 2022 KeePassXC Team <team@keepassxc.org>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 *  Issu de Shredder (https://github.com/Antidote1911/shredder), adapté pour
 *  JellyPass : réglages via QSettings, intégration dans une boîte de dialogue.
 */

#ifndef KEEPASSX_PASSWORDGENERATORWIDGET_H
#define KEEPASSX_PASSWORDGENERATORWIDGET_H

#include <QScopedPointer>
#include <QWidget>

#include "PasswordGenerator.h"

namespace Ui
{
    class PasswordGeneratorWidget;
}

class PasswordGeneratorWidget : public QWidget
{
    Q_OBJECT

public:
    explicit PasswordGeneratorWidget(QWidget* parent = nullptr);
    ~PasswordGeneratorWidget() override;

    void loadSettings();
    void saveSettings();
    void setPasswordLength(int length);
    QString password() const;
    // Libellés des deux boutons du bas (« Utiliser ce mot de passe » / « Annuler » par défaut).
    void setButtonTexts(const QString& apply, const QString& close);

signals:
    void appliedPassword(const QString& password);
    void closed();

public slots:
    void regeneratePassword();
    void applyPassword();
    void copyPassword();

private slots:
    void updateButtonsEnabled(const QString& password);
    void updatePasswordStrength();
    void updatePasswordLengthLabel(const QString& password);
    void setAdvancedMode(bool advanced);
    void setPasswordVisibility(bool visible);
    void excludeHexChars();
    void passwordLengthChanged(int length);
    void updateGenerator();

private:
    PasswordGenerator::CharClasses charClasses();
    PasswordGenerator::GeneratorFlags generatorFlags();

    const QScopedPointer<PasswordGenerator> m_passwordGenerator;
    const QScopedPointer<Ui::PasswordGeneratorWidget> m_ui;
    bool m_loading = false;
};

#endif // KEEPASSX_PASSWORDGENERATORWIDGET_H
