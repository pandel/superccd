#ifndef IMAGECATALOG_H
#define IMAGECATALOG_H

#include "SuperCCDProcessor.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

// The catalog of a library: one record per image the program has seen, with
// its shooting data and what the user says about it (keywords, rating, color
// label). It is what the search runs on, across all folders.
//
// Unlike the previews of a library, the catalog is the user's data: it is not
// limited in size and nothing is removed from it unless the user asks.
//
// A record is found by the same key as the preview of the image (file name,
// size, modification time), so it follows an image to another folder. When an
// image is first recorded, keywords, rating and label are taken from an XMP
// file beside it, if there is one. XMP files are read then and never written.
//
// The records are kept in memory and stored in the library folder, one file
// per image folder: catalog/<folder>.json.
class ImageCatalog
{
public:
    struct Record {
        QString key;
        QString folder;
        QString fileName;
        QString dateTaken; // "2011-07-31 14:02:11", empty when unknown
        QString camera;
        QString lens;
        QString filmMode;
        int iso = 0;
        double shutter = 0.0;
        double aperture = 0.0;
        double focalLength = 0.0;
        int rating = 0;    // 0..5 stars
        QString label;     // red, yellow, green, blue, purple, or empty
        QStringList keywords;

        QString path() const;
    };

    bool open(const QString &libraryFolder);
    void close();
    bool isOpen() const { return !m_folder.isEmpty(); }
    int count() const { return static_cast<int>(m_records.size()); }

    // Null when the image is not in the catalog.
    const Record *find(const QString &key) const;
    // Records an image, or where a known image lies now, and returns its record.
    Record noteImage(const QString &imagePath, const QString &key,
                     const SuperCCDMetadata &metadata);
    void setRating(const QString &key, int rating);
    void setLabel(const QString &key, const QString &label);
    void setKeywords(const QString &key, const QStringList &keywords);
    void remove(const QString &key);

    QList<Record> imagesInFolder(const QString &folder) const;
    QList<Record> allImages() const { return m_records.values(); }
    QSet<QString> allKeys() const
    {
        const QList<QString> keys = m_records.keys();
        return QSet<QString>(keys.cbegin(), keys.cend());
    }
    // Images that match every word of the query, oldest first. A word is
    // looked for in the file name, folder, keywords, camera, lens, film
    // simulation and date; "rating:3" asks for at least three stars,
    // "label:red" for a color label, "iso:400" for that ISO, and
    // keyword:"Eva Pankok" for an image that has exactly that keyword.
    QList<Record> search(const QString &query, int limit, bool *truncated) const;
    // Every keyword in use, sorted.
    QStringList allKeywords() const;
    // Every ISO value among the images, ascending.
    QList<int> allIsoValues() const;

    // Writes the folders whose records changed.
    void flush();

    // The label names of the catalog, and the color name for a label as
    // another program wrote it ("Rot", "Red"...); empty when it is none of them.
    static QStringList labelNames();
    static QString normalizedLabel(const QString &label);
    // Reads keywords, rating and label from the XMP file beside an image.
    static bool readXmp(const QString &imagePath, QStringList &keywords, int &rating,
                        QString &label);

private:
    QString folderFilePath(const QString &folder) const;

    QString m_folder;
    QHash<QString, Record> m_records;
    QSet<QString> m_changedFolders;
};

#endif // IMAGECATALOG_H
