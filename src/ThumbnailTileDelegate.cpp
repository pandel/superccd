#include "ThumbnailTileDelegate.h"

#include <QFileInfo>
#include <QPainter>
#include <QPen>
#include <QPixmap>

namespace {
constexpr int kPadding = 6;
constexpr int kBadgeSize = 20;
}

ThumbnailTileDelegate::ThumbnailTileDelegate(int pathRole, int thumbnailRole,
                                             int developSettingsRole, int missingRole,
                                             int ratingRole, int labelRole, QObject *parent)
    : QStyledItemDelegate(parent)
    , m_pathRole(pathRole)
    , m_thumbnailRole(thumbnailRole)
    , m_developSettingsRole(developSettingsRole)
    , m_missingRole(missingRole)
    , m_ratingRole(ratingRole)
    , m_labelRole(labelRole)
{
}

QSize ThumbnailTileDelegate::sizeHint(const QStyleOptionViewItem &option,
                                      const QModelIndex &) const
{
    // The thumbnail area is 3:2, the shape of the pictures in landscape.
    return QSize(m_tileSize + 2 * kPadding,
                 m_tileSize * 2 / 3 + option.fontMetrics.height() + 3 * kPadding);
}

void ThumbnailTileDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                                  const QModelIndex &index) const
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRect tile = option.rect.adjusted(2, 2, -2, -2);
    const bool selected = option.state & QStyle::State_Selected;
    if (selected) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(option.palette.color(QPalette::Highlight));
        painter->drawRoundedRect(tile, 4, 4);
    } else if (option.state & QStyle::State_MouseOver) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(255, 255, 255, 18));
        painter->drawRoundedRect(tile, 4, 4);
    }

    const int textHeight = option.fontMetrics.height();
    const QRect imageArea(tile.left() + kPadding - 2, tile.top() + kPadding - 2,
                          tile.width() - 2 * (kPadding - 2),
                          tile.height() - textHeight - 3 * kPadding + 4);
    // The selection shows as a frame around the picture area and a band behind
    // the name. The area itself keeps the background of the grid, so that a
    // picture in portrait format is not set in a block of the selection color.
    if (selected) {
        painter->fillRect(imageArea, option.palette.color(QPalette::Base));
    }
    const QPixmap thumbnail = index.data(m_thumbnailRole).value<QPixmap>();
    QRect imageRect = imageArea;
    if (thumbnail.isNull()) {
        painter->setPen(QColor(0x50, 0x50, 0x50));
        painter->setBrush(QColor(0x2a, 0x2a, 0x2a));
        painter->drawRect(imageArea);
        painter->setPen(QColor(0x80, 0x80, 0x80));
        painter->drawText(imageArea, Qt::AlignCenter, QStringLiteral("No thumb"));
    } else {
        const QSize size = thumbnail.size().scaled(imageArea.size(), Qt::KeepAspectRatio);
        imageRect = QRect(imageArea.center().x() - size.width() / 2,
                          imageArea.center().y() - size.height() / 2,
                          size.width(), size.height());
        painter->drawPixmap(imageRect, thumbnail);
    }

    // The preview is still in the library, but the image is no longer in the folder.
    if (index.data(m_missingRole).toBool()) {
        painter->setPen(QPen(QColor(0xe0, 0x40, 0x40), 3));
        painter->setBrush(QColor(0, 0, 0, 90));
        painter->drawRect(imageRect.adjusted(1, 1, -2, -2));
    }

    // A file that is only shown, not a raw file of the list.
    if (m_lockedRole >= 0 && index.data(m_lockedRole).toBool()) {
        const QRect badge(imageRect.left() + 3, imageRect.top() + 3, kBadgeSize + 2, kBadgeSize + 2);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(0, 0, 0, 190));
        painter->drawEllipse(badge);
        painter->setPen(Qt::white);
        painter->drawText(badge, Qt::AlignCenter, QString::fromUcs4(U"\U0001F512"));
    }

    // Rating as stars at the lower left, color label as a square at the lower right.
    const int rating = index.data(m_ratingRole).toInt();
    if (rating > 0) {
        const QString stars(rating, QChar(0x2605));
        const QRect starRect(imageRect.left() + 3,
                             imageRect.bottom() - option.fontMetrics.height() - 3,
                             option.fontMetrics.horizontalAdvance(stars) + 8,
                             option.fontMetrics.height() + 2);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(0, 0, 0, 170));
        painter->drawRoundedRect(starRect, 3, 3);
        painter->setPen(QColor(0xff, 0xd0, 0x60));
        painter->drawText(starRect, Qt::AlignCenter, stars);
    }
    const QString label = index.data(m_labelRole).toString();
    if (!label.isEmpty()) {
        const QRect labelRect(imageRect.right() - 16, imageRect.bottom() - 16, 13, 13);
        painter->setPen(QPen(QColor(0, 0, 0, 200), 1));
        painter->setBrush(QColor::isValidColorName(label) ? QColor(label) : QColor(Qt::gray));
        painter->drawRect(labelRect);
    }

    if (index.data(m_developSettingsRole).toBool()) {
        const QRect badge(imageRect.right() - kBadgeSize - 2, imageRect.top() + 3,
                          kBadgeSize, kBadgeSize);
        painter->setPen(QColor(0xff, 0xd0, 0x60));
        painter->setBrush(QColor(0, 0, 0, 190));
        painter->drawEllipse(badge);
        painter->drawText(badge, Qt::AlignCenter, QString(QChar(0x2699)));
    }

    const QRect textRect(tile.left() + kPadding, tile.bottom() - textHeight - kPadding + 2,
                         tile.width() - 2 * kPadding, textHeight);
    const QString name = QFileInfo(index.data(m_pathRole).toString()).fileName();
    painter->setPen(option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text));
    painter->drawText(textRect, Qt::AlignCenter,
                      option.fontMetrics.elidedText(name, Qt::ElideMiddle, textRect.width()));
    painter->restore();
}
