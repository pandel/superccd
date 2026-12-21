#ifndef FOLDERPANEL_H
#define FOLDERPANEL_H

#include <QString>
#include <QStringList>
#include <QWidget>

class QFileSystemModel;
class QListWidget;
class QListWidgetItem;
class QSortFilterProxyModel;
class QSplitter;
class QTimer;
class QTreeView;

// Folder selection of the single-window layout: a list of places (standard
// folders, volumes including network volumes and memory cards, favorites,
// recent folders) above a tree of the subfolders of the chosen place.
class FolderPanel : public QWidget
{
    Q_OBJECT

public:
    explicit FolderPanel(QWidget *parent = nullptr);

    // Shows the folder in the tree, below the closest place, and reports it
    // with folderSelected().
    // highlightedPlace keeps that entry of the places list selected instead of
    // the place the tree starts at.
    void selectFolder(const QString &folder, const QString &highlightedPlace = QString());
    // Puts a folder images were loaded from at the top of the recent folders.
    void noteFolderUsed(const QString &folder);
    // Lists the entry "Catalog" among the volumes, which stands for the images
    // of the open catalog instead of a folder.
    void setCatalogShown(bool shown);

signals:
    void folderSelected(const QString &folder);
    // The entry "Catalog" was chosen. clicked is true for a click on the entry
    // while it is selected already.
    void catalogSelected(bool clicked);

private:
    void rebuildPlaces();
    void refreshVolumes();
    void setTreeRoot(const QString &folder);
    void selectPlaceItem(const QString &folder);
    void addFavorite(const QString &folder);
    void removeFavorite(const QString &folder);
    void showPlaceContextMenu(const QPoint &position);
    void showTreeContextMenu(const QPoint &position);
    void chooseFolder();
    QString treePath(const QModelIndex &index) const;
    // The folders of the places list a tree can start at: standard folders,
    // volumes, and favorites. Recent folders are shown inside one of these.
    QStringList rootPlacePaths() const;

    QListWidget *m_places;
    QTreeView *m_tree;
    QFileSystemModel *m_model;
    QSortFilterProxyModel *m_proxy;
    QSplitter *m_splitter;
    QTimer *m_volumeTimer;
    QString m_rootPath;
    QStringList m_volumePaths; // As listed, to notice volumes that come and go
    QStringList m_favorites;
    QStringList m_recent;
    bool m_selecting = false; // Selection is being set from code
    bool m_catalogShown = false;
};

#endif // FOLDERPANEL_H
