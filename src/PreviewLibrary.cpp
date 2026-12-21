#include "PreviewLibrary.h"

#include "ImageSettingsManager.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <vector>

namespace {
const char kMarkerFileName[] = "superccd-library.json";
const char kPreviewFolderName[] = "previews";
const char kLibraryFolderName[] = "SuperCCD Library";
constexpr int kJpegQuality = 88;
constexpr int kSavesBetweenTrims = 200;
// An entry read after this many days is marked as used again.
constexpr int kTouchAfterDays = 7;

QJsonObject metadataToJson(const SuperCCDMetadata &metadata)
{
    QJsonObject json;
    json[QStringLiteral("make")] = metadata.make;
    json[QStringLiteral("model")] = metadata.model;
    json[QStringLiteral("lensModel")] = metadata.lensModel;
    json[QStringLiteral("shootingMode")] = metadata.shootingMode;
    json[QStringLiteral("filmMode")] = metadata.filmMode;
    json[QStringLiteral("dynamicRangePercent")] = metadata.dynamicRangePercent;
    json[QStringLiteral("dynamicRangeAuto")] = metadata.dynamicRangeAuto;
    json[QStringLiteral("exrDynamicRangeMode")] = metadata.exrDynamicRangeMode;
    json[QStringLiteral("iso")] = metadata.iso;
    json[QStringLiteral("shutter")] = metadata.shutter;
    json[QStringLiteral("aperture")] = metadata.aperture;
    json[QStringLiteral("focalLength")] = metadata.focalLength;
    json[QStringLiteral("dateTime")] = metadata.dateTime;
    json[QStringLiteral("flip")] = metadata.flip;
    json[QStringLiteral("hasFlip")] = metadata.hasFlip;
    return json;
}

SuperCCDMetadata metadataFromJson(const QJsonObject &json)
{
    SuperCCDMetadata metadata;
    metadata.make = json.value(QStringLiteral("make")).toString();
    metadata.model = json.value(QStringLiteral("model")).toString();
    metadata.lensModel = json.value(QStringLiteral("lensModel")).toString();
    metadata.shootingMode = json.value(QStringLiteral("shootingMode")).toString();
    metadata.filmMode = json.value(QStringLiteral("filmMode")).toString();
    metadata.dynamicRangePercent = json.value(QStringLiteral("dynamicRangePercent")).toInt();
    metadata.dynamicRangeAuto = json.value(QStringLiteral("dynamicRangeAuto")).toBool();
    metadata.exrDynamicRangeMode = json.value(QStringLiteral("exrDynamicRangeMode")).toBool();
    metadata.iso = json.value(QStringLiteral("iso")).toInt();
    metadata.shutter = json.value(QStringLiteral("shutter")).toDouble();
    metadata.aperture = json.value(QStringLiteral("aperture")).toDouble();
    metadata.focalLength = json.value(QStringLiteral("focalLength")).toDouble();
    metadata.dateTime = json.value(QStringLiteral("dateTime")).toString();
    metadata.flip = json.value(QStringLiteral("flip")).toInt();
    metadata.hasFlip = json.value(QStringLiteral("hasFlip")).toBool();
    return metadata;
}

const char kDevelopedImageSuffix[] = ".dev.jpg";
const char kDevelopedDataSuffix[] = ".dev.json";

QString sha1Hex(const QString &text)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha1).toHex());
}

// What identifies an image wherever it lies: name, size, modification time.
QString identityKey(const QFileInfo &info)
{
    return sha1Hex(QStringLiteral("%1|%2|%3")
                       .arg(info.fileName())
                       .arg(info.size())
                       .arg(info.lastModified().toMSecsSinceEpoch()));
}

// What identifies one file in one place.
QString pathKey(const QString &imagePath)
{
    return sha1Hex(QFileInfo(imagePath).absoluteFilePath()).left(16);
}

// Modification time of the sidecar file of an image, 0 without one.
qint64 sidecarStamp(const QString &imagePath)
{
    const QFileInfo sidecar(ImageSettingsManager::sidecarPath(imagePath));
    return sidecar.exists() ? sidecar.lastModified().toMSecsSinceEpoch() : 0;
}

QJsonObject readJson(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QJsonObject();
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool writeJson(const QString &path, const QJsonObject &json)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(QJsonDocument(json).toJson(QJsonDocument::Compact));
    return file.commit();
}

bool writeJpeg(const QString &path, const QImage &image)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly)
        && PreviewLibrary::reduced(image).save(&file, "JPG", kJpegQuality) && file.commit();
}

qint64 readStamp(const QString &developedDataPath)
{
    return static_cast<qint64>(
        readJson(developedDataPath).value(QStringLiteral("sidecarStamp")).toDouble());
}

// Deletes the least recently used entries of a library until it is back
// under the size limit, with some room to spare.
void trimLibrary(const QString &previewFolder)
{
    struct File {
        QString path;
        qint64 size;
        qint64 used;
    };
    std::vector<File> files;
    qint64 total = 0;
    QDirIterator iterator(previewFolder, QDir::Files, QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        iterator.next();
        const QFileInfo info = iterator.fileInfo();
        files.push_back({info.absoluteFilePath(), info.size(),
                         info.lastModified().toMSecsSinceEpoch()});
        total += info.size();
    }
    if (total <= PreviewLibrary::kSizeLimitBytes) {
        return;
    }
    std::sort(files.begin(), files.end(),
              [](const File &a, const File &b) { return a.used < b.used; });
    const qint64 target = PreviewLibrary::kSizeLimitBytes / 10 * 9;
    for (const File &file : files) {
        if (total <= target) {
            break;
        }
        // An entry that loses one of its two files is read from the raw file again.
        if (QFile::remove(file.path)) {
            total -= file.size;
        }
    }
}
}

bool PreviewLibrary::isLibrary(const QString &folder)
{
    return !folder.isEmpty() && QFile::exists(QDir(folder).filePath(QLatin1String(kMarkerFileName)));
}

QString PreviewLibrary::createIn(const QString &parentFolder)
{
    if (parentFolder.isEmpty()) {
        return QString();
    }
    // The folder chosen may be a library itself.
    if (isLibrary(parentFolder)) {
        return parentFolder;
    }
    const QDir parent(parentFolder);
    QString name = QLatin1String(kLibraryFolderName);
    // A folder of that name that is not a library is left alone.
    for (int number = 2; parent.exists(name) && !isLibrary(parent.filePath(name)); ++number) {
        name = QStringLiteral("%1 %2").arg(QLatin1String(kLibraryFolderName)).arg(number);
    }
    const QString folder = parent.filePath(name);
    if (isLibrary(folder)) {
        return folder;
    }
    if (!parent.mkpath(name + QLatin1Char('/') + QLatin1String(kPreviewFolderName))) {
        return QString();
    }
    QJsonObject marker;
    marker[QStringLiteral("format")] = 1;
    marker[QStringLiteral("created")] = QDateTime::currentDateTime().toString(Qt::ISODate);
    QSaveFile file(QDir(folder).filePath(QLatin1String(kMarkerFileName)));
    if (!file.open(QIODevice::WriteOnly)) {
        return QString();
    }
    file.write(QJsonDocument(marker).toJson(QJsonDocument::Indented));
    return file.commit() ? folder : QString();
}

bool PreviewLibrary::open(const QString &folder)
{
    if (!isLibrary(folder)) {
        return false;
    }
    m_folder = folder;
    m_savesSinceTrim = 0;
    QDir(folder).mkpath(QLatin1String(kPreviewFolderName));
    trimInBackground();
    return true;
}

QString PreviewLibrary::imageKey(const QString &imagePath)
{
    const QFileInfo info(imagePath);
    return info.exists() ? identityKey(info) : QString();
}

bool PreviewLibrary::isOnConnectedVolume(const QString &path)
{
    // The nearest folder on the way to the path that exists.
    QString existing = QFileInfo(path).absolutePath();
    while (!QFileInfo(existing).isDir()) {
        const QString parent = QFileInfo(existing).absolutePath();
        if (parent == existing) {
            return false; // Not even the root: a drive that is not there
        }
        existing = parent;
    }
    static const QStringList mountFolders = {
        QStringLiteral("/Volumes"), QStringLiteral("/media"), QStringLiteral("/mnt"),
        QStringLiteral("/run/media")};
    if (mountFolders.contains(existing)) {
        return false;
    }
    // Linux mounts removable media in /media/<user> and /run/media/<user>.
    const QString parent = QFileInfo(existing).absolutePath();
    const bool userMountFolder = parent == QLatin1String("/media")
        || parent == QLatin1String("/run/media");
    return !(userMountFolder && QDir(existing).isEmpty());
}


QString PreviewLibrary::basePathForKey(const QString &key) const
{
    if (m_folder.isEmpty() || key.size() < 2) {
        return QString();
    }
    return QDir(m_folder).filePath(QStringLiteral("%1/%2/%3")
                                       .arg(QLatin1String(kPreviewFolderName), key.left(2), key));
}

QString PreviewLibrary::developedBasePath(const QString &imagePath) const
{
    const QString base = basePathForKey(imageKey(imagePath));
    return base.isEmpty() ? QString() : base + QLatin1Char('-') + pathKey(imagePath);
}

bool PreviewLibrary::loadBase(const QString &base, Entry &entry) const
{
    if (base.isEmpty()) {
        return false;
    }
    QFile dataFile(base + QStringLiteral(".json"));
    if (!dataFile.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QJsonObject json = QJsonDocument::fromJson(dataFile.readAll()).object();
    QImageReader reader(base + QStringLiteral(".jpg"));
    const QImage preview = reader.read();
    if (json.isEmpty() || preview.isNull()) {
        return false;
    }
    // The first library format stored the snapshot of a developed image in
    // place of the camera preview. Such an entry is read from the raw file again.
    if (json.value(QStringLiteral("developed")).toBool()) {
        return false;
    }
    // Entries from before the catalog lack the date of the shot.
    if (!json.value(QStringLiteral("metadata")).toObject().contains(QStringLiteral("dateTime"))) {
        return false;
    }
    entry.preview = preview;
    entry.metadata = metadataFromJson(json.value(QStringLiteral("metadata")).toObject());
    entry.rotation = json.value(QStringLiteral("rotation")).toInt();
    entry.isF200Dump = json.value(QStringLiteral("isF200Dump")).toBool();
    entry.developed = false;

    // The file time stands for "used last", which decides what goes first
    // when the library is full.
    const QDateTime now = QDateTime::currentDateTime();
    if (QFileInfo(dataFile).lastModified().daysTo(now) >= kTouchAfterDays) {
        for (const char *suffix : {".json", ".jpg"}) {
            QFile file(base + QLatin1String(suffix));
            if (file.open(QIODevice::ReadWrite)) {
                file.setFileTime(now, QFileDevice::FileModificationTime);
            }
        }
    }
    return true;
}

bool PreviewLibrary::load(const QString &imagePath, Entry &entry) const
{
    const QString base = basePathForKey(imageKey(imagePath));
    if (!loadBase(base, entry)) {
        return false;
    }
    // The snapshot counts while the develop settings it shows are unchanged.
    const qint64 stamp = sidecarStamp(imagePath);
    const QString developedBase = developedBasePath(imagePath);
    if (stamp != 0 && readStamp(developedBase + QLatin1String(kDevelopedDataSuffix)) == stamp) {
        const QImage snapshot =
            QImageReader(developedBase + QLatin1String(kDevelopedImageSuffix)).read();
        if (!snapshot.isNull()) {
            entry.preview = snapshot;
            entry.developed = true;
        }
    }
    return true;
}

bool PreviewLibrary::loadByKey(const QString &key, Entry &entry) const
{
    return loadBase(basePathForKey(key), entry);
}

bool PreviewLibrary::save(const QString &imagePath, const Entry &entry)
{
    const QString base = basePathForKey(imageKey(imagePath));
    if (base.isEmpty() || entry.preview.isNull()) {
        return false;
    }
    if (!QFileInfo(base).dir().mkpath(QStringLiteral("."))) {
        return false;
    }
    if (!writeJpeg(base + QStringLiteral(".jpg"), entry.preview)) {
        return false;
    }
    QJsonObject json;
    json[QStringLiteral("source")] = QFileInfo(imagePath).absoluteFilePath();
    json[QStringLiteral("metadata")] = metadataToJson(entry.metadata);
    json[QStringLiteral("rotation")] = entry.rotation;
    json[QStringLiteral("isF200Dump")] = entry.isF200Dump;
    if (!writeJson(base + QStringLiteral(".json"), json)) {
        return false;
    }
    if (++m_savesSinceTrim >= kSavesBetweenTrims) {
        m_savesSinceTrim = 0;
        trimInBackground();
    }
    return true;
}

bool PreviewLibrary::saveDeveloped(const QString &imagePath, const QImage &preview)
{
    const QString base = developedBasePath(imagePath);
    const qint64 stamp = sidecarStamp(imagePath);
    if (base.isEmpty() || preview.isNull() || stamp == 0) {
        return false;
    }
    if (!QFileInfo(base).dir().mkpath(QStringLiteral("."))
        || !writeJpeg(base + QLatin1String(kDevelopedImageSuffix), preview)) {
        return false;
    }
    QJsonObject json;
    json[QStringLiteral("source")] = QFileInfo(imagePath).absoluteFilePath();
    json[QStringLiteral("sidecarStamp")] = static_cast<double>(stamp);
    return writeJson(base + QLatin1String(kDevelopedDataSuffix), json);
}

void PreviewLibrary::removeDeveloped(const QString &imagePath)
{
    const QString base = developedBasePath(imagePath);
    if (!base.isEmpty()) {
        QFile::remove(base + QLatin1String(kDevelopedImageSuffix));
        QFile::remove(base + QLatin1String(kDevelopedDataSuffix));
    }
}

void PreviewLibrary::removeByKey(const QString &key)
{
    const QString base = basePathForKey(key);
    if (base.isEmpty()) {
        return;
    }
    // The camera preview and the snapshots made of any copy of the image.
    const QFileInfo baseInfo(base);
    const QStringList files =
        baseInfo.dir().entryList({baseInfo.fileName() + QStringLiteral("*")}, QDir::Files);
    for (const QString &file : files) {
        baseInfo.dir().remove(file);
    }
}

PreviewLibrary::CheckReport PreviewLibrary::checkAndClean(
    const QString &folder, const std::function<bool(int, int)> &progress)
{
    CheckReport report;
    const QString previewFolder = QDir(folder).filePath(QLatin1String(kPreviewFolderName));
    QStringList files;
    QDirIterator iterator(previewFolder, QDir::Files, QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        files.append(iterator.next());
    }
    const QSet<QString> present(files.cbegin(), files.cend());
    const auto removeFiles = [](std::initializer_list<QString> paths) {
        for (const QString &path : paths) {
            QFile::remove(path);
        }
    };

    int done = 0;
    for (const QString &file : files) {
        if (progress && !progress(done++, static_cast<int>(files.size()))) {
            report.cancelled = true;
            return report;
        }
        const bool developed = file.endsWith(QLatin1String(kDevelopedDataSuffix))
            || file.endsWith(QLatin1String(kDevelopedImageSuffix));
        const QString imageSuffix =
            developed ? QLatin1String(kDevelopedImageSuffix) : QStringLiteral(".jpg");
        const QString dataSuffix =
            developed ? QLatin1String(kDevelopedDataSuffix) : QStringLiteral(".json");
        if (file.endsWith(imageSuffix)) {
            // A picture without its data file is of no use.
            const QString data = file.left(file.size() - imageSuffix.size()) + dataSuffix;
            if (!present.contains(data)) {
                removeFiles({file});
                ++report.removedBroken;
            }
            continue;
        }
        if (!file.endsWith(dataSuffix)) {
            continue;
        }
        ++report.checked;
        const QString image = file.left(file.size() - dataSuffix.size()) + imageSuffix;
        const QJsonObject json = readJson(file);
        const QString source = json.value(QStringLiteral("source")).toString();
        if (json.isEmpty() || source.isEmpty() || !present.contains(image)
            || !QImageReader(image).canRead()) {
            removeFiles({file, image});
            ++report.removedBroken;
            continue;
        }
        const QFileInfo sourceInfo(source);
        if (!sourceInfo.exists()) {
            if (isOnConnectedVolume(source)) {
                removeFiles({file, image});
                ++report.removedMissing;
            } else {
                ++report.skippedOffline;
            }
            continue;
        }
        // The file names carry what the entry was made from.
        const QString name = QFileInfo(file).fileName();
        bool current = name.startsWith(identityKey(sourceInfo));
        if (current && developed) {
            const qint64 stamp = sidecarStamp(source);
            current = stamp != 0
                && static_cast<qint64>(json.value(QStringLiteral("sidecarStamp")).toDouble()) == stamp;
        }
        if (!current) {
            removeFiles({file, image});
            ++report.removedOutdated;
        }
    }

    trimLibrary(previewFolder);
    return report;
}

void PreviewLibrary::clear()
{
    if (m_folder.isEmpty()) {
        return;
    }
    QDir previews(QDir(m_folder).filePath(QLatin1String(kPreviewFolderName)));
    previews.removeRecursively();
    QDir(m_folder).mkpath(QLatin1String(kPreviewFolderName));
}

QImage PreviewLibrary::reduced(const QImage &image)
{
    if (image.isNull() || std::max(image.width(), image.height()) <= kPreviewSize) {
        return image;
    }
    return image.scaled(kPreviewSize, kPreviewSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

void PreviewLibrary::trimInBackground() const
{
    const QString previewFolder = QDir(m_folder).filePath(QLatin1String(kPreviewFolderName));
    QThread *thread = QThread::create([previewFolder]() { trimLibrary(previewFolder); });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
}
