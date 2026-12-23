#include "MainWindow.h"

#include "AttachmentFiles.h"
#include "EntryDialog.h"
#include "GroupDialog.h"
#include "GroupIcons.h"
#include "JellyfinSettingsDialog.h"
#include "JellyfinUserDialog.h"
#include "MasterPasswordDialog.h"
#include "PasswordField.h"
#include "PasswordGeneratorDialog.h"
#include "ScreenLockListener.h"
#include "Search.h"
#include "SeerrClient.h"

#include <botan/version.h>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QDialogButtonBox>
#include <QDropEvent>
#include <QEventLoop>
#include <QFrame>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTableWidget>
#include <QTextBrowser>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>
#include <memory>

namespace {

constexpr int KindRole = Qt::UserRole;
constexpr int GroupIdRole = Qt::UserRole + 1;
constexpr int IdRole = Qt::UserRole;
constexpr int UserRowRole = Qt::UserRole + 2; // ligne de résultat = utilisateur Jellyfin
constexpr int GroupColumn = 5;              // colonne « Groupe » (affichée pendant une recherche)

constexpr int IdleLockMs = 10 * 60 * 1000;  // verrouillage après 10 min d'inactivité
constexpr int ClipboardClearMs = 20 * 1000; // effacement du presse-papiers après 20 s

QTableWidgetItem* cell(const QString& text)
{
    auto* item = new QTableWidgetItem(text);
    item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsDragEnabled);
    return item;
}

// Type MIME interne pour le glisser-déposer d'une entrée vers un groupe.
const QString EntryMimeType = QStringLiteral("application/x-jellypass-entry");

// Table des entrées : le glisser transporte l'identifiant de l'entrée.
class EntryTable : public QTableWidget
{
public:
    using QTableWidget::QTableWidget;

protected:
    QStringList mimeTypes() const override { return {EntryMimeType}; }

    QMimeData* mimeData(const QList<QTableWidgetItem*>& items) const override
    {
        if (items.isEmpty())
            return nullptr;
        const auto* first = item(items.first()->row(), 0);
        if (!first || first->data(UserRowRole).toBool()) // les utilisateurs Jellyfin ne se déplacent pas
            return nullptr;
        auto* mime = new QMimeData;
        mime->setData(EntryMimeType, first->data(IdRole).toUuid().toByteArray(QUuid::WithoutBraces));
        mime->setText(first->text()); // titre seulement, jamais le mot de passe
        return mime;
    }
};

QTableWidget* makeTable(const QStringList& headers, QWidget* parent, bool draggable = false)
{
    auto* t = draggable ? new EntryTable(0, static_cast<int>(headers.size()), parent)
                        : new QTableWidget(0, static_cast<int>(headers.size()), parent);
    if (draggable) {
        t->setDragEnabled(true);
        t->setDragDropMode(QAbstractItemView::DragOnly);
        t->setDefaultDropAction(Qt::MoveAction);
    }
    t->setHorizontalHeaderLabels(headers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setAlternatingRowColors(true);
    t->setSortingEnabled(true);
    t->sortByColumn(0, Qt::AscendingOrder); // ordre alphabétique (Qt trie de Z à A par défaut)
    t->setContextMenuPolicy(Qt::CustomContextMenu);
    t->verticalHeader()->hide();
    t->horizontalHeader()->setStretchLastSection(true);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    t->setWordWrap(false);
    return t;
}

QString row(const QString& label, const QString& valueHtml)
{
    return QStringLiteral("<tr><td style='padding-right:12px;color:palette(placeholder-text)'><b>%1</b></td>"
                          "<td>%2</td></tr>")
        .arg(label.toHtmlEscaped(), valueHtml);
}

// Ajoute un petit trombone en bas à droite de l'icône (entrée avec pièces jointes).
QIcon withAttachmentBadge(const QIcon& base)
{
    QIcon result;
    for (int size : {16, 22, 24, 32}) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.drawPixmap(0, 0, base.pixmap(size, size));
        const int b = size * 9 / 16; // taille du badge
        const QRect badge(size - b, size - b, b, b);
        p.setPen(Qt::NoPen);
        p.setBrush(QGuiApplication::palette().color(QPalette::Base));
        p.drawEllipse(badge);
        p.drawPixmap(badge.adjusted(1, 1, -1, -1), GroupIcons::icon(QStringLiteral("paperclip"), QStringLiteral("#e67e22")).pixmap(b, b));
        p.end();
        result.addPixmap(pm);
    }
    return result;
}

QString attachmentsRow(const QList<Attachment>& list)
{
    if (list.isEmpty())
        return {};
    QStringList files;
    for (const auto& a : list)
        files << QStringLiteral("📎 %1 (%2)").arg(a.name.toHtmlEscaped(), AttachmentFiles::formatSize(a.data.size()));
    return row(QCoreApplication::translate("MainWindow", "Pièces jointes"), files.join(QStringLiteral("<br>")));
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , m_jellyfin(new JellyfinClient(this))
    , m_seerr(new SeerrClient(this))
{
    setWindowTitle(QStringLiteral("JellyPass"));
    resize(1150, 720);

    buildActions();
    buildMenus();

    m_pages = new QStackedWidget(this);
    m_welcomePage = buildWelcomePage();
    m_unlockPage = buildUnlockPage();
    m_databasePage = buildDatabasePage();
    m_pages->addWidget(m_welcomePage);
    m_pages->addWidget(m_unlockPage);
    m_pages->addWidget(m_databasePage);
    setCentralWidget(m_pages);

    m_idleTimer.setSingleShot(true);
    m_idleTimer.setInterval(IdleLockMs);
    connect(&m_idleTimer, &QTimer::timeout, this, [this] {
        if (!m_db) return;
        if (QApplication::activeModalWidget()) { // ne pas verrouiller sous une boîte de dialogue
            m_idleTimer.start();
            return;
        }
        lockDatabase();
    });
    qApp->installEventFilter(this);

    setupTray();

    // Mise en veille de l'ordinateur, verrouillage de la session ou de l'écran : base verrouillée.
    connect(new ScreenLockListener(this), &ScreenLockListener::lockRequested, this, &MainWindow::lockNow);

    m_clipboardTimer.setSingleShot(true);
    connect(&m_clipboardTimer, &QTimer::timeout, this, [this] {
        QClipboard* cb = QGuiApplication::clipboard();
        if (cb->text() == m_clipboardText)
            cb->clear();
        m_clipboardText.clear();
        statusBar()->showMessage(tr("Presse-papiers effacé."), 3000);
    });

    QSettings settings;
    restoreGeometry(settings.value("window/geometry").toByteArray());
    const QString last = settings.value("lastDatabase").toString();
    if (!last.isEmpty() && QFileInfo::exists(last))
        showUnlock(last);
    else
        m_pages->setCurrentWidget(m_welcomePage);
    updateActions();
}

MainWindow::~MainWindow()
{
    AttachmentFiles::cleanup();
    if (!m_clipboardText.isEmpty() && QGuiApplication::clipboard()->text() == m_clipboardText)
        QGuiApplication::clipboard()->clear();
}

void MainWindow::openPath(const QString& path)
{
    showUnlock(QFileInfo(path).absoluteFilePath());
}

// ---------------------------------------------------------------------------
// Construction de l'interface
// ---------------------------------------------------------------------------

void MainWindow::buildActions()
{
    auto make = [this](const QString& icon, const QString& text, const QKeySequence& shortcut = {}) {
        // Icônes intégrées (Lucide) : identiques quel que soit le thème du système.
        auto* a = new QAction(icon.isEmpty() ? QIcon() : GroupIcons::icon(icon), text, this);
        if (!shortcut.isEmpty())
            a->setShortcut(shortcut);
        return a;
    };

    m_actNew = make("file-plus", tr("&Nouvelle base…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N));
    m_actOpen = make("folder-open", tr("&Ouvrir une base…"), QKeySequence::Open);
    m_actLock = make("lock", tr("&Verrouiller"), QKeySequence(Qt::CTRL | Qt::Key_L));
    m_actChangePassword = make("key-round", tr("Changer le mot de passe &maître…"));
    m_actQuit = make("", tr("&Quitter"), QKeySequence::Quit);

    m_actAdd = make("circle-plus", tr("&Ajouter"), QKeySequence::New);
    m_actEdit = make("pencil", tr("&Modifier"), QKeySequence(Qt::CTRL | Qt::Key_E));
    m_actDelete = make("trash-2", tr("Envoyer à la &corbeille"), QKeySequence::Delete);
    m_actCopyUser = make("user-round", tr("Copier l'&identifiant"), QKeySequence(Qt::CTRL | Qt::Key_B));
    m_actCopyPassword = make("key-round", tr("Copier le &mot de passe"), QKeySequence::Copy);
    m_actOpenUrl = make("external-link", tr("Ouvrir l'&URL"), QKeySequence(Qt::CTRL | Qt::Key_U));

    m_actAddGroup = make("circle-plus", tr("Nouveau &groupe…"));
    m_actEditGroup = make("pencil", tr("É&diter le groupe…"));
    m_actDeleteGroup = make("trash-2", tr("Supprimer le groupe"));
    m_actEmptyBin = make("trash-2", tr("&Vider la corbeille…"));

    m_actJellyfinSettings = make("settings", tr("&Configurer les serveurs…"));
    m_actJellyfinSync = make("refresh-cw", tr("&Synchroniser depuis le serveur"), QKeySequence(Qt::Key_F5));
    m_actJellyfinAdd = make("user", tr("&Ajouter un utilisateur…"));
    m_actGenerator = make("dices", tr("&Générateur de mot de passe…"), QKeySequence(Qt::CTRL | Qt::Key_G));
    m_actGenerator->setToolTip(tr("Générer un mot de passe (sans ouvrir de base)"));
    m_actAbout = make("circle-help", tr("À &propos"));

    connect(m_actNew, &QAction::triggered, this, &MainWindow::newDatabase);
    connect(m_actOpen, &QAction::triggered, this, &MainWindow::openDatabase);
    connect(m_actLock, &QAction::triggered, this, &MainWindow::lockDatabase);
    connect(m_actChangePassword, &QAction::triggered, this, &MainWindow::changeMasterPassword);
    connect(m_actQuit, &QAction::triggered, this, &MainWindow::quitApplication);
    connect(m_actAdd, &QAction::triggered, this, &MainWindow::addItem);
    connect(m_actEdit, &QAction::triggered, this, &MainWindow::editItem);
    connect(m_actDelete, &QAction::triggered, this, &MainWindow::deleteItem);
    connect(m_actCopyUser, &QAction::triggered, this, &MainWindow::copyUsername);
    connect(m_actCopyPassword, &QAction::triggered, this, &MainWindow::copyPassword);
    connect(m_actOpenUrl, &QAction::triggered, this, &MainWindow::openUrl);
    connect(m_actAddGroup, &QAction::triggered, this, &MainWindow::addGroup);
    connect(m_actEditGroup, &QAction::triggered, this, &MainWindow::editGroup);
    connect(m_actDeleteGroup, &QAction::triggered, this, &MainWindow::deleteGroup);
    connect(m_actEmptyBin, &QAction::triggered, this, &MainWindow::emptyRecycleBin);
    connect(m_actJellyfinSettings, &QAction::triggered, this, &MainWindow::configureJellyfin);
    connect(m_actJellyfinSync, &QAction::triggered, this, &MainWindow::syncJellyfin);
    connect(m_actJellyfinAdd, &QAction::triggered, this, &MainWindow::addJellyfinUser);
    connect(m_actGenerator, &QAction::triggered, this, &MainWindow::openGenerator);
    connect(m_actAbout, &QAction::triggered, this, [this] {
        QMessageBox::about(this, tr("À propos de JellyPass"),
                           tr("<h3>JellyPass %1</h3>"
                              "<p>Gestionnaire de mots de passe chiffré avec gestion des utilisateurs "
                              "Jellyfin et Jellyseerr.</p>"
                              "<p><b>Dérivation de clé :</b> Argon2id (1 Gio, 3 passes, 4 fils)<br>"
                              "<b>Chiffrement :</b> cascade XChaCha20-Poly1305 → AES-256/GCM → Serpent-256/GCM<br>"
                              "<b>Sous-clés :</b> HKDF-SHA-512, renouvelées à chaque enregistrement</p>"
                              "<p>Botan %2 · Qt %3</p>")
                               .arg(QStringLiteral(JELLYPASS_VERSION),
                                    QString::fromStdString(Botan::short_version_string()),
                                    QString::fromLatin1(qVersion())));
    });
}

void MainWindow::buildMenus()
{
    QMenu* file = menuBar()->addMenu(tr("&Base"));
    file->addAction(m_actNew);
    file->addAction(m_actOpen);
    file->addSeparator();
    file->addAction(m_actLock);
    file->addAction(m_actChangePassword);
    file->addSeparator();
    file->addAction(m_actQuit);

    QMenu* entries = menuBar()->addMenu(tr("&Entrées"));
    entries->addAction(m_actAdd);
    entries->addAction(m_actEdit);
    entries->addAction(m_actDelete);
    entries->addSeparator();
    entries->addAction(m_actCopyUser);
    entries->addAction(m_actCopyPassword);
    entries->addAction(m_actOpenUrl);

    QMenu* groups = menuBar()->addMenu(tr("&Groupes"));
    groups->addAction(m_actAddGroup);
    groups->addAction(m_actEditGroup);
    groups->addAction(m_actDeleteGroup);
    groups->addSeparator();
    groups->addAction(m_actEmptyBin);

    QMenu* jellyfin = menuBar()->addMenu(tr("&Jellyfin"));
    jellyfin->addAction(m_actJellyfinAdd);
    jellyfin->addAction(m_actJellyfinSync);
    jellyfin->addSeparator();
    jellyfin->addAction(m_actJellyfinSettings);

    QMenu* tools = menuBar()->addMenu(tr("&Outils"));
    tools->addAction(m_actGenerator);

    menuBar()->addMenu(tr("&Aide"))->addAction(m_actAbout);

    QToolBar* tb = addToolBar(tr("Barre d'outils"));
    m_toolbar = tb;
    tb->setObjectName(QStringLiteral("mainToolbar"));
    tb->setMovable(false);

    // Style des boutons (icônes seules, texte…), mémorisé dans les réglages.
    auto* view = new QMenu(tr("A&ffichage"), this);
    menuBar()->insertMenu(tools->menuAction(), view); // avant « Outils »
    QMenu* styleMenu = view->addMenu(tr("Boutons de la barre d'outils"));
    auto* styleGroup = new QActionGroup(this);
    const std::pair<Qt::ToolButtonStyle, QString> styles[] = {
        {Qt::ToolButtonIconOnly, tr("Icônes seules")},
        {Qt::ToolButtonTextUnderIcon, tr("Texte sous les icônes")},
        {Qt::ToolButtonTextBesideIcon, tr("Texte à côté des icônes")},
        {Qt::ToolButtonTextOnly, tr("Texte seul")},
    };
    const auto saved = static_cast<Qt::ToolButtonStyle>(
        QSettings().value("ui/toolButtonStyle", int(Qt::ToolButtonTextUnderIcon)).toInt());
    for (const auto& [style, label] : styles) {
        QAction* a = styleMenu->addAction(label);
        a->setCheckable(true);
        a->setChecked(style == saved);
        styleGroup->addAction(a);
        connect(a, &QAction::triggered, this, [this, style] {
            m_toolbar->setToolButtonStyle(style);
            QSettings().setValue("ui/toolButtonStyle", int(style));
        });
    }
    tb->setToolButtonStyle(saved);
    // Fermer la fenêtre la cache dans la zone de notification (par défaut) au lieu de quitter.
    view->addSeparator();
    m_actCloseToTray = view->addAction(tr("&Rester dans la zone de notification à la fermeture"));
    m_actCloseToTray->setCheckable(true);
    m_actCloseToTray->setChecked(QSettings().value("ui/closeToTray", true).toBool());
    connect(m_actCloseToTray, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue("ui/closeToTray", on);
        if (m_tray)
            m_tray->setVisible(on);
    });
    // Mots de passe : affichés en clair par défaut (listes et panneau d'informations).
    view->addSeparator();
    m_actHidePasswords = view->addAction(GroupIcons::icon(QStringLiteral("lock")), tr("&Masquer les mots de passe"));
    m_actHidePasswords->setCheckable(true);
    m_actHidePasswords->setChecked(QSettings().value("ui/hidePasswords", false).toBool());
    connect(m_actHidePasswords, &QAction::toggled, this, [this](bool hide) {
        QSettings().setValue("ui/hidePasswords", hide);
        refreshTable();
        updateDetails();
    });
    // Clic droit sur la barre d'outils : même choix.
    tb->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tb, &QToolBar::customContextMenuRequested, this, [tb, styleMenu](const QPoint& pos) {
        styleMenu->exec(tb->mapToGlobal(pos));
    });
    tb->addAction(m_actNew);
    tb->addAction(m_actOpen);
    tb->addAction(m_actLock);
    tb->addSeparator();
    tb->addAction(m_actAdd);
    tb->addAction(m_actEdit);
    tb->addAction(m_actDelete);
    tb->addSeparator();
    tb->addAction(m_actCopyUser);
    tb->addAction(m_actCopyPassword);
    tb->addAction(m_actOpenUrl);
    tb->addSeparator();
    tb->addAction(m_actJellyfinSync);
    tb->addAction(m_actGenerator);

    auto* spacer = new QWidget(tb);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(spacer);

    m_search = new QLineEdit(tb);
    m_search->setPlaceholderText(tr("Recherche (Ctrl+F)…"));
    m_search->setClearButtonEnabled(true);
    m_search->setMinimumWidth(260);
    m_search->setMaximumWidth(420);
    m_search->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_search->setToolTip(tr("Recherche dans tous les champs, mot de passe compris"));
    m_search->addAction(GroupIcons::icon(QStringLiteral("search")), QLineEdit::LeadingPosition);
    // Bouton « ? » : aide sur la syntaxe de recherche
    QAction* help = m_search->addAction(GroupIcons::icon(QStringLiteral("circle-help")), QLineEdit::TrailingPosition);
    help->setToolTip(tr("Aide sur la recherche"));
    connect(help, &QAction::triggered, this, [this] {
        auto* popup = new QLabel(SearchQuery::helpHtml(), this, Qt::Popup);
        popup->setAttribute(Qt::WA_DeleteOnClose);
        popup->setTextFormat(Qt::RichText);
        popup->setMargin(12);
        popup->setWordWrap(true);
        popup->setFixedWidth(480);
        popup->setFrameShape(QFrame::StyledPanel);
        popup->setAutoFillBackground(true);
        popup->adjustSize();
        QPoint pos = m_search->mapToGlobal(QPoint(m_search->width() - popup->width(), m_search->height() + 2));
        popup->move(pos);
        popup->show();
    });
    // Échap dans le champ : efface la recherche
    auto* clearSearch = new QAction(m_search);
    clearSearch->setShortcut(Qt::Key_Escape);
    clearSearch->setShortcutContext(Qt::WidgetShortcut);
    connect(clearSearch, &QAction::triggered, m_search, &QLineEdit::clear);
    m_search->addAction(clearSearch);
    tb->addWidget(m_search);
    connect(m_search, &QLineEdit::textChanged, this, &MainWindow::refreshTable);

    auto* focusSearch = new QAction(this);
    focusSearch->setShortcut(QKeySequence::Find);
    connect(focusSearch, &QAction::triggered, m_search, [this] {
        m_search->setFocus();
        m_search->selectAll();
    });
    addAction(focusSearch);
}

QWidget* MainWindow::buildWelcomePage()
{
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->addStretch();

    auto* icon = new QLabel(page);
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("dialog-password")).pixmap(96, 96));
    icon->setAlignment(Qt::AlignCenter);
    auto* title = new QLabel(tr("<h1>JellyPass</h1><p>Vos mots de passe et vos utilisateurs Jellyfin, chiffrés.</p>"),
                             page);
    title->setAlignment(Qt::AlignCenter);

    auto* newBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("document-new")), tr("Créer une nouvelle base"), page);
    auto* openBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open")), tr("Ouvrir une base existante"), page);
    auto* genBtn = new QPushButton(m_actGenerator->icon(), tr("Générateur de mot de passe"), page);
    connect(genBtn, &QPushButton::clicked, this, &MainWindow::openGenerator);
    for (auto* b : {newBtn, openBtn, genBtn})
        b->setMinimumWidth(280);
    connect(newBtn, &QPushButton::clicked, this, &MainWindow::newDatabase);
    connect(openBtn, &QPushButton::clicked, this, &MainWindow::openDatabase);

    layout->addWidget(icon);
    layout->addWidget(title);
    layout->addSpacing(16);
    layout->addWidget(newBtn, 0, Qt::AlignHCenter);
    layout->addWidget(openBtn, 0, Qt::AlignHCenter);
    layout->addSpacing(8);
    layout->addWidget(genBtn, 0, Qt::AlignHCenter);
    layout->addStretch();
    return page;
}

QWidget* MainWindow::buildUnlockPage()
{
    auto* page = new QWidget(this);
    auto* outer = new QVBoxLayout(page);
    outer->addStretch();

    auto* box = new QWidget(page);
    box->setMaximumWidth(480);
    auto* layout = new QVBoxLayout(box);

    auto* icon = new QLabel(box);
    icon->setPixmap(QIcon::fromTheme(QStringLiteral("object-locked")).pixmap(64, 64));
    icon->setAlignment(Qt::AlignCenter);
    auto* title = new QLabel(tr("<h2>Déverrouiller la base</h2>"), box);
    title->setAlignment(Qt::AlignCenter);
    m_unlockPath = new QLabel(box);
    m_unlockPath->setAlignment(Qt::AlignCenter);
    m_unlockPath->setWordWrap(true);

    m_unlockPassword = new PasswordField(false, box);
    m_unlockPassword->setPlaceholderText(tr("Mot de passe maître"));
    m_unlockError = new QLabel(box);
    m_unlockError->setAlignment(Qt::AlignCenter);
    m_unlockError->setStyleSheet(QStringLiteral("color:#c0392b"));

    auto* unlockBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("object-unlocked")), tr("Déverrouiller"), box);
    unlockBtn->setDefault(true);
    auto* otherBtn = new QPushButton(tr("Ouvrir une autre base…"), box);
    otherBtn->setFlat(true);

    layout->addWidget(icon);
    layout->addWidget(title);
    layout->addWidget(m_unlockPath);
    layout->addSpacing(8);
    layout->addWidget(m_unlockPassword);
    layout->addWidget(m_unlockError);
    layout->addWidget(unlockBtn);
    layout->addWidget(otherBtn, 0, Qt::AlignHCenter);

    outer->addWidget(box, 0, Qt::AlignHCenter);
    outer->addStretch();

    connect(unlockBtn, &QPushButton::clicked, this, &MainWindow::unlock);
    connect(m_unlockPassword, &PasswordField::returnPressed, this, &MainWindow::unlock);
    connect(otherBtn, &QPushButton::clicked, this, &MainWindow::openDatabase);
    auto* genBtn = new QPushButton(m_actGenerator->icon(), tr("Générateur de mot de passe"), box);
    genBtn->setFlat(true);
    layout->addWidget(genBtn, 0, Qt::AlignHCenter);
    connect(genBtn, &QPushButton::clicked, this, &MainWindow::openGenerator);
    return page;
}

QWidget* MainWindow::buildDatabasePage()
{
    auto* splitter = new QSplitter(Qt::Horizontal, this);

    m_tree = new QTreeWidget(splitter);
    m_tree->setHeaderHidden(true);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setMinimumWidth(180);

    auto* right = new QSplitter(Qt::Vertical, splitter);
    m_views = new QStackedWidget(right);
    m_entryTable = makeTable({tr("Titre"), tr("Identifiant"), tr("Mot de passe"), tr("URL"), tr("Modifié"), tr("Groupe")},
                             m_views, true);
    // Colonne « Groupe » placée en tête, visible seulement pendant une recherche.
    m_entryTable->horizontalHeader()->moveSection(GroupColumn, 0);
    m_entryTable->setColumnHidden(GroupColumn, true);
    // Dépôt d'une entrée sur un groupe de l'arbre (géré dans eventFilter).
    m_tree->setAcceptDrops(true);
    m_tree->viewport()->setAcceptDrops(true);
    m_tree->viewport()->installEventFilter(this);
    m_jellyfinTable = makeTable({tr("Identifiant"), tr("Mot de passe"), tr("Nom réel"), tr("E-mail"), tr("Médiathèques"), tr("Serveur")},
                                 m_views);
    m_views->addWidget(m_entryTable);
    m_views->addWidget(m_jellyfinTable);

    // Panneau d'informations : en-tête (icône, chemin, croix) + contenu. Caché sans sélection.
    m_detailsPanel = new QWidget(right);
    auto* detailsLayout = new QVBoxLayout(m_detailsPanel);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    detailsLayout->setSpacing(2);
    auto* detailsHeader = new QHBoxLayout;
    detailsHeader->setContentsMargins(6, 2, 2, 0);
    m_detailsIcon = new QLabel(m_detailsPanel);
    m_detailsIcon->setFixedSize(24, 24);
    m_detailsTitle = new QLabel(m_detailsPanel);
    m_detailsTitle->setTextFormat(Qt::RichText);
    auto* closeDetails = new QToolButton(m_detailsPanel);
    closeDetails->setIcon(GroupIcons::icon(QStringLiteral("x")));
    closeDetails->setAutoRaise(true);
    closeDetails->setToolTip(tr("Fermer le panneau d'informations"));
    detailsHeader->addWidget(m_detailsIcon);
    detailsHeader->addWidget(m_detailsTitle, 1);
    detailsHeader->addWidget(closeDetails);
    m_details = new QTextBrowser(m_detailsPanel);
    m_details->setOpenExternalLinks(true);
    m_details->setMinimumHeight(90);
    detailsLayout->addLayout(detailsHeader);
    detailsLayout->addWidget(m_details, 1);
    m_detailsPanel->hide();
    // La croix masque le panneau pour la sélection en cours ; il réapparaît à la sélection suivante.
    connect(closeDetails, &QToolButton::clicked, this, [this] {
        m_detailsClosedFor = selectedId();
        m_detailsPanel->hide();
    });

    // Bandeau « Résultats de recherche (N) » au-dessus de la liste.
    auto* listArea = new QWidget(right);
    auto* listLayout = new QVBoxLayout(listArea);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->setSpacing(2);
    m_searchBanner = new QLabel(listArea);
    m_searchBanner->setAlignment(Qt::AlignCenter);
    {
        QColor bg = palette().color(QPalette::Highlight);
        bg.setAlpha(60);
        m_searchBanner->setStyleSheet(QStringLiteral("QLabel { background: %1; border: 1px solid %2; font-weight: bold; padding: 3px; }")
                                          .arg(bg.name(QColor::HexArgb), palette().color(QPalette::Highlight).name()));
    }
    m_searchBanner->hide();
    m_views->setParent(listArea);
    listLayout->addWidget(m_searchBanner);
    listLayout->addWidget(m_views, 1);
    right->addWidget(listArea);
    right->addWidget(m_detailsPanel);
    right->setStretchFactor(0, 3);
    right->setStretchFactor(1, 1);

    splitter->addWidget(m_tree);
    splitter->addWidget(right);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({220, 900});

    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this] {
        // Choisir un groupe quitte la recherche (comme KeePassXC).
        if (!m_search->text().isEmpty())
            m_search->clear(); // déclenche refreshTable()
        else
            refreshTable();
    });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        if (item && item->data(0, KindRole).toInt() == GroupNode && !isRecycleBinSelected())
            editGroup();
    });
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (QTreeWidgetItem* clicked = m_tree->itemAt(pos))
            m_tree->setCurrentItem(clicked);
        QMenu menu;
        if (isRecycleBinSelected()) {
            menu.addAction(m_actEmptyBin);
        } else if (isJellyfinView()) {
            menu.addAction(m_actJellyfinAdd);
            menu.addAction(m_actJellyfinSync);
            menu.addAction(m_actJellyfinSettings);
        } else {
            menu.addAction(m_actAddGroup);
            menu.addAction(m_actEditGroup);
            menu.addAction(m_actDeleteGroup);
        }
        menu.exec(m_tree->viewport()->mapToGlobal(pos));
    });

    for (auto* table : {m_entryTable, m_jellyfinTable}) {
        connect(table, &QTableWidget::itemSelectionChanged, this, [this] {
            updateDetails();
            updateActions();
        });
        connect(table, &QTableWidget::itemDoubleClicked, this, &MainWindow::editItem);
        connect(table, &QTableWidget::customContextMenuRequested, this, [this, table](const QPoint& pos) {
            QMenu menu;
            menu.addAction(m_actAdd);
            menu.addAction(m_actEdit);
            menu.addAction(m_actDelete);
            menu.addSeparator();
            menu.addAction(m_actCopyUser);
            menu.addAction(m_actCopyPassword);
            if (table == m_entryTable)
                menu.addAction(m_actOpenUrl);
            menu.addSeparator();
            menu.addAction(m_actHidePasswords);
            menu.exec(table->viewport()->mapToGlobal(pos));
        });
    }
    return splitter;
}

// ---------------------------------------------------------------------------
// Ouverture / création / verrouillage
// ---------------------------------------------------------------------------

void MainWindow::newDatabase()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Nouvelle base"), QDir::homePath() + "/coffre.jpdb",
                                                tr("Bases JellyPass (*.jpdb)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QLatin1String(".jpdb")))
        path += QLatin1String(".jpdb");

    MasterPasswordDialog dlg(tr("Mot de passe maître de la nouvelle base"), this);
    if (execEmbedded(dlg) != QDialog::Accepted)
        return;

    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString error;
    auto db = Database::create(path, dlg.password(), &error);
    QApplication::restoreOverrideCursor();
    if (!db) {
        QMessageBox::critical(this, tr("Création impossible"), error);
        return;
    }
    onDatabaseOpened(std::move(db));
}

void MainWindow::openDatabase()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Ouvrir une base"), QDir::homePath(),
                                                      tr("Bases JellyPass (*.jpdb);;Tous les fichiers (*)"));
    if (!path.isEmpty())
        showUnlock(path);
}

void MainWindow::showUnlock(const QString& path)
{
    if (m_db)
        lockDatabase();
    m_pendingPath = path;
    m_unlockPath->setText(QStringLiteral("<code>%1</code>").arg(path.toHtmlEscaped()));
    m_unlockPassword->setText({});
    m_unlockError->clear();
    m_pages->setCurrentWidget(m_unlockPage);
    m_unlockPassword->lineEdit()->setFocus();
    updateActions();
}

void MainWindow::unlock()
{
    if (m_pendingPath.isEmpty())
        return;
    m_unlockError->setText(tr("Déverrouillage…"));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QApplication::processEvents();
    QString error;
    auto db = Database::open(m_pendingPath, m_unlockPassword->text(), &error);
    QApplication::restoreOverrideCursor();
    m_unlockPassword->setText({});
    if (!db) {
        m_unlockError->setText(error);
        m_unlockPassword->lineEdit()->setFocus();
        return;
    }
    onDatabaseOpened(std::move(db));
}

void MainWindow::onDatabaseOpened(std::unique_ptr<Database> db)
{
    m_db = std::move(db);
    m_pendingPath = m_db->path();
    QSettings().setValue("lastDatabase", m_db->path());
    setWindowTitle(QStringLiteral("%1 — JellyPass").arg(QFileInfo(m_db->path()).fileName()));
    applyJellyfinConfig();
    m_search->clear();
    refreshGroups();
    m_pages->setCurrentWidget(m_databasePage);
    m_idleTimer.start();
    updateActions();

    if (!m_db->upgradeBackup().isEmpty())
        QMessageBox::information(
            this, tr("Base convertie au nouveau format"),
            tr("La base utilisait un ancien format de chiffrement. Elle est maintenant chiffrée par une "
               "<b>cascade triple</b> (XChaCha20-Poly1305, AES-256 et Serpent-256), avec une nouvelle clé "
               "dérivée du même mot de passe maître (Argon2id renforcé).<br><br>"
               "Le fichier d'origine a été conservé, toujours chiffré :<br><code>%1</code><br><br>"
               "Vous pouvez le supprimer une fois la base vérifiée.")
                .arg(m_db->upgradeBackup().toHtmlEscaped()));
}

// Verrouillage demandé par le système (veille, session verrouillée) : immédiat, ou dès la fermeture
// de la boîte de dialogue ouverte (son code utilise encore la base).
void MainWindow::lockNow()
{
    if (!m_db)
        return;
    if (QApplication::activeModalWidget()) {
        QTimer::singleShot(500, this, &MainWindow::lockNow);
        return;
    }
    lockDatabase();
}

void MainWindow::lockDatabase()
{
    if (!m_db)
        return;
    m_idleTimer.stop();
    if (m_embedded)
        m_embedded->done(QDialog::Rejected); // fenêtre intégrée ouverte : annulée (l'appelant voit m_db vide)
    m_db.reset();
    AttachmentFiles::cleanup(); // pièces jointes ouvertes : copies déchiffrées supprimées
    applyJellyfinConfig();
    m_entryTable->setRowCount(0);
    m_jellyfinTable->setRowCount(0);
    m_tree->clear();
    m_details->clear();
    m_detailsPanel->hide();
    m_detailsClosedFor = QUuid();
    m_search->clear();
    setWindowTitle(QStringLiteral("JellyPass"));
    showUnlock(m_pendingPath);
}

void MainWindow::changeMasterPassword()
{
    if (!m_db)
        return;
    MasterPasswordDialog dlg(tr("Nouveau mot de passe maître"), this);
    if (execEmbedded(dlg) != QDialog::Accepted || !m_db)
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString error;
    const bool ok = m_db->changeMasterPassword(dlg.password(), &error);
    QApplication::restoreOverrideCursor();
    if (ok)
        statusBar()->showMessage(tr("Mot de passe maître modifié."), 4000);
    else
        QMessageBox::critical(this, tr("Erreur"), error);
}

bool MainWindow::persist(const DatabaseData& data, QString* error)
{
    if (!m_db)
        return false;
    QString reason;
    if (!m_db->saveChanges(data, &reason)) {
        if (error)
            *error = reason;
        else
            QMessageBox::critical(this, tr("Erreur d'enregistrement"), reason);
        return false;
    }
    statusBar()->showMessage(tr("Base enregistrée."), 2000);
    return true;
}

// Groupe cible valide pour un dépôt : un vrai groupe (ni la racine
// « Mots de passe », ni Jellyfin) différent du groupe actuel de l'entrée.
QTreeWidgetItem* MainWindow::dropTarget(const QPoint& pos, const QMimeData* mime) const
{
    if (!m_db || !mime || !mime->hasFormat(EntryMimeType))
        return nullptr;
    QTreeWidgetItem* item = m_tree->itemAt(pos);
    if (!item || item->data(0, KindRole).toInt() != GroupNode)
        return nullptr;
    const auto* entry = m_db->findEntry(QUuid::fromString(QString::fromLatin1(mime->data(EntryMimeType))));
    if (!entry || entry->groupId == item->data(0, GroupIdRole).toUuid())
        return nullptr;
    return item;
}

void MainWindow::setDropHighlight(QTreeWidgetItem* item)
{
    if (m_dropHighlight == item)
        return;
    // L'arbre est reconstruit régulièrement : on ne touche l'ancien élément que s'il existe encore.
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if (*it == m_dropHighlight)
            m_dropHighlight->setBackground(0, QBrush());
    m_dropHighlight = item;
    if (item) {
        QColor c = palette().color(QPalette::Highlight);
        c.setAlpha(90);
        item->setBackground(0, c);
    }
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (m_tree && watched == m_tree->viewport()) {
        switch (event->type()) {
        case QEvent::DragEnter: {
            auto* e = static_cast<QDragEnterEvent*>(event);
            if (m_db && e->mimeData()->hasFormat(EntryMimeType))
                e->acceptProposedAction(); // la validité de la cible est vérifiée au survol
            else
                e->ignore();
            return true;
        }
        case QEvent::DragMove: {
            auto* e = static_cast<QDragMoveEvent*>(event);
            QTreeWidgetItem* target = dropTarget(e->position().toPoint(), e->mimeData());
            setDropHighlight(target);
            if (target) {
                e->setDropAction(Qt::MoveAction);
                e->accept();
            } else {
                e->ignore(); // curseur « interdit » sur Jellyfin, la racine ou le groupe actuel
            }
            return true;
        }
        case QEvent::DragLeave:
            setDropHighlight(nullptr);
            return true;
        case QEvent::Drop: {
            auto* e = static_cast<QDropEvent*>(event);
            QTreeWidgetItem* target = dropTarget(e->position().toPoint(), e->mimeData());
            setDropHighlight(nullptr);
            if (!target) {
                e->ignore();
                return true;
            }
            const QUuid entryId = QUuid::fromString(QString::fromLatin1(e->mimeData()->data(EntryMimeType)));
            const QUuid groupId = target->data(0, GroupIdRole).toUuid();
            e->setDropAction(Qt::MoveAction);
            e->accept();
            // Différé : on ne reconstruit pas l'arbre pendant le traitement de l'événement de dépôt.
            QTimer::singleShot(0, this, [this, entryId, groupId] { moveEntryToGroup(entryId, groupId); });
            return true;
        }
        default:
            break;
        }
    }

    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove:
    case QEvent::Wheel:
        if (m_db)
            m_idleTimer.start();
        break;
    default:
        break;
    }
    return QMainWindow::eventFilter(watched, event);
}

// Icône de la zone de notification : clic pour afficher ou cacher la fenêtre, menu pour verrouiller
// ou quitter. Elle n'est visible que si « Rester dans la zone de notification » est coché.
void MainWindow::setupTray()
{
    m_tray = new QSystemTrayIcon(QApplication::windowIcon(), this);
    m_tray->setToolTip(QStringLiteral("JellyPass"));
    auto* menu = new QMenu(this);
    QAction* toggle = menu->addAction(tr("Afficher ou cacher JellyPass"));
    connect(toggle, &QAction::triggered, this, [this] {
        if (isVisible() && !isMinimized())
            hide();
        else
            showWindow();
    });
    menu->addAction(m_actLock);
    menu->addSeparator();
    menu->addAction(m_actQuit);
    m_tray->setContextMenu(menu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [toggle](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            toggle->trigger();
    });
    m_tray->setVisible(m_actCloseToTray->isChecked());

    // Fin de session (déconnexion, extinction) : la fermeture doit vraiment quitter.
    connect(qApp, &QGuiApplication::commitDataRequest, this, [this] { m_quitting = true; });
}

void MainWindow::showWindow()
{
    if (isMinimized())
        showNormal();
    show();
    raise();
    activateWindow();
}

void MainWindow::activateFromOtherInstance(const QString& path)
{
    showWindow();
    if (path.isEmpty())
        return;
    const QString absolute = QFileInfo(path).absoluteFilePath();
    if (!m_db || QFileInfo(m_db->path()).absoluteFilePath() != absolute)
        openPath(absolute);
}

void MainWindow::quitApplication()
{
    m_quitting = true;
    close();
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    QSettings().setValue("window/geometry", saveGeometry());

    // Fermeture de la fenêtre : elle est cachée dans la zone de notification (si l'option est cochée
    // et qu'une zone de notification existe), la base reste dans l'état où elle est ; le
    // verrouillage par inactivité continue de s'appliquer.
    if (!m_quitting && m_actCloseToTray->isChecked() && m_tray && m_tray->isVisible()
        && QSystemTrayIcon::isSystemTrayAvailable()) {
        event->ignore();
        hide();
        if (!QSettings().value("ui/trayHintShown", false).toBool()) { // expliqué une seule fois
            QSettings().setValue("ui/trayHintShown", true);
            m_tray->showMessage(QStringLiteral("JellyPass"),
                                tr("JellyPass reste ouvert dans la zone de notification. Pour le quitter : menu Base → "
                                   "Quitter, ou clic droit sur l'icône. Réglage : Affichage → Rester dans la zone de "
                                   "notification à la fermeture."),
                                QApplication::windowIcon(), 10000);
        }
        return;
    }

    if (m_embedded)
        m_embedded->reject();
    event->accept();
    // La fermeture de la dernière fenêtre ne quitte plus toute seule (voir main.cpp).
    QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection);
}

// ---------------------------------------------------------------------------
// Affichage
// ---------------------------------------------------------------------------

bool MainWindow::isJellyfinView() const
{
    const auto* item = m_tree->currentItem();
    return item && item->data(0, KindRole).toInt() == JellyfinNode;
}

QUuid MainWindow::currentGroupId() const
{
    const auto* item = m_tree->currentItem();
    if (item && item->data(0, KindRole).toInt() == GroupNode)
        return item->data(0, GroupIdRole).toUuid();
    return {};
}

bool MainWindow::isSearching() const
{
    return m_search && !SearchQuery(m_search->text()).isEmpty();
}

// Pendant une recherche, les résultats (entrées de tous les groupes + utilisateurs
// Jellyfin) s'affichent dans la table des entrées.
QTableWidget* MainWindow::currentTable() const
{
    return (!isSearching() && isJellyfinView()) ? m_jellyfinTable : m_entryTable;
}

bool MainWindow::selectedIsUser() const
{
    const QTableWidget* table = currentTable();
    if (table == m_jellyfinTable)
        return true;
    const auto rows = table->selectionModel()->selectedRows();
    if (rows.isEmpty())
        return false;
    const auto* item = table->item(rows.first().row(), 0);
    return item && item->data(UserRowRole).toBool();
}

int MainWindow::execEmbedded(QDialog& dlg, const std::function<void(DatabaseData&)>& edit)
{
    if (m_embedded) // une seule page à la fois
        return QDialog::Rejected;

    QWidget* const previous = m_pages->currentWidget();
    QWidget* const dlgParent = dlg.parentWidget();
    const Qt::WindowFlags dlgFlags = dlg.windowFlags();

    // Page : titre de la fenêtre en grand, trait, puis son contenu.
    auto* page = new QWidget(m_pages);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 12, 16, 12);
    auto* title = new QLabel(dlg.windowTitle(), page);
    title->setObjectName(QStringLiteral("PageTitle")); // grand et gras (feuille de style du thème)
    auto* line = new QFrame(page);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    layout->addWidget(title);
    layout->addWidget(line);
    dlg.setParent(page, Qt::Widget);
    dlg.setMinimumSize(0, 0);
    dlg.setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    // Fenêtre sans zone extensible (mot de passe maître, groupe…) : hauteur naturelle, en haut,
    // plutôt qu'étirée sur toute la page.
    if (dlg.layout() && !(dlg.layout()->expandingDirections() & Qt::Vertical)) {
        layout->addWidget(&dlg);
        layout->addStretch(1);
    } else {
        layout->addWidget(&dlg, 1);
    }
    m_pages->addWidget(page);
    m_pages->setCurrentWidget(page);
    dlg.show();

    // Pendant l'édition, menus et barre d'outils sont inactifs (comme KeePassXC).
    menuBar()->setEnabled(false);
    m_toolbar->setEnabled(false);
    m_embedded = &dlg;

    QEventLoop loop;
    connect(&dlg, &QDialog::finished, &loop, &QEventLoop::exit);
    const quint64 session = m_session;
    QLabel* saveError = nullptr;
    int result;
    for (;;) {
        result = loop.exec(QEventLoop::DialogExec);
        if (!edit || result != QDialog::Accepted)
            break;
        if (!m_db || session != m_session) {
            result = QDialog::Rejected;
            break;
        }
        DatabaseData draft = *m_db;
        edit(draft);
        QString error;
        if (persist(draft, &error))
            break;

        if (!saveError) {
            saveError = new QLabel(page);
            saveError->setTextFormat(Qt::PlainText);
            saveError->setWordWrap(true);
            layout->insertWidget(2, saveError);
            auto* buttons = dlg.findChild<QDialogButtonBox*>(QString(), Qt::FindDirectChildrenOnly);
            if (auto* ok = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr)
                ok->setText(tr("Réessayer"));
        }
        saveError->setText(tr("Modifications non enregistrées. %1").arg(error));
        dlg.show();
    }

    m_embedded = nullptr;
    menuBar()->setEnabled(true);
    m_toolbar->setEnabled(true);
    // Retour à la page précédente, sauf si la base a été verrouillée entre-temps.
    if (m_pages->currentWidget() == page)
        m_pages->setCurrentWidget(previous);
    // La fenêtre appartient à l'appelant : elle est retirée de la page avant sa suppression.
    layout->removeWidget(&dlg);
    dlg.hide();
    dlg.setParent(dlgParent, dlgFlags);
    m_pages->removeWidget(page);
    page->deleteLater();
    return result;
}

// Mot de passe tel qu'affiché : en clair, ou masqué selon « Affichage → Masquer les mots de passe ».
QString MainWindow::shownPassword(const QString& password) const
{
    if (password.isEmpty() || !m_actHidePasswords->isChecked())
        return password;
    return QStringLiteral("••••••••");
}

QUuid MainWindow::selectedId() const
{
    const QTableWidget* table = currentTable();
    const auto rows = table->selectionModel()->selectedRows();
    if (rows.isEmpty())
        return {};
    const auto* item = table->item(rows.first().row(), 0);
    return item ? item->data(IdRole).toUuid() : QUuid();
}

void MainWindow::selectId(const QUuid& id)
{
    QTableWidget* table = currentTable();
    for (int r = 0; r < table->rowCount(); ++r) {
        if (table->item(r, 0)->data(IdRole).toUuid() == id) {
            table->selectRow(r);
            table->scrollToItem(table->item(r, 0));
            return;
        }
    }
}

void MainWindow::refreshGroups()
{
    if (!m_db)
        return;

    int prevKind = AllEntriesNode;
    QUuid prevGroup;
    if (const auto* cur = m_tree->currentItem()) {
        prevKind = cur->data(0, KindRole).toInt();
        prevGroup = cur->data(0, GroupIdRole).toUuid();
    }

    const QSignalBlocker blocker(m_tree);
    m_dropHighlight = nullptr; // les éléments vont être détruits
    m_tree->clear();

    auto* root = new QTreeWidgetItem(m_tree, {tr("Mots de passe")});
    root->setIcon(0, QIcon::fromTheme(QStringLiteral("dialog-password")));
    root->setData(0, KindRole, AllEntriesNode);

    QTreeWidgetItem* toSelect = root;
    QList<Group> groups = m_db->groups;
    std::stable_sort(groups.begin(), groups.end(),
              [this](const Group& a, const Group& b) {
                  const bool binA = m_db->isRecycleBin(a.id), binB = m_db->isRecycleBin(b.id);
                  if (binA != binB)
                      return binB; // corbeille toujours en dernier
                  return QString::localeAwareCompare(a.name, b.name) < 0;
              });
    for (const auto& g : groups) {
        const auto count = std::count_if(m_db->entries.cbegin(), m_db->entries.cend(),
                                         [&g](const PasswordEntry& e) { return e.groupId == g.id; });
        auto* item = new QTreeWidgetItem(root, {QStringLiteral("%1 (%2)").arg(g.name).arg(count)});
        item->setIcon(0, GroupDialog::iconFor(g));
        item->setData(0, KindRole, GroupNode);
        item->setData(0, GroupIdRole, g.id);
        if (prevKind == GroupNode && g.id == prevGroup)
            toSelect = item;
    }

    auto* jf = new QTreeWidgetItem(m_tree, {tr("Jellyfin (%1)").arg(m_db->jellyfinUsers.size())});
    jf->setIcon(0, GroupIcons::icon(QStringLiteral("jellyfin")));
    jf->setData(0, KindRole, JellyfinNode);
    if (prevKind == JellyfinNode)
        toSelect = jf;

    m_tree->expandAll();
    m_tree->setCurrentItem(toSelect);
    refreshTable();
}

QString MainWindow::libraryNames(const JellyfinUser& u) const
{
    if (u.allLibraries)
        return tr("Toutes");
    QStringList names;
    int obsolete = 0;
    for (const auto& id : u.libraryIds) {
        // Un identifiant inconnu désigne une médiathèque supprimée ou recréée sur le
        // serveur : Jellyfin le laisse dans la politique, on ne l'affiche pas.
        if (const auto it = m_db->jellyfin.libraries.constFind(id); it != m_db->jellyfin.libraries.cend())
            names << it.value();
        else
            ++obsolete;
    }
    names.sort(Qt::CaseInsensitive);
    QString text = names.isEmpty() ? tr("Aucune") : names.join(QStringLiteral(", "));
    if (obsolete > 0)
        text += tr(" (+%n obsolète(s), F5 pour nettoyer)", nullptr, obsolete);
    return text;
}

void MainWindow::refreshTable()
{
    if (!m_db) {
        updateActions();
        return;
    }
    const QUuid previous = selectedId();
    const SearchQuery query(m_search->text());
    const bool searching = !query.isEmpty();

    m_views->setCurrentWidget(currentTable());
    m_entryTable->setColumnHidden(GroupColumn, !searching);
    m_searchBanner->setVisible(searching);

    if (!searching && isJellyfinView()) {
        QTableWidget* t = m_jellyfinTable;
        t->setSortingEnabled(false);
        t->setRowCount(0);
        for (const auto& u : m_db->jellyfinUsers) {
            if (!query.matches(u))
                continue;
            const int r = t->rowCount();
            t->insertRow(r);
            auto* first = cell(u.username);
            first->setData(IdRole, u.id);
            first->setIcon(u.attachments.isEmpty() ? JellyfinUserDialog::iconFor(u)
                                                   : withAttachmentBadge(JellyfinUserDialog::iconFor(u)));
            if (!u.attachments.isEmpty())
                first->setToolTip(tr("%n pièce(s) jointe(s)", nullptr, static_cast<int>(u.attachments.size())));
            t->setItem(r, 0, first);
            t->setItem(r, 1, cell(shownPassword(u.password)));
            t->setItem(r, 2, cell(u.realName));
            t->setItem(r, 3, cell(u.email));
            t->setItem(r, 4, cell(libraryNames(u)));
            auto* srv = cell(u.serverId.isEmpty() ? tr("Local uniquement") : tr("Lié"));
            srv->setIcon(QIcon::fromTheme(u.serverId.isEmpty() ? QStringLiteral("network-disconnect")
                                                               : QStringLiteral("network-connect")));
            t->setItem(r, 5, srv);
        }
        t->setSortingEnabled(true);
        t->resizeColumnsToContents(); // colonnes ajustées au contenu (toujours redimensionnables)
    } else {
        const QUuid group = currentGroupId();
        QTableWidget* t = m_entryTable;
        t->setSortingEnabled(false);
        t->setRowCount(0);
        for (const auto& e : m_db->entries) {
            // Sans recherche : le groupe sélectionné. Avec recherche : tous les groupes (comme KeePassXC).
            if (!searching && !group.isNull() && e.groupId != group)
                continue;
            // La corbeille n'apparaît que lorsqu'elle est sélectionnée (ni dans « Mots de passe » ni dans la recherche).
            if (m_db->isRecycleBin(e.groupId) && (searching || group.isNull()))
                continue;
            const Group* g = m_db->findGroup(e.groupId);
            if (searching && !query.matches(e, g ? g->name : QString()))
                continue;
            const int r = t->rowCount();
            t->insertRow(r);
            auto* first = cell(e.title);
            first->setData(IdRole, e.id);
            if (e.attachments.isEmpty()) {
                first->setIcon(EntryDialog::iconFor(e));
            } else {
                first->setIcon(withAttachmentBadge(EntryDialog::iconFor(e)));
                first->setToolTip(tr("%n pièce(s) jointe(s)", nullptr, static_cast<int>(e.attachments.size())));
            }
            t->setItem(r, 0, first);
            t->setItem(r, 1, cell(e.username));
            t->setItem(r, 2, cell(shownPassword(e.password)));
            t->setItem(r, 3, cell(e.url));
            auto* mod = cell(QLocale().toString(e.modified, QLocale::ShortFormat));
            mod->setData(Qt::UserRole + 1, e.modified);
            t->setItem(r, 4, mod);
            auto* groupCell = cell(g ? g->name : QString());
            if (g)
                groupCell->setIcon(GroupDialog::iconFor(*g));
            t->setItem(r, GroupColumn, groupCell);
        }

        // Pendant une recherche, les utilisateurs Jellyfin correspondants sont aussi listés.
        if (searching) {
            const QIcon jellyfinIcon =
                GroupIcons::icon(QStringLiteral("jellyfin"));
            for (const auto& u : m_db->jellyfinUsers) {
                if (!query.matches(u))
                    continue;
                const int r = t->rowCount();
                t->insertRow(r);
                auto* first = cell(u.realName.isEmpty() ? u.username
                                                        : QStringLiteral("%1 (%2)").arg(u.username, u.realName));
                first->setData(IdRole, u.id);
                first->setData(UserRowRole, true);
                first->setIcon(u.attachments.isEmpty() ? JellyfinUserDialog::iconFor(u)
                                                       : withAttachmentBadge(JellyfinUserDialog::iconFor(u)));
                t->setItem(r, 0, first);
                t->setItem(r, 1, cell(u.username));
                t->setItem(r, 2, cell(shownPassword(u.password)));
                t->setItem(r, 3, cell(u.serverId.isEmpty() ? QString() : m_db->jellyfin.serverUrl));
                auto* mod = cell(QLocale().toString(u.modified, QLocale::ShortFormat));
                mod->setData(Qt::UserRole + 1, u.modified);
                t->setItem(r, 4, mod);
                auto* groupCell = cell(QStringLiteral("Jellyfin"));
                groupCell->setIcon(jellyfinIcon);
                t->setItem(r, GroupColumn, groupCell);
            }
        }
        t->setSortingEnabled(true);
        t->resizeColumnsToContents();
    }

    if (searching)
        m_searchBanner->setText(tr("Résultats de recherche (%1)").arg(m_entryTable->rowCount()));
    if (!previous.isNull())
        selectId(previous);
    updateDetails();
    updateActions();
}

void MainWindow::updateDetails()
{
    const QUuid id = m_db ? selectedId() : QUuid();
    // Rien de sélectionné, ou panneau fermé à la main pour cette sélection : on le cache.
    // (La fermeture manuelle est mémorisée jusqu'à la sélection d'une autre entrée, même si
    // la liste est reconstruite entre-temps.)
    if (id.isNull() || id == m_detailsClosedFor) {
        m_detailsPanel->hide();
        m_details->clear();
        return;
    }
    m_detailsClosedFor = QUuid(); // nouvelle sélection : le panneau réapparaît
    QString html;
    QIcon icon;
    QString path;
    if (selectedIsUser()) {
        if (const auto* u = m_db->findJellyfinUser(id)) {
            icon = JellyfinUserDialog::iconFor(*u);
            path = QStringLiteral("Jellyfin / <b>%1</b>").arg(u->username.toHtmlEscaped());
            html += QStringLiteral("<table>");
            html += row(tr("Nom réel"), u->realName.toHtmlEscaped());
            html += row(tr("E-mail"), u->email.isEmpty() ? QString()
                                                         : QStringLiteral("<a href='mailto:%1'>%1</a>")
                                                               .arg(u->email.toHtmlEscaped()));
            html += row(tr("Mot de passe"), u->password.isEmpty() ? tr("<i>(aucun / inconnu)</i>")
                                                                  : shownPassword(u->password).toHtmlEscaped());
            html += row(tr("Médiathèques"), libraryNames(*u).toHtmlEscaped());
            html += row(tr("Serveur"), u->serverId.isEmpty() ? tr("Non lié")
                                                             : tr("Lié (id <code>%1</code>)").arg(u->serverId));
            html += row(tr("Notes"), u->notes.toHtmlEscaped().replace('\n', "<br>"));
            html += attachmentsRow(u->attachments);
            html += QStringLiteral("</table>");
        }
    } else if (const auto* e = m_db->findEntry(id)) {
        icon = EntryDialog::iconFor(*e);
        const Group* g = m_db->findGroup(e->groupId);
        path = QStringLiteral("%1 / <b>%2</b>").arg((g ? g->name : QString()).toHtmlEscaped(), e->title.toHtmlEscaped());
        html += QStringLiteral("<table>");
        html += row(tr("Identifiant"), e->username.toHtmlEscaped());
        html += row(tr("Mot de passe"), shownPassword(e->password).toHtmlEscaped());
        const QUrl url = QUrl::fromUserInput(e->url);
        html += row(tr("URL"), e->url.isEmpty() ? QString()
                                                : QStringLiteral("<a href='%1'>%2</a>")
                                                      .arg(url.toString().toHtmlEscaped(), e->url.toHtmlEscaped()));
        html += row(tr("Notes"), e->notes.toHtmlEscaped().replace('\n', "<br>"));
        html += attachmentsRow(e->attachments);
        html += row(tr("Créé"), QLocale().toString(e->created, QLocale::ShortFormat));
        html += row(tr("Modifié"), QLocale().toString(e->modified, QLocale::ShortFormat));
        html += QStringLiteral("</table>");
    }
    m_detailsIcon->setPixmap(icon.pixmap(22, 22));
    m_detailsTitle->setText(path);
    m_details->setHtml(html);
    m_detailsPanel->setVisible(!html.isEmpty());
}

void MainWindow::updateActions()
{
    const bool open = m_db != nullptr;
    const bool selected = open && !selectedId().isNull();
    const bool jf = open && !isSearching() && isJellyfinView(); // vue Jellyfin (hors recherche)
    const bool userSelected = selected && selectedIsUser();
    const bool group = open && !currentGroupId().isNull();

    m_actLock->setEnabled(open);
    m_actChangePassword->setEnabled(open);
    m_actAdd->setEnabled(open);
    m_actEdit->setEnabled(selected);
    m_actDelete->setEnabled(selected);
    m_actCopyUser->setEnabled(selected);
    m_actCopyPassword->setEnabled(selected);
    m_actOpenUrl->setEnabled(selected && !userSelected);
    m_actAddGroup->setEnabled(open);
    const bool bin = open && isRecycleBinSelected();
    m_actEditGroup->setEnabled(group && !bin);
    m_actDeleteGroup->setEnabled(group && !bin && regularGroupCount() > 1);
    m_actEmptyBin->setEnabled(open && m_db->recycleBin(false) != nullptr);
    // Libellé de « Supprimer » selon la sélection.
    if (userSelected)
        m_actDelete->setText(tr("&Supprimer"));
    else if (const auto* e = selected ? m_db->findEntry(selectedId()) : nullptr; e && m_db->isRecycleBin(e->groupId))
        m_actDelete->setText(tr("&Supprimer définitivement"));
    else
        m_actDelete->setText(tr("Envoyer à la &corbeille"));
    m_actJellyfinSettings->setEnabled(open);
    m_actJellyfinSync->setEnabled(open && !m_syncInProgress);
    m_actJellyfinAdd->setEnabled(open);
    m_search->setEnabled(open);
    m_actAdd->setText(jf ? tr("&Ajouter un utilisateur") : tr("&Ajouter une entrée"));
}

// ---------------------------------------------------------------------------
// Entrées
// ---------------------------------------------------------------------------

void MainWindow::addItem()
{
    if (!isSearching() && isJellyfinView())
        addJellyfinUser();
    else
        addEntry();
}

void MainWindow::editItem()
{
    const QUuid id = selectedId();
    if (id.isNull())
        return;
    if (selectedIsUser())
        editJellyfinUser(id);
    else
        editEntry(id);
}

void MainWindow::deleteItem()
{
    const QUuid id = selectedId();
    if (id.isNull() || !m_db)
        return;
    if (selectedIsUser()) {
        deleteJellyfinUser(id);
        return;
    }
    PasswordEntry* e = m_db->findEntry(id);
    if (!e)
        return;
    const QString title = e->title;
    const quint64 session = m_session;
    if (m_db->isRecycleBin(e->groupId)) {
        // Déjà dans la corbeille : suppression définitive.
        if (QMessageBox::question(this, tr("Supprimer définitivement"),
                                  tr("Supprimer définitivement l'entrée « %1 » ? Cette action est irréversible.").arg(title))
            != QMessageBox::Yes || session != m_session)
            return;
        DatabaseData draft = *m_db;
        draft.entries.removeIf([&id](const PasswordEntry& x) { return x.id == id; });
        if (persist(draft))
            statusBar()->showMessage(tr("« %1 » supprimée définitivement.").arg(title), 4000);
    } else {
        // Envoi à la corbeille (réversible : glisser l'entrée vers un groupe pour la restaurer).
        DatabaseData draft = *m_db;
        auto* entry = draft.findEntry(id);
        entry->groupId = draft.recycleBin(true)->id;
        entry->modified = QDateTime::currentDateTime();
        if (persist(draft))
            statusBar()->showMessage(tr("« %1 » envoyée à la corbeille.").arg(title), 4000);
    }
    refreshGroups();
}

void MainWindow::moveEntryToGroup(const QUuid& entryId, const QUuid& groupId)
{
    if (!m_db)
        return;
    DatabaseData draft = *m_db;
    PasswordEntry* entry = draft.findEntry(entryId);
    const Group* group = draft.findGroup(groupId);
    if (!entry || !group || entry->groupId == groupId)
        return;
    entry->groupId = groupId;
    entry->modified = QDateTime::currentDateTime();
    const QString title = entry->title;
    const QString groupName = group->name;
    if (persist(draft))
        statusBar()->showMessage(tr("« %1 » déplacé dans « %2 ».").arg(title, groupName), 4000);
    refreshGroups();
}

void MainWindow::addEntry()
{
    if (!m_db)
        return;
    PasswordEntry e;
    e.id = QUuid::createUuid();
    e.groupId = (currentGroupId().isNull() || m_db->isRecycleBin(currentGroupId())) ? selectableGroups({}).first().id
                                                                                     : currentGroupId();
    e.created = e.modified = QDateTime::currentDateTime();

    EntryDialog dlg(e, selectableGroups(e.groupId), true, this);
    if (execEmbedded(dlg, [&](DatabaseData& draft) { draft.entries.append(dlg.entry()); }) != QDialog::Accepted)
        return;
    refreshGroups();
    selectId(e.id);
}

void MainWindow::editEntry(const QUuid& id)
{
    const auto* e = m_db ? m_db->findEntry(id) : nullptr;
    if (!e)
        return;
    EntryDialog dlg(*e, selectableGroups(e->groupId), false, this);
    if (execEmbedded(dlg, [&](DatabaseData& draft) {
            if (auto* target = draft.findEntry(id))
                *target = dlg.entry();
        }) == QDialog::Accepted) {
        refreshGroups();
        selectId(id);
    }
}

void MainWindow::addJellyfinUser()
{
    if (!m_db)
        return;
    // Bascule sur la vue Jellyfin si on n'y est pas déjà.
    if (!isJellyfinView()) {
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
            if (m_tree->topLevelItem(i)->data(0, KindRole).toInt() == JellyfinNode)
                m_tree->setCurrentItem(m_tree->topLevelItem(i));
    }

    JellyfinUser u;
    u.id = QUuid::createUuid();
    u.allLibraries = false;
    u.created = u.modified = QDateTime::currentDateTime();

    JellyfinUserDialog dlg(m_jellyfin, m_seerr, m_db->jellyfin.libraries, u, true, this);
    if (execEmbedded(dlg, [&](DatabaseData& draft) {
            rememberLibraries(draft, dlg.fetchedLibraries());
            draft.jellyfinUsers.append(dlg.user());
        }) != QDialog::Accepted)
        return;
    refreshGroups();
    selectId(u.id);
}

void MainWindow::editJellyfinUser(const QUuid& id)
{
    const auto* u = m_db ? m_db->findJellyfinUser(id) : nullptr;
    if (!u)
        return;
    JellyfinUserDialog dlg(m_jellyfin, m_seerr, m_db->jellyfin.libraries, *u, false, this);
    if (execEmbedded(dlg, [&](DatabaseData& draft) {
            rememberLibraries(draft, dlg.fetchedLibraries());
            if (auto* target = draft.findJellyfinUser(id))
                *target = dlg.user();
        }) == QDialog::Accepted) {
        refreshTable();
        selectId(id);
    }
}

void MainWindow::deleteJellyfinUser(const QUuid& id)
{
    const auto* u = m_db->findJellyfinUser(id);
    if (!u)
        return;
    const QString name = u->username;
    const QString serverId = u->serverId;

    const quint64 session = m_session;
    auto removeLocal = [this, id, session] {
        if (!m_db || session != m_session) return false;
        DatabaseData draft = *m_db;
        draft.jellyfinUsers.removeIf([&id](const JellyfinUser& x) { return x.id == id; });
        if (!persist(draft)) return false;
        refreshGroups();
        return true;
    };

    if (serverId.isEmpty() || !m_jellyfin->isConfigured()) {
        if (QMessageBox::question(this, tr("Supprimer"), tr("Supprimer « %1 » de la base ?").arg(name))
            == QMessageBox::Yes)
            removeLocal();
        return;
    }

    QMessageBox box(QMessageBox::Question, tr("Supprimer l'utilisateur Jellyfin"),
                    tr("Supprimer « %1 » ?").arg(name), QMessageBox::NoButton, this);
    box.setInformativeText(m_seerr->isConfigured()
                               ? tr("Ce compte est lié au serveur Jellyfin. Supprimer aussi le compte sur Jellyfin "
                                    "(historique de lecture perdu) et sur Jellyseerr (ses demandes seront "
                                    "supprimées) ?")
                               : tr("Ce compte est lié au serveur Jellyfin. Supprimer aussi le compte sur le serveur "
                                    "(son historique de lecture sera perdu) ?"));
    auto* both = box.addButton(m_seerr->isConfigured() ? tr("Supprimer aussi sur Jellyfin et Jellyseerr")
                                                       : tr("Supprimer aussi sur le serveur"),
                               QMessageBox::DestructiveRole);
    auto* local = box.addButton(tr("Seulement dans la base"), QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (session != m_session) return;

    if (box.clickedButton() == local) {
        removeLocal();
    } else if (box.clickedButton() == both) {
        statusBar()->showMessage(tr("Suppression de « %1 » sur le serveur…").arg(name));
        QPointer<MainWindow> self(this);
        m_jellyfin->deleteUser(serverId, [this, self, name, serverId, removeLocal](bool ok, const QJsonDocument& doc,
                                                                                   const QString& err) {
            if (!self) return;
            const int status = doc.object().value("status").toInt();
            if (ok || status == 404) { // 404 : déjà supprimé côté serveur
                if (!m_seerr->isConfigured()) {
                    if (!removeLocal()) return;
                    statusBar()->showMessage(tr("« %1 » supprimé du serveur et de la base.").arg(name), 4000);
                    return;
                }
                statusBar()->showMessage(tr("Suppression de « %1 » dans Jellyseerr…").arg(name));
                m_seerr->deleteByJellyfinId(serverId, [this, self, name, removeLocal](bool ok, const QJsonDocument&,
                                                                                      const QString& err) {
                    if (!self) return;
                    // Le compte Jellyfin n'existe plus : on retire l'entrée quoi qu'il arrive.
                    if (!removeLocal()) return;
                    if (ok) {
                        statusBar()->showMessage(
                            tr("« %1 » supprimé de Jellyfin, de Jellyseerr et de la base.").arg(name), 4000);
                    } else {
                        statusBar()->clearMessage();
                        QMessageBox::warning(this, tr("Jellyseerr"),
                                             tr("« %1 » a été supprimé de Jellyfin et de la base, mais pas de "
                                                "Jellyseerr :\n%2\n\nSupprimez-le à la main dans Jellyseerr "
                                                "(Utilisateurs).").arg(name, err));
                    }
                });
                return;
            }
            statusBar()->clearMessage();
            if (QMessageBox::question(this, tr("Erreur Jellyfin"),
                                      tr("La suppression sur le serveur a échoué :\n%1\n\nSupprimer quand même de "
                                         "la base ?").arg(err))
                == QMessageBox::Yes)
                removeLocal();
        });
    }
}

// ---------------------------------------------------------------------------
// Groupes
// ---------------------------------------------------------------------------

void MainWindow::addGroup()
{
    if (!m_db)
        return;
    Group g{QUuid::createUuid(), {}, QStringLiteral("folder"), {}, {}};
    GroupDialog dlg(g, true, this);
    if (execEmbedded(dlg, [&](DatabaseData& draft) { draft.groups.append(dlg.group()); }) != QDialog::Accepted)
        return;
    refreshGroups();
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->data(0, GroupIdRole).toUuid() == g.id)
            m_tree->setCurrentItem(*it);
}

void MainWindow::editGroup()
{
    const Group* g = m_db ? m_db->findGroup(currentGroupId()) : nullptr;
    if (!g)
        return;
    const QUuid id = g->id;
    GroupDialog dlg(*g, false, this);
    if (execEmbedded(dlg, [&](DatabaseData& draft) {
            if (auto* target = draft.findGroup(id))
                *target = dlg.group();
        }) == QDialog::Accepted)
        refreshGroups();
}

bool MainWindow::isRecycleBinSelected() const
{
    return m_db && m_db->isRecycleBin(currentGroupId());
}

// Nombre de groupes hors corbeille (il doit toujours en rester au moins un).
int MainWindow::regularGroupCount() const
{
    return static_cast<int>(std::count_if(m_db->groups.cbegin(), m_db->groups.cend(),
                                          [this](const Group& g) { return !m_db->isRecycleBin(g.id); }));
}

// Groupes proposés dans la fenêtre d'une entrée : sans la corbeille, sauf si l'entrée y est.
QList<Group> MainWindow::selectableGroups(const QUuid& current) const
{
    QList<Group> list;
    for (const auto& g : m_db->groups)
        if (!m_db->isRecycleBin(g.id) || g.id == current)
            list << g;
    return list;
}

void MainWindow::emptyRecycleBin()
{
    const Group* bin = m_db ? m_db->recycleBin(false) : nullptr;
    if (!bin)
        return;
    const quint64 session = m_session;
    const QUuid binId = bin->id;
    const auto count = std::count_if(m_db->entries.cbegin(), m_db->entries.cend(),
                                     [&binId](const PasswordEntry& e) { return e.groupId == binId; });
    if (count == 0) {
        statusBar()->showMessage(tr("La corbeille est déjà vide."), 3000);
        return;
    }
    if (QMessageBox::question(this, tr("Vider la corbeille"),
                              tr("Supprimer définitivement le contenu de la corbeille (%n entrée(s)) ? Cette action est "
                                 "irréversible.", nullptr, static_cast<int>(count)))
        != QMessageBox::Yes
        || session != m_session)
        return;
    DatabaseData draft = *m_db;
    draft.entries.removeIf([&binId](const PasswordEntry& e) { return e.groupId == binId; });
    if (persist(draft))
        statusBar()->showMessage(tr("Corbeille vidée (%n entrée(s) supprimée(s)).", nullptr, static_cast<int>(count)), 4000);
    refreshGroups();
}

void MainWindow::deleteGroup()
{
    const Group* g = m_db ? m_db->findGroup(currentGroupId()) : nullptr;
    if (!g || m_db->isRecycleBin(g->id) || regularGroupCount() <= 1)
        return;
    const QUuid id = g->id;
    const auto count = std::count_if(m_db->entries.cbegin(), m_db->entries.cend(),
                                     [&id](const PasswordEntry& e) { return e.groupId == id; });
    const quint64 session = m_session;
    const QString question = count == 0
        ? tr("Supprimer le groupe « %1 » ?").arg(g->name)
        : tr("Supprimer le groupe « %1 » ? Ses %2 entrée(s) seront envoyées à la corbeille.").arg(g->name).arg(count);
    if (QMessageBox::question(this, tr("Supprimer le groupe"), question) != QMessageBox::Yes || session != m_session)
        return;
    DatabaseData draft = *m_db;
    if (count > 0) {
        const QUuid binId = draft.recycleBin(true)->id;
        for (auto& e : draft.entries)
            if (e.groupId == id)
                e.groupId = binId;
    }
    draft.groups.removeIf([&id](const Group& x) { return x.id == id; });
    if (!persist(draft)) return;
    m_tree->setCurrentItem(m_tree->topLevelItem(0));
    refreshGroups();
}

// ---------------------------------------------------------------------------
// Presse-papiers
// ---------------------------------------------------------------------------

void MainWindow::copyToClipboard(const QString& text, const QString& what)
{
    if (text.isEmpty()) {
        statusBar()->showMessage(tr("%1 vide.").arg(what), 3000);
        return;
    }
    auto* mime = new QMimeData;
    mime->setText(text);
    // Demande aux gestionnaires de presse-papiers (Klipper…) de ne pas l'historiser.
    mime->setData(QStringLiteral("x-kde-passwordManagerHint"), QByteArrayLiteral("secret"));
    QGuiApplication::clipboard()->setMimeData(mime);
    m_clipboardText = text;
    m_clipboardTimer.start(ClipboardClearMs);
    statusBar()->showMessage(tr("%1 copié — effacement dans %2 s.").arg(what).arg(ClipboardClearMs / 1000),
                             ClipboardClearMs);
}

void MainWindow::copyUsername()
{
    if (!m_db) return;
    const QUuid id = selectedId();
    if (selectedIsUser()) {
        if (const auto* u = m_db->findJellyfinUser(id))
            copyToClipboard(u->username, tr("Identifiant"));
    } else if (const auto* e = m_db->findEntry(id)) {
        copyToClipboard(e->username, tr("Identifiant"));
    }
}

void MainWindow::copyPassword()
{
    if (!m_db) return;
    // Ctrl+C dans le champ de recherche doit garder son comportement normal.
    if (m_search->hasFocus() && m_search->hasSelectedText()) {
        m_search->copy();
        return;
    }
    const QUuid id = selectedId();
    if (selectedIsUser()) {
        if (const auto* u = m_db->findJellyfinUser(id))
            copyToClipboard(u->password, tr("Mot de passe"));
    } else if (const auto* e = m_db->findEntry(id)) {
        copyToClipboard(e->password, tr("Mot de passe"));
    }
}

// Générateur utilisable sans base ouverte (création de comptes ailleurs, etc.).
// Fenêtre non modale : on peut la garder ouverte à côté du navigateur.
void MainWindow::openGenerator()
{
    if (!m_generator) {
        m_generator = new PasswordGeneratorDialog(this, PasswordGeneratorDialog::Mode::Standalone);
        m_generator->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_generator, &QDialog::accepted, this, [this] {
            statusBar()->showMessage(tr("Mot de passe copié — effacement dans 20 s."), 20000);
        });
    }
    m_generator->show();
    m_generator->raise();
    m_generator->activateWindow();
}

void MainWindow::openUrl()
{
    if (!m_db || selectedIsUser()) return;
    if (const auto* e = m_db->findEntry(selectedId()); e && !e->url.isEmpty())
        QDesktopServices::openUrl(QUrl::fromUserInput(e->url));
}

// ---------------------------------------------------------------------------
// Jellyfin
// ---------------------------------------------------------------------------

void MainWindow::applyJellyfinConfig()
{
    ++m_session;
    m_syncInProgress = false;
    statusBar()->clearMessage();
    if (m_db) {
        m_jellyfin->setServer(m_db->jellyfin.serverUrl, m_db->jellyfin.apiKey);
        m_seerr->setServer(m_db->jellyfin.seerrUrl, m_db->jellyfin.seerrApiKey);
    } else {
        m_jellyfin->setServer({}, {});
        m_seerr->setServer({}, {});
    }
}

void MainWindow::rememberLibraries(DatabaseData& data, const QList<JellyfinClient::Library>& libs)
{
    if (libs.isEmpty())
        return;
    data.jellyfin.libraries.clear();
    for (const auto& l : libs)
        data.jellyfin.libraries.insert(l.id, l.name);
}

void MainWindow::configureJellyfin()
{
    if (!m_db)
        return;
    JellyfinSettingsDialog dlg(m_db->jellyfin, this);
    bool changed = false;
    if (execEmbedded(dlg, [&](DatabaseData& draft) {
            JellyfinConfig updated = dlg.config();
            const auto& current = draft.jellyfin;
            changed = current.serverUrl != updated.serverUrl || current.apiKey != updated.apiKey
                || current.seerrUrl != updated.seerrUrl || current.seerrApiKey != updated.seerrApiKey;
            updated.libraries = current.libraries;
            draft.jellyfin = std::move(updated);
        }) == QDialog::Accepted && changed) {
        applyJellyfinConfig();
        updateActions();
    }
}

// Dernière étape de la synchronisation : récupération des e-mails saisis dans
// Jellyseerr, puis affichage du bilan complet.
void MainWindow::finishSync(const QString& summary, bool warning)
{
    auto show = [this](const QString& text, bool warn) {
        m_syncInProgress = false;
        updateActions();
        statusBar()->clearMessage();
        if (warn)
            QMessageBox::warning(this, tr("Synchronisation Jellyfin"), text);
        else
            QMessageBox::information(this, tr("Synchronisation Jellyfin"), text);
    };

    if (!m_db || !m_seerr->isConfigured()) {
        show(summary, warning);
        return;
    }

    m_actJellyfinSync->setEnabled(false);
    statusBar()->showMessage(tr("Lecture des utilisateurs Jellyseerr…"));
    QPointer<MainWindow> self(this);
    m_seerr->allUsers([this, self, summary, warning, show](bool ok, const QJsonArray& users, const QString& err) {
        if (!self) return;
        if (!m_db) return;
        if (!ok) {
            show(summary + QStringLiteral("\n\n") + tr("Jellyseerr : lecture impossible (%1).").arg(err), true);
            return;
        }

        DatabaseData draft = *m_db;
        int imported = 0, conflicts = 0, matched = 0;
        for (const auto& v : users) {
            const QJsonObject su = v.toObject();
            const QString email = su.value("email").toString().trimmed();
            // Jellyseerr peut mettre le pseudo à la place de l'e-mail : on ne garde que les vraies adresses.
            if (!email.contains(QLatin1Char('@')))
                continue;
            const QString jfId = JellyfinClient::normalizeId(su.value("jellyfinUserId").toString());
            const QString jfName = su.value("jellyfinUsername").toString();

            JellyfinUser* local = nullptr;
            for (auto& u : draft.jellyfinUsers) {
                if ((!jfId.isEmpty() && u.serverId == jfId)
                    || (jfId.isEmpty() && !jfName.isEmpty() && u.username.compare(jfName, Qt::CaseInsensitive) == 0)) {
                    local = &u;
                    break;
                }
            }
            if (!local)
                continue;
            ++matched;

            if (local->email.isEmpty()) {
                local->email = email;
                local->seerrEmail = email; // déjà présent dans Jellyseerr : rien à renvoyer
                local->modified = QDateTime::currentDateTime();
                ++imported;
            } else if (local->email.compare(email, Qt::CaseInsensitive) == 0) {
                local->seerrEmail = email;
            } else {
                ++conflicts; // l'e-mail de la base est conservé
            }
        }

        QString error;
        if (!persist(draft, &error)) {
            show(summary + QStringLiteral("\n\n") + error, true);
            return;
        }
        refreshTable();
        QString text = summary + QStringLiteral("\n\n")
            + tr("Jellyseerr : %1 utilisateur(s) reconnu(s), %2 e-mail(s) importé(s).").arg(matched).arg(imported);
        if (conflicts > 0)
            text += QLatin1Char('\n')
                + tr("%1 e-mail(s) différent(s) entre la base et Jellyseerr : celui de la base est conservé "
                     "(il sera envoyé à Jellyseerr au prochain enregistrement de l'utilisateur).")
                      .arg(conflicts);
        show(text, warning);
    });
}

void MainWindow::syncJellyfin()
{
    if (!m_db || m_syncInProgress)
        return;
    if (!m_jellyfin->isConfigured()) {
        if (QMessageBox::question(this, tr("Jellyfin"),
                                  tr("Le serveur Jellyfin n'est pas configuré. Le configurer maintenant ?"))
            == QMessageBox::Yes)
            configureJellyfin();
        return;
    }

    m_syncInProgress = true;
    m_actJellyfinSync->setEnabled(false);
    statusBar()->showMessage(tr("Synchronisation avec %1…").arg(m_jellyfin->baseUrl()));
    QPointer<MainWindow> self(this);

    m_jellyfin->libraries([this, self](bool ok, const QList<JellyfinClient::Library>& libs, const QString& err) {
        if (!self) return;
        if (!m_db) return;
        if (!ok) {
            m_syncInProgress = false;
            updateActions();
            statusBar()->clearMessage();
            QMessageBox::critical(this, tr("Erreur Jellyfin"), err);
            return;
        }
        QSet<QString> validLibraries;
        for (const auto& l : libs)
            validLibraries.insert(l.id);

        m_jellyfin->users([this, self, validLibraries, libs](bool ok, const QJsonDocument& doc, const QString& err) {
            if (!self) return;
            if (!m_db) return;
            statusBar()->clearMessage();
            if (!ok) {
                m_syncInProgress = false;
                updateActions();
                QMessageBox::critical(this, tr("Erreur Jellyfin"), err);
                return;
            }

            DatabaseData draft = *m_db;
            rememberLibraries(draft, libs);
            int added = 0, updated = 0;
            QSet<QString> onServer;
            for (const auto& v : doc.array()) {
                const QJsonObject o = v.toObject();
                const QString sid = JellyfinClient::normalizeId(o.value("Id").toString());
                const QString name = o.value("Name").toString();
                const QJsonObject policy = o.value("Policy").toObject();
                onServer.insert(sid);

                QStringList folders;
                for (const auto& f : policy.value("EnabledFolders").toArray()) {
                    const QString fid = JellyfinClient::normalizeId(f.toString());
                    // Les médiathèques supprimées sont ignorées (et retirées du serveur plus bas).
                    if (validLibraries.isEmpty() || validLibraries.contains(fid))
                        folders << fid;
                }
                const bool all = policy.value("EnableAllFolders").toBool();

                JellyfinUser* local = nullptr;
                for (auto& u : draft.jellyfinUsers)
                    if (u.serverId == sid) { local = &u; break; }
                if (!local) // liaison d'un utilisateur saisi localement avec le même pseudo
                    for (auto& u : draft.jellyfinUsers)
                        if (u.serverId.isEmpty() && u.username.compare(name, Qt::CaseInsensitive) == 0) {
                            local = &u;
                            break;
                        }

                if (!local) {
                    JellyfinUser u;
                    u.id = QUuid::createUuid();
                    u.serverId = sid;
                    u.username = name;
                    u.allLibraries = all;
                    u.libraryIds = folders;
                    if (policy.value("IsAdministrator").toBool())
                        u.notes = tr("Administrateur du serveur.");
                    u.created = u.modified = QDateTime::currentDateTime();
                    draft.jellyfinUsers.append(u);
                    ++added;
                } else if (local->serverId != sid || local->username != name || local->allLibraries != all
                           || local->libraryIds != folders) {
                    local->serverId = sid;
                    local->username = name;
                    local->allLibraries = all;
                    local->libraryIds = folders;
                    local->modified = QDateTime::currentDateTime();
                    ++updated;
                }
            }

            int orphans = 0;
            for (const auto& u : draft.jellyfinUsers)
                if (!u.serverId.isEmpty() && !onServer.contains(u.serverId))
                    ++orphans;

            QString error;
            if (!persist(draft, &error)) {
                m_syncInProgress = false;
                updateActions();
                QMessageBox::critical(this, tr("Erreur d'enregistrement"), error);
                return;
            }
            refreshGroups();
            QString msg = tr("%1 utilisateur(s) importé(s), %2 mis à jour.").arg(added).arg(updated);
            if (orphans > 0)
                msg += QLatin1Char('\n')
                    + tr("%1 utilisateur(s) de la base n'existent plus sur le serveur.").arg(orphans);

            // Restrictions obligatoires sur tous les comptes non administrateurs.
            struct Pending { QString id; QString name; QJsonObject policy; };
            QList<Pending> pending;
            for (const auto& v : doc.array()) {
                const QJsonObject o = v.toObject();
                QJsonObject policy = o.value("Policy").toObject();
                if (policy.isEmpty() || policy.value("IsAdministrator").toBool())
                    continue;
                // Retire les identifiants de médiathèques qui n'existent plus.
                bool cleaned = false;
                if (!validLibraries.isEmpty()) {
                    QJsonArray kept;
                    for (const auto& f : policy.value("EnabledFolders").toArray()) {
                        if (validLibraries.contains(JellyfinClient::normalizeId(f.toString())))
                            kept.append(f);
                        else
                            cleaned = true;
                    }
                    policy["EnabledFolders"] = kept;
                }
                if (!cleaned && !JellyfinClient::needsMandatoryRestrictions(policy))
                    continue;
                JellyfinClient::applyMandatoryRestrictions(policy);
                pending.append({JellyfinClient::normalizeId(o.value("Id").toString()), o.value("Name").toString(),
                                policy});
            }
            if (pending.isEmpty()) {
                finishSync(msg + QLatin1Char('\n') + tr("Restrictions déjà en place, aucune médiathèque obsolète."),
                           false);
                return;
            }

            // Envoi séquentiel des politiques corrigées.
            m_actJellyfinSync->setEnabled(false);
            auto failures = std::make_shared<QStringList>();
            auto step = std::make_shared<std::function<void(int)>>();
            *step = [this, self, pending, failures, msg, weakStep = std::weak_ptr(step)](int i) {
                if (!self) return;
                if (i >= pending.size()) {
                    updateActions();
                    statusBar()->clearMessage();
                    QString text = msg + QLatin1Char('\n')
                        + tr("Restrictions et nettoyage des médiathèques obsolètes appliqués à %1 compte(s).").arg(pending.size() - failures->size());
                    if (!failures->isEmpty())
                        text += QLatin1Char('\n') + tr("Échecs :") + QLatin1Char('\n') + failures->join('\n');
                    finishSync(text, !failures->isEmpty());
                    return;
                }
                const Pending& p = pending.at(i);
                statusBar()->showMessage(tr("Restrictions : %1 (%2/%3)…").arg(p.name).arg(i + 1).arg(pending.size()));
                m_jellyfin->updatePolicy(p.id, p.policy,
                                         [self, step = weakStep.lock(), failures, i, name = p.name](bool ok, const QJsonDocument&,
                                                                                  const QString& err) {
                                             if (!self || !step) return;
                                             if (!ok)
                                                 failures->append(QStringLiteral("• %1 : %2").arg(name, err));
                                             (*step)(i + 1);
                                         });
            };
            (*step)(0);
        });
    });
}
