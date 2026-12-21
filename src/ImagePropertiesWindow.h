#ifndef IMAGEPROPERTIESWINDOW_H
#define IMAGEPROPERTIESWINDOW_H

#include <QString>
#include <QWidget>

class QLabel;
class QTreeWidget;

// A window that lists the properties of one image: file, camera, exposure,
// lens, and raw data, plus every tag exiftool reports when it is installed.
class ImagePropertiesWindow : public QWidget
{
    Q_OBJECT

public:
    explicit ImagePropertiesWindow(QWidget *parent = nullptr);

    // Reads the properties of the file and shows them.
    void showFile(const QString &path);
    QString filePath() const { return m_path; }

private:
    QString m_path;
    QLabel *m_titleLabel;
    QTreeWidget *m_tree;
};

#endif // IMAGEPROPERTIESWINDOW_H
