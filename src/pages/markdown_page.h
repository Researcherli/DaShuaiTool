#pragma once

#include <QWidget>

class QDir;
class QLabel;
class QPlainTextEdit;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;

namespace dsto {

class IconButton;
class PillButton;
class WebView;

/// Markdown 预览：左侧文件树，右侧编辑/预览单视图切换，可导出 HTML。
class MarkdownPage : public QWidget
{
    Q_OBJECT

public:
    explicit MarkdownPage(QWidget *parent = nullptr);
    ~MarkdownPage() override;

    /// 打开外部文件或文件夹（命令行、文件关联、外部程序调用）
    void openFile(const QString &path);
    void openFolder(const QString &path);

    /// 有未保存修改时询问保存；返回 false 表示用户取消
    bool maybeSave();

private:
    void build();
    QWidget *buildExplorer();
    QWidget *buildStart();
    void showStart();
    void showEditor();
    void refreshRecent();
    void rememberRecent(const QString &path);
    void rememberRecentFolder(const QString &path);
    QStringList recentFiles() const;
    QStringList recentFolders() const;
    void refreshTree();
    void addTreeDirectory(QTreeWidgetItem *parent, const QDir &dir);
    void refreshExplorerStyle();
    void refreshExplorerIcons();
    void selectTreeFile();
    void loadFile(const QString &path, bool remember = true);
    bool saveFile();
    void chooseFile();
    void chooseFolder();
    void restoreSession();
    void saveSession();
    void render();
    void scheduleRender();
    void refreshTheme();
    void applyEditorStyle();
    void updateStats();
    void updateEditorState();
    void toggleView();
    void exportPdf();
    QString buildStyleSheet() const;
    QString buildPage(const QString &bodyHtml) const;

    QPlainTextEdit *m_editor = nullptr;
    WebView *m_preview = nullptr;
    QStackedWidget *m_stack = nullptr;
    PillButton *m_toggle = nullptr;
    PillButton *m_saveButton = nullptr;
    QLabel *m_stats = nullptr;
    QLabel *m_viewLabel = nullptr;

    QStackedWidget *m_mode = nullptr;
    QWidget *m_startPage = nullptr;
    QWidget *m_editorPage = nullptr;
    QLabel *m_startTitle = nullptr;
    QLabel *m_startSubtitle = nullptr;
    QLabel *m_recentTitle = nullptr;
    QLabel *m_recentEmpty = nullptr;
    QWidget *m_recentBox = nullptr;
    QVBoxLayout *m_recentLayout = nullptr;
    QLabel *m_foldersTitle = nullptr;
    QWidget *m_foldersBox = nullptr;
    QVBoxLayout *m_foldersLayout = nullptr;

    QWidget *m_explorer = nullptr;
    QLabel *m_explorerTitle = nullptr;
    QLabel *m_folderLabel = nullptr;
    QLabel *m_emptyHint = nullptr;
    QTreeWidget *m_tree = nullptr;
    IconButton *m_refreshFolderButton = nullptr;
    IconButton *m_openFolderButton = nullptr;
    IconButton *m_openFileButton = nullptr;

    QString m_folder;
    QString m_file;
    QString m_savedText;
    bool m_rendering = false;
    bool m_previewMode = false;
    bool m_dirty = false;
    bool m_loading = false;
    bool m_crlf = false;
};

} // namespace dsto
