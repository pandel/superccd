#ifndef MANUALWINDOW_H
#define MANUALWINDOW_H

#include <QHash>
#include <QString>
#include <QWidget>

class QListWidget;
class QTextBrowser;
class QUrl;

// Shows the application manual (docs/MANUAL.md, built into the program) with
// a list of its sections.
class ManualWindow : public QWidget
{
    Q_OBJECT

public:
    explicit ManualWindow(QWidget *parent = nullptr);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    // Leaves room below the text, so that the last sections can be scrolled
    // to the top of the window like the others.
    void updateBottomSpace();
    void scrollToBlock(int blockNumber);
    void openLink(const QUrl &url);

    QListWidget *m_sections;
    QTextBrowser *m_browser;
    // Heading anchors as Markdown links name them ("f200exr-files") and the
    // text block of each heading.
    QHash<QString, int> m_anchorBlocks;
};

#endif // MANUALWINDOW_H
