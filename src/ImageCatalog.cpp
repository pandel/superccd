#include "ImageCatalog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QXmlStreamReader>

#include <algorithm>

namespace {
const char kCatalogFolderName[] = "catalog";

QString displayCamera(const SuperCCDMetadata &metadata)
{
    const QString make = metadata.make.trimmed();
    const QString model = metadata.model.trimmed();
    if (model.isEmpty() || make.isEmpty() || model.startsWith(make, Qt::CaseInsensitive)) {
        return model.isEmpty() ? make : model;
    }
    return make + QLatin1Char(' ') + model;
}

QJsonObject toJson(const ImageCatalog::Record &record)
{
    QJsonObject json;
    json[QStringLiteral("key")] = record.key;
    json[QStringLiteral("fileName")] = record.fileName;
    json[QStringLiteral("dateTaken")] = record.dateTaken;
    json[QStringLiteral("camera")] = record.camera;
    json[QStringLiteral("lens")] = record.lens;
    json[QStringLiteral("filmMode")] = record.filmMode;
    json[QStringLiteral("iso")] = record.iso;
    json[QStringLiteral("shutter")] = record.shutter;
    json[QStringLiteral("aperture")] = record.aperture;
    json[QStringLiteral("focalLength")] = record.focalLength;
    json[QStringLiteral("rating")] = record.rating;
    json[QStringLiteral("label")] = record.label;
    json[QStringLiteral("keywords")] = QJsonArray::fromStringList(record.keywords);
    return json;
}

ImageCatalog::Record fromJson(const QJsonObject &json, const QString &folder)
{
    ImageCatalog::Record record;
    record.key = json.value(QStringLiteral("key")).toString();
    record.folder = folder;
    record.fileName = json.value(QStringLiteral("fileName")).toString();
    record.dateTaken = json.value(QStringLiteral("dateTaken")).toString();
    record.camera = json.value(QStringLiteral("camera")).toString();
    record.lens = json.value(QStringLiteral("lens")).toString();
    record.filmMode = json.value(QStringLiteral("filmMode")).toString();
    record.iso = json.value(QStringLiteral("iso")).toInt();
    record.shutter = json.value(QStringLiteral("shutter")).toDouble();
    record.aperture = json.value(QStringLiteral("aperture")).toDouble();
    record.focalLength = json.value(QStringLiteral("focalLength")).toDouble();
    record.rating = json.value(QStringLiteral("rating")).toInt();
    record.label = json.value(QStringLiteral("label")).toString();
    const QJsonArray keywords = json.value(QStringLiteral("keywords")).toArray();
    for (const QJsonValue &keyword : keywords) {
        record.keywords.append(keyword.toString());
    }
    return record;
}

// Everything a plain search word is looked for in, in lower case.
QString searchText(const ImageCatalog::Record &record)
{
    return QStringList{record.fileName, record.folder, record.keywords.join(QLatin1Char(' ')),
                       record.camera, record.lens, record.filmMode, record.dateTaken}
        .join(QLatin1Char(' '))
        .toLower();
}
}

QString ImageCatalog::Record::path() const
{
    return QDir(folder).filePath(fileName);
}

bool ImageCatalog::open(const QString &libraryFolder)
{
    close();
    if (libraryFolder.isEmpty() || !QDir(libraryFolder).mkpath(QLatin1String(kCatalogFolderName))) {
        return false;
    }
    m_folder = libraryFolder;
    const QDir catalog(QDir(m_folder).filePath(QLatin1String(kCatalogFolderName)));
    const QStringList files = catalog.entryList({QStringLiteral("*.json")}, QDir::Files);
    for (const QString &name : files) {
        QFile file(catalog.filePath(name));
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
        const QString folder = json.value(QStringLiteral("folder")).toString();
        const QJsonArray images = json.value(QStringLiteral("images")).toArray();
        for (const QJsonValue &image : images) {
            const Record record = fromJson(image.toObject(), folder);
            if (!record.key.isEmpty()) {
                m_records.insert(record.key, record);
            }
        }
    }
    return true;
}

void ImageCatalog::close()
{
    flush();
    m_folder.clear();
    m_records.clear();
    m_changedFolders.clear();
}

const ImageCatalog::Record *ImageCatalog::find(const QString &key) const
{
    const auto record = m_records.constFind(key);
    return record == m_records.constEnd() ? nullptr : &record.value();
}

ImageCatalog::Record ImageCatalog::noteImage(const QString &imagePath, const QString &key,
                                             const SuperCCDMetadata &metadata)
{
    if (!isOpen() || key.isEmpty()) {
        return Record();
    }
    const QFileInfo info(imagePath);
    const QString folder = info.absolutePath();
    auto existing = m_records.find(key);
    if (existing != m_records.end()) {
        // Known image: it may lie in another folder or have another name now.
        if (existing->folder != folder || existing->fileName != info.fileName()) {
            m_changedFolders.insert(existing->folder);
            existing->folder = folder;
            existing->fileName = info.fileName();
            m_changedFolders.insert(folder);
        }
        return existing.value();
    }

    Record record;
    record.key = key;
    record.folder = folder;
    record.fileName = info.fileName();
    // "2011:07:31 14:02:11" as cameras write it, with the date made sortable.
    record.dateTaken = metadata.dateTime;
    if (record.dateTaken.size() >= 10) {
        record.dateTaken[4] = QLatin1Char('-');
        record.dateTaken[7] = QLatin1Char('-');
    }
    record.camera = displayCamera(metadata);
    record.lens = metadata.lensModel.trimmed();
    record.filmMode = metadata.filmMode;
    record.iso = metadata.iso;
    record.shutter = metadata.shutter;
    record.aperture = metadata.aperture;
    record.focalLength = metadata.focalLength;
    // What another program noted about the image is the starting point.
    QString label;
    if (readXmp(imagePath, record.keywords, record.rating, label)) {
        record.label = normalizedLabel(label);
    }
    m_records.insert(key, record);
    m_changedFolders.insert(folder);
    return record;
}

void ImageCatalog::setRating(const QString &key, int rating)
{
    const auto record = m_records.find(key);
    if (record != m_records.end() && record->rating != rating) {
        record->rating = std::clamp(rating, 0, 5);
        m_changedFolders.insert(record->folder);
    }
}

void ImageCatalog::setLabel(const QString &key, const QString &label)
{
    const auto record = m_records.find(key);
    if (record != m_records.end() && record->label != label) {
        record->label = label;
        m_changedFolders.insert(record->folder);
    }
}

void ImageCatalog::setKeywords(const QString &key, const QStringList &keywords)
{
    const auto record = m_records.find(key);
    if (record != m_records.end() && record->keywords != keywords) {
        record->keywords = keywords;
        m_changedFolders.insert(record->folder);
    }
}

void ImageCatalog::remove(const QString &key)
{
    const auto record = m_records.find(key);
    if (record != m_records.end()) {
        m_changedFolders.insert(record->folder);
        m_records.erase(record);
    }
}

QList<ImageCatalog::Record> ImageCatalog::imagesInFolder(const QString &folder) const
{
    QList<Record> images;
    for (const Record &record : m_records) {
        if (record.folder == folder) {
            images.append(record);
        }
    }
    return images;
}

QList<ImageCatalog::Record> ImageCatalog::search(const QString &query, int limit,
                                                 bool *truncated) const
{
    // Words are separated by spaces; a part in quotes stays together.
    QStringList words;
    QString word;
    bool quoted = false;
    for (const QChar character : query.toLower()) {
        if (character == QLatin1Char('"')) {
            quoted = !quoted;
        } else if (character == QLatin1Char(' ') && !quoted) {
            if (!word.isEmpty()) {
                words.append(word);
                word.clear();
            }
        } else {
            word.append(character);
        }
    }
    if (!word.isEmpty()) {
        words.append(word);
    }
    QList<Record> found;
    for (const Record &record : m_records) {
        const QString text = searchText(record);
        bool matches = !words.isEmpty();
        for (const QString &word : words) {
            if (word.startsWith(QLatin1String("rating:"))) {
                matches = record.rating >= word.mid(7).toInt();
            } else if (word.startsWith(QLatin1String("label:"))) {
                matches = record.label == normalizedLabel(word.mid(6));
            } else if (word.startsWith(QLatin1String("iso:"))) {
                matches = record.iso == word.mid(4).toInt();
            } else if (word.startsWith(QLatin1String("keyword:"))) {
                matches = record.keywords.contains(word.mid(8), Qt::CaseInsensitive);
            } else {
                matches = text.contains(word);
            }
            if (!matches) {
                break;
            }
        }
        if (matches) {
            found.append(record);
        }
    }
    std::sort(found.begin(), found.end(), [](const Record &a, const Record &b) {
        return a.dateTaken != b.dateTaken ? a.dateTaken < b.dateTaken : a.fileName < b.fileName;
    });
    if (truncated) {
        *truncated = found.size() > limit;
    }
    if (found.size() > limit) {
        found.resize(limit);
    }
    return found;
}

QStringList ImageCatalog::allKeywords() const
{
    QSet<QString> keywords;
    for (const Record &record : m_records) {
        for (const QString &keyword : record.keywords) {
            keywords.insert(keyword);
        }
    }
    QStringList sorted(keywords.cbegin(), keywords.cend());
    sorted.sort(Qt::CaseInsensitive);
    return sorted;
}

QList<int> ImageCatalog::allIsoValues() const
{
    QSet<int> values;
    for (const Record &record : m_records) {
        if (record.iso > 0) {
            values.insert(record.iso);
        }
    }
    QList<int> sorted(values.cbegin(), values.cend());
    std::sort(sorted.begin(), sorted.end());
    return sorted;
}

QString ImageCatalog::folderFilePath(const QString &folder) const
{
    const QString name = QString::fromLatin1(
        QCryptographicHash::hash(folder.toUtf8(), QCryptographicHash::Sha1).toHex());
    return QDir(m_folder).filePath(
        QStringLiteral("%1/%2.json").arg(QLatin1String(kCatalogFolderName), name));
}

void ImageCatalog::flush()
{
    if (!isOpen()) {
        return;
    }
    for (const QString &folder : std::as_const(m_changedFolders)) {
        QJsonArray images;
        const QList<Record> records = imagesInFolder(folder);
        for (const Record &record : records) {
            images.append(toJson(record));
        }
        const QString path = folderFilePath(folder);
        if (images.isEmpty()) {
            QFile::remove(path);
            continue;
        }
        QJsonObject json;
        json[QStringLiteral("folder")] = folder;
        json[QStringLiteral("images")] = images;
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QJsonDocument(json).toJson(QJsonDocument::Compact));
            file.commit();
        }
    }
    m_changedFolders.clear();
}

QStringList ImageCatalog::labelNames()
{
    return {QStringLiteral("red"), QStringLiteral("yellow"), QStringLiteral("green"),
            QStringLiteral("blue"), QStringLiteral("purple")};
}

QString ImageCatalog::normalizedLabel(const QString &label)
{
    // Lightroom writes the label in the language it runs in.
    static const QHash<QString, QString> names = {
        {QStringLiteral("red"), QStringLiteral("red")},
        {QStringLiteral("rot"), QStringLiteral("red")},
        {QStringLiteral("yellow"), QStringLiteral("yellow")},
        {QStringLiteral("gelb"), QStringLiteral("yellow")},
        {QStringLiteral("green"), QStringLiteral("green")},
        {QStringLiteral("grün"), QStringLiteral("green")},
        {QStringLiteral("blue"), QStringLiteral("blue")},
        {QStringLiteral("blau"), QStringLiteral("blue")},
        {QStringLiteral("purple"), QStringLiteral("purple")},
        {QStringLiteral("lila"), QStringLiteral("purple")},
        {QStringLiteral("violett"), QStringLiteral("purple")}};
    return names.value(label.trimmed().toLower());
}

bool ImageCatalog::readXmp(const QString &imagePath, QStringList &keywords, int &rating,
                           QString &label)
{
    // DSCF1234.xmp, as Lightroom names it, or DSCF1234.RAF.xmp, as others do.
    const QFileInfo info(imagePath);
    QFile file;
    for (const QString &name : {info.completeBaseName() + QStringLiteral(".xmp"),
                                info.completeBaseName() + QStringLiteral(".XMP"),
                                info.fileName() + QStringLiteral(".xmp")}) {
        file.setFileName(info.dir().filePath(name));
        if (file.open(QIODevice::ReadOnly)) {
            break;
        }
    }
    if (!file.isOpen()) {
        return false;
    }

    QXmlStreamReader xml(&file);
    bool inSubject = false;
    while (!xml.atEnd()) {
        const QXmlStreamReader::TokenType token = xml.readNext();
        if (token == QXmlStreamReader::StartElement) {
            const QString name = xml.qualifiedName().toString();
            // Rating and label come as attributes of the description or as
            // elements of their own, depending on the writer.
            const QXmlStreamAttributes attributes = xml.attributes();
            if (attributes.hasAttribute(QStringLiteral("xmp:Rating"))) {
                rating = attributes.value(QStringLiteral("xmp:Rating")).toInt();
            }
            if (attributes.hasAttribute(QStringLiteral("xmp:Label"))) {
                label = attributes.value(QStringLiteral("xmp:Label")).toString();
            }
            if (name == QLatin1String("dc:subject")) {
                inSubject = true;
            } else if (name == QLatin1String("rdf:li") && inSubject) {
                const QString keyword = xml.readElementText().trimmed();
                if (!keyword.isEmpty() && !keywords.contains(keyword)) {
                    keywords.append(keyword);
                }
            } else if (name == QLatin1String("xmp:Rating")) {
                rating = xml.readElementText().toInt();
            } else if (name == QLatin1String("xmp:Label")) {
                label = xml.readElementText();
            }
        } else if (token == QXmlStreamReader::EndElement
                   && xml.qualifiedName() == QLatin1String("dc:subject")) {
            inSubject = false;
        }
    }
    rating = std::clamp(rating, 0, 5);
    return true;
}
