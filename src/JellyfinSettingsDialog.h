#pragma once

#include "Database.h"

#include <QDialog>

class JellyfinClient;
class PasswordField;
class SeerrClient;
class QLabel;
class QLineEdit;
class QPushButton;

class JellyfinSettingsDialog : public QDialog
{
    Q_OBJECT
public:
    JellyfinSettingsDialog(const JellyfinConfig& config, QWidget* parent = nullptr);
    // Renvoie la configuration modifiée (le cache des médiathèques est conservé).
    JellyfinConfig config() const;

private:
    void testJellyfin();
    void testSeerr();

    JellyfinConfig m_config;
    JellyfinClient* m_testJellyfin = nullptr;
    SeerrClient* m_testSeerr = nullptr;

    QLineEdit* m_url = nullptr;
    PasswordField* m_apiKey = nullptr;
    QLabel* m_status = nullptr;
    QPushButton* m_test = nullptr;

    QLineEdit* m_seerrUrl = nullptr;
    PasswordField* m_seerrKey = nullptr;
    QLabel* m_seerrStatus = nullptr;
    QPushButton* m_seerrTest = nullptr;
};
