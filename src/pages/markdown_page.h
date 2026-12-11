#pragma once

#include <QWidget>

class QLabel;
class QPlainTextEdit;
class QStackedWidget;

namespace dsto {

class PillButton;
class WebView;

/// Markdown 预览：编辑与预览共用一个整页视图，通过按钮切换。
class MarkdownPage : public QWidget
{
    Q_OBJECT

public:
    explicit MarkdownPage(QWidget *parent = nullptr);

private:
    void build();
    void render();
    void scheduleRender();
    void refreshTheme();
    void applyEditorStyle();
    void updateStats();
    void toggleView();
    void exportHtml();
    void copyHtml();
    QString buildStyleSheet() const;
    QString buildPage(const QString &bodyHtml) const;

    QPlainTextEdit *m_editor = nullptr;
    WebView *m_preview = nullptr;
    QStackedWidget *m_stack = nullptr;
    PillButton *m_toggle = nullptr;
    QLabel *m_stats = nullptr;
    QLabel *m_viewLabel = nullptr;

    bool m_rendering = false;
    bool m_previewMode = false;
};

} // namespace dsto
