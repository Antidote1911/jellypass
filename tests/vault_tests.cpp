#include "AttachmentsWidget.h"
#include "Database.h"
#include "EntryDialog.h"
#include "MainWindow.h"
#include "JellyfinSettingsDialog.h"
#include "PasswordField.h"

#include <QAction>
#include <QApplication>
#include <QDataStream>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

namespace {
const QString password = QStringLiteral("test-coffre");

// Base de test au format courant, avec une dérivation peu coûteuse pour les tests d'interface.
bool createVault(const QString& path, const QString& server = {})
{
    crypto::KdfParams params{1, 1024 * 1024, 1, crypto::randomBytes(crypto::saltSize())};
    SecureKey key;
    if (!crypto::deriveKey(password, params, key))
        return false;
    const QByteArray salt = crypto::randomBytes(crypto::fileSaltSize());
    QByteArray header;
    QDataStream out(&header, QIODevice::WriteOnly);
    out.writeRawData("JPDB", 4);
    out << quint16(3) << quint16(params.parallelism) << params.opsLimit << params.memLimit;
    header += params.salt + salt;
    QJsonObject config{{"serverUrl", server}, {"apiKey", "test"}};
    const auto json = QJsonDocument(QJsonObject{{"jellyfin", config}}).toJson();
    const QByteArray contents = header + crypto::sealCascade(json, header, salt, key);
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

void unlock(MainWindow& window, const QString& path)
{
    window.openPath(path);
    auto* field = window.findChild<PasswordField*>();
    field->setText(password);
    field->returnPressed();
    QVERIFY(window.windowTitle().contains(QFileInfo(path).fileName()));
}

QAction* action(MainWindow& window, const QKeySequence& shortcut)
{
    for (auto* a : window.findChildren<QAction*>())
        if (a->shortcut() == shortcut)
            return a;
    return nullptr;
}

void respond(QTcpSocket* socket, const QByteArray& json)
{
    socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "
                  + QByteArray::number(json.size()) + "\r\n\r\n" + json);
    socket->disconnectFromHost();
}
} // namespace

class VaultTests : public QObject
{
    Q_OBJECT
    QTemporaryDir m_temp;

    void failedSave(bool retry)
    {
        QTemporaryDir dir;
        QDir root(dir.path());
        QVERIFY(root.mkdir("writable"));
        const QString path = root.filePath("writable/test.jpdb");
        QVERIFY(createVault(path));
        QFile attachment(root.filePath("note.txt"));
        QVERIFY(attachment.open(QIODevice::WriteOnly));
        QCOMPARE(attachment.write("note de test"), 12);
        attachment.close();

        MainWindow window;
        window.show();
        unlock(window, path);
        auto* add = action(window, QKeySequence::New);
        QVERIFY(add && add->isEnabled());
        // Un renommage provoque une véritable erreur d'écriture, même sous root.
        QVERIFY(root.rename("writable", "unavailable"));
        QTimer::singleShot(0, &window, [&] {
            auto* form = window.findChild<EntryDialog*>();
            QVERIFY(form);
            auto* title = form->findChild<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly);
            QVERIFY(title);
            title->setText("Première saisie");
            auto* secret = form->findChild<PasswordField*>();
            secret->setText("secret-de-test");
            form->findChild<AttachmentsWidget*>()->addFiles({attachment.fileName()});
            form->accept();
            QTimer::singleShot(0, &window, [&, form, title, secret] {
                QVERIFY(form->isVisible());
                auto* ok = form->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
                QCOMPARE(ok->text(), QStringLiteral("Réessayer"));
                QCOMPARE(title->text(), QStringLiteral("Première saisie"));
                QCOMPARE(secret->text(), QStringLiteral("secret-de-test"));
                QVERIFY(root.rename("unavailable", "writable"));
                QString error;
                auto original = Database::open(path, password, &error);
                QVERIFY2(original, qPrintable(error));
                QVERIFY(original->entries.isEmpty());
                if (retry) {
                    title->setText("Saisie corrigée");
                    ok->click();
                } else {
                    form->reject();
                }
            });
        });
        add->trigger();

        QString error;
        auto saved = Database::open(path, password, &error);
        QVERIFY2(saved, qPrintable(error));
        QCOMPARE(saved->entries.size(), retry ? 1 : 0);
        if (retry) {
            QCOMPARE(saved->entries.first().title, QStringLiteral("Saisie corrigée"));
            QCOMPARE(saved->entries.first().password, QStringLiteral("secret-de-test"));
            const auto& files = saved->entries.first().attachments;
            QCOMPARE(files.size(), 1);
            QCOMPARE(files.first().data, QByteArray("note de test"));
        }
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_temp.isValid());
        QCoreApplication::setOrganizationName("JellyPassTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temp.path());
    }

    void retryEntrySave() { failedSave(true); }
    void cancelEntrySave() { failedSave(false); }

    void staleSyncReply_data()
    {
        QTest::addColumn<bool>("switchVault");
        QTest::newRow("autre coffre, même serveur et même clé") << true;
        QTest::newRow("même coffre, nouvelle clé API") << false;
    }

    void staleSyncReply()
    {
        QFETCH(bool, switchVault);
        QTcpServer server;
        QVERIFY2(server.listen(QHostAddress::LocalHost), qPrintable(server.errorString()));
        const QString url = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
        const QString pathA = m_temp.filePath("a.jpdb");
        const QString pathB = m_temp.filePath("b.jpdb");
        QVERIFY(createVault(pathA, url));
        QVERIFY(createVault(pathB, url));
        QPointer<QTcpSocket> oldRequest;
        int userRequests = 0;
        connect(&server, &QTcpServer::newConnection, this, [&] {
            auto* socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                if (!socket->peek(socket->bytesAvailable()).contains("\r\n\r\n"))
                    return;
                const auto request = socket->readAll();
                if (request.startsWith("GET /Library/MediaFolders")) {
                    respond(socket, R"({"Items":[]})");
                } else if (request.startsWith("GET /Users ")) {
                    if (++userRequests == 1)
                        oldRequest = socket;
                    else
                        respond(socket, R"([{"Id":"b","Name":"Compte B"}])");
                } else {
                    QFAIL("Requête inattendue");
                }
            });
        });

        MainWindow window;
        window.show();
        unlock(window, pathA);
        auto* sync = action(window, QKeySequence(Qt::Key_F5));
        QVERIFY(sync);
        sync->trigger();
        QTRY_VERIFY(oldRequest);
        QVERIFY(!sync->isEnabled());
        if (switchVault) {
            unlock(window, pathB);
        } else {
            QAction* settings = nullptr;
            for (auto* a : window.findChildren<QAction*>())
                if (a->text().contains("Configurer les serveurs"))
                    settings = a;
            QVERIFY(settings);
            QTimer::singleShot(0, &window, [&] {
                auto* form = window.findChild<JellyfinSettingsDialog*>();
                QVERIFY(form);
                form->findChild<PasswordField*>()->setText("nouvelle-clé");
                form->accept();
            });
            settings->trigger();
        }
        QVERIFY(sync->isEnabled());

        int reports = 0;
        QTimer dismiss;
        connect(&dismiss, &QTimer::timeout, this, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                ++reports;
                box->accept();
            }
        });
        dismiss.start(5);
        respond(oldRequest, R"([{"Id":"a","Name":"Compte A"}])");
        sync->trigger();
        QTRY_VERIFY(reports > 0 && userRequests == 2 && sync->isEnabled());
        QCOMPARE(reports, 1);

        QString error;
        auto saved = Database::open(switchVault ? pathB : pathA, password, &error);
        QVERIFY2(saved, qPrintable(error));
        QCOMPARE(saved->jellyfinUsers.size(), 1);
        QCOMPARE(saved->jellyfinUsers.first().serverId, QStringLiteral("b"));
    }
};

QTEST_MAIN(VaultTests)
#include "vault_tests.moc"
