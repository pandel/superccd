#include "FolderPanel.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStandardPaths>
#include <QStyle>
#include <QStorageInfo>
#include <QTimer>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace {
constexpr int kMaximumRecentFolders = 5;
constexpr int kVolumeRefreshIntervalMs = 4000;
constexpr int kPathRole = Qt::UserRole;
constexpr int kCatalogRole = Qt::UserRole + 20;
constexpr int kFavoriteRole = Qt::UserRole + 1;
constexpr int kRecentRole = Qt::UserRole + 2;

QSettings panelSettings()
{
    return QSettings(QStringLiteral("superccd"), QStringLiteral("superccd2dng"));
}

// True when folder is ancestor or the same as path.
bool containsPath(const QString &folder, const QString &path)
{
    if (folder == path) {
        return true;
    }
    const QString prefix = folder.endsWith(QLatin1Char('/')) ? folder : folder + QLatin1Char('/');
    return path.startsWith(prefix);
}

// Hides dot folders and hidden system folders. The folders leading to the
// root of the tree always pass, or the tree could not be rooted in a place
// that lies in a hidden folder, such as a volume in /Volumes.
class FolderFilterModel : public QSortFilterProxyModel
{
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

    void setRootPath(const QString &path)
    {
        m_rootPath = path;
        invalidateFilter();
    }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override
    {
        const auto *model = static_cast<const QFileSystemModel *>(sourceModel());
        const QFileInfo info = model->fileInfo(model->index(sourceRow, 0, sourceParent));
        if (containsPath(info.absoluteFilePath(), m_rootPath)) {
            return true;
        }
        return !info.fileName().startsWith(QLatin1Char('.')) && !info.isHidden();
    }

private:
    QString m_rootPath;
};

// The menu text for opening a folder in the file browser of the system.
QString fileBrowserActionText()
{
#if defined(Q_OS_MACOS)
    return FolderPanel::tr("Open in Finder");
#elif defined(Q_OS_WIN)
    return FolderPanel::tr("Open in Explorer");
#else
    return FolderPanel::tr("Open in File Manager");
#endif
}

struct Volume {
    QString path;
    QString name;
};

// Mounted volumes a user stores pictures on: disks, memory cards, network
// shares. System and pseudo file systems are left out.
QList<Volume> pictureVolumes()
{
    static const QStringList systemPrefixes = {
        QStringLiteral("/System"), QStringLiteral("/private"), QStringLiteral("/dev"),
        QStringLiteral("/proc"), QStringLiteral("/sys"), QStringLiteral("/boot"),
        QStringLiteral("/snap"), QStringLiteral("/var"), QStringLiteral("/run/user"),
        QStringLiteral("/run/lock"), QStringLiteral("/run/credentials")};
    static const QStringList pseudoFileSystems = {
        QStringLiteral("tmpfs"), QStringLiteral("devtmpfs"), QStringLiteral("devfs"),
        QStringLiteral("squashfs"), QStringLiteral("overlay"), QStringLiteral("autofs"),
        QStringLiteral("proc"), QStringLiteral("sysfs"), QStringLiteral("efivarfs")};

    QList<Volume> volumes;
    const QList<QStorageInfo> mounted = QStorageInfo::mountedVolumes();
    for (const QStorageInfo &storage : mounted) {
        if (!storage.isValid() || !storage.isReady()) {
            continue;
        }
        const QString path = storage.rootPath();
        if (pseudoFileSystems.contains(QString::fromLatin1(storage.fileSystemType()))
            || path == QLatin1String("/run")) {
            continue;
        }
        const bool system = std::any_of(systemPrefixes.cbegin(), systemPrefixes.cend(),
                                        [&path](const QString &prefix) {
                                            return containsPath(prefix, path);
                                        });
        if (system) {
            continue;
        }
        // Mounts the system keeps out of sight, such as the Time Machine share
        // of a NAS (/Volumes/.timemachine/...) and local snapshots.
        if (path.contains(QLatin1String("/.")) || path.contains(QLatin1String("com.apple.TimeMachine"))) {
            continue;
        }
        const bool known = std::any_of(volumes.cbegin(), volumes.cend(),
                                       [&path](const Volume &volume) {
                                           return volume.path == path;
                                       });
        if (known) {
            continue;
        }
        QString name = storage.displayName();
        if (name.isEmpty() || name == path) {
            name = path == QLatin1String("/") ? QStringLiteral("Computer")
                                              : QDir(path).dirName();
        }
        volumes.append({path, name.isEmpty() ? path : name});
    }
    return volumes;
}
}

FolderPanel::FolderPanel(QWidget *parent)
    : QWidget(parent)
    , m_places(new QListWidget(this))
    , m_tree(new QTreeView(this))
    , m_model(new QFileSystemModel(this))
    , m_proxy(new FolderFilterModel(this))
    , m_splitter(new QSplitter(Qt::Vertical, this))
    , m_volumeTimer(new QTimer(this))
{
    QSettings settings = panelSettings();
    m_favorites = settings.value(QStringLiteral("ui/folderFavorites")).toStringList();
    m_recent = settings.value(QStringLiteral("ui/recentFolders")).toStringList();

    m_model->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Drives | QDir::Hidden);
    m_model->setRootPath(QString());
    m_proxy->setSourceModel(m_model);
    m_proxy->setSortCaseSensitivity(Qt::CaseInsensitive);
    m_proxy->sort(0);
    m_tree->setModel(m_proxy);
    for (int column = 1; column < m_proxy->columnCount(); ++column) {
        m_tree->hideColumn(column);
    }
    m_tree->setHeaderHidden(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setToolTip(tr("Subfolders of the selected place. Select a folder to list its "
                          "RAF and F200EXR RAW files."));

    m_places->setContextMenuPolicy(Qt::CustomContextMenu);
    m_places->setToolTip(tr("Standard folders, volumes, favorites, and recent folders. "
                            "Right-click a folder to add it to the favorites."));

    QPushButton *chooseButton = new QPushButton(tr("Open Folder..."), this);
    chooseButton->setToolTip(tr("Choose any folder, including network folders that are not "
                                "connected yet."));

    m_splitter->addWidget(m_places);
    m_splitter->addWidget(m_tree);
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->restoreState(settings.value(QStringLiteral("ui/folderPanelSplitter")).toByteArray());

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    layout->addWidget(m_splitter, 1);
    layout->addWidget(chooseButton);

    connect(m_splitter, &QSplitter::splitterMoved, this, [this]() {
        panelSettings().setValue(QStringLiteral("ui/folderPanelSplitter"),
                                 m_splitter->saveState());
    });
    connect(chooseButton, &QPushButton::clicked, this, &FolderPanel::chooseFolder);
    connect(m_places, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem *current, QListWidgetItem *) {
                if (m_selecting || !current) {
                    return;
                }
                if (current->data(kCatalogRole).toBool()) {
                    emit catalogSelected(false);
                    return;
                }
                const QString folder = current->data(kPathRole).toString();
                if (folder.isEmpty()) {
                    return;
                }
                // A recent folder is shown where it lies: in the tree of the
                // place that contains it, with the folders leading to it open.
                if (current->data(kRecentRole).toBool()) {
                    selectFolder(folder, folder);
                    return;
                }
                setTreeRoot(folder);
                emit folderSelected(folder);
            });
    connect(m_places, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (item && item->data(kCatalogRole).toBool()) {
            emit catalogSelected(true);
        }
    });
    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex &current, const QModelIndex &) {
                if (!m_selecting && current.isValid()) {
                    emit folderSelected(treePath(current));
                }
            });
    connect(m_places, &QWidget::customContextMenuRequested, this,
            &FolderPanel::showPlaceContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this,
            &FolderPanel::showTreeContextMenu);

    // Memory cards and network volumes come and go while the program runs.
    m_volumeTimer->setInterval(kVolumeRefreshIntervalMs);
    connect(m_volumeTimer, &QTimer::timeout, this, &FolderPanel::refreshVolumes);
    m_volumeTimer->start();

    rebuildPlaces();
    setTreeRoot(QDir::homePath());
    selectPlaceItem(QDir::homePath());
}

void FolderPanel::rebuildPlaces()
{
    const QString selected =
        m_places->currentItem() ? m_places->currentItem()->data(kPathRole).toString() : QString();
    const bool catalogSelected =
        m_places->currentItem() && m_places->currentItem()->data(kCatalogRole).toBool();
    m_selecting = true;
    m_places->clear();

    QFileIconProvider icons;
    const auto addHeader = [this](const QString &title) {
        QListWidgetItem *item = new QListWidgetItem(title, m_places);
        item->setFlags(Qt::NoItemFlags);
        QFont font = item->font();
        font.setBold(true);
        font.setPointSizeF(font.pointSizeF() * 0.85);
        item->setFont(font);
        item->setForeground(palette().color(QPalette::Disabled, QPalette::Text));
    };
    const auto addPlace = [this, &icons](const QString &name, const QString &folder,
                                         bool favorite = false, bool recent = false) {
        QListWidgetItem *item =
            new QListWidgetItem(icons.icon(QFileInfo(folder)), name, m_places);
        item->setData(kPathRole, folder);
        item->setData(kFavoriteRole, favorite);
        item->setData(kRecentRole, recent);
        item->setToolTip(QDir::toNativeSeparators(folder));
    };
    const auto standardFolder = [](QStandardPaths::StandardLocation location) {
        return QStandardPaths::standardLocations(location).value(0);
    };

    addHeader(tr("Places"));
    const QList<QPair<QString, QString>> standardPlaces = {
        {tr("Home"), QDir::homePath()},
        {tr("Desktop"), standardFolder(QStandardPaths::DesktopLocation)},
        {tr("Documents"), standardFolder(QStandardPaths::DocumentsLocation)},
        {tr("Downloads"), standardFolder(QStandardPaths::DownloadLocation)},
        {tr("Pictures"), standardFolder(QStandardPaths::PicturesLocation)}};
    for (const auto &place : standardPlaces) {
        if (!place.second.isEmpty() && QFileInfo(place.second).isDir()) {
            addPlace(place.first, place.second);
        }
    }

    addHeader(tr("Volumes"));
    m_volumePaths.clear();
    const QList<Volume> volumes = pictureVolumes();
    for (const Volume &volume : volumes) {
        addPlace(volume.name, volume.path);
        m_volumePaths.append(volume.path);
    }
    QListWidgetItem *catalogItem = nullptr;
    if (m_catalogShown) {
        // Not a volume, but found where one looks for the places images are in.
        catalogItem = new QListWidgetItem(style()->standardIcon(QStyle::SP_FileDialogContentsView),
                                          tr("Catalog"), m_places);
        catalogItem->setData(kCatalogRole, true);
        catalogItem->setToolTip(tr("All images of the open catalog, also those that are "
                                   "not within reach at the moment."));
    }

    // Folders on a volume that is not connected are left out until it is back.
    const auto existing = [](const QStringList &folders) {
        QStringList found;
        for (const QString &folder : folders) {
            if (QFileInfo(folder).isDir()) {
                found.append(folder);
            }
        }
        return found;
    };
    const QStringList favorites = existing(m_favorites);
    if (!favorites.isEmpty()) {
        addHeader(tr("Favorites"));
        for (const QString &folder : favorites) {
            addPlace(QDir(folder).dirName(), folder, true);
        }
    }
    const QStringList recent = existing(m_recent);
    if (!recent.isEmpty()) {
        addHeader(tr("Recent"));
        for (const QString &folder : recent) {
            addPlace(QDir(folder).dirName(), folder, false, true);
        }
    }

    m_selecting = false;
    selectPlaceItem(selected);
    if (catalogSelected && catalogItem) {
        m_selecting = true;
        m_places->setCurrentItem(catalogItem);
        m_selecting = false;
    }
}

void FolderPanel::setCatalogShown(bool shown)
{
    if (shown != m_catalogShown) {
        m_catalogShown = shown;
        rebuildPlaces();
    }
}

void FolderPanel::refreshVolumes()
{
    if (!isVisible()) {
        return;
    }
    QStringList paths;
    const QList<Volume> volumes = pictureVolumes();
    for (const Volume &volume : volumes) {
        paths.append(volume.path);
    }
    if (paths != m_volumePaths) {
        rebuildPlaces();
    }
}

QStringList FolderPanel::rootPlacePaths() const
{
    QStringList paths;
    for (int row = 0; row < m_places->count(); ++row) {
        const QListWidgetItem *item = m_places->item(row);
        const QString folder = item->data(kPathRole).toString();
        if (!folder.isEmpty() && !item->data(kRecentRole).toBool()) {
            paths.append(folder);
        }
    }
    return paths;
}

void FolderPanel::setTreeRoot(const QString &folder)
{
    m_rootPath = folder;
    static_cast<FolderFilterModel *>(m_proxy)->setRootPath(folder);
    m_selecting = true;
    m_tree->setRootIndex(m_proxy->mapFromSource(m_model->index(folder)));
    m_tree->setCurrentIndex(QModelIndex());
    m_selecting = false;
}

void FolderPanel::selectPlaceItem(const QString &folder)
{
    m_selecting = true;
    m_places->setCurrentItem(nullptr);
    for (int row = 0; row < m_places->count() && !folder.isEmpty(); ++row) {
        if (m_places->item(row)->data(kPathRole).toString() == folder) {
            m_places->setCurrentRow(row);
            break;
        }
    }
    m_selecting = false;
}

void FolderPanel::selectFolder(const QString &folder, const QString &highlightedPlace)
{
    if (!QFileInfo(folder).isDir()) {
        return;
    }
    // The tree starts at the place closest to the folder: the longest place
    // path that contains it. A folder outside of every place is its own root.
    QString root;
    const QStringList places = rootPlacePaths();
    for (const QString &place : places) {
        if (containsPath(place, folder) && place.size() > root.size()) {
            root = place;
        }
    }
    if (root.isEmpty()) {
        root = folder;
    }
    setTreeRoot(root);
    selectPlaceItem(highlightedPlace.isEmpty() ? root : highlightedPlace);

    if (folder != root) {
        const QModelIndex index = m_proxy->mapFromSource(m_model->index(folder));
        if (index.isValid()) {
            m_selecting = true;
            // Opens the folders on the way, so the place of the folder shows.
            for (QModelIndex parent = index.parent();
                 parent.isValid() && parent != m_tree->rootIndex(); parent = parent.parent()) {
                m_tree->expand(parent);
            }
            m_tree->setCurrentIndex(index);
            m_selecting = false;
            // The model reads folders in the background, so the tree is only
            // complete a moment later.
            QTimer::singleShot(300, this, [this]() {
                m_tree->scrollTo(m_tree->currentIndex(), QAbstractItemView::PositionAtCenter);
            });
        }
    }
    emit folderSelected(folder);
}

void FolderPanel::noteFolderUsed(const QString &folder)
{
    // Standard folders and volumes are one click away already.
    if (m_recent.value(0) == folder) {
        return;
    }
    m_recent.removeAll(folder);
    m_recent.prepend(folder);
    while (m_recent.size() > kMaximumRecentFolders) {
        m_recent.removeLast();
    }
    panelSettings().setValue(QStringLiteral("ui/recentFolders"), m_recent);
    // Not from inside a click on the list this rebuilds.
    QTimer::singleShot(0, this, &FolderPanel::rebuildPlaces);
}

void FolderPanel::addFavorite(const QString &folder)
{
    if (folder.isEmpty() || m_favorites.contains(folder)) {
        return;
    }
    m_favorites.append(folder);
    panelSettings().setValue(QStringLiteral("ui/folderFavorites"), m_favorites);
    rebuildPlaces();
}

void FolderPanel::removeFavorite(const QString &folder)
{
    if (m_favorites.removeAll(folder) > 0) {
        panelSettings().setValue(QStringLiteral("ui/folderFavorites"), m_favorites);
        rebuildPlaces();
    }
}

void FolderPanel::showPlaceContextMenu(const QPoint &position)
{
    const QListWidgetItem *item = m_places->itemAt(position);
    const QString folder = item ? item->data(kPathRole).toString() : QString();
    if (folder.isEmpty()) {
        return;
    }
    QMenu menu(this);
    const QAction *openAction = menu.addAction(fileBrowserActionText());
    const bool favorite = item->data(kFavoriteRole).toBool();
    QAction *action = menu.addAction(favorite ? tr("Remove from Favorites")
                                              : tr("Add to Favorites"));
    action->setEnabled(favorite || !m_favorites.contains(folder));
    const QAction *chosen = menu.exec(m_places->viewport()->mapToGlobal(position));
    if (chosen == openAction) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    } else if (chosen == action) {
        if (favorite) {
            removeFavorite(folder);
        } else {
            addFavorite(folder);
        }
    }
}

void FolderPanel::showTreeContextMenu(const QPoint &position)
{
    const QModelIndex index = m_tree->indexAt(position);
    if (!index.isValid()) {
        return;
    }
    const QString folder = treePath(index);
    QMenu menu(this);
    const QAction *openAction = menu.addAction(fileBrowserActionText());
    QAction *action = menu.addAction(tr("Add to Favorites"));
    action->setEnabled(!m_favorites.contains(folder));
    const QAction *chosen = menu.exec(m_tree->viewport()->mapToGlobal(position));
    if (chosen == openAction) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    } else if (chosen == action) {
        addFavorite(folder);
    }
}

void FolderPanel::chooseFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(
        this, tr("Open Folder"), m_rootPath.isEmpty() ? QDir::homePath() : m_rootPath);
    if (!folder.isEmpty()) {
        selectFolder(folder);
    }
}

QString FolderPanel::treePath(const QModelIndex &index) const
{
    return m_model->filePath(m_proxy->mapToSource(index));
}
