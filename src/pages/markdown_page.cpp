#include "markdown_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/settings_store.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/icon_button.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/webview.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextStream>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

namespace dsto {
namespace {

QString escapeHtml(const QString &text)
{
    QString out = text;
    out.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
    out.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
    out.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
    return out;
}

/// 行内语法：`代码`、**粗体**、*斜体*、[文字](链接)
QString inlineHtml(QString text)
{
    text = escapeHtml(text);

    // 行内代码先占位，避免内部内容被后续规则处理
    QStringList codes;
    QRegularExpression codeRe(QStringLiteral("`([^`]+)`"));
    auto codeIt = codeRe.globalMatch(text);
    QString result;
    int last = 0;
    while (codeIt.hasNext()) {
        const auto match = codeIt.next();
        result += text.mid(last, match.capturedStart() - last);
        result += QStringLiteral("\x01%1\x01").arg(codes.size());
        codes << match.captured(1);
        last = match.capturedEnd();
    }
    result += text.mid(last);
    text = result;

    text.replace(QRegularExpression(QStringLiteral("\\*\\*([^*]+)\\*\\*")),
                 QStringLiteral("<b>\\1</b>"));
    text.replace(QRegularExpression(QStringLiteral("\\*([^*]+)\\*")), QStringLiteral("<i>\\1</i>"));
    text.replace(QRegularExpression(QStringLiteral("\\[([^\\]]+)\\]\\(([^)]+)\\)")),
                 QStringLiteral("<a href=\"\\2\">\\1</a>"));

    for (int i = 0; i < codes.size(); ++i)
        text.replace(QStringLiteral("\x01%1\x01").arg(i),
                     QStringLiteral("<code>%1</code>").arg(codes.at(i)));

    return text;
}

/// 极简 Markdown → HTML：只覆盖常用语法，输出稳定的标签结构方便套样式
QString markdownToHtml(const QString &markdown)
{
    const QStringList lines = markdown.split(QLatin1Char('\n'));
    QString html;

    bool inCode = false;
    QString codeBuffer;
    bool inList = false;

    auto closeList = [&]() {
        if (inList) {
            html += QStringLiteral("</ul>");
            inList = false;
        }
    };

    auto emitCode = [&]() {
        html += QStringLiteral("<pre><code>%1</code></pre>").arg(escapeHtml(codeBuffer));
        codeBuffer.clear();
    };

    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines.at(i);
        const QString trimmed = line.trimmed();

        // 代码块
        if (trimmed.startsWith(QStringLiteral("```"))) {
            if (inCode) {
                emitCode();
                inCode = false;
            } else {
                closeList();
                inCode = true;
            }
            continue;
        }
        if (inCode) {
            codeBuffer += line + QLatin1Char('\n');
            continue;
        }

        if (trimmed.isEmpty()) {
            closeList();
            continue;
        }

        // 分隔线
        if (trimmed == QStringLiteral("---") || trimmed == QStringLiteral("***")) {
            closeList();
            html += QStringLiteral("<hr>");
            continue;
        }

        // 标题
        if (trimmed.startsWith(QLatin1Char('#'))) {
            int level = 0;
            while (level < trimmed.size() && trimmed.at(level) == QLatin1Char('#'))
                ++level;
            if (level <= 6 && level < trimmed.size() && trimmed.at(level) == QLatin1Char(' ')) {
                closeList();
                const QString title = trimmed.mid(level + 1).trimmed();
                html += QStringLiteral("<h%1>%2</h%1>").arg(level).arg(inlineHtml(title));
                continue;
            }
        }

        // 引用
        if (trimmed.startsWith(QLatin1Char('>'))) {
            closeList();
            html += QStringLiteral("<blockquote>%1</blockquote>")
                        .arg(inlineHtml(trimmed.mid(1).trimmed()));
            continue;
        }

        // 无序列表
        if (trimmed.startsWith(QStringLiteral("- ")) || trimmed.startsWith(QStringLiteral("* "))) {
            if (!inList) {
                html += QStringLiteral("<ul>");
                inList = true;
            }
            html += QStringLiteral("<li>%1</li>").arg(inlineHtml(trimmed.mid(2)));
            continue;
        }

        // 表格：连续的 | ... | 行
        if (trimmed.startsWith(QLatin1Char('|')) && trimmed.endsWith(QLatin1Char('|'))) {
            closeList();

            QStringList rows;
            int j = i;
            while (j < lines.size()) {
                const QString row = lines.at(j).trimmed();
                if (!row.startsWith(QLatin1Char('|')) || !row.endsWith(QLatin1Char('|')))
                    break;
                rows << row;
                ++j;
            }
            i = j - 1;

            auto cells = [](const QString &row) {
                QString inner = row;
                inner.remove(0, 1);
                inner.chop(1);
                QStringList parts = inner.split(QLatin1Char('|'));
                for (QString &part : parts)
                    part = part.trimmed();
                return parts;
            };

            html += QStringLiteral("<table width=\"100%\">");
            bool headerDone = false;
            for (const QString &row : rows) {
                // 分隔行 | --- | --- |
                if (row.contains(QStringLiteral("---")))
                    continue;

                const QStringList parts = cells(row);
                html += QStringLiteral("<tr>");
                for (const QString &part : parts) {
                    if (headerDone) {
                        html += QStringLiteral("<td>%1</td>").arg(inlineHtml(part));
                    } else {
                        html += QStringLiteral("<th>%1</th>").arg(inlineHtml(part));
                    }
                }
                html += QStringLiteral("</tr>");
                headerDone = true;
            }
            html += QStringLiteral("</table>");
            continue;
        }

        // 普通段落
        closeList();
        html += QStringLiteral("<p>%1</p>").arg(inlineHtml(trimmed));
    }

    if (inCode)
        emitCode();
    closeList();

    return html;
}

const QString kSample = QStringLiteral(
    "# DaSTo Markdown\n"
    "\n"
    "这个预览只做排版，不加装饰。点右上角按钮在编辑与预览之间切换。\n"
    "\n"
    "## 支持的内容\n"
    "\n"
    "- 标题、列表、引用\n"
    "- **加粗**、*斜体*、`行内代码`\n"
    "- 代码块、表格、链接\n"
    "\n"
    "> 引用块用淡底色区分，不抢正文的注意力。\n"
    "\n"
    "### 代码块\n"
    "\n"
    "```cpp\n"
    "int main()\n"
    "{\n"
    "    return 0;\n"
    "}\n"
    "```\n"
    "\n"
    "### 表格\n"
    "\n"
    "| 工具 | 状态 |\n"
    "| --- | --- |\n"
    "| 系统信息 | 已完成 |\n"
    "| 进制转换 | 已完成 |\n"
    "| Markdown | 进行中 |\n"
    "\n"
    "参考资料：[CommonMark](https://commonmark.org)\n");

} // namespace

MarkdownPage::MarkdownPage(QWidget *parent)
    : QWidget(parent)
{
    // 页面里嵌了 WebView2 原生子窗口，切页不做淡入（离屏合成会和原生窗口错位）
    setProperty("dsto_nativeChild", true);

    build();
    refreshTheme();
    restoreSession();

    // 调试参数：--preview 启动时直接显示预览，--file=<路径> 载入指定 Markdown
    const QStringList arguments = QCoreApplication::arguments();
    bool openedFromArgs = false;
    for (const QString &argument : arguments) {
        if (argument.startsWith(QStringLiteral("--file="))) {
            loadFile(argument.mid(7), false);
            openedFromArgs = true;
        }
    }

    // 默认停在起始页：最近打开 / 快速打开，不直接把编辑器怼到脸上
    if (openedFromArgs)
        showEditor();
    else
        showStart();

    if (arguments.contains(QStringLiteral("--preview"))) {
        showEditor();
        toggleView();
    }

    // 调试：--pdf=<路径> 启动后把当前内容导出为 PDF，便于自动验证
    QString pdfPath;
    for (const QString &argument : arguments) {
        if (argument.startsWith(QStringLiteral("--pdf=")))
            pdfPath = argument.mid(6);
    }
    if (!pdfPath.isEmpty()) {
        QTimer::singleShot(4000, this, [this, pdfPath]() {
            showEditor();
            if (m_preview)
                m_preview->exportPdf(pdfPath);
        });
    }

    connect(&Theme::instance(), &Theme::changed, this, &MarkdownPage::refreshTheme);
}

MarkdownPage::~MarkdownPage()
{
    saveSession();
}

void MarkdownPage::build()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // 左侧文件树：进入 Markdown 子界面后替代全局侧边栏
    root->addWidget(buildExplorer());
    m_explorer->hide();

    // 起始页（最近打开 / 快速打开）与编辑器共用一个栈
    m_mode = new QStackedWidget(this);
    root->addWidget(m_mode, 1);

    m_startPage = buildStart();
    m_mode->addWidget(m_startPage);

    m_editorPage = new QWidget(this);
    auto *contentLayout = new QVBoxLayout(m_editorPage);
    contentLayout->setContentsMargins(metrics.pagePadding, 14, metrics.pagePadding, 24);
    contentLayout->setSpacing(12);

    // 工具栏：左侧切换按钮与状态，右侧操作
    auto *toolbar = new QHBoxLayout;
    toolbar->setContentsMargins(4, 0, 4, 0);
    toolbar->setSpacing(10);

    m_toggle = new PillButton(QStringLiteral("预览"), QString(), m_editorPage);
    m_toggle->setPill(false);
    m_toggle->setTextPixelSize(12);
    m_toggle->setMinimumWidth(88);
    connect(m_toggle, &QAbstractButton::clicked, this, &MarkdownPage::toggleView);
    toolbar->addWidget(m_toggle);

    m_viewLabel = new QLabel(QStringLiteral("正在编辑"), m_editorPage);
    m_viewLabel->setFont(uiFont(11));
    m_viewLabel->setObjectName(QStringLiteral("viewLabel"));
    toolbar->addWidget(m_viewLabel);

    toolbar->addStretch(1);

    m_stats = new QLabel(m_editorPage);
    m_stats->setFont(uiFont(11));
    toolbar->addWidget(m_stats);

    auto *exportButton = new PillButton(QStringLiteral("导出 PDF"), QStringLiteral("download"), m_editorPage);
    exportButton->setVariant(PillButton::Variant::Primary);
    exportButton->setTextPixelSize(12);
    connect(exportButton, &QAbstractButton::clicked, this, &MarkdownPage::exportPdf);
    toolbar->addWidget(exportButton);

    contentLayout->addLayout(toolbar);

    // 单一视图：编辑与预览共用这块区域
    auto *card = new GlassCard(m_editorPage);
    card->setRadius(20);
    card->setContentMargins(QMargins(24, 18, 24, 18));
    card->setSpacing(0);

    m_stack = new QStackedWidget(card);

    m_editor = new QPlainTextEdit(m_stack);
    m_editor->setFrameShape(QFrame::NoFrame);
    m_editor->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_editor->setTabStopDistance(28);
    m_editor->setPlaceholderText(QStringLiteral("在这里写 Markdown…"));
    m_stack->addWidget(m_editor);

    m_preview = new WebView(m_stack);
    m_stack->addWidget(m_preview);
    connect(m_preview, &WebView::pdfExported, this, [this](const QString &, bool ok) {
        if (m_viewLabel)
            m_viewLabel->setText(ok ? QStringLiteral("已导出 PDF") : QStringLiteral("PDF 导出失败"));
    });

    card->body()->addWidget(m_stack, 1);
    contentLayout->addWidget(card, 1);

    m_mode->addWidget(m_editorPage);
    m_mode->setCurrentWidget(m_startPage);

    connect(m_editor, &QPlainTextEdit::textChanged, this, &MarkdownPage::scheduleRender);
}

void MarkdownPage::toggleView()
{
    if (!m_stack)
        return;

    m_previewMode = !m_previewMode;
    m_stack->setCurrentWidget(m_previewMode ? static_cast<QWidget *>(m_preview)
                                            : static_cast<QWidget *>(m_editor));

    if (m_toggle) {
        m_toggle->setText(m_previewMode ? QStringLiteral("编辑") : QStringLiteral("预览"));
    }
    if (m_viewLabel) {
        m_viewLabel->setText(m_previewMode ? QStringLiteral("正在预览")
                                           : QStringLiteral("正在编辑"));
    }

    if (m_previewMode)
        render();
}

void MarkdownPage::scheduleRender()
{
    updateStats();
    QTimer::singleShot(160, this, [this]() {
        if (m_rendering)
            return;
        render();
    });
}

void MarkdownPage::render()
{
    if (!m_preview || !m_editor)
        return;

    m_rendering = true;

    const QString body = markdownToHtml(m_editor->toPlainText());
    m_preview->setHtml(buildPage(body));

    m_rendering = false;
}

QString MarkdownPage::buildPage(const QString &bodyHtml) const
{
    return QStringLiteral(
               "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
               "<style>%1</style></head><body><div class=\"wrap\">%2</div></body></html>")
        .arg(buildStyleSheet(), bodyHtml);
}

QString MarkdownPage::buildStyleSheet() const
{
    const Palette &p = Theme::instance().palette();
    const bool dark = p.window.lightness() < 128;

    const QString bg = dark ? "#0B0D12" : "#FFFFFF";
    const QString text = dark ? "#EEF0F6" : "#0E0E0E";
    const QString muted = dark ? "#B2BCCD" : "#577A87";
    const QString link = dark ? "#6CB8F0" : "#1A79C6";
    const QString h1 = dark ? "#7FC4FF" : "#0A2C73";
    const QString h2 = dark ? "#69B8F7" : "#0066A8";
    const QString h3 = dark ? "#57ABEF" : "#0E6BB8";
    const QString h4 = dark ? "#4A9EE4" : "#3578C7";
    const QString codeBg = dark ? "#1B2230" : "#F5F6F8";
    const QString codeText = dark ? "#7FD1FF" : "#C7254E";
    const QString tableHead = dark ? "#1F2837" : "#EFF4FD";
    const QString border = dark ? "#2C3546" : "#E8EEF6";
    const QString quoteBar = dark ? "#33405A" : "#D5E3F3";

    QString css = QStringLiteral(R"CSS(
html, body { margin: 0; padding: 0; background: @BG@; }
body {
    color: @TEXT@;
    font-family: "JetBrains Mono", "LXGW WenKai GB", "LXGW WenKai", "Microsoft YaHei", "Sarasa Mono SC", "Cascadia Mono", Consolas, monospace;
    font-size: 14px;
    line-height: 1.85;
    overflow-x: hidden;
    -webkit-font-smoothing: antialiased;
}
::-webkit-scrollbar { width: 10px; height: 10px; }
::-webkit-scrollbar-track { background: transparent; }
::-webkit-scrollbar-thumb { background: @SCROLL@; border-radius: 5px; border: 2px solid transparent; background-clip: content-box; }
::-webkit-scrollbar-thumb:hover { background: @SCROLLHOVER@; background-clip: content-box; }
.wrap { max-width: 860px; margin: 0 auto; padding: 40px 28px 90px; }
@media (min-width: 1200px) { .wrap { max-width: 1080px; } }
@media (min-width: 1500px) { .wrap { max-width: 1260px; } }
h1 { color: @H1@; font-size: 25px; font-weight: 700; margin: 26px 0 14px; }
h2 { color: @H2@; font-size: 22px; font-weight: 700; margin: 30px 0 12px; }
h3 { color: @H3@; font-size: 19px; font-weight: 700; margin: 24px 0 9px; }
h4 { color: @H4@; font-size: 17px; font-weight: 700; margin: 20px 0 7px; }
h5, h6 { font-size: 15px; font-weight: 700; margin: 18px 0 6px; }
p { margin: 11px 0; }
a { color: @LINK@; text-decoration: none; }
strong { font-weight: 700; }
code {
    font-family: "JetBrains Mono", "LXGW WenKai GB", "LXGW WenKai", "Microsoft YaHei", "Sarasa Mono SC", "Cascadia Mono", Consolas, monospace;
    background: @CODEBG@;
    color: @TEXT@;
    padding: 1px 6px;
    border-radius: 4px;
    font-size: 13px;
}
pre {
    background: @CODEBG@;
    border-radius: 8px;
    padding: 14px 18px;
    overflow-x: auto;
    margin: 14px 0;
    line-height: 1.6;
}
pre code { background: none; color: @TEXT@; padding: 0; font-size: 13px;
    font-family: "JetBrains Mono", "LXGW WenKai GB", "LXGW WenKai", "Microsoft YaHei", "Sarasa Mono SC", "Cascadia Mono", Consolas, monospace; }
blockquote {
    border-left: 3px solid @QUOTEBAR@;
    color: @MUTED@;
    margin: 14px 0;
    padding: 2px 0 2px 16px;
}
ul, ol { margin: 10px 0; padding-left: 26px; }
li { margin: 4px 0; }
table { width: 100%; border-collapse: collapse; margin: 16px 0; font-size: 13.5px; }
th { background: @THEAD@; font-weight: 600; text-align: left; }
th, td { border: 1px solid @BORDER@; padding: 8px 14px; }
hr { border: none; border-top: 1px solid @BORDER@; margin: 28px 0; }
img { max-width: 100%; }
)CSS");

    css.replace("@BG@", bg);
    css.replace("@TEXT@", text);
    css.replace("@MUTED@", muted);
    css.replace("@LINK@", link);
    css.replace("@H1@", h1);
    css.replace("@H2@", h2);
    css.replace("@H3@", h3);
    css.replace("@H4@", h4);
    css.replace("@CODEBG@", codeBg);
    css.replace("@CODETEXT@", codeText);
    css.replace("@THEAD@", tableHead);
    css.replace("@BORDER@", border);
    css.replace("@QUOTEBAR@", quoteBar);
    css.replace("@SCROLL@", dark ? "rgba(255,255,255,0.16)" : "rgba(0,0,0,0.18)");
    css.replace("@SCROLLHOVER@", dark ? "rgba(255,255,255,0.28)" : "rgba(0,0,0,0.30)");

    return css;
}

void MarkdownPage::updateStats()
{
    if (!m_stats || !m_editor)
        return;

    const QString text = m_editor->toPlainText();
    const int chars = text.size();
    const int lines = text.isEmpty() ? 0 : text.count(QLatin1Char('\n')) + 1;
    m_stats->setText(QStringLiteral("%1 字符 · %2 行").arg(chars).arg(lines));
}

void MarkdownPage::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();

    auto applyColor = [&palette](QLabel *label, const QColor &color) {
        if (!label)
            return;
        QPalette p = label->palette();
        p.setColor(QPalette::WindowText, color);
        label->setPalette(p);
    };

    applyColor(m_stats, palette.textFaint);
    applyColor(m_viewLabel, palette.textMuted);
    applyColor(m_startTitle, palette.text);
    applyColor(m_startSubtitle, palette.textMuted);
    applyColor(m_recentTitle, palette.textMuted);
    applyColor(m_recentEmpty, palette.textFaint);

    applyEditorStyle();
    refreshExplorerStyle();
    refreshTree();

    render();
}

void MarkdownPage::applyEditorStyle()
{
    const Palette &palette = Theme::instance().palette();

    if (m_editor) {
        m_editor->setFont(uiFont(13));
        m_editor->setStyleSheet(
            QStringLiteral("QPlainTextEdit { background: transparent; border: none;"
                           " color: %1; selection-background-color: %2; }")
                .arg(palette.text.name(QColor::HexRgb),
                     palette.accentSoft.name(QColor::HexArgb)));
    }

    if (m_preview) {
        const bool dark = palette.window.lightness() < 128;
        m_preview->setBackgroundColor(dark ? QColor(0x0B, 0x0D, 0x12) : QColor(0xFF, 0xFF, 0xFF));
    }
}

void MarkdownPage::exportPdf()
{
    if (!m_preview)
        return;

    const QString suggested = m_file.isEmpty()
        ? QStringLiteral("untitled.pdf")
        : QFileInfo(m_file).completeBaseName() + QStringLiteral(".pdf");
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出 PDF"), suggested, QStringLiteral("PDF 文件 (*.pdf)"));
    if (path.isEmpty())
        return;

    m_preview->exportPdf(path);
}


QWidget *MarkdownPage::buildExplorer()
{
    auto *panel = new QWidget(this);
    panel->setObjectName(QStringLiteral("mdExplorer"));
    panel->setFixedWidth(238);

    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(16, 16, 10, 16);
    layout->setSpacing(8);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(4);

    m_explorerTitle = new QLabel(QStringLiteral("文件"), panel);
    m_explorerTitle->setFont(uiFont(11, QFont::DemiBold));
    header->addWidget(m_explorerTitle);
    header->addStretch(1);

    m_openFolderButton = new IconButton(QStringLiteral("folder"), 28, 15, panel);
    m_openFolderButton->setToolTip(QStringLiteral("打开文件夹"));
    connect(m_openFolderButton, &QAbstractButton::clicked, this, &MarkdownPage::chooseFolder);
    header->addWidget(m_openFolderButton);

    m_openFileButton = new IconButton(QStringLiteral("file-text"), 28, 15, panel);
    m_openFileButton->setToolTip(QStringLiteral("打开文件"));
    connect(m_openFileButton, &QAbstractButton::clicked, this, &MarkdownPage::chooseFile);
    header->addWidget(m_openFileButton);

    layout->addLayout(header);

    m_folderLabel = new QLabel(panel);
    m_folderLabel->setFont(uiFont(10));
    layout->addWidget(m_folderLabel);

    m_tree = new QTreeWidget(panel);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setIndentation(12);
    m_tree->setUniformRowHeights(true);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setAnimated(true);
    m_tree->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(m_tree, 1);

    m_emptyHint = new QLabel(panel);
    m_emptyHint->setFont(uiFont(11));
    m_emptyHint->setWordWrap(true);
    m_emptyHint->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    layout->addWidget(m_emptyHint, 1);

    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item, int) {
        if (item->data(0, Qt::UserRole + 1).toBool()) {
            item->setExpanded(!item->isExpanded());
            return;
        }
        const QString path = item->data(0, Qt::UserRole).toString();
        if (!path.isEmpty())
            loadFile(path);
    });

    m_explorer = panel;
    return panel;
}

void MarkdownPage::refreshTree()
{
    if (!m_tree)
        return;

    m_tree->clear();
    m_folderLabel->clear();

    if (m_folder.isEmpty()) {
        m_tree->hide();
        m_emptyHint->show();
        m_emptyHint->setText(QStringLiteral("打开一个文件夹，这里会列出其中的 Markdown 文件。"));
        return;
    }

    addTreeDirectory(nullptr, QDir(m_folder));
    m_tree->expandAll();
    m_folderLabel->setText(QDir(m_folder).dirName());

    if (m_tree->topLevelItemCount() == 0) {
        m_tree->hide();
        m_emptyHint->show();
        m_emptyHint->setText(QStringLiteral("这个文件夹里没有 Markdown 文件。"));
        return;
    }

    m_emptyHint->hide();
    m_tree->show();
    selectTreeFile();
}

void MarkdownPage::addTreeDirectory(QTreeWidgetItem *parent, const QDir &dir)
{
    const QColor iconColor = Theme::instance().palette().textFaint;
    const QFileInfoList entries = dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
                                                    QDir::DirsFirst | QDir::Name);

    for (const QFileInfo &info : entries) {
        if (info.isDir()) {
            if (info.fileName().startsWith(QLatin1Char('.')))
                continue;

            auto *node = new QTreeWidgetItem;
            node->setText(0, info.fileName());
            node->setIcon(0, icons::icon(QStringLiteral("folder"), iconColor, 15));
            node->setData(0, Qt::UserRole, info.absoluteFilePath());
            node->setData(0, Qt::UserRole + 1, true);

            addTreeDirectory(node, QDir(info.absoluteFilePath()));

            if (node->childCount() == 0) {
                delete node;
                continue;
            }

            if (parent)
                parent->addChild(node);
            else
                m_tree->addTopLevelItem(node);
            continue;
        }

        const QString suffix = info.suffix().toLower();
        if (suffix != QStringLiteral("md") && suffix != QStringLiteral("markdown"))
            continue;

        auto *item = new QTreeWidgetItem;
        item->setText(0, info.fileName());
        item->setIcon(0, icons::icon(QStringLiteral("file-text"), iconColor, 15));
        item->setData(0, Qt::UserRole, info.absoluteFilePath());
        if (parent)
            parent->addChild(item);
        else
            m_tree->addTopLevelItem(item);
    }
}

void MarkdownPage::refreshExplorerStyle()
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;

    if (m_explorer) {
        m_explorer->setStyleSheet(
            QStringLiteral("#mdExplorer { background: %1; border-right: 1px solid %2; }")
                .arg(dark ? QStringLiteral("rgba(255,255,255,0.035)")
                          : QStringLiteral("#F2F2F5"),
                     dark ? palette.border.name(QColor::HexArgb) : QStringLiteral("#E8E8EC")));
    }

    if (m_tree) {
        const QString hover = dark ? QStringLiteral("rgba(255,255,255,0.06)")
                                   : QStringLiteral("rgba(12,16,26,0.045)");
        const QString selected = Theme::withAlpha(palette.accent, dark ? 0.17 : 0.12)
                                     .name(QColor::HexArgb);
        m_tree->setStyleSheet(
            QStringLiteral("QTreeWidget { background: transparent; border: none; outline: 0; color: %1; }"
                           "QTreeWidget::item { height: 26px; border-radius: 7px; padding-left: 2px; }"
                           "QTreeWidget::item:hover { background: %2; }"
                           "QTreeWidget::item:selected { background: %3; color: %4; }"
                           "QTreeWidget::branch { background: transparent; }"
                           "QScrollBar:vertical { width: 6px; background: transparent; margin: 0; }"
                           "QScrollBar::handle:vertical { background: %5; border-radius: 3px; min-height: 24px; }"
                           "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
                           "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }")
                .arg(palette.textMuted.name(QColor::HexRgb), hover, selected,
                     palette.accent.name(QColor::HexRgb),
                     dark ? QStringLiteral("rgba(255,255,255,0.22)")
                          : QStringLiteral("rgba(0,0,0,0.18)")));
    }

    auto applyColor = [](QLabel *label, const QColor &color) {
        if (!label)
            return;
        QPalette p = label->palette();
        p.setColor(QPalette::WindowText, color);
        label->setPalette(p);
    };
    applyColor(m_explorerTitle, palette.textMuted);
    applyColor(m_folderLabel, palette.textFaint);
    applyColor(m_emptyHint, palette.textFaint);
}

void MarkdownPage::selectTreeFile()
{
    if (!m_tree || m_file.isEmpty())
        return;

    QTreeWidgetItemIterator it(m_tree);
    while (*it) {
        QTreeWidgetItem *item = *it;
        if (!item->data(0, Qt::UserRole + 1).toBool()
            && item->data(0, Qt::UserRole).toString() == m_file) {
            m_tree->setCurrentItem(item);
            m_tree->scrollToItem(item);
            return;
        }
        ++it;
    }
}

void MarkdownPage::loadFile(const QString &path, bool remember)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;

    m_file = QFileInfo(path).absoluteFilePath();
    if (m_editor)
        m_editor->setPlainText(QString::fromUtf8(file.readAll()));

    updateStats();
    render();
    selectTreeFile();
    showEditor();

    if (remember) {
        rememberRecent(m_file);
        saveSession();
    }
}

void MarkdownPage::openFile(const QString &path)
{
    const QFileInfo info(path);
    if (!info.isFile())
        return;

    const QString absolute = info.absoluteFilePath();
    const QString parent = info.absolutePath();
    const bool inside = !m_folder.isEmpty()
        && absolute.startsWith(m_folder + QLatin1Char('/'), Qt::CaseInsensitive);

    if (!inside && parent != m_folder) {
        m_folder = parent;
        refreshTree();
    }

    loadFile(absolute);
}

void MarkdownPage::openFolder(const QString &path)
{
    const QFileInfo info(path);
    if (!info.isDir())
        return;

    m_folder = info.absoluteFilePath();
    refreshTree();
    rememberRecentFolder(m_folder);
    showEditor();
    saveSession();
}

void MarkdownPage::chooseFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开 Markdown 文件"), m_folder,
        QStringLiteral("Markdown 文件 (*.md *.markdown);;所有文件 (*.*)"));
    if (!path.isEmpty())
        openFile(path);
}

void MarkdownPage::chooseFolder()
{
    const QString path = QFileDialog::getExistingDirectory(
        this, QStringLiteral("打开文件夹"), m_folder);
    if (!path.isEmpty())
        openFolder(path);
}

void MarkdownPage::restoreSession()
{
    const QString folder = SettingsStore::instance().string(QStringLiteral("markdown/lastFolder"));
    if (!folder.isEmpty() && QFileInfo(folder).isDir()) {
        m_folder = folder;
        refreshTree();
    }

    const QString file = SettingsStore::instance().string(QStringLiteral("markdown/lastFile"));
    if (!file.isEmpty() && QFileInfo(file).isFile()) {
        loadFile(file, false);
        return;
    }

    render();
}

void MarkdownPage::saveSession()
{
    SettingsStore::instance().setString(QStringLiteral("markdown/lastFolder"), m_folder);
    SettingsStore::instance().setString(QStringLiteral("markdown/lastFile"), m_file);
}



QWidget *MarkdownPage::buildStart()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *page = new QWidget(this);
    auto *outer = new QVBoxLayout(page);
    outer->setContentsMargins(metrics.pagePadding + 16, 26, metrics.pagePadding + 16, 30);
    outer->setSpacing(0);
    outer->addStretch(1);

    auto *card = new GlassCard(page);
    card->setRadius(24);
    card->setContentMargins(QMargins(44, 36, 44, 36));
    card->setSpacing(0);
    card->setMinimumWidth(880);
    card->setMaximumWidth(1040);

    m_startTitle = new QLabel(QStringLiteral("Markdown"), card);
    m_startTitle->setFont(uiFont(30, QFont::Bold));
    card->body()->addWidget(m_startTitle);

    card->body()->addSpacing(10);
    m_startSubtitle = new QLabel(
        QStringLiteral("打开一个 Markdown 文件，或直接打开整个文件夹浏览其中的文档。"), card);
    m_startSubtitle->setFont(uiFont(13));
    m_startSubtitle->setWordWrap(true);
    card->body()->addWidget(m_startSubtitle);

    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(0, 22, 0, 26);
    actions->setSpacing(12);

    auto *openFileButton =
        new PillButton(QStringLiteral("打开文件"), QStringLiteral("file-text"), card);
    openFileButton->setVariant(PillButton::Variant::Primary);
    openFileButton->setTextPixelSize(13);
    openFileButton->setMinimumWidth(132);
    openFileButton->setFixedHeight(40);
    connect(openFileButton, &QAbstractButton::clicked, this, &MarkdownPage::chooseFile);
    actions->addWidget(openFileButton);

    auto *openFolderButton =
        new PillButton(QStringLiteral("打开文件夹"), QStringLiteral("folder"), card);
    openFolderButton->setPill(false);
    openFolderButton->setTextPixelSize(13);
    openFolderButton->setMinimumWidth(132);
    openFolderButton->setFixedHeight(40);
    connect(openFolderButton, &QAbstractButton::clicked, this, &MarkdownPage::chooseFolder);
    actions->addWidget(openFolderButton);

    actions->addStretch(1);
    card->body()->addLayout(actions);

    m_recentTitle = new QLabel(QStringLiteral("最近打开"), card);
    m_recentTitle->setFont(uiFont(12, QFont::DemiBold));
    card->body()->addWidget(m_recentTitle);
    card->body()->addSpacing(10);

    m_recentBox = new QWidget(card);
    m_recentLayout = new QVBoxLayout(m_recentBox);
    m_recentLayout->setContentsMargins(0, 0, 0, 0);
    m_recentLayout->setSpacing(6);
    card->body()->addWidget(m_recentBox);

    m_recentEmpty = new QLabel(QStringLiteral("还没有打开记录，先打开一个文件吧。"), card);
    m_recentEmpty->setFont(uiFont(12));
    m_recentEmpty->setWordWrap(true);
    card->body()->addWidget(m_recentEmpty);

    card->body()->addSpacing(22);
    m_foldersTitle = new QLabel(QStringLiteral("最近文件夹"), card);
    m_foldersTitle->setFont(uiFont(12, QFont::DemiBold));
    card->body()->addWidget(m_foldersTitle);
    card->body()->addSpacing(10);

    m_foldersBox = new QWidget(card);
    m_foldersLayout = new QVBoxLayout(m_foldersBox);
    m_foldersLayout->setContentsMargins(0, 0, 0, 0);
    m_foldersLayout->setSpacing(6);
    card->body()->addWidget(m_foldersBox);

    outer->addWidget(card, 0, Qt::AlignHCenter);
    outer->addStretch(1);
    return page;
}

void MarkdownPage::showStart()
{
    refreshRecent();
    if (m_explorer)
        m_explorer->hide();
    if (m_mode)
        m_mode->setCurrentWidget(m_startPage);
}

void MarkdownPage::showEditor()
{
    if (m_explorer)
        m_explorer->show();
    if (m_mode)
        m_mode->setCurrentWidget(m_editorPage);
}

QStringList MarkdownPage::recentFiles() const
{
    const QString stored = SettingsStore::instance().string(QStringLiteral("markdown/recentFiles"));
    QStringList files;
    for (const QString &path : stored.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        if (QFileInfo::exists(path))
            files.append(path);
    }
    return files;
}

void MarkdownPage::rememberRecent(const QString &path)
{
    QStringList files = recentFiles();
    files.removeAll(path);
    files.prepend(path);
    while (files.size() > 6)
        files.removeLast();
    SettingsStore::instance().setString(QStringLiteral("markdown/recentFiles"),
                                        files.join(QLatin1Char('\n')));
}


QStringList MarkdownPage::recentFolders() const
{
    const QString stored =
        SettingsStore::instance().string(QStringLiteral("markdown/recentFolders"));
    QStringList folders;
    for (const QString &path : stored.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        if (QFileInfo(path).isDir())
            folders.append(path);
    }
    return folders;
}

void MarkdownPage::rememberRecentFolder(const QString &path)
{
    QStringList folders = recentFolders();
    folders.removeAll(path);
    folders.prepend(path);
    while (folders.size() > 4)
        folders.removeLast();
    SettingsStore::instance().setString(QStringLiteral("markdown/recentFolders"),
                                        folders.join(QLatin1Char('\n')));
}

void MarkdownPage::refreshRecent()
{
    if (!m_recentLayout)
        return;

    while (QLayoutItem *item = m_recentLayout->takeAt(0)) {
        if (QWidget *widget = item->widget())
            widget->deleteLater();
        delete item;
    }
    while (QLayoutItem *item = m_foldersLayout->takeAt(0)) {
        if (QWidget *widget = item->widget())
            widget->deleteLater();
        delete item;
    }

    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;
    const QString rowStyle =
        QStringLiteral("QPushButton { text-align: left; padding: 0 16px; border: none;"
                       " border-radius: 10px; background: transparent; color: %1; }"
                       "QPushButton:hover { background: %2; }")
            .arg(palette.text.name(QColor::HexRgb),
                 dark ? QStringLiteral("rgba(255,255,255,0.07)") : QStringLiteral("#F2F2F5"));

    auto addRow = [&](QVBoxLayout *layout, QWidget *parent, const QString &path, bool isFolder) {
        const QFileInfo info(path);
        auto *row = new QPushButton(parent);
        row->setCursor(Qt::PointingHandCursor);
        row->setIcon(icons::icon(isFolder ? QStringLiteral("folder") : QStringLiteral("file-text"),
                                 palette.textMuted, 16));
        row->setIconSize(QSize(16, 16));
        row->setText(QStringLiteral("%1      %2").arg(info.fileName(), info.absolutePath()));
        row->setFont(uiFont(12));
        row->setFixedHeight(40);
        row->setToolTip(path);
        row->setStyleSheet(rowStyle);
        connect(row, &QPushButton::clicked, this, [this, path, isFolder]() {
            if (isFolder)
                openFolder(path);
            else
                loadFile(path);
        });
        layout->addWidget(row);
    };

    const QStringList files = recentFiles();
    for (const QString &path : files)
        addRow(m_recentLayout, m_recentBox, path, false);
    if (m_recentEmpty)
        m_recentEmpty->setVisible(files.isEmpty());

    const QStringList folders = recentFolders();
    for (const QString &path : folders)
        addRow(m_foldersLayout, m_foldersBox, path, true);
    if (m_foldersTitle)
        m_foldersTitle->setVisible(!folders.isEmpty());
    if (m_foldersBox)
        m_foldersBox->setVisible(!folders.isEmpty());
}
} // namespace dsto
