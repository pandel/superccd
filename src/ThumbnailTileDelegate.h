#ifndef THUMBNAILTILEDELEGATE_H
#define THUMBNAILTILEDELEGATE_H

#include <QStyledItemDelegate>

// Paints the entries of the image list as tiles: the thumbnail, the file name
// below it, and a gear for images that have develop settings of their own.
// The data comes from item roles, which the owner of the list names.
class ThumbnailTileDelegate : public QStyledItemDelegate
{
public:
    // missingRole marks images whose file is gone; they get a red frame.
    // ratingRole holds 0..5 stars, labelRole a color name; both are drawn on
    // the lower edge of the thumbnail.
    ThumbnailTileDelegate(int pathRole, int thumbnailRole, int developSettingsRole,
                          int missingRole, int ratingRole, int labelRole,
                          QObject *parent = nullptr);

    // Marks files that can be looked at but not worked on; they get a lock.
    void setLockedRole(int role) { m_lockedRole = role; }

    // Width of the thumbnail area in pixels.
    void setTileSize(int size) { m_tileSize = size; }
    int tileSize() const { return m_tileSize; }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override;

private:
    int m_pathRole;
    int m_thumbnailRole;
    int m_developSettingsRole;
    int m_missingRole;
    int m_ratingRole;
    int m_labelRole;
    int m_lockedRole = -1;
    int m_tileSize = 180;
};

#endif // THUMBNAILTILEDELEGATE_H
