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
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollBar>
#include <QShortcut>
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
    out.replace(QLatin1Char('"'), QStringLiteral("&quot;"));
    return out;
}

/// 行内语法：`代码`、**粗体**、*斜体*、~~删除线~~、[文字](链接)、![图片](地址)
QString inlineHtml(QString text)
{
    text = escapeHtml(text);

    // 行内代码先占位，避免内部内容被后续规则处理
    QStringList codes;
    QRegularExpression codeRe(QStringLiteral("`+([^`]+)`+"));
    auto codeIt = codeRe.globalMatch(text);
    QString result;
    int last = 0;
    while (codeIt.hasNext()) {
        const auto match = codeIt.next();
        result += text.mid(last, match.capturedStart() - last);
        result += QStringLiteral("\x01%1\x02").arg(codes.size());
        codes << match.captured(1);
        last = match.capturedEnd();
    }
    result += text.mid(last);
    text = result;

    text.replace(QRegularExpression(QStringLiteral("!\\[([^\\]]*)\\]\\(([^)\\s]+)\\)")),
                 QStringLiteral("<img src=\"\\2\" alt=\"\\1\">"));
    text.replace(QRegularExpression(QStringLiteral("\\[([^\\]]+)\\]\\(([^)\\s]+)\\)")),
                 QStringLiteral("<a href=\"\\2\" target=\"_blank\" rel=\"noreferrer\">\\1</a>"));
    text.replace(QRegularExpression(QStringLiteral("\\*\\*([^*\\n]+)\\*\\*")),
                 QStringLiteral("<strong>\\1</strong>"));
    text.replace(QRegularExpression(QStringLiteral("__([^_\\n]+)__")),
                 QStringLiteral("<strong>\\1</strong>"));
    text.replace(QRegularExpression(QStringLiteral("~~([^~\\n]+)~~")),
                 QStringLiteral("<del>\\1</del>"));
    text.replace(QRegularExpression(QStringLiteral("\\*([^*\\n]+)\\*")),
                 QStringLiteral("<em>\\1</em>"));

    for (int i = 0; i < codes.size(); ++i)
        text.replace(QStringLiteral("\x01%1\x02").arg(i),
                     QStringLiteral("<code>%1</code>").arg(codes.at(i)));

    return text;
}

/// 轻量 Markdown → HTML：覆盖标题、列表/任务列表、引用、表格、代码块与常用行内语法
QString markdownToHtml(const QString &markdown)
{
    QString normalized = markdown;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QStringList lines = normalized.split(QLatin1Char('\n'));
    QString html;

    static const QRegularExpression orderedRe(QStringLiteral("^(\\d+)[.)]\\s+(.*)$"));
    static const QRegularExpression hrRe(
        QStringLiteral("^(?:-\\s*){3,}$|^(?:\\*\\s*){3,}$|^(?:_\\s*){3,}$"));
    static const QRegularExpression tableSepRe(
        QStringLiteral("^\\|?\\s*:?-{3,}:?\\s*(\\|\\s*:?-{3,}:?\\s*)*\\|?$"));

    auto isHeading = [](const QString &t) {
        int level = 0;
        while (level < t.size() && t.at(level) == QLatin1Char('#'))
            ++level;
        return level >= 1 && level <= 6 && level < t.size()
               && t.at(level) == QLatin1Char(' ');
    };
    auto isHr = [](const QString &t) { return hrRe.match(t).hasMatch(); };
    auto isTableSep = [](const QString &t) {
        return t.contains(QLatin1Char('|')) && tableSepRe.match(t).hasMatch();
    };
    auto isTableStart = [&](int index) {
        if (index + 1 >= lines.size())
            return false;
        const QString cur = lines.at(index).trimmed();
        return cur.contains(QLatin1Char('|')) && isTableSep(lines.at(index + 1).trimmed());
    };
    auto matchListItem = [](const QString &t, QString *tag, QString *content) {
        if (t.startsWith(QStringLiteral("- ")) || t.startsWith(QStringLiteral("* "))
            || t.startsWith(QStringLiteral("+ "))) {
            *tag = QStringLiteral("ul");
            *content = t.mid(2);
            return true;
        }
        const auto match = orderedRe.match(t);
        if (match.hasMatch()) {
            *tag = QStringLiteral("ol");
            *content = match.captured(2);
            return true;
        }
        return false;
    };
    auto splitTableRow = [](const QString &row) {
        QString inner = row.trimmed();
        if (inner.startsWith(QLatin1Char('|')))
            inner.remove(0, 1);
        if (inner.endsWith(QLatin1Char('|')))
            inner.chop(1);
        QStringList parts = inner.split(QLatin1Char('|'));
        for (QString &part : parts)
            part = part.trimmed();
        return parts;
    };

    bool inCode = false;
    QString codeBuffer;
    QString codeLang;
    bool inList = false;
    QString listTag;

    auto closeList = [&]() {
        if (inList) {
            html += QStringLiteral("</%1>").arg(listTag);
            inList = false;
            listTag.clear();
        }
    };

    auto emitCode = [&]() {
        const QString cls =
            codeLang.isEmpty()
                ? QString()
                : QStringLiteral(" class=\"language-%1\"").arg(escapeHtml(codeLang));
        html += QStringLiteral("<pre><code%1>%2</code></pre>").arg(cls, escapeHtml(codeBuffer));
        codeBuffer.clear();
        codeLang.clear();
    };

    for (int i = 0; i < lines.size(); ++i) {
        const QString line = lines.at(i);
        const QString trimmed = line.trimmed();

        if (trimmed.startsWith(QStringLiteral("```"))) {
            if (inCode) {
                emitCode();
                inCode = false;
            } else {
                closeList();
                inCode = true;
                codeLang = trimmed.mid(3).trimmed().section(QLatin1Char(' '), 0, 0);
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

        if (isHr(trimmed)) {
            closeList();
            html += QStringLiteral("<hr>");
            continue;
        }

        if (isHeading(trimmed)) {
            closeList();
            int level = 0;
            while (level < trimmed.size() && trimmed.at(level) == QLatin1Char('#'))
                ++level;
            level = qMin(level, 6);
            html += QStringLiteral("<h%1>%2</h%1>")
                        .arg(level)
                        .arg(inlineHtml(trimmed.mid(level + 1).trimmed()));
            continue;
        }

        if (trimmed.startsWith(QLatin1Char('>'))) {
            closeList();
            QStringList quoted;
            int j = i;
            while (j < lines.size()) {
                const QString qt = lines.at(j).trimmed();
                if (!qt.startsWith(QLatin1Char('>')))
                    break;
                QString content = qt.mid(1);
                if (content.startsWith(QLatin1Char(' ')))
                    content.remove(0, 1);
                quoted << inlineHtml(content);
                ++j;
            }
            html += QStringLiteral("<blockquote>%1</blockquote>")
                        .arg(quoted.join(QStringLiteral("<br>")));
            i = j - 1;
            continue;
        }

        QString itemTag;
        QString itemText;
        if (matchListItem(trimmed, &itemTag, &itemText)) {
            if (inList && listTag != itemTag)
                closeList();
            if (!inList) {
                html += QStringLiteral("<%1>").arg(itemTag);
                inList = true;
                listTag = itemTag;
            }
            bool task = false;
            bool checked = false;
            if (itemTag == QStringLiteral("ul") && itemText.size() >= 4
                && itemText.startsWith(QLatin1Char('[')) && itemText.at(2) == QLatin1Char(']')
                && itemText.at(3) == QLatin1Char(' ')) {
                const QChar mark = itemText.at(1).toLower();
                if (mark == QLatin1Char(' ') || mark == QLatin1Char('x')) {
                    task = true;
                    checked = mark == QLatin1Char('x');
                    itemText = itemText.mid(4);
                }
            }
            if (task) {
                html += QStringLiteral("<li class=\"task\"><input type=\"checkbox\" disabled%1> %2</li>")
                            .arg(checked ? QStringLiteral(" checked") : QString(),
                                 inlineHtml(itemText));
            } else {
                html += QStringLiteral("<li>%1</li>").arg(inlineHtml(itemText));
            }
            continue;
        }

        if (isTableStart(i)) {
            closeList();
            const QStringList headers = splitTableRow(trimmed);
            const QStringList seps = splitTableRow(lines.at(i + 1).trimmed());
            QStringList aligns;
            for (const QString &sep : seps) {
                const bool left = sep.startsWith(QLatin1Char(':'));
                const bool right = sep.endsWith(QLatin1Char(':'));
                aligns << (left && right ? QStringLiteral("center")
                                         : right ? QStringLiteral("right")
                                                 : QStringLiteral("left"));
            }
            auto cellAlign = [&aligns](int col) {
                return col < aligns.size() ? aligns.at(col) : QStringLiteral("left");
            };
            html += QStringLiteral("<table><thead><tr>");
            for (int c = 0; c < headers.size(); ++c) {
                html += QStringLiteral("<th style=\"text-align:%1\">%2</th>")
                            .arg(cellAlign(c), inlineHtml(headers.at(c)));
            }
            html += QStringLiteral("</tr></thead><tbody>");
            i += 2;
            while (i < lines.size()) {
                const QString row = lines.at(i).trimmed();
                if (row.isEmpty() || !row.contains(QLatin1Char('|')))
                    break;
                const QStringList cells = splitTableRow(row);
                html += QStringLiteral("<tr>");
                for (int c = 0; c < headers.size(); ++c) {
                    const QString cell = c < cells.size() ? cells.at(c) : QString();
                    html += QStringLiteral("<td style=\"text-align:%1\">%2</td>")
                                .arg(cellAlign(c), inlineHtml(cell));
                }
                html += QStringLiteral("</tr>");
                ++i;
            }
            html += QStringLiteral("</tbody></table>");
            --i;
            continue;
        }

        // 普通段落：连续行合并为一个段落
        closeList();
        QStringList paragraph;
        int j = i;
        while (j < lines.size()) {
            const QString cur = lines.at(j).trimmed();
            if (cur.isEmpty() || cur.startsWith(QStringLiteral("```")) || isHeading(cur)
                || cur.startsWith(QLatin1Char('>')) || isHr(cur) || isTableStart(j)) {
                break;
            }
            QString itemTagTmp;
            QString itemTextTmp;
            if (matchListItem(cur, &itemTagTmp, &itemTextTmp))
                break;
            paragraph << inlineHtml(cur);
            ++j;
        }
        if (!paragraph.isEmpty()) {
            html += QStringLiteral("<p>%1</p>").arg(paragraph.join(QStringLiteral("<br>")));
            i = j - 1;
        }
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

    // 工具栏：左侧切换按钮与文件状态，右侧保存与导出
    auto *toolbar = new QHBoxLayout;
    toolbar->setContentsMargins(4, 0, 4, 0);
    toolbar->setSpacing(10);

    m_toggle = new PillButton(QStringLiteral("预览"), QString(), m_editorPage);
    m_toggle->setVariant(PillButton::Variant::Outline);
    m_toggle->setPill(false);
    m_toggle->setTextPixelSize(12);
    m_toggle->setMinimumWidth(88);
    m_toggle->setFixedHeight(34);
    m_toggle->setToolTip(QStringLiteral("在编辑与预览之间切换"));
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

    m_saveButton = new PillButton(QStringLiteral("保存"), QStringLiteral("check"), m_editorPage);
    m_saveButton->setVariant(PillButton::Variant::Primary);
    m_saveButton->setTextPixelSize(12);
    m_saveButton->setIconSize(14);
    m_saveButton->setMinimumWidth(86);
    m_saveButton->setFixedHeight(34);
    m_saveButton->setToolTip(QStringLiteral("保存当前文件（Ctrl+S）"));
    connect(m_saveButton, &QAbstractButton::clicked, this, [this]() { saveFile(); });
    toolbar->addWidget(m_saveButton);

    auto *exportButton = new PillButton(QStringLiteral("导出 PDF"), QStringLiteral("download"), m_editorPage);
    exportButton->setVariant(PillButton::Variant::Outline);
    exportButton->setPill(false);
    exportButton->setTextPixelSize(12);
    exportButton->setIconSize(14);
    exportButton->setFixedHeight(34);
    exportButton->setMinimumWidth(104);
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
        if (ok) {
            if (m_stats)
                m_stats->setText(QStringLiteral("PDF 已导出"));
            QTimer::singleShot(2600, this, [this]() { updateStats(); });
        } else {
            QMessageBox::warning(this, QStringLiteral("导出失败"),
                                 QStringLiteral("PDF 导出失败，请确认预览已正常加载。"));
        }
    });

    card->body()->addWidget(m_stack, 1);
    contentLayout->addWidget(card, 1);

    m_mode->addWidget(m_editorPage);
    m_mode->setCurrentWidget(m_startPage);

    connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
        if (m_loading)
            return;
        const bool dirty = m_editor->toPlainText() != m_savedText;
        if (dirty != m_dirty) {
            m_dirty = dirty;
            updateEditorState();
        }
        scheduleRender();
    });

    auto *saveShortcut = new QShortcut(QKeySequence::Save, this);
    saveShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(saveShortcut, &QShortcut::activated, this, [this]() {
        if (m_mode && m_mode->currentWidget() == m_editorPage)
            saveFile();
    });
}

void MarkdownPage::toggleView()
{
    if (!m_stack)
        return;

    m_previewMode = !m_previewMode;
    m_stack->setCurrentWidget(m_previewMode ? static_cast<QWidget *>(m_preview)
                                            : static_cast<QWidget *>(m_editor));

    updateEditorState();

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
h5, h6 { color: @H4@; font-size: 15px; font-weight: 700; margin: 18px 0 6px; }
p { margin: 11px 0; }
a { color: @LINK@; text-decoration: none; }
a:hover { text-decoration: underline; }
strong { font-weight: 700; }
del { color: @MUTED@; }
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
    border: 1px solid @BORDER@;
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
li.task { list-style: none; margin-left: -20px; }
li.task input { margin-right: 6px; accent-color: @LINK@; vertical-align: middle; }
table { width: 100%; border-collapse: collapse; margin: 16px 0; font-size: 13.5px; }
th { background: @THEAD@; font-weight: 600; text-align: left; }
th, td { border: 1px solid @BORDER@; padding: 8px 14px; }
hr { border: none; border-top: 1px solid @BORDER@; margin: 28px 0; }
img { max-width: 100%; border-radius: 8px; }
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

void MarkdownPage::updateEditorState()
{
    if (m_toggle)
        m_toggle->setText(m_previewMode ? QStringLiteral("编辑") : QStringLiteral("预览"));

    if (m_viewLabel) {
        if (m_file.isEmpty()) {
            m_viewLabel->setText(QStringLiteral("未打开文件"));
            m_viewLabel->setToolTip(QString());
        } else {
            QStringList parts;
            parts << QFileInfo(m_file).fileName();
            if (m_dirty)
                parts << QStringLiteral("未保存");
            if (m_previewMode)
                parts << QStringLiteral("预览");
            else if (!m_dirty)
                parts << QStringLiteral("已保存");
            m_viewLabel->setText(parts.join(QStringLiteral(" · ")));
            m_viewLabel->setToolTip(m_file);
        }
    }

    if (m_saveButton)
        m_saveButton->setEnabled(m_dirty && !m_file.isEmpty());

    updateStats();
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
    if (!m_preview || !m_editor)
        return;

    const QString suggested = m_file.isEmpty()
        ? QStringLiteral("untitled.pdf")
        : QFileInfo(m_file).completeBaseName() + QStringLiteral(".pdf");
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出 PDF"), suggested, QStringLiteral("PDF 文件 (*.pdf)"));
    if (path.isEmpty())
        return;

    render();
    if (!m_previewMode)
        toggleView();

    auto *clock = new QElapsedTimer;
    clock->start();
    auto *timer = new QTimer(this);
    timer->setInterval(60);
    connect(timer, &QTimer::timeout, this, [this, path, timer, clock]() {
        const bool ready = m_preview && m_preview->isReady();
        if (!ready && clock->elapsed() < 4000)
            return;
        timer->stop();
        timer->deleteLater();
        delete clock;
        if (m_preview)
            m_preview->exportPdf(path);
    });
    timer->start();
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

    m_refreshFolderButton = new IconButton(QStringLiteral("refresh"), 28, 15, panel);
    m_refreshFolderButton->setToolTip(QStringLiteral("刷新文件列表"));
    m_refreshFolderButton->setEnabled(false);
    connect(m_refreshFolderButton, &QAbstractButton::clicked, this, &MarkdownPage::refreshTree);
    header->addWidget(m_refreshFolderButton);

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
    if (m_refreshFolderButton)
        m_refreshFolderButton->setEnabled(!m_folder.isEmpty());

    if (m_folder.isEmpty()) {
        m_tree->hide();
        m_emptyHint->show();
        m_emptyHint->setText(QStringLiteral("打开一个文件夹，这里会列出其中的 Markdown 文件。"));
        if (m_folderLabel)
            m_folderLabel->setToolTip(QString());
        return;
    }

    addTreeDirectory(nullptr, QDir(m_folder));
    m_tree->expandAll();
    m_folderLabel->setText(QDir(m_folder).dirName());
    m_folderLabel->setToolTip(m_folder);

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

bool MarkdownPage::maybeSave()
{
    if (!m_dirty || !m_editor)
        return true;

    const QString name =
        m_file.isEmpty() ? QStringLiteral("当前文档") : QFileInfo(m_file).fileName();
    const QMessageBox::StandardButton choice = QMessageBox::question(
        this, QStringLiteral("保存修改"),
        QStringLiteral("“%1” 有未保存的修改，是否保存？").arg(name),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (choice == QMessageBox::Cancel)
        return false;
    if (choice == QMessageBox::Discard) {
        if (m_editor && !m_file.isEmpty()) {
            m_loading = true;
            m_editor->setPlainText(m_savedText);
            m_loading = false;
            updateEditorState();
            render();
        } else {
            m_dirty = false;
            updateEditorState();
        }
        return true;
    }
    return saveFile();
}

bool MarkdownPage::saveFile()
{
    if (!m_editor)
        return false;

    if (m_file.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("保存失败"),
                             QStringLiteral("当前没有打开的文件。"));
        return false;
    }

    QSaveFile file(m_file);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"),
                             QStringLiteral("无法写入文件：\n%1").arg(m_file));
        return false;
    }

    const QString text = m_editor->toPlainText();
    QString output = text;
    if (m_crlf)
        output.replace(QStringLiteral("\n"), QStringLiteral("\r\n"));
    const QByteArray data = output.toUtf8();
    if (file.write(data) != data.size() || !file.commit()) {
        QMessageBox::warning(this, QStringLiteral("保存失败"),
                             QStringLiteral("写入文件失败：\n%1").arg(m_file));
        return false;
    }

    m_savedText = text;
    m_dirty = false;
    updateEditorState();
    return true;
}

void MarkdownPage::loadFile(const QString &path, bool remember)
{
    const QFileInfo pathInfo(path);
    if (!pathInfo.isFile())
        return;
    const QString absolute = pathInfo.absoluteFilePath();
    if (!m_file.isEmpty() && absolute == m_file) {
        showEditor();
        return;
    }
    if (!maybeSave())
        return;

    QFile file(absolute);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QStringLiteral("打开失败"),
                             QStringLiteral("无法读取文件：\n%1").arg(absolute));
        return;
    }

    const QByteArray raw = file.readAll();
    m_crlf = raw.contains("\r\n");
    QString text = QString::fromUtf8(raw);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    m_file = absolute;
    m_savedText = text;
    m_dirty = false;
    m_loading = true;
    if (m_editor)
        m_editor->setPlainText(text);
    m_loading = false;

    updateEditorState();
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
    if (!m_file.isEmpty() && absolute == m_file) {
        showEditor();
        return;
    }
    if (!maybeSave())
        return;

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

    const QString absolute = info.absoluteFilePath();
    if (absolute == m_folder && !m_file.isEmpty()) {
        showEditor();
        return;
    }
    if (!maybeSave())
        return;

    m_folder = absolute;
    const bool fileInside = !m_file.isEmpty()
        && m_file.startsWith(m_folder + QLatin1Char('/'), Qt::CaseInsensitive);
    if (!fileInside) {
        m_file.clear();
        m_savedText.clear();
        m_dirty = false;
        m_crlf = false;
        m_loading = true;
        if (m_editor)
            m_editor->clear();
        m_loading = false;
        updateEditorState();
        render();
    }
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
        QStringLiteral("打开 Markdown 文件或文件夹，直接编辑保存，并实时预览排版。"), card);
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
    m_recentLayout->setSpacing(4);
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
    m_foldersLayout->setSpacing(4);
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
    updateEditorState();
}

void MarkdownPage::showEditor()
{
    if (m_explorer)
        m_explorer->show();
    if (m_mode)
        m_mode->setCurrentWidget(m_editorPage);
    updateEditorState();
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
        QStringLiteral("QPushButton { padding: 0; border: none; border-radius: 10px;"
                       " background: transparent; }"
                       "QPushButton:hover { background: %1; }")
            .arg(dark ? QStringLiteral("rgba(255,255,255,0.07)") : QStringLiteral("#F2F2F5"));
    const QString nameStyle =
        QStringLiteral("color: %1; background: transparent;").arg(palette.text.name(QColor::HexRgb));
    const QString pathStyle =
        QStringLiteral("color: %1; background: transparent;").arg(palette.textFaint.name(QColor::HexRgb));

    auto addRow = [&](QVBoxLayout *layout, QWidget *parent, const QString &path, bool isFolder) {
        const QFileInfo info(path);
        auto *row = new QPushButton(parent);
        row->setCursor(Qt::PointingHandCursor);
        row->setFixedHeight(44);
        row->setToolTip(path);
        row->setStyleSheet(rowStyle);

        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(14, 0, 12, 0);
        line->setSpacing(10);

        auto *icon = new QLabel(row);
        icon->setFixedSize(18, 18);
        icon->setAlignment(Qt::AlignCenter);
        icon->setPixmap(icons::pixmap(isFolder ? QStringLiteral("folder") : QStringLiteral("file-text"),
                                      palette.textMuted, 16));
        icon->setAttribute(Qt::WA_TransparentForMouseEvents);
        line->addWidget(icon);

        auto *name = new QLabel(row);
        name->setFont(uiFont(12, QFont::DemiBold));
        name->setStyleSheet(nameStyle);
        name->setText(name->fontMetrics().elidedText(info.fileName(), Qt::ElideMiddle, 240));
        name->setToolTip(info.fileName());
        name->setAttribute(Qt::WA_TransparentForMouseEvents);
        line->addWidget(name);

        line->addStretch(1);

        auto *dir = new QLabel(row);
        dir->setFont(uiFont(11));
        dir->setStyleSheet(pathStyle);
        dir->setAlignment(Qt::AlignVCenter | Qt::AlignRight);
        dir->setText(dir->fontMetrics().elidedText(info.absolutePath(), Qt::ElideMiddle, 300));
        dir->setAttribute(Qt::WA_TransparentForMouseEvents);
        line->addWidget(dir);

        auto *arrow = new QLabel(row);
        arrow->setFixedSize(14, 14);
        arrow->setAlignment(Qt::AlignCenter);
        arrow->setPixmap(icons::pixmap(QStringLiteral("chevron-right"), palette.textFaint, 13));
        arrow->setAttribute(Qt::WA_TransparentForMouseEvents);
        line->addWidget(arrow);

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
