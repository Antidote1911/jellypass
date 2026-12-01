#include "AttachmentFiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>

#include <memory>

namespace AttachmentFiles {

namespace {
std::unique_ptr<QTemporaryDir> g_dir;

QString tr(const char* s)
{
    return QCoreApplication::translate("AttachmentFiles", s);
}

QTemporaryDir* directory()
{
    if (!g_dir) {
        QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (base.isEmpty())
            base = QDir::tempPath();
        g_dir = std::make_unique<QTemporaryDir>(base + QStringLiteral("/jellypass-XXXXXX"));
        if (!g_dir->isValid()) {
            g_dir.reset();
            return nullptr;
        }
        QFile::setPermissions(g_dir->path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    }
    return g_dir.get();
}
} // namespace

QString writeTemporary(const QString& name, const QByteArray& data, QString* error)
{
    QTemporaryDir* dir = directory();
    if (!dir) {
        if (error) *error = tr("Impossible de créer le dossier temporaire.");
        return {};
    }
    // Un sous-dossier par ouverture : garde le nom d'origine sans collision.
    const QString sub = dir->path() + QLatin1Char('/') + QUuid::createUuid().toString(QUuid::Id128).left(12);
    if (!QDir().mkpath(sub)) {
        if (error) *error = tr("Impossible de créer le dossier temporaire.");
        return {};
    }
    QFile::setPermissions(sub, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);

    QString safeName = QFileInfo(name).fileName();
    if (safeName.isEmpty() || safeName == QLatin1String(".") || safeName == QLatin1String(".."))
        safeName = QStringLiteral("piece-jointe");

    QFile file(sub + QLatin1Char('/') + safeName);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) *error = file.errorString();
        return {};
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (file.write(data) != data.size()) {
        if (error) *error = file.errorString();
        file.remove();
        return {};
    }
    file.close();
    return file.fileName();
}

void cleanup()
{
    g_dir.reset(); // QTemporaryDir supprime récursivement son contenu
}

QString formatSize(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

} // namespace AttachmentFiles
