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

#include "PasswordGeneratorWidget.h"

#include "PasswordHealth.h"
#include "ui_PasswordGeneratorWidget.h"

#include <QClipboard>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QMimeData>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QShortcut>
#include <QTimer>

namespace
{
    // Mêmes clés et valeurs par défaut que Shredder / KeePassXC.
    QVariant setting(const QString& key)
    {
        static const QHash<QString, QVariant> defaults{
            {"ViewPassword", true},   {"LowerCase", true},    {"UpperCase", true},     {"Numbers", true},
            {"EASCII", false},        {"AdvancedMode", false}, {"SpecialChars", true}, {"Braces", false},
            {"Punctuation", false},   {"Quotes", false},      {"Dashes", false},       {"Math", false},
            {"Logograms", false},     {"AdditionalChars", QString()}, {"ExcludedChars", QString()},
            {"ExcludeAlike", true},   {"EnsureEvery", true},  {"Length", 20},
        };
        return QSettings().value("PasswordGenerator/" + key, defaults.value(key));
    }

    void setSetting(const QString& key, const QVariant& value)
    {
        QSettings().setValue("PasswordGenerator/" + key, value);
    }

    constexpr int ClipboardClearMs = 20 * 1000;
} // namespace

PasswordGeneratorWidget::PasswordGeneratorWidget(QWidget* parent)
    : QWidget(parent)
    , m_passwordGenerator(new PasswordGenerator())
    , m_ui(new Ui::PasswordGeneratorWidget())
{
    m_ui->setupUi(this);

    m_ui->buttonGenerate->setIcon(QIcon(":/generator/pixmaps/refresh.svg"));
    m_ui->togglePasswordButton->setIcon(QIcon(":/generator/pixmaps/password-show-on.svg"));
    m_ui->buttonCopy->setIcon(QIcon(":/generator/pixmaps/clipboard.svg"));
    m_ui->editNewPassword->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    m_ui->buttonGenerate->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_R));
    m_ui->buttonGenerate->setToolTip(
        tr("Régénérer le mot de passe (%1)").arg(m_ui->buttonGenerate->shortcut().toString(QKeySequence::NativeText)));

    m_ui->buttonClose->setShortcut(Qt::Key_Escape);

    // Ctrl+Entrée et Ctrl+S valident le mot de passe
    auto shortcut = new QShortcut(Qt::CTRL | Qt::Key_Return, this);
    connect(shortcut, &QShortcut::activated, this, [this] { applyPassword(); });
    shortcut = new QShortcut(Qt::CTRL | Qt::Key_S, this);
    connect(shortcut, &QShortcut::activated, this, [this] { applyPassword(); });

    connect(m_ui->editNewPassword, &QLineEdit::textChanged, this, &PasswordGeneratorWidget::updateButtonsEnabled);
    connect(m_ui->editNewPassword, &QLineEdit::textChanged, this, &PasswordGeneratorWidget::updatePasswordStrength);
    connect(m_ui->editNewPassword, &QLineEdit::textChanged, this, &PasswordGeneratorWidget::updatePasswordLengthLabel);
    connect(m_ui->buttonAdvancedMode, &QPushButton::toggled, this, &PasswordGeneratorWidget::setAdvancedMode);
    connect(m_ui->buttonAddHex, &QPushButton::clicked, this, &PasswordGeneratorWidget::excludeHexChars);
    connect(m_ui->editAdditionalChars, &QLineEdit::textChanged, this, &PasswordGeneratorWidget::updateGenerator);
    connect(m_ui->editExcludedChars, &QLineEdit::textChanged, this, &PasswordGeneratorWidget::updateGenerator);
    connect(m_ui->buttonCopy, &QPushButton::clicked, this, &PasswordGeneratorWidget::copyPassword);
    connect(m_ui->buttonGenerate, &QPushButton::clicked, this, &PasswordGeneratorWidget::regeneratePassword);
    connect(m_ui->buttonApply, &QPushButton::clicked, this, &PasswordGeneratorWidget::applyPassword);
    connect(m_ui->buttonClose, &QPushButton::clicked, this, [this] {
        saveSettings();
        emit closed();
    });
    connect(m_ui->togglePasswordButton, &QPushButton::toggled, this, &PasswordGeneratorWidget::setPasswordVisibility);

    connect(m_ui->sliderLength, &QSlider::valueChanged, this, &PasswordGeneratorWidget::passwordLengthChanged);
    connect(m_ui->spinBoxLength, &QSpinBox::valueChanged, this, &PasswordGeneratorWidget::passwordLengthChanged);

    connect(m_ui->optionButtons, &QButtonGroup::idClicked, this, &PasswordGeneratorWidget::updateGenerator);

    // Libellés de qualité, caractères et entropie à 80 % de la taille par défaut (min. 8 pt)
    QFont defaultFont;
    auto smallerSize = static_cast<int>(defaultFont.pointSize() * 0.8f);
    if (smallerSize >= 8) {
        defaultFont.setPointSize(smallerSize);
        m_ui->entropyLabel->setFont(defaultFont);
        m_ui->strengthLabel->setFont(defaultFont);
        m_ui->passwordLengthLabel->setFont(defaultFont);
    }

    loadSettings();
}

PasswordGeneratorWidget::~PasswordGeneratorWidget() = default;

void PasswordGeneratorWidget::loadSettings()
{
    m_loading = true;
    m_ui->checkBoxLower->setChecked(setting("LowerCase").toBool());
    m_ui->checkBoxUpper->setChecked(setting("UpperCase").toBool());
    m_ui->checkBoxNumbers->setChecked(setting("Numbers").toBool());
    m_ui->editAdditionalChars->setText(setting("AdditionalChars").toString());
    m_ui->editExcludedChars->setText(setting("ExcludedChars").toString());

    const bool advanced = setting("AdvancedMode").toBool();
    m_ui->checkBoxSpecialChars->setChecked(setting(advanced ? "Logograms" : "SpecialChars").toBool());

    m_ui->checkBoxBraces->setChecked(setting("Braces").toBool());
    m_ui->checkBoxQuotes->setChecked(setting("Quotes").toBool());
    m_ui->checkBoxPunctuation->setChecked(setting("Punctuation").toBool());
    m_ui->checkBoxDashes->setChecked(setting("Dashes").toBool());
    m_ui->checkBoxMath->setChecked(setting("Math").toBool());

    m_ui->checkBoxExtASCII->setChecked(setting("EASCII").toBool());
    m_ui->checkBoxExcludeAlike->setChecked(setting("ExcludeAlike").toBool());
    m_ui->checkBoxEnsureEvery->setChecked(setting("EnsureEvery").toBool());
    m_ui->spinBoxLength->setValue(setting("Length").toInt());
    m_ui->sliderLength->setValue(setting("Length").toInt());

    const bool visible = setting("ViewPassword").toBool();
    m_ui->togglePasswordButton->setChecked(visible);
    setPasswordVisibility(visible);

    m_ui->buttonAdvancedMode->setChecked(advanced);
    m_loading = false;
    setAdvancedMode(advanced);
    updateGenerator();
}

void PasswordGeneratorWidget::saveSettings()
{
    if (m_loading)
        return;
    setSetting("ViewPassword", m_ui->togglePasswordButton->isChecked());
    setSetting("LowerCase", m_ui->checkBoxLower->isChecked());
    setSetting("UpperCase", m_ui->checkBoxUpper->isChecked());
    setSetting("Numbers", m_ui->checkBoxNumbers->isChecked());
    setSetting("EASCII", m_ui->checkBoxExtASCII->isChecked());

    setSetting("AdvancedMode", m_ui->buttonAdvancedMode->isChecked());
    setSetting(m_ui->buttonAdvancedMode->isChecked() ? "Logograms" : "SpecialChars",
               m_ui->checkBoxSpecialChars->isChecked());
    setSetting("Braces", m_ui->checkBoxBraces->isChecked());
    setSetting("Punctuation", m_ui->checkBoxPunctuation->isChecked());
    setSetting("Quotes", m_ui->checkBoxQuotes->isChecked());
    setSetting("Dashes", m_ui->checkBoxDashes->isChecked());
    setSetting("Math", m_ui->checkBoxMath->isChecked());

    setSetting("AdditionalChars", m_ui->editAdditionalChars->text());
    setSetting("ExcludedChars", m_ui->editExcludedChars->text());
    setSetting("ExcludeAlike", m_ui->checkBoxExcludeAlike->isChecked());
    setSetting("EnsureEvery", m_ui->checkBoxEnsureEvery->isChecked());
    setSetting("Length", m_ui->spinBoxLength->value());
}

void PasswordGeneratorWidget::setPasswordLength(int length)
{
    m_ui->spinBoxLength->setValue(length > 0 ? length : setting("Length").toInt());
}

void PasswordGeneratorWidget::setButtonTexts(const QString& apply, const QString& close)
{
    m_ui->buttonApply->setText(apply);
    m_ui->buttonClose->setText(close);
}

QString PasswordGeneratorWidget::password() const
{
    return m_ui->editNewPassword->text();
}

void PasswordGeneratorWidget::regeneratePassword()
{
    if (m_passwordGenerator->isValid()) {
        m_ui->editNewPassword->setText(m_passwordGenerator->generatePassword());
    }
}

void PasswordGeneratorWidget::updateButtonsEnabled(const QString& password)
{
    m_ui->buttonCopy->setEnabled(!password.isEmpty());
    m_ui->buttonApply->setEnabled(!password.isEmpty());
}

void PasswordGeneratorWidget::updatePasswordStrength()
{
    const PasswordHealth passwordHealth(m_ui->editNewPassword->text());

    m_ui->entropyLabel->setText(tr("Entropie : %1 bits").arg(QString::number(passwordHealth.entropy(), 'f', 2)));
    m_ui->entropyProgressBar->setValue(std::min(int(passwordHealth.entropy()), m_ui->entropyProgressBar->maximum()));

    // Couleur de la jauge selon la qualité (palette KDE Breeze)
    QString style = m_ui->entropyProgressBar->styleSheet();
    static const QRegularExpression re(
        "(QProgressBar::chunk\\s*\\{.*?background-color:)[^;]+;",
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption);
    style.replace(re, "\\1 %1;");

    switch (passwordHealth.quality()) {
    case PasswordHealth::Quality::Bad:
    case PasswordHealth::Quality::Poor:
        m_ui->entropyProgressBar->setStyleSheet(style.arg("#c0392b"));
        m_ui->strengthLabel->setText(tr("Qualité : %1").arg(tr("mauvaise")));
        break;
    case PasswordHealth::Quality::Weak:
        m_ui->entropyProgressBar->setStyleSheet(style.arg("#f39c1f"));
        m_ui->strengthLabel->setText(tr("Qualité : %1").arg(tr("faible")));
        break;
    case PasswordHealth::Quality::Good:
        m_ui->entropyProgressBar->setStyleSheet(style.arg("#11d116"));
        m_ui->strengthLabel->setText(tr("Qualité : %1").arg(tr("bonne")));
        break;
    case PasswordHealth::Quality::Excellent:
        m_ui->entropyProgressBar->setStyleSheet(style.arg("#27ae60"));
        m_ui->strengthLabel->setText(tr("Qualité : %1").arg(tr("excellente")));
        break;
    }
}

void PasswordGeneratorWidget::updatePasswordLengthLabel(const QString& password)
{
    m_ui->passwordLengthLabel->setText(tr("Caractères : %1").arg(password.length()));
}

void PasswordGeneratorWidget::applyPassword()
{
    if (m_ui->editNewPassword->text().isEmpty())
        return;
    saveSettings();
    emit appliedPassword(m_ui->editNewPassword->text());
}

void PasswordGeneratorWidget::copyPassword()
{
    const QString text = m_ui->editNewPassword->text();
    auto* mime = new QMimeData;
    mime->setText(text);
    // Pas d'historique dans Klipper & co.
    mime->setData(QStringLiteral("x-kde-passwordManagerHint"), QByteArrayLiteral("secret"));
    QGuiApplication::clipboard()->setMimeData(mime);
    // Effacement automatique, même si la fenêtre a été fermée entre-temps.
    QTimer::singleShot(ClipboardClearMs, qApp, [text] {
        if (QGuiApplication::clipboard()->text() == text)
            QGuiApplication::clipboard()->clear();
    });
}

void PasswordGeneratorWidget::passwordLengthChanged(int length)
{
    m_ui->spinBoxLength->blockSignals(true);
    m_ui->sliderLength->blockSignals(true);

    m_ui->spinBoxLength->setValue(length);
    m_ui->sliderLength->setValue(length);

    m_ui->spinBoxLength->blockSignals(false);
    m_ui->sliderLength->blockSignals(false);

    updateGenerator();
}

void PasswordGeneratorWidget::setPasswordVisibility(bool visible)
{
    m_ui->togglePasswordButton->setIcon(QIcon(visible ? ":/generator/pixmaps/password-show-on.svg"
                                                      : ":/generator/pixmaps/password-show-off.svg"));
    m_ui->editNewPassword->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
}

void PasswordGeneratorWidget::setAdvancedMode(bool advanced)
{
    saveSettings();

    if (advanced) {
        m_ui->checkBoxSpecialChars->setText("# $ % && @ ^ ` ~");
        m_ui->checkBoxSpecialChars->setToolTip(tr("Logogrammes"));
        m_ui->checkBoxSpecialChars->setChecked(setting("Logograms").toBool());
    } else {
        m_ui->checkBoxSpecialChars->setText("/ * + && …");
        m_ui->checkBoxSpecialChars->setToolTip(tr("Caractères spéciaux"));
        m_ui->checkBoxSpecialChars->setChecked(setting("SpecialChars").toBool());
    }

    m_ui->advancedContainer->setVisible(advanced);
    m_ui->checkBoxBraces->setVisible(advanced);
    m_ui->checkBoxPunctuation->setVisible(advanced);
    m_ui->checkBoxQuotes->setVisible(advanced);
    m_ui->checkBoxMath->setVisible(advanced);
    m_ui->checkBoxDashes->setVisible(advanced);

    QPointer<QWidget> top(window());
    QTimer::singleShot(50, this, [top] {
        if (top) top->adjustSize();
    });
    if (!m_loading)
        updateGenerator();
}

void PasswordGeneratorWidget::excludeHexChars()
{
    m_ui->editExcludedChars->setText("GHIJKLMNOPQRSTUVWXYZ");
    m_ui->checkBoxNumbers->setChecked(true);
    m_ui->checkBoxUpper->setChecked(true);

    m_ui->checkBoxLower->setChecked(false);
    m_ui->checkBoxSpecialChars->setChecked(false);
    m_ui->checkBoxExtASCII->setChecked(false);
    m_ui->checkBoxPunctuation->setChecked(false);
    m_ui->checkBoxQuotes->setChecked(false);
    m_ui->checkBoxDashes->setChecked(false);
    m_ui->checkBoxMath->setChecked(false);
    m_ui->checkBoxBraces->setChecked(false);

    updateGenerator();
}

PasswordGenerator::CharClasses PasswordGeneratorWidget::charClasses()
{
    PasswordGenerator::CharClasses classes;

    if (m_ui->checkBoxLower->isChecked())
        classes |= PasswordGenerator::LowerLetters;
    if (m_ui->checkBoxUpper->isChecked())
        classes |= PasswordGenerator::UpperLetters;
    if (m_ui->checkBoxNumbers->isChecked())
        classes |= PasswordGenerator::Numbers;
    if (m_ui->checkBoxExtASCII->isChecked())
        classes |= PasswordGenerator::EASCII;

    if (!m_ui->buttonAdvancedMode->isChecked()) {
        if (m_ui->checkBoxSpecialChars->isChecked())
            classes |= PasswordGenerator::SpecialCharacters;
    } else {
        if (m_ui->checkBoxBraces->isChecked())
            classes |= PasswordGenerator::Braces;
        if (m_ui->checkBoxPunctuation->isChecked())
            classes |= PasswordGenerator::Punctuation;
        if (m_ui->checkBoxQuotes->isChecked())
            classes |= PasswordGenerator::Quotes;
        if (m_ui->checkBoxDashes->isChecked())
            classes |= PasswordGenerator::Dashes;
        if (m_ui->checkBoxMath->isChecked())
            classes |= PasswordGenerator::Math;
        if (m_ui->checkBoxSpecialChars->isChecked())
            classes |= PasswordGenerator::Logograms;
    }

    return classes;
}

PasswordGenerator::GeneratorFlags PasswordGeneratorWidget::generatorFlags()
{
    PasswordGenerator::GeneratorFlags flags;

    if (m_ui->buttonAdvancedMode->isChecked()) {
        if (m_ui->checkBoxExcludeAlike->isChecked())
            flags |= PasswordGenerator::ExcludeLookAlike;
        if (m_ui->checkBoxEnsureEvery->isChecked())
            flags |= PasswordGenerator::CharFromEveryGroup;
    }

    return flags;
}

void PasswordGeneratorWidget::updateGenerator()
{
    if (m_loading)
        return;

    m_passwordGenerator->setLength(m_ui->spinBoxLength->value());
    m_passwordGenerator->setCharClasses(charClasses());
    if (m_ui->buttonAdvancedMode->isChecked()) {
        m_passwordGenerator->setCustomCharacterSet(m_ui->editAdditionalChars->text());
        m_passwordGenerator->setExcludedCharacterSet(m_ui->editExcludedChars->text());
    } else {
        m_passwordGenerator->setCustomCharacterSet({});
        m_passwordGenerator->setExcludedCharacterSet({});
    }
    m_passwordGenerator->setFlags(generatorFlags());

    m_ui->buttonGenerate->setEnabled(m_passwordGenerator->isValid());
    regeneratePassword();
}
