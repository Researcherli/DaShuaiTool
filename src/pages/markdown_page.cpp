#include "markdown_page.h"

#include "app/theme.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/webview.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextStream>
#include <QTimer>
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
    build();
    refreshTheme();

    if (m_editor)
        m_editor->setPlainText(kSample);

    render();

    // 调试参数：--preview 启动时直接显示预览，--file=<路径> 载入指定 Markdown
    const QStringList arguments = QCoreApplication::arguments();
    for (const QString &argument : arguments) {
        if (argument.startsWith(QStringLiteral("--file="))) {
            QFile file(argument.mid(7));
            if (file.open(QIODevice::ReadOnly))
                m_editor->setPlainText(QString::fromUtf8(file.readAll()));
        }
    }
    if (arguments.contains(QStringLiteral("--preview")))
        toggleView();

    connect(&Theme::instance(), &Theme::changed, this, &MarkdownPage::refreshTheme);
}

void MarkdownPage::build()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(metrics.pagePadding, 14, metrics.pagePadding, 24);
    root->setSpacing(12);

    // 工具栏：左侧切换按钮与状态，右侧操作
    auto *toolbar = new QHBoxLayout;
    toolbar->setContentsMargins(4, 0, 4, 0);
    toolbar->setSpacing(10);

    m_toggle = new PillButton(QStringLiteral("预览"), QString(), this);
    m_toggle->setPill(false);
    m_toggle->setTextPixelSize(12);
    m_toggle->setMinimumWidth(88);
    connect(m_toggle, &QAbstractButton::clicked, this, &MarkdownPage::toggleView);
    toolbar->addWidget(m_toggle);

    m_viewLabel = new QLabel(QStringLiteral("正在编辑"), this);
    m_viewLabel->setFont(uiFont(11));
    m_viewLabel->setObjectName(QStringLiteral("viewLabel"));
    toolbar->addWidget(m_viewLabel);

    toolbar->addStretch(1);

    m_stats = new QLabel(this);
    m_stats->setFont(uiFont(11));
    toolbar->addWidget(m_stats);

    auto *copyButton = new PillButton(QStringLiteral("复制 HTML"), QStringLiteral("copy"), this);
    copyButton->setPill(false);
    copyButton->setTextPixelSize(12);
    connect(copyButton, &QAbstractButton::clicked, this, &MarkdownPage::copyHtml);
    toolbar->addWidget(copyButton);

    auto *exportButton = new PillButton(QStringLiteral("导出 HTML"), QStringLiteral("download"), this);
    exportButton->setVariant(PillButton::Variant::Primary);
    exportButton->setTextPixelSize(12);
    connect(exportButton, &QAbstractButton::clicked, this, &MarkdownPage::exportHtml);
    toolbar->addWidget(exportButton);

    root->addLayout(toolbar);

    // 单一视图：编辑与预览共用这块区域
    auto *card = new GlassCard(this);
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

    card->body()->addWidget(m_stack, 1);
    root->addWidget(card, 1);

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
    font-family: "JetBrains Mono", "Sarasa Mono SC", "Cascadia Mono", Consolas, monospace;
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
    font-family: "JetBrains Mono", "Sarasa Mono SC", "Cascadia Mono", Consolas, monospace;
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
    font-family: "JetBrains Mono", "Sarasa Mono SC", "Cascadia Mono", Consolas, monospace; }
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

    applyEditorStyle();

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

void MarkdownPage::exportHtml()
{
    if (!m_editor)
        return;

    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出 HTML"), QStringLiteral("untitled.html"),
        QStringLiteral("HTML 文件 (*.html)"));
    if (path.isEmpty())
        return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return;

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream << buildPage(markdownToHtml(m_editor->toPlainText()));
}

void MarkdownPage::copyHtml()
{
    if (!m_editor)
        return;

    QGuiApplication::clipboard()->setText(buildPage(markdownToHtml(m_editor->toPlainText())));
}

} // namespace dsto
