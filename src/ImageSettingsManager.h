#ifndef IMAGESETTINGSMANAGER_H
#define IMAGESETTINGSMANAGER_H

#include <QJsonObject>
#include <QString>

// Per-image develop settings, kept in a sidecar file next to the image, as
// raw editors do: DSCF5577.RAF has DSCF5577.superccd. The file holds the same
// JSON as a preset.
class ImageSettingsManager
{
public:
    // The sidecar file of an image.
    static QString sidecarPath(const QString &imagePath);

    bool hasImageSettings(const QString &imagePath) const;
    // Returns an empty object when the image has no sidecar or it is not valid.
    QJsonObject loadImageSettings(const QString &imagePath) const;
    bool saveImageSettings(const QString &imagePath, const QJsonObject &settings) const;
    bool removeImageSettings(const QString &imagePath) const;

    // Earlier versions kept the settings of all images of a folder in one
    // hidden file. It is no longer read; this deletes it.
    static void removeLegacySettingsFile(const QString &folder);
};

#endif // IMAGESETTINGSMANAGER_H
