#ifndef PREVIEWLIBRARY_H
#define PREVIEWLIBRARY_H

#include "SuperCCDProcessor.h"

#include <QImage>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

// A library keeps a reduced preview of every image the program has shown,
// together with the data the image list displays. With it, a folder that was
// listed before is listed again without opening its raw files, and an image
// with develop settings shows its developed state in the list and the grid.
//
// A library is a folder the user chooses; several can exist, one is open.
// The preview the camera stored in a raw file is found by file name, size and
// modification time of the image, so it survives moving a folder and is
// shared by copies of the file. The snapshot of a developed image belongs to
// one file in one place, since each copy can have develop settings of its own:
// it is found by the path as well. The folder holds:
//   superccd-library.json            marks the folder as a library
//   previews/ab/<key>.jpg            the camera preview, longer side kPreviewSize
//   previews/ab/<key>.json           the list data
//   previews/ab/<key>-<path>.dev.jpg   snapshot of the developed image
//   previews/ab/<key>-<path>.dev.json  what the snapshot was made from
//   catalog/                         the catalog of the library (ImageCatalog.h)
class PreviewLibrary
{
public:
    // Longer side of a stored preview in pixels.
    static constexpr int kPreviewSize = 1024;
    // The least recently used previews go when the library grows beyond this.
    static constexpr qint64 kSizeLimitBytes = 2LL * 1024 * 1024 * 1024;

    struct Entry {
        QImage preview;            // As shown: rotated like the photo
        SuperCCDMetadata metadata; // Only the fields the image list shows
        int rotation = 0;
        bool isF200Dump = false;
        // True when preview is the snapshot of the developed image; false for
        // the preview the camera stored in the raw file.
        bool developed = false;
    };

    // What checkAndClean() found and removed.
    struct CheckReport {
        int checked = 0;
        int removedMissing = 0; // The image is gone
        int removedOutdated = 0; // The image or its develop settings changed since
        int removedBroken = 0;  // Incomplete or unreadable entries
        int skippedOffline = 0; // On a volume that is not connected: left alone
        bool cancelled = false;
    };

    // True when the folder holds a library.
    static bool isLibrary(const QString &folder);
    // Creates the library "SuperCCD Library" inside the given folder and
    // returns its path, or an existing library of that name. Empty on failure.
    static QString createIn(const QString &parentFolder);

    bool open(const QString &folder);
    void close() { m_folder.clear(); }
    bool isOpen() const { return !m_folder.isEmpty(); }
    QString folder() const { return m_folder; }

    // Loads what the list shows for an image. The preview is the snapshot of
    // the developed image when there is one for this file in this place and
    // the develop settings are unchanged since; otherwise the camera preview.
    bool load(const QString &imagePath, Entry &entry) const;
    // Stores the camera preview and the list data of an image.
    bool save(const QString &imagePath, const Entry &entry);
    // Stores the snapshot of the developed image, made with the sidecar file
    // as it is now.
    bool saveDeveloped(const QString &imagePath, const QImage &preview);
    void removeDeveloped(const QString &imagePath);

    // The entry of an image whose file may be gone.
    bool loadByKey(const QString &key, Entry &entry) const;
    void removeByKey(const QString &key);

    // Checks every entry of a library and removes those whose image is gone
    // or has changed, and incomplete ones. Entries of images on a volume that
    // is not connected are left alone. progress is called with the number of
    // entries done and their total; returning false stops the check.
    static CheckReport checkAndClean(const QString &folder,
                                     const std::function<bool(int, int)> &progress);
    // Deletes every preview of the library.
    void clear();

    // The key an image is found by: file name, size and modification time.
    // Empty when the file does not exist.
    static QString imageKey(const QString &imagePath);
    // False when the path lies on a volume that is not connected, such as a
    // network share or a memory card: its files are then out of reach, not gone.
    static bool isOnConnectedVolume(const QString &path);

    // Reduces an image to the stored preview size.
    static QImage reduced(const QImage &image);

private:
    QString basePathForKey(const QString &key) const;
    QString developedBasePath(const QString &imagePath) const;
    bool loadBase(const QString &base, Entry &entry) const;
    // Starts a background pass that enforces the size limit.
    void trimInBackground() const;

    QString m_folder;
    int m_savesSinceTrim = 0;
};

#endif // PREVIEWLIBRARY_H
