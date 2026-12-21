#include "app/theme.h"
#include "core/settings_store.h"
#include "ui/widgets/serial_highlight.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QVBoxLayout>

namespace dsto {
namespace {

const QString kRulesKey = QStringLiteral("serial/highlightJson");

QString colorName(const QColor &color)
{
    return color.isValid() && color.alpha() > 0 ? color.name(QColor::HexRgb) : QString();
}

QColor colorFromName(const QJsonValue &value, const QColor &fallback)
{
    const QColor color(value.toString());
    return color.isValid() ? color : fallback;
}

} // namespace

QVector<HighlightRule> defaultHighlightRules()
{
    const bool dark = Theme::instance().isDark();
    QVector<HighlightRule> rules;

    // 数字
    HighlightRule number;
    number.pattern = QStringLiteral("\\b\\d+(?:\\.\\d+)?\\b");
    number.regex = true;
    number.foreground = dark ? QColor(0x7D, 0xD3, 0xFC) : QColor(0x0B, 0x84, 0xCC);
    rules.append(number);

    // 时间戳：浅色底 / 深色底
    HighlightRule stamp;
    stamp.pattern = QStringLiteral("^\\[\\d{2}:\\d{2}:\\d{2}\\.\\d{3}\\]|^\\[\\d{4}-\\d{2}-\\d{2} \\d{2}:\\d{2}:\\d{2}\\.\\d{3}\\]");
    stamp.regex = true;
    stamp.foreground = dark ? QColor(0xCB, 0xD5, 0xE1) : QColor(0x5E, 0x61, 0x66);
    stamp.background = dark ? QColor(0x1E, 0x29, 0x3B) : QColor(0xEE, 0xF0, 0xF3);
    rules.append(stamp);

    // 接收 / 发送方向：只改文字颜色，不铺底色
    HighlightRule rx;
    rx.pattern = QStringLiteral("RX:");
    rx.foreground = dark ? QColor(0x4A, 0xDE, 0x80) : QColor(0x0B, 0x8A, 0x5F);
    rx.bold = true;
    rules.append(rx);

    HighlightRule tx;
    tx.pattern = QStringLiteral("TX:");
    tx.foreground = dark ? QColor(0x7D, 0xD3, 0xFC) : QColor(0x0B, 0x84, 0xCC);
    tx.bold = true;
    rules.append(tx);

    // 常见状态词
    HighlightRule error;
    error.pattern = QStringLiteral("ERROR");
    error.foreground = QColor(0xFF, 0xFF, 0xFF);
    error.background = dark ? QColor(0xDC, 0x26, 0x26) : QColor(0xC8, 0x2E, 0x39);
    error.bold = true;
    rules.append(error);

    HighlightRule fail;
    fail.pattern = QStringLiteral("FAIL");
    fail.foreground = dark ? QColor(0xF8, 0x71, 0x71) : QColor(0xC8, 0x2E, 0x39);
    fail.bold = true;
    rules.append(fail);

    HighlightRule warn;
    warn.pattern = QStringLiteral("WARN");
    warn.foreground = dark ? QColor(0xFB, 0xBF, 0x24) : QColor(0xB9, 0x66, 0x00);
    warn.bold = true;
    rules.append(warn);

    HighlightRule ok;
    ok.pattern = QStringLiteral("OK");
    ok.foreground = dark ? QColor(0x4A, 0xDE, 0x80) : QColor(0x0B, 0x8A, 0x5F);
    ok.bold = true;
    rules.append(ok);

    return rules;
}

QJsonArray highlightRulesToJson(const QVector<HighlightRule> &rules)
{
    QJsonArray array;
    for (const HighlightRule &rule : rules) {
        QJsonObject object;
        object.insert(QStringLiteral("p"), rule.pattern);
        object.insert(QStringLiteral("re"), rule.regex);
        object.insert(QStringLiteral("fg"), colorName(rule.foreground));
        object.insert(QStringLiteral("bg"), colorName(rule.background));
        object.insert(QStringLiteral("b"), rule.bold);
        object.insert(QStringLiteral("on"), rule.enabled);
        array.append(object);
    }
    return array;
}

QVector<HighlightRule> highlightRulesFromJson(const QJsonArray &array)
{
    QVector<HighlightRule> rules;
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        HighlightRule rule;
        rule.pattern = object.value(QStringLiteral("p")).toString();
        if (rule.pattern.isEmpty())
            continue;
        rule.regex = object.value(QStringLiteral("re")).toBool();
        rule.foreground = colorFromName(object.value(QStringLiteral("fg")), QColor(0x17, 0x18, 0x1A));
        rule.background = colorFromName(object.value(QStringLiteral("bg")), QColor(Qt::transparent));
        if (!object.contains(QStringLiteral("bg")))
            rule.background = QColor(Qt::transparent);
        rule.bold = object.value(QStringLiteral("b")).toBool();
        rule.enabled = object.value(QStringLiteral("on")).toBool(true);
        rules.append(rule);
    }
    return rules;
}

QVector<HighlightRule> loadHighlightRules()
{
    const QString json = SettingsStore::instance().string(kRulesKey);
    if (!json.isEmpty()) {
        const QVector<HighlightRule> rules =
            highlightRulesFromJson(QJsonDocument::fromJson(json.toUtf8()).array());
        if (!rules.isEmpty())
            return rules;
    }
    return defaultHighlightRules();
}

void saveHighlightRules(const QVector<HighlightRule> &rules)
{
    SettingsStore::instance().setString(
        kRulesKey, QString::fromUtf8(QJsonDocument(highlightRulesToJson(rules))
                                         .toJson(QJsonDocument::Compact)));
}

SerialLogHighlighter::SerialLogHighlighter(QTextDocument *document)
    : QSyntaxHighlighter(document)
    , m_rules(loadHighlightRules())
{
}

void SerialLogHighlighter::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    rehighlight();
}

void SerialLogHighlighter::setRules(const QVector<HighlightRule> &rules)
{
    m_rules = rules;
    rehighlight();
}

void SerialLogHighlighter::highlightBlock(const QString &text)
{
    if (!m_active || text.isEmpty() || text.size() > 600)
        return;

    for (const HighlightRule &rule : m_rules) {
        if (!rule.enabled || rule.pattern.isEmpty())
            continue;
        if (rule.foreground.alpha() == 0 && rule.background.alpha() == 0 && !rule.bold)
            continue;

        QRegularExpression expression;
        if (rule.regex) {
            expression = QRegularExpression(rule.pattern);
        } else {
            expression = QRegularExpression(QRegularExpression::escape(rule.pattern),
                                            QRegularExpression::CaseInsensitiveOption);
        }
        if (!expression.isValid())
            continue;

        QTextCharFormat format;
        if (rule.foreground.alpha() > 0)
            format.setForeground(rule.foreground);
        if (rule.background.alpha() > 0)
            format.setBackground(rule.background);
        if (rule.bold)
            format.setFontWeight(QFont::DemiBold);

        auto it = expression.globalMatch(text);
        while (it.hasNext()) {
            const QRegularExpressionMatch match = it.next();
            if (match.capturedLength() <= 0)
                continue;
            setFormat(match.capturedStart(), match.capturedLength(), format);
        }
    }
}

// ---------------------------------------------------------------- 编辑对话框

namespace {

class HighlightRulesDialog : public QDialog
{
public:
    HighlightRulesDialog(QWidget *parent, const QVector<HighlightRule> &rules)
        : QDialog(parent)
        , m_rules(rules)
    {
        setWindowTitle(QStringLiteral("高亮规则"));
        resize(520, 460);

        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 16, 16, 16);
        layout->setSpacing(10);

        auto *hint = new QLabel(
            QStringLiteral("按顺序匹配：时间戳、RX、TX 默认带底色，可自行增删。\n"
                           "“正则”勾上后 pattern 按正则表达式解析，否则按普通文本匹配。"),
            this);
        hint->setWordWrap(true);
        layout->addWidget(hint);

        m_list = new QListWidget(this);
        m_list->setFixedHeight(160);
        layout->addWidget(m_list);

        auto *form = new QFormLayout;
        form->setSpacing(8);
        m_pattern = new QLineEdit(this);
        form->addRow(QStringLiteral("匹配内容"), m_pattern);

        auto *flags = new QHBoxLayout;
        m_regex = new QCheckBox(QStringLiteral("正则"), this);
        m_bold = new QCheckBox(QStringLiteral("加粗"), this);
        m_enabled = new QCheckBox(QStringLiteral("启用"), this);
        flags->addWidget(m_regex);
        flags->addWidget(m_bold);
        flags->addWidget(m_enabled);
        flags->addStretch(1);
        form->addRow(QStringLiteral("选项"), flags);

        auto *colors = new QHBoxLayout;
        m_foreground = new QPushButton(QStringLiteral("文字色"), this);
        m_background = new QPushButton(QStringLiteral("底色"), this);
        auto *clearBackground = new QPushButton(QStringLiteral("去掉底色"), this);
        colors->addWidget(m_foreground);
        colors->addWidget(m_background);
        colors->addWidget(clearBackground);
        colors->addStretch(1);
        form->addRow(QStringLiteral("颜色"), colors);
        layout->addLayout(form);

        auto *actions = new QHBoxLayout;
        auto *addButton = new QPushButton(QStringLiteral("新增"), this);
        auto *removeButton = new QPushButton(QStringLiteral("删除"), this);
        auto *upButton = new QPushButton(QStringLiteral("上移"), this);
        auto *downButton = new QPushButton(QStringLiteral("下移"), this);
        auto *resetButton = new QPushButton(QStringLiteral("恢复默认"), this);
        actions->addWidget(addButton);
        actions->addWidget(removeButton);
        actions->addWidget(upButton);
        actions->addWidget(downButton);
        actions->addStretch(1);
        actions->addWidget(resetButton);
        layout->addLayout(actions);

        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("保存"));
        buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);

        connect(m_list, &QListWidget::currentRowChanged, this, [this](int) { loadCurrent(); });
        connect(m_pattern, &QLineEdit::editingFinished, this, [this]() { applyFields(); });
        connect(m_regex, &QCheckBox::toggled, this, [this]() { applyFields(); });
        connect(m_bold, &QCheckBox::toggled, this, [this]() { applyFields(); });
        connect(m_enabled, &QCheckBox::toggled, this, [this]() { applyFields(); });
        connect(m_foreground, &QPushButton::clicked, this, [this]() {
            const int row = m_list->currentRow();
            if (row < 0 || row >= m_rules.size())
                return;
            const QColor color = QColorDialog::getColor(m_rules.at(row).foreground, this,
                                                        QStringLiteral("文字颜色"));
            if (!color.isValid())
                return;
            m_rules[row].foreground = color;
            refreshRow(row);
            updateColorButtons();
        });
        connect(m_background, &QPushButton::clicked, this, [this]() {
            const int row = m_list->currentRow();
            if (row < 0 || row >= m_rules.size())
                return;
            const QColor color = QColorDialog::getColor(
                m_rules.at(row).background.isValid() ? m_rules.at(row).background : QColor(0xEE, 0xF0, 0xF3),
                this, QStringLiteral("底色"));
            if (!color.isValid())
                return;
            m_rules[row].background = color;
            refreshRow(row);
            updateColorButtons();
        });
        connect(clearBackground, &QPushButton::clicked, this, [this]() {
            const int row = m_list->currentRow();
            if (row < 0 || row >= m_rules.size())
                return;
            m_rules[row].background = QColor(Qt::transparent);
            refreshRow(row);
            updateColorButtons();
        });
        connect(addButton, &QPushButton::clicked, this, [this]() {
            HighlightRule rule;
            rule.pattern = QStringLiteral("新规则");
            m_rules.append(rule);
            rebuildList();
            m_list->setCurrentRow(m_rules.size() - 1);
        });
        connect(removeButton, &QPushButton::clicked, this, [this]() {
            const int row = m_list->currentRow();
            if (row < 0 || row >= m_rules.size())
                return;
            m_rules.removeAt(row);
            rebuildList();
            m_list->setCurrentRow(qBound(0, row, m_rules.size() - 1));
        });
        connect(upButton, &QPushButton::clicked, this, [this]() { moveCurrent(-1); });
        connect(downButton, &QPushButton::clicked, this, [this]() { moveCurrent(1); });
        connect(resetButton, &QPushButton::clicked, this, [this]() {
            m_rules = defaultHighlightRules();
            rebuildList();
            m_list->setCurrentRow(0);
        });

        rebuildList();
        if (!m_rules.isEmpty())
            m_list->setCurrentRow(0);
        applyFields(); // 初始化控件状态
        loadCurrent();
    }

    QVector<HighlightRule> rules() const { return m_rules; }

private:
    void rebuildList()
    {
        m_list->clear();
        for (int i = 0; i < m_rules.size(); ++i) {
            auto *item = new QListWidgetItem(m_list);
            refreshRow(i);
            item->setData(Qt::UserRole, i);
        }
    }

    void refreshRow(int row)
    {
        if (row < 0 || row >= m_rules.size() || row >= m_list->count())
            return;
        const HighlightRule &rule = m_rules.at(row);
        QListWidgetItem *item = m_list->item(row);
        item->setText(QStringLiteral("%1  %2%3")
                          .arg(rule.enabled ? QStringLiteral("●") : QStringLiteral("○"),
                               rule.pattern,
                               rule.regex ? QStringLiteral("  [正则]") : QString()));
        item->setForeground(rule.foreground.alpha() > 0 ? rule.foreground
                                                        : QColor(0x17, 0x18, 0x1A));
        if (rule.background.alpha() > 0)
            item->setBackground(rule.background);
        else
            item->setBackground(QBrush(Qt::transparent));
    }

    void loadCurrent()
    {
        const int row = m_list->currentRow();
        const bool valid = row >= 0 && row < m_rules.size();
        m_pattern->setEnabled(valid);
        m_regex->setEnabled(valid);
        m_bold->setEnabled(valid);
        m_enabled->setEnabled(valid);
        m_foreground->setEnabled(valid);
        m_background->setEnabled(valid);
        if (!valid)
            return;

        const HighlightRule &rule = m_rules.at(row);
        m_pattern->setText(rule.pattern);
        m_regex->setChecked(rule.regex);
        m_bold->setChecked(rule.bold);
        m_enabled->setChecked(rule.enabled);
        updateColorButtons();
    }

    void updateColorButtons()
    {
        const int row = m_list->currentRow();
        if (row < 0 || row >= m_rules.size())
            return;
        const HighlightRule &rule = m_rules.at(row);
        m_foreground->setStyleSheet(
            QStringLiteral("QPushButton { border:1px solid #D5D7DC; border-radius:6px; padding:3px 10px;"
                           " background:%1; color:%2; }")
                .arg(rule.foreground.name(QColor::HexRgb),
                     rule.foreground.lightness() > 140 ? QStringLiteral("#17181A")
                                                       : QStringLiteral("#FFFFFF")));
        const bool hasBackground = rule.background.alpha() > 0;
        m_background->setStyleSheet(
            QStringLiteral("QPushButton { border:1px solid #D5D7DC; border-radius:6px; padding:3px 10px;"
                           " background:%1; color:%2; }")
                .arg(hasBackground ? rule.background.name(QColor::HexRgb) : QStringLiteral("#FFFFFF"),
                     hasBackground && rule.background.lightness() < 140 ? QStringLiteral("#FFFFFF")
                                                                        : QStringLiteral("#17181A")));
    }

    void applyFields()
    {
        const int row = m_list->currentRow();
        if (row < 0 || row >= m_rules.size())
            return;
        m_rules[row].pattern = m_pattern->text();
        m_rules[row].regex = m_regex->isChecked();
        m_rules[row].bold = m_bold->isChecked();
        m_rules[row].enabled = m_enabled->isChecked();
        refreshRow(row);
    }

    void moveCurrent(int delta)
    {
        const int row = m_list->currentRow();
        const int target = row + delta;
        if (row < 0 || target < 0 || target >= m_rules.size())
            return;
        m_rules.move(row, target);
        rebuildList();
        m_list->setCurrentRow(target);
    }

    QVector<HighlightRule> m_rules;
    QListWidget *m_list = nullptr;
    QLineEdit *m_pattern = nullptr;
    QCheckBox *m_regex = nullptr;
    QCheckBox *m_bold = nullptr;
    QCheckBox *m_enabled = nullptr;
    QPushButton *m_foreground = nullptr;
    QPushButton *m_background = nullptr;
};

} // namespace

bool editHighlightRules(QWidget *parent, QVector<HighlightRule> *rules)
{
    if (!rules)
        return false;

    HighlightRulesDialog dialog(parent, *rules);
    if (dialog.exec() != QDialog::Accepted)
        return false;

    *rules = dialog.rules();
    saveHighlightRules(*rules);
    return true;
}

} // namespace dsto
