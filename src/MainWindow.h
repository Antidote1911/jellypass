#pragma once

#include "Database.h"
#include "JellyfinClient.h"

#include <QMainWindow>
#include <QDialog>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QTimer>

#include <functional>
#include <memory>

class PasswordField;
class PasswordGeneratorDialog;
class SeerrClient;
class QAction;
class QLabel;
class QLineEdit;
class QStackedWidget;
class QTableWidget;
class QToolBar;
class QTextBrowser;
class QTreeWidget;
class QTreeWidgetItem;
class QMimeData;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void openPath(const QString& path);
    // JellyPass relancé alors qu'il tourne déjà (fenêtre peut-être cachée dans la zone de
    // notification) : la fenêtre est réaffichée, et `path` ouvert s'il n'est pas déjà la base ouverte.
    void activateFromOtherInstance(const QString& path);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    enum NodeKind { AllEntriesNode = 1, GroupNode, JellyfinNode };

    void buildActions();
    void buildMenus();
    QWidget* buildWelcomePage();
    QWidget* buildUnlockPage();
    QWidget* buildDatabasePage();

    // Base
    void newDatabase();
    void openDatabase();
    void showUnlock(const QString& path);
    void unlock();
    void lockDatabase();
    void lockNow();
    void setupTray();
    void showWindow();
    void quitApplication();
    void changeMasterPassword();
    void onDatabaseOpened(std::unique_ptr<Database> db);
    bool persist(const DatabaseData& data, QString* error = nullptr);

    // Entrées
    void addItem();
    void editItem();
    void deleteItem();
    void moveEntryToGroup(const QUuid& entryId, const QUuid& groupId);
    void addEntry();
    void editEntry(const QUuid& id);
    void addJellyfinUser();
    void editJellyfinUser(const QUuid& id);
    void deleteJellyfinUser(const QUuid& id);

    // Groupes
    void addGroup();
    void editGroup();
    void deleteGroup();
    void emptyRecycleBin();
    bool isRecycleBinSelected() const;
    int regularGroupCount() const;
    QList<Group> selectableGroups(const QUuid& current) const;

    // Presse-papiers
    void copyUsername();
    void copyPassword();
    void copyToClipboard(const QString& text, const QString& what);
    void openUrl();
    void openGenerator();

    // Jellyfin
    void configureJellyfin();
    void syncJellyfin();
    void finishSync(const QString& summary, bool warning);
    void applyJellyfinConfig();
    static void rememberLibraries(DatabaseData& data, const QList<JellyfinClient::Library>& libs);

    // Affichage
    void refreshGroups();
    void refreshTable();
    void updateDetails();
    void updateActions();
    bool isJellyfinView() const;
    bool isSearching() const;
    QTableWidget* currentTable() const;
    bool selectedIsUser() const; // la ligne sélectionnée est un utilisateur Jellyfin
    // Affiche `dlg` comme une page de la fenêtre principale (à la manière de KeePassXC) au lieu
    // d'une fenêtre séparée, et attend sa fermeture comme QDialog::exec().
    int execEmbedded(QDialog& dlg, const std::function<void(DatabaseData&)>& edit = {});
    QString shownPassword(const QString& password) const;
    QUuid currentGroupId() const;
    QUuid selectedId() const;
    void selectId(const QUuid& id);
    QString libraryNames(const JellyfinUser& u) const;
    QTreeWidgetItem* dropTarget(const QPoint& pos, const QMimeData* mime) const;
    void setDropHighlight(QTreeWidgetItem* item);

    std::unique_ptr<Database> m_db;
    quint64 m_session = 0;
    bool m_syncInProgress = false;
    QString m_pendingPath;
    JellyfinClient* m_jellyfin = nullptr;
    SeerrClient* m_seerr = nullptr;
    QTimer m_idleTimer;
    QTimer m_clipboardTimer;
    QString m_clipboardText;

    // Pages
    QToolBar* m_toolbar = nullptr;
    QStackedWidget* m_pages = nullptr;
    QWidget* m_welcomePage = nullptr;
    QWidget* m_unlockPage = nullptr;
    QWidget* m_databasePage = nullptr;

    // Déverrouillage
    QLabel* m_unlockPath = nullptr;
    PasswordField* m_unlockPassword = nullptr;
    QLabel* m_unlockError = nullptr;

    // Vue base
    QTreeWidget* m_tree = nullptr;
    QTreeWidgetItem* m_dropHighlight = nullptr; // groupe survolé pendant un glisser-déposer
    QStackedWidget* m_views = nullptr;
    QLabel* m_searchBanner = nullptr;
    QTableWidget* m_entryTable = nullptr;
    QTableWidget* m_jellyfinTable = nullptr;
    QWidget* m_detailsPanel = nullptr;
    QLabel* m_detailsIcon = nullptr;
    QLabel* m_detailsTitle = nullptr;
    QTextBrowser* m_details = nullptr;
    QUuid m_detailsClosedFor; // sélection pour laquelle le panneau a été fermé à la main
    QLineEdit* m_search = nullptr;

    // Actions
    QAction* m_actNew = nullptr;
    QAction* m_actOpen = nullptr;
    QAction* m_actLock = nullptr;
    QAction* m_actChangePassword = nullptr;
    QAction* m_actQuit = nullptr;
    QAction* m_actAdd = nullptr;
    QAction* m_actEdit = nullptr;
    QAction* m_actDelete = nullptr;
    QAction* m_actCopyUser = nullptr;
    QAction* m_actCopyPassword = nullptr;
    QAction* m_actOpenUrl = nullptr;
    QAction* m_actAddGroup = nullptr;
    QAction* m_actEditGroup = nullptr;
    QAction* m_actDeleteGroup = nullptr;
    QAction* m_actEmptyBin = nullptr;
    QAction* m_actJellyfinSettings = nullptr;
    QAction* m_actJellyfinSync = nullptr;
    QAction* m_actJellyfinAdd = nullptr;
    QAction* m_actAbout = nullptr;
    QAction* m_actGenerator = nullptr;
    QAction* m_actHidePasswords = nullptr;
    QAction* m_actCloseToTray = nullptr;
    QSystemTrayIcon* m_tray = nullptr;
    bool m_quitting = false; // « Quitter » demandé : la fermeture ne cache pas la fenêtre
    QPointer<PasswordGeneratorDialog> m_generator; // générateur autonome (non modal)
    QPointer<QDialog> m_embedded;                  // fenêtre affichée dans la fenêtre principale
};
