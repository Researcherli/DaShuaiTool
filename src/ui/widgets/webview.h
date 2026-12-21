#pragma once

#include <QColor>
#include <QString>
#include <QWidget>

struct ICoreWebView2;
struct ICoreWebView2Controller;
struct ICoreWebView2Environment;

namespace dsto {

/// 基于 Edge WebView2 的 HTML 视图。
/// 用来渲染 Markdown 预览：Chromium 内核，支持完整的 CSS（圆角、背景、引用竖线）。
class WebView : public QWidget
{
    Q_OBJECT

public:
    explicit WebView(QWidget *parent = nullptr);
    ~WebView() override;

    void setHtml(const QString &html);
    void setBackgroundColor(const QColor &color);
    bool isReady() const { return m_ready; }

    /// 把当前页面导出为 PDF（Chromium 打印，保留预览排版）
    void exportPdf(const QString &path);

signals:
    void pdfExported(const QString &path, bool ok);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void initialize();
    void updateBounds();
    void applyPendingContent();

    ICoreWebView2Environment *m_environment = nullptr;
    ICoreWebView2Controller *m_controller = nullptr;
    ICoreWebView2 *m_webview = nullptr;
    QColor m_background;
    QString m_pendingHtml;
    QString m_userDataDir;
    bool m_initializing = false;
    bool m_ready = false;
};

} // namespace dsto
