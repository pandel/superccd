#include "ImageSettingsManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

namespace {
const char kSidecarSuffix[] = ".superccd";
const char kLegacySettingsFileName[] = ".superccd_settings.json";
}

QString ImageSettingsManager::sidecarPath(const QString &imagePath)
{
    if (imagePath.isEmpty()) {
        return QString();
    }
    const QFileInfo info(imagePath);
    return info.dir().filePath(info.completeBaseName() + QLatin1String(kSidecarSuffix));
}

bool ImageSettingsManager::hasImageSettings(const QString &imagePath) const
{
    const QString path = sidecarPath(imagePath);
    return !path.isEmpty() && QFile::exists(path);
}

QJsonObject ImageSettingsManager::loadImageSettings(const QString &imagePath) const
{
    QFile file(sidecarPath(imagePath));
    if (!file.open(QIODevice::ReadOnly)) {
        return QJsonObject();
    }
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return QJsonObject();
    }
    return document.object();
}

bool ImageSettingsManager::saveImageSettings(const QString &imagePath,
                                             const QJsonObject &settings) const
{
    const QString path = sidecarPath(imagePath);
    if (path.isEmpty()) {
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(QJsonDocument(settings).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool ImageSettingsManager::removeImageSettings(const QString &imagePath) const
{
    const QString path = sidecarPath(imagePath);
    return !path.isEmpty() && QFile::remove(path);
}

void ImageSettingsManager::removeLegacySettingsFile(const QString &folder)
{
    if (!folder.isEmpty()) {
        QFile::remove(QDir(folder).filePath(QLatin1String(kLegacySettingsFileName)));
    }
}
