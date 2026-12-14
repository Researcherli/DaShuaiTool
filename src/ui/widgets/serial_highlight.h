#pragma once

#include <QColor>
#include <QJsonArray>
#include <QString>
#include <QSyntaxHighlighter>
#include <QVector>

class QTextDocument;
class QWidget;

namespace dsto {

/// 一条接收区高亮规则：命中后按前景/背景/加粗着色。
///
/// pattern 默认按普通文本匹配（忽略大小写）；regex=true 时按正则匹配。
struct HighlightRule
{
    QString pattern;
    bool regex = false;
    QColor foreground = QColor(0x17, 0x18, 0x1A);
    QColor background = QColor(Qt::transparent);
    bool bold = false;
    bool enabled = true;
};

/// 默认规则：时间戳、RX、TX 各自带底色，再加几个常见状态词。
QVector<HighlightRule> defaultHighlightRules();

QJsonArray highlightRulesToJson(const QVector<HighlightRule> &rules);
QVector<HighlightRule> highlightRulesFromJson(const QJsonArray &array);

/// 从设置里读规则，没有就返回默认规则。
QVector<HighlightRule> loadHighlightRules();
void saveHighlightRules(const QVector<HighlightRule> &rules);

/// 接收区高亮器，规则可在运行时替换。
class SerialLogHighlighter : public QSyntaxHighlighter
{
public:
    explicit SerialLogHighlighter(QTextDocument *document);

    void setActive(bool active);
    bool isActive() const { return m_active; }
    void setRules(const QVector<HighlightRule> &rules);

protected:
    void highlightBlock(const QString &text) override;

private:
    bool m_active = true;
    QVector<HighlightRule> m_rules;
};

/// 弹出高亮规则编辑框，返回 true 表示用户点了保存。
bool editHighlightRules(QWidget *parent, QVector<HighlightRule> *rules);

} // namespace dsto
