#pragma once

#include <QObject>

// Écoute, par D-Bus, la mise en veille de l'ordinateur et le verrouillage de la session ou de
// l'écran, pour verrouiller la base à ce moment-là (en plus du délai d'inactivité).
//   - logind : PrepareForSleep (veille, hibernation) et Lock de la session (loginctl lock-session)
//   - économiseurs d'écran : ActiveChanged (org.freedesktop.ScreenSaver, GNOME, Cinnamon)
// Sans bus D-Bus, l'objet ne fait rien.
class ScreenLockListener : public QObject
{
    Q_OBJECT
public:
    explicit ScreenLockListener(QObject* parent = nullptr);

signals:
    void lockRequested();

private slots:
    void onPrepareForSleep(bool starting);
    void onSessionLock();
    void onScreenSaverActive(bool active);
};
