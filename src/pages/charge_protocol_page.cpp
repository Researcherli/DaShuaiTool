#include "pages/charge_protocol_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/charge_cdc_client.h"
#include "core/charge_usb3_client.h"
#include "core/settings_store.h"
#include "ui/widgets/charge_wave_plot.h"
#include "ui/widgets/chevron_combo_box.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/status_pill.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QEnterEvent>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSerialPortInfo>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextEdit>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <deque>
#include <cmath>
#include <functional>
#include <utility>

namespace dsto {
namespace {

constexpr int kWaveGroupVbus = 1;
constexpr int kWaveGroupCc = 2;
constexpr int kWaveGroupDpdm = 3;

QString waveGroupName(int group)
{
    switch (group) {
    case kWaveGroupVbus:
        return QStringLiteral("VBUS");
    case kWaveGroupCc:
        return QStringLiteral("CC1 / CC2");
    case kWaveGroupDpdm:
        return QStringLiteral("D+ / D-");
    default:
        return QStringLiteral("波形");
    }
}

QString formatZoomFactor(double factor)
{
    if (factor >= 0.001 || factor < 0.00001)
        return QString::number(factor, 'g', 3);
    QString text = QString::number(factor, 'f', 5);
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

QString formatPointCount(int count)
{
    if (count < 10000)
        return QString::number(count);
    if (count < 1000000) {
        const double value = count / 1000.0;
        return QString::number(value, 'f', value >= 100.0 ? 0 : 1) + QLatin1Char('k');
    }
    const double value = count / 1000000.0;
    return QString::number(value, 'f', value >= 100.0 ? 0 : 1) + QLatin1Char('M');
}

QString formatDurationCompact(double seconds)
{
    seconds = qMax(0.0, seconds);
    if (seconds < 0.0005)
        return QStringLiteral("0s");
    if (seconds < 1.0)
        return QStringLiteral("%1ms").arg(qRound(seconds * 1000.0));
    if (seconds < 60.0) {
        QString text = QString::number(seconds, 'f', seconds < 10.0 ? 2 : 1);
        while (text.endsWith(QLatin1Char('0')))
            text.chop(1);
        if (text.endsWith(QLatin1Char('.')))
            text.chop(1);
        return text + QLatin1Char('s');
    }
    if (seconds < 3600.0) {
        const int total = int(std::llround(seconds));
        const int minutes = total / 60;
        const int secs = total % 60;
        if (secs == 0)
            return QStringLiteral("%1m").arg(minutes);
        return QStringLiteral("%1m%2s").arg(minutes).arg(secs, 2, 10, QLatin1Char('0'));
    }
    const int totalMinutes = int(std::llround(seconds / 60.0));
    const int hours = totalMinutes / 60;
    const int minutes = totalMinutes % 60;
    if (minutes == 0)
        return QStringLiteral("%1h").arg(hours);
    return QStringLiteral("%1h%2m").arg(hours).arg(minutes, 2, 10, QLatin1Char('0'));
}

QString waveGroupCommand(int group)
{
    switch (group) {
    case kWaveGroupVbus:
        return QStringLiteral("wave vbus");
    case kWaveGroupCc:
        return QStringLiteral("wave cc");
    case kWaveGroupDpdm:
        return QStringLiteral("wave dpdm");
    default:
        return QStringLiteral("wave off");
    }
}

/// 协议命令卡片：两行文字 + 可选图标，悬停高亮。
class ActionTile : public QAbstractButton
{
public:
    ActionTile(const QString &title, const QString &subtitle, const QString &iconName,
               QWidget *parent = nullptr)
        : QAbstractButton(parent)
        , m_title(title)
        , m_subtitle(subtitle)
        , m_iconName(iconName)
    {
        setText(title);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover, true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMinimumHeight(56);
        setMinimumWidth(80);
        connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    }

    void setHighlighted(bool highlighted)
    {
        if (m_highlighted == highlighted)
            return;
        m_highlighted = highlighted;
        update();
    }

protected:
    void enterEvent(QEnterEvent *event) override
    {
        QAbstractButton::enterEvent(event);
        update();
    }

    void leaveEvent(QEvent *event) override
    {
        QAbstractButton::leaveEvent(event);
        update();
    }

    void paintEvent(QPaintEvent *) override
    {
        const Palette &palette = Theme::instance().palette();
        const bool dark = palette.window.lightness() < 128;
        const bool hover = underMouse() && isEnabled();

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(box, 14.0, 14.0);

        QColor fill;
        QColor border;
        QColor titleColor;
        QColor subColor;
        if (!isEnabled()) {
            fill = dark ? QColor(255, 255, 255, 12) : QColor(12, 16, 26, 8);
            border = Theme::withAlpha(palette.border, 0.9);
            titleColor = palette.textMuted;
            subColor = palette.textFaint;
        } else if (m_highlighted) {
            fill = Theme::withAlpha(palette.accent,
                                    dark ? (hover ? 0.22 : 0.15) : (hover ? 0.14 : 0.09));
            border = Theme::withAlpha(palette.accent, hover ? 0.62 : 0.42);
            titleColor = palette.accent;
            subColor = palette.textMuted;
        } else {
            if (dark) {
                fill = QColor(255, 255, 255, hover ? 18 : 10);
                border = hover ? palette.borderStrong : palette.border;
            } else {
                fill = hover ? QColor(0xF2, 0xF4, 0xF8) : QColor(0xFF, 0xFF, 0xFF);
                border = hover ? palette.borderStrong : palette.border;
            }
            titleColor = palette.text;
            subColor = dark ? Theme::blend(palette.textMuted, palette.text, 0.3) : palette.textMuted;
        }

        painter.fillPath(path, fill);
        painter.setPen(QPen(border, 1.0));
        painter.drawPath(path);

        qreal left = box.left() + 12.0;
        if (!m_iconName.isEmpty() && isEnabled()) {
            const QColor iconColor =
                m_highlighted ? palette.accent : (dark ? QColor(0xCF, 0xD8, 0xE6) : palette.textMuted);
            const QPixmap pixmap = icons::pixmap(m_iconName, iconColor, 18);
            if (!pixmap.isNull()) {
                const QSize logical = pixmap.deviceIndependentSize().toSize();
                painter.drawPixmap(QPoint(qRound(left),
                                          qRound(box.center().y() - logical.height() / 2.0)),
                                   pixmap);
                left += logical.width() + 8.0;
            }
        }

        const qreal textWidth = box.right() - 10.0 - left;
        if (textWidth <= 8.0)
            return;

        const QFont titleFont = uiFont(12, QFont::DemiBold);
        const QFont subFont = uiFont(10);
        const QFontMetrics titleMetrics(titleFont);
        const QFontMetrics subMetrics(subFont);
        const qreal totalHeight = titleMetrics.height() + 2.0 + subMetrics.height();
        const qreal top = box.center().y() - totalHeight / 2.0;

        painter.setFont(titleFont);
        painter.setPen(titleColor);
        painter.drawText(QRectF(left, top, textWidth, titleMetrics.height()),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         titleMetrics.elidedText(m_title, Qt::ElideRight, int(textWidth)));

        painter.setFont(subFont);
        painter.setPen(subColor);
        painter.drawText(QRectF(left, top + titleMetrics.height() + 2.0, textWidth,
                                subMetrics.height()),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         subMetrics.elidedText(m_subtitle, Qt::ElideRight, int(textWidth)));
    }

private:
    QString m_title;
    QString m_subtitle;
    QString m_iconName;
    bool m_highlighted = false;
};

QFont consoleMonoFont(int pixelSize)
{
    QFont font(QStringLiteral("Consolas"));
    font.setStyleHint(QFont::Monospace);
    font.setPixelSize(pixelSize);
    font.setKerning(false);
    return font;
}

QString consoleByteText(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
}

/// 只拦截 Ctrl+滚轮用于缩放字号，普通滚轮照常翻日志。
class ConsoleLogView : public QPlainTextEdit
{
public:
    using QPlainTextEdit::QPlainTextEdit;
    std::function<void(int)> onZoomStep;

protected:
    void wheelEvent(QWheelEvent *event) override
    {
        if (event->modifiers() & Qt::ControlModifier) {
            const int dy = event->angleDelta().y();
            if (dy != 0 && onZoomStep)
                onZoomStep(dy > 0 ? 1 : -1);
            event->accept();
            return;
        }
        QPlainTextEdit::wheelEvent(event);
    }
};

/// 支持 ↑/↓ 翻阅历史命令的单行输入框。
class CommandLineEdit : public QLineEdit
{
public:
    using QLineEdit::QLineEdit;
    std::function<void()> onHistoryUp;
    std::function<void()> onHistoryDown;

protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Up) {
            if (onHistoryUp)
                onHistoryUp();
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Down) {
            if (onHistoryDown) {
                onHistoryDown();
            }
            event->accept();
            return;
        }
        QLineEdit::keyPressEvent(event);
    }
};

} // namespace

/// 分段切换控件：用于连接方式（CDC / USB3）与波形采集分组切换。
class SegmentSwitcher : public QWidget
{
public:
    SegmentSwitcher(const QStringList &labels, const QStringList &iconNames, int minItemWidth,
                    QWidget *parent = nullptr)
        : QWidget(parent)
        , m_labels(labels)
        , m_icons(iconNames)
    {
        setFixedHeight(36);
        setCursor(Qt::PointingHandCursor);
        setMouseTracking(true);
        const QFontMetrics metrics(uiFont(12, QFont::DemiBold));
        int total = 6;
        for (int i = 0; i < m_labels.size(); ++i) {
            const bool hasIcon = i < m_icons.size() && !m_icons.at(i).isEmpty();
            const int content = metrics.horizontalAdvance(m_labels.at(i)) + (hasIcon ? 21 : 0);
            const int width = qMax(minItemWidth, content + 24);
            m_widths.append(width);
            total += width;
        }
        setFixedSize(total, 36);
        connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    }

    void setCurrentIndex(int index)
    {
        index = qBound(-1, index, int(m_labels.size()) - 1);
        if (m_current == index)
            return;
        m_current = index;
        update();
    }

    int currentIndex() const { return m_current; }

    std::function<void(int)> onActivated;

protected:
    void paintEvent(QPaintEvent *) override
    {
        const Palette &palette = Theme::instance().palette();
        const bool dark = palette.window.lightness() < 128;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath container;
        container.addRoundedRect(box, 12.0, 12.0);
        painter.fillPath(container, palette.surfaceSunken);
        painter.setPen(QPen(palette.border, 1.0));
        painter.drawPath(container);

        qreal x = box.left() + 3.0;
        for (int i = 0; i < m_labels.size(); ++i) {
            const QRectF item(x, box.top() + 3.0, m_widths.at(i), box.height() - 6.0);
            QColor fill = Qt::transparent;
            QColor edge = Qt::transparent;
            QColor foreground = palette.textMuted;
            if (i == m_current && isEnabled()) {
                fill = dark ? Theme::withAlpha(palette.accent, 0.18) : QColor(255, 255, 255);
                edge = dark ? Theme::withAlpha(palette.accent, 0.45) : palette.border;
                foreground = palette.accent;
            } else if (i == m_hover && isEnabled()) {
                fill = dark ? Theme::withAlpha(QColor(255, 255, 255), 0.055)
                            : Theme::withAlpha(QColor(12, 16, 26), 0.045);
                foreground = Theme::blend(palette.textMuted, palette.text, 0.65);
            }
            if (!isEnabled())
                foreground = palette.textFaint;

            if (fill.alpha() > 0) {
                painter.setPen(QPen(edge, 1.0));
                painter.setBrush(fill);
                painter.drawRoundedRect(item, 9.0, 9.0);
            }

            const QFont font = uiFont(12, i == m_current ? QFont::DemiBold : QFont::Medium);
            const QFontMetrics metrics(font);
            const bool hasIcon = i < m_icons.size() && !m_icons.at(i).isEmpty();
            constexpr int iconSize = 15;
            const int contentWidth =
                metrics.horizontalAdvance(m_labels.at(i)) + (hasIcon ? iconSize + 6 : 0);
            qreal cursorX = item.center().x() - contentWidth / 2.0;
            if (hasIcon) {
                const QPixmap icon = icons::pixmap(m_icons.at(i), foreground, iconSize);
                if (!icon.isNull()) {
                    const QSize logical = icon.deviceIndependentSize().toSize();
                    painter.drawPixmap(QPoint(qRound(cursorX),
                                              qRound(item.center().y() - logical.height() / 2.0)),
                                       icon);
                }
                cursorX += iconSize + 6.0;
            }
            painter.setFont(font);
            painter.setPen(foreground);
            painter.drawText(QRectF(cursorX, item.top(), item.right() - cursorX, item.height()),
                             Qt::AlignVCenter | Qt::AlignLeft, m_labels.at(i));
            x += m_widths.at(i);
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int index = indexAt(event->position());
        if (index != m_hover) {
            m_hover = index;
            update();
        }
        QWidget::mouseMoveEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        if (m_hover != -1) {
            m_hover = -1;
            update();
        }
        QWidget::leaveEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && isEnabled()) {
            const int index = indexAt(event->position());
            if (index >= 0 && onActivated)
                onActivated(index);
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

private:
    int indexAt(const QPointF &pos) const
    {
        if (!rect().contains(pos.toPoint()))
            return -1;
        qreal x = 3.5;
        for (int i = 0; i < m_widths.size(); ++i) {
            if (pos.x() >= x && pos.x() < x + m_widths.at(i))
                return i;
            x += m_widths.at(i);
        }
        return -1;
    }

    QStringList m_labels;
    QStringList m_icons;
    QVector<int> m_widths;
    int m_current = -1;
    int m_hover = -1;
};

/// 串口助手式控制台：等宽日志、行缓冲分包、过滤/搜索、字号缩放、历史命令与导出。
class ChargeConsolePanel : public GlassCard
{
public:
    explicit ChargeConsolePanel(QWidget *parent = nullptr);
    ~ChargeConsolePanel() override = default;

    std::function<bool(const QString &)> onSendCommand;

    void appendRx(const QString &text);
    void appendTx(const QString &line);
    void appendLocal(const QString &text);
    void setPlaceholder(const QString &text);
    void refreshTheme();

private:
    struct LogEntry
    {
        enum class Kind { Rx, Tx, Sys } kind = Kind::Rx;
        QString text;
        QString stamp;
    };

    void applyFontSize(int pixelSize, bool persist);
    void scrollToBottom();
    void updateBottomFollowState();
    void flushPartialRx();
    void pushEntry(const LogEntry &entry);
    void flushPendingRender();
    void insertEntriesBatch(const QList<LogEntry> &batch);
    bool passesFilter(const LogEntry &entry) const;
    QString renderLine(const LogEntry &entry) const;
    void rebuildView(bool keepScrollPosition = true);
    void updateSearchHighlights();
    void findNextMatch(bool backward);
    void copyText();
    void exportLog();
    void clearAll();
    void submitInput();
    void pushHistory(const QString &command);
    void rebuildHistoryCombo();
    void persistHistory();
    void recallHistory(int step);
    void updateStatsLabel();
    QString currentStamp();
    QColor colorForEntry(const LogEntry &entry) const;

    static constexpr int kMaxEntries = 20000;
    static constexpr int kMaxHistory = 50;

    ConsoleLogView *m_view = nullptr;
    QLabel *m_titleLabel = nullptr;
    QVector<QLabel *> m_mutedLabels;
    PillButton *m_fontResetButton = nullptr;
    PillButton *m_bottomButton = nullptr;
    QLabel *m_statsLabel = nullptr;
    QLabel *m_matchLabel = nullptr;
    QLineEdit *m_filterEdit = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QCheckBox *m_showRxCheck = nullptr;
    QCheckBox *m_showTxCheck = nullptr;
    QCheckBox *m_timestampCheck = nullptr;
    QCheckBox *m_autoScrollCheck = nullptr;
    QCheckBox *m_wrapCheck = nullptr;
    CommandLineEdit *m_input = nullptr;
    QComboBox *m_historyCombo = nullptr;

    QTimer *m_partialTimer = nullptr;
    QTimer *m_renderTimer = nullptr;
    QTimer *m_filterTimer = nullptr;
    QTimer *m_searchTimer = nullptr;
    QTimer *m_statsTimer = nullptr;

    std::deque<LogEntry> m_entries;
    QList<LogEntry> m_pendingRender;
    QString m_rxPartial;
    QStringList m_history;
    int m_historyIndex = -1;
    QString m_historyDraft;

    int m_fontPixelSize = 13;
    bool m_stickToBottom = true;
    bool m_programmaticScroll = false;
    bool m_rebuilding = false;
    qint64 m_rxBytes = 0;
    qint64 m_txBytes = 0;
    qint64 m_lastStampMs = 0;
    QString m_cachedStamp;
    QString m_filterText;
};

ChargeConsolePanel::ChargeConsolePanel(QWidget *parent)
    : GlassCard(parent)
{
    setObjectName(QStringLiteral("chargeConsoleCard"));
    setRadius(20);
    setContentMargins(QMargins(16, 12, 16, 14));
    setSpacing(8);
    setMinimumWidth(460);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    SettingsStore &settings = SettingsStore::instance();
    m_fontPixelSize = qBound(10, settings.integer(QStringLiteral("chargeConsole/fontSize"), 14), 28);

    auto makeButton = [this](const QString &text, const QString &tip, int width) {
        auto *btn = new PillButton(text, QString(), this);
        btn->setVariant(PillButton::Variant::Ghost);
        btn->setPill(false);
        btn->setTextPixelSize(11);
        btn->setFixedHeight(28);
        btn->setMinimumWidth(width);
        btn->setToolTip(tip);
        return btn;
    };
    auto makeCheck = [this](const QString &text, const QString &tip, bool checked) {
        auto *box = new QCheckBox(text, this);
        box->setToolTip(tip);
        box->setChecked(checked);
        box->setCursor(Qt::PointingHandCursor);
        return box;
    };
    auto makeFieldLabel = [this](const QString &text) {
        auto *label = new QLabel(text, this);
        label->setFont(uiFont(11, QFont::Normal));
        m_mutedLabels.append(label);
        return label;
    };

    // 第一行：标题 + 快速查询 + 字号缩放 + 导出/清空
    auto *row1 = new QHBoxLayout;
    row1->setContentsMargins(0, 0, 0, 0);
    row1->setSpacing(5);
    m_titleLabel = new QLabel(QStringLiteral("控制台"), this);
    m_titleLabel->setFont(uiFont(14, QFont::Bold));
    row1->addWidget(m_titleLabel, 0, Qt::AlignVCenter);
    row1->addStretch(1);

    m_bottomButton = makeButton(QStringLiteral("到底"), QStringLiteral("回到日志底部并恢复自动跟随"), 42);
    connect(m_bottomButton, &QAbstractButton::clicked, this, [this]() {
        m_stickToBottom = true;
        scrollToBottom();
    });
    row1->addWidget(m_bottomButton);

    auto *fontDownBtn = makeButton(QStringLiteral("A-"), QStringLiteral("缩小日志字号（或按住 Ctrl 滚轮向下）"), 30);
    m_fontResetButton = makeButton(QString::number(m_fontPixelSize),
                                   QStringLiteral("点击恢复默认字号 14px；也可在日志框内 Ctrl + 滚轮 缩放"), 32);
    auto *fontUpBtn = makeButton(QStringLiteral("A+"), QStringLiteral("放大日志字号（或按住 Ctrl 滚轮向上）"), 30);
    fontUpBtn->setObjectName(QStringLiteral("chargeFontUpBtn"));
    connect(fontDownBtn, &QAbstractButton::clicked, this, [this]() { applyFontSize(m_fontPixelSize - 1, true); });
    connect(m_fontResetButton, &QAbstractButton::clicked, this, [this]() { applyFontSize(14, true); });
    connect(fontUpBtn, &QAbstractButton::clicked, this, [this]() { applyFontSize(m_fontPixelSize + 1, true); });
    row1->addWidget(fontDownBtn);
    row1->addWidget(m_fontResetButton);
    row1->addWidget(fontUpBtn);

    auto *copyBtn = makeButton(QStringLiteral("复制"), QStringLiteral("复制选中文字；未选中则复制当前全部显示内容"), 44);
    connect(copyBtn, &QAbstractButton::clicked, this, &ChargeConsolePanel::copyText);
    row1->addWidget(copyBtn);
    auto *exportBtn = makeButton(QStringLiteral("导出"), QStringLiteral("将当前显示的日志导出为 .log 文件"), 44);
    connect(exportBtn, &QAbstractButton::clicked, this, &ChargeConsolePanel::exportLog);
    row1->addWidget(exportBtn);
    auto *clearBtn = makeButton(QStringLiteral("清空"), QStringLiteral("清空日志显示与计数"), 44);
    connect(clearBtn, &QAbstractButton::clicked, this, &ChargeConsolePanel::clearAll);
    row1->addWidget(clearBtn);
    body()->addLayout(row1);

    // 第二行：关键字过滤 + 搜索定位（左右自适应拉伸，不会挤压）
    auto *row2 = new QHBoxLayout;
    row2->setContentsMargins(0, 0, 0, 0);
    row2->setSpacing(6);
    row2->addWidget(makeFieldLabel(QStringLiteral("过滤")));
    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setObjectName(QStringLiteral("chargeConsoleFilter"));
    m_filterEdit->setPlaceholderText(QStringLiteral("过滤关键字"));
    m_filterEdit->setClearButtonEnabled(true);
    m_filterEdit->setFixedHeight(28);
    m_filterEdit->setMinimumWidth(80);
    row2->addWidget(m_filterEdit, 1);

    row2->addSpacing(4);
    row2->addWidget(makeFieldLabel(QStringLiteral("搜索")));
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(QStringLiteral("查找并跳转"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setFixedHeight(28);
    m_searchEdit->setFixedWidth(124);
    row2->addWidget(m_searchEdit, 0);
    m_matchLabel = new QLabel(QString(), this);
    m_matchLabel->setFont(uiFont(10));
    m_matchLabel->setFixedWidth(54);
    m_matchLabel->setAlignment(Qt::AlignCenter);
    m_mutedLabels.append(m_matchLabel);
    row2->addWidget(m_matchLabel);
    auto *prevBtn = makeButton(QStringLiteral("↑"), QStringLiteral("上一个匹配项（Shift+Enter 同上）"), 28);
    auto *nextBtn = makeButton(QStringLiteral("↓"), QStringLiteral("下一个匹配项（Enter）"), 28);
    connect(prevBtn, &QAbstractButton::clicked, this, [this]() { findNextMatch(true); });
    connect(nextBtn, &QAbstractButton::clicked, this, [this]() { findNextMatch(false); });
    connect(m_searchEdit, &QLineEdit::returnPressed, this, [this]() {
        findNextMatch(QGuiApplication::keyboardModifiers() & Qt::ShiftModifier);
    });
    row2->addWidget(prevBtn);
    row2->addWidget(nextBtn);
    body()->addLayout(row2);

    // 第三行：串口助手常用显示开关（统计移到底部发送行，避免挤压开关文字）
    auto *row3 = new QHBoxLayout;
    row3->setContentsMargins(0, 0, 0, 0);
    row3->setSpacing(8);
    m_showRxCheck = makeCheck(QStringLiteral("RX"), QStringLiteral("显示接收数据（只影响显示，后台记录保留）"),
                              settings.boolean(QStringLiteral("chargeConsole/showRx"), true));
    m_showTxCheck = makeCheck(QStringLiteral("TX"), QStringLiteral("显示本地发送命令（只影响显示）"),
                              settings.boolean(QStringLiteral("chargeConsole/showTx"), true));
    m_timestampCheck = makeCheck(QStringLiteral("时间戳"), QStringLiteral("每行前加 HH:mm:ss.zzz 时间戳"),
                                 settings.boolean(QStringLiteral("chargeConsole/timestamp"), true));
    m_autoScrollCheck = makeCheck(QStringLiteral("自动滚动"), QStringLiteral("在底部时自动跟随；上翻查看历史时自动暂停"),
                                  settings.boolean(QStringLiteral("chargeConsole/autoScroll"), true));
    m_wrapCheck = makeCheck(QStringLiteral("换行"), QStringLiteral("长行自动换行（默认关闭以保持表格对齐）"),
                            settings.boolean(QStringLiteral("chargeConsole/wrap"), false));
    for (QCheckBox *box : {m_showRxCheck, m_showTxCheck, m_timestampCheck, m_autoScrollCheck, m_wrapCheck})
        row3->addWidget(box);
    row3->addStretch(1);
    body()->addLayout(row3);

    // 大号等宽接收区
    m_view = new ConsoleLogView(this);
    m_view->setObjectName(QStringLiteral("chargeLog"));
    m_view->setReadOnly(true);
    m_view->setUndoRedoEnabled(false);
    m_view->setMaximumBlockCount(kMaxEntries);
    m_view->setLineWrapMode(m_wrapCheck->isChecked() ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    m_view->setPlaceholderText(QStringLiteral("连接设备后，设备回显与发送记录将实时显示在这里\nCtrl + 滚轮缩放字号，鼠标上翻可暂停自动滚动"));
    m_view->onZoomStep = [this](int step) { applyFontSize(m_fontPixelSize + step, true); };
    body()->addWidget(m_view, 1);

    connect(m_view->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        if (m_programmaticScroll || m_rebuilding)
            return;
        m_stickToBottom = (value >= m_view->verticalScrollBar()->maximum() - 4);
        updateBottomFollowState();
    });

    // 底部发送栏：命令 + 历史下拉 + 发送
    auto *sendRow = new QHBoxLayout;
    sendRow->setContentsMargins(0, 0, 0, 0);
    sendRow->setSpacing(8);
    sendRow->addWidget(makeFieldLabel(QStringLiteral("命令")));
    m_input = new CommandLineEdit(this);
    m_input->setPlaceholderText(QStringLiteral("输入命令"));
    m_input->setToolTip(QStringLiteral("输入命令后按 Enter 或点击发送；↑/↓ 翻历史命令（最长 127 字符，行尾固定 LF \\n）"));
    m_input->setMaxLength(127);
    m_input->setFixedHeight(34);
    connect(m_input, &QLineEdit::returnPressed, this, &ChargeConsolePanel::submitInput);
    m_input->onHistoryUp = [this]() { recallHistory(-1); };
    m_input->onHistoryDown = [this]() { recallHistory(1); };
    sendRow->addWidget(m_input, 1);

    m_statsLabel = new QLabel(this);
    m_statsLabel->setFont(uiFont(10));
    m_statsLabel->setFixedWidth(112);
    m_statsLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_mutedLabels.append(m_statsLabel);
    sendRow->addWidget(m_statsLabel);

    m_historyCombo = new QComboBox(this);
    m_historyCombo->setFixedHeight(34);
    m_historyCombo->setFixedWidth(104);
    m_historyCombo->setToolTip(QStringLiteral("最近发送过的命令，选中填入输入框"));
    connect(m_historyCombo, qOverload<int>(&QComboBox::activated), this, [this](int index) {
        if (index > 0)
            m_input->setText(m_historyCombo->itemData(index).toString());
        QSignalBlocker blocker(m_historyCombo);
        m_historyCombo->setCurrentIndex(0);
        m_input->setFocus();
    });
    sendRow->addWidget(m_historyCombo);

    auto *sendButton = new PillButton(QStringLiteral("发送"), QString(), this);
    sendButton->setVariant(PillButton::Variant::Primary);
    sendButton->setPill(false);
    sendButton->setTextPixelSize(11);
    sendButton->setFixedHeight(34);
    sendButton->setMinimumWidth(80);
    connect(sendButton, &QAbstractButton::clicked, this, &ChargeConsolePanel::submitInput);
    sendRow->addWidget(sendButton);
    body()->addLayout(sendRow);

    // 定时器：50ms 刷新无换行残行；30ms 合并帧批量渲染日志；过滤/搜索防抖；1s 刷新统计
    m_partialTimer = new QTimer(this);
    m_partialTimer->setSingleShot(true);
    m_partialTimer->setInterval(50);
    connect(m_partialTimer, &QTimer::timeout, this, &ChargeConsolePanel::flushPartialRx);

    m_renderTimer = new QTimer(this);
    m_renderTimer->setSingleShot(true);
    m_renderTimer->setInterval(30);
    connect(m_renderTimer, &QTimer::timeout, this, &ChargeConsolePanel::flushPendingRender);

    m_filterTimer = new QTimer(this);
    m_filterTimer->setSingleShot(true);
    m_filterTimer->setInterval(150);
    connect(m_filterTimer, &QTimer::timeout, this, [this]() { rebuildView(true); });
    m_filterText = m_filterEdit->text().trimmed();
    connect(m_filterEdit, &QLineEdit::textChanged, this, [this]() {
        m_filterText = m_filterEdit->text().trimmed();
        m_filterTimer->start();
    });

    m_searchTimer = new QTimer(this);
    m_searchTimer->setSingleShot(true);
    m_searchTimer->setInterval(160);
    connect(m_searchTimer, &QTimer::timeout, this, &ChargeConsolePanel::updateSearchHighlights);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this]() { m_searchTimer->start(); });

    m_statsTimer = new QTimer(this);
    m_statsTimer->setInterval(1000);
    connect(m_statsTimer, &QTimer::timeout, this, [this]() {
        updateStatsLabel();
    });
    m_statsTimer->start();

    // 显示开关持久化
    auto saveBool = [](const char *key, bool value) { SettingsStore::instance().setBool(QString::fromLatin1(key), value); };
    connect(m_showRxCheck, &QCheckBox::toggled, this, [this, saveBool](bool v) { saveBool("chargeConsole/showRx", v); rebuildView(true); });
    connect(m_showTxCheck, &QCheckBox::toggled, this, [this, saveBool](bool v) { saveBool("chargeConsole/showTx", v); rebuildView(true); });
    connect(m_timestampCheck, &QCheckBox::toggled, this, [this, saveBool](bool v) { saveBool("chargeConsole/timestamp", v); rebuildView(true); });
    connect(m_wrapCheck, &QCheckBox::toggled, this, [this, saveBool](bool v) { saveBool("chargeConsole/wrap", v); m_view->setLineWrapMode(v ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap); });
    connect(m_autoScrollCheck, &QCheckBox::toggled, this, [this, saveBool](bool v) {
        saveBool("chargeConsole/autoScroll", v);
        if (v) {
            m_stickToBottom = true;
            scrollToBottom();
        }
        updateBottomFollowState();
    });

    const QString savedHistory = settings.string(QStringLiteral("chargeConsole/history"));
    if (!savedHistory.isEmpty())
        m_history = savedHistory.split(QLatin1Char('\n'), Qt::SkipEmptyParts).mid(0, kMaxHistory);
    rebuildHistoryCombo();

    applyFontSize(m_fontPixelSize, false);
    updateStatsLabel();
    updateBottomFollowState();
    refreshTheme();
    connect(&Theme::instance(), &Theme::changed, this, [this]() { refreshTheme(); });
}

void ChargeConsolePanel::applyFontSize(int pixelSize, bool persist)
{
    m_fontPixelSize = qBound(10, pixelSize, 28);
    const QFont font = consoleMonoFont(m_fontPixelSize);
    m_view->setUpdatesEnabled(false);
    m_view->setFont(font);
    m_view->document()->setDefaultFont(font);
    m_view->setUpdatesEnabled(true);
    if (m_fontResetButton)
        m_fontResetButton->setText(QString::number(m_fontPixelSize));
    if (persist)
        SettingsStore::instance().setInt(QStringLiteral("chargeConsole/fontSize"), m_fontPixelSize);
}

void ChargeConsolePanel::scrollToBottom()
{
    QScrollBar *bar = m_view->verticalScrollBar();
    m_programmaticScroll = true;
    bar->setValue(bar->maximum());
    m_programmaticScroll = false;
    updateBottomFollowState();
}

void ChargeConsolePanel::updateBottomFollowState()
{
    if (m_bottomButton) {
        const bool needJump = m_autoScrollCheck->isChecked() && !m_stickToBottom;
        m_bottomButton->setEnabled(needJump);
    }
}

void ChargeConsolePanel::appendRx(const QString &text)
{
    if (text.isEmpty())
        return;
    const int bytes = text.toUtf8().size();
    m_rxBytes += bytes;

    m_rxPartial += text;
    m_rxPartial.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    m_rxPartial.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    int start = 0;
    while (true) {
        const int end = m_rxPartial.indexOf(QLatin1Char('\n'), start);
        if (end < 0)
            break;
        const QString line = m_rxPartial.mid(start, end - start);
        start = end + 1;
        if (!line.isEmpty()) {
            LogEntry e;
            e.kind = LogEntry::Kind::Rx;
            e.text = line;
            e.stamp = currentStamp();
            pushEntry(e);
        }
    }
    if (start > 0)
        m_rxPartial.remove(0, start);
    if (!m_rxPartial.isEmpty())
        m_partialTimer->start();
}

void ChargeConsolePanel::flushPartialRx()
{
    m_partialTimer->stop();
    const QString line = m_rxPartial.trimmed().isEmpty() ? QString() : m_rxPartial;
    m_rxPartial.clear();
    if (line.isEmpty())
        return;
    LogEntry e;
    e.kind = LogEntry::Kind::Rx;
    e.text = line;
    e.stamp = currentStamp();
    pushEntry(e);
}

void ChargeConsolePanel::appendTx(const QString &line)
{
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty())
        return;
    flushPartialRx();
    const int bytes = trimmed.toUtf8().size() + 1;
    m_txBytes += bytes;
    LogEntry e;
    e.kind = LogEntry::Kind::Tx;
    e.text = trimmed;
    e.stamp = currentStamp();
    pushEntry(e);
    flushPendingRender();
}

void ChargeConsolePanel::appendLocal(const QString &text)
{
    if (text.isEmpty())
        return;
    flushPartialRx();
    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QStringList lines = normalized.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        if (line.isEmpty())
            continue;
        LogEntry e;
        e.kind = LogEntry::Kind::Sys;
        e.text = line;
        e.stamp = currentStamp();
        pushEntry(e);
    }
    flushPendingRender();
}

void ChargeConsolePanel::setPlaceholder(const QString &text)
{
    m_view->setPlaceholderText(text);
}

void ChargeConsolePanel::pushEntry(const LogEntry &entry)
{
    if (m_entries.size() >= kMaxEntries)
        m_entries.pop_front();
    m_entries.push_back(entry);
    if (!passesFilter(entry))
        return;

    m_pendingRender.append(entry);
    if (!m_renderTimer->isActive())
        m_renderTimer->start();
}

bool ChargeConsolePanel::passesFilter(const LogEntry &entry) const
{
    if (entry.kind == LogEntry::Kind::Rx && !m_showRxCheck->isChecked())
        return false;
    if (entry.kind == LogEntry::Kind::Tx && !m_showTxCheck->isChecked())
        return false;
    if (m_filterText.isEmpty())
        return true;
    return entry.text.contains(m_filterText, Qt::CaseInsensitive);
}

QString ChargeConsolePanel::renderLine(const LogEntry &entry) const
{
    QString line;
    if (m_timestampCheck->isChecked())
        line = QStringLiteral("[%1] ").arg(entry.stamp);
    if (entry.kind == LogEntry::Kind::Tx)
        line += QStringLiteral("> ") + entry.text;
    else
        line += entry.text;
    return line;
}

QColor ChargeConsolePanel::colorForEntry(const LogEntry &entry) const
{
    const Palette &palette = Theme::instance().palette();
    if (entry.kind == LogEntry::Kind::Tx)
        return palette.accent;
    if (entry.kind == LogEntry::Kind::Rx)
        return palette.text;
    if (entry.text.contains(QStringLiteral("[错误]")) || entry.text.contains(QStringLiteral("失败")))
        return palette.danger;
    if (entry.text.contains(QStringLiteral("[未连接]")) || entry.text.contains(QStringLiteral("[提示]")))
        return palette.warning;
    return palette.textMuted;
}

void ChargeConsolePanel::flushPendingRender()
{
    if (m_pendingRender.isEmpty() || m_rebuilding)
        return;
    m_renderTimer->stop();
    QList<LogEntry> batch;
    batch.swap(m_pendingRender);
    m_programmaticScroll = true;
    m_view->setUpdatesEnabled(false);
    insertEntriesBatch(batch);
    m_view->setUpdatesEnabled(true);
    if (m_autoScrollCheck->isChecked() && m_stickToBottom)
        scrollToBottom();
    m_programmaticScroll = false;
    updateBottomFollowState();
}

void ChargeConsolePanel::insertEntriesBatch(const QList<LogEntry> &batch)
{
    if (batch.isEmpty())
        return;

    // 相同颜色的连续行合并成一个字符串一次插入，避免几千次单行光标操作与块重排。
    QTextCursor cursor(m_view->document());
    cursor.movePosition(QTextCursor::End);
    cursor.beginEditBlock();
    bool hasExisting = !m_view->document()->isEmpty();
    QStringList runLines;
    QColor runColor;
    bool haveColor = false;
    auto flushRun = [&]() {
        if (runLines.isEmpty())
            return;
        QTextCharFormat fmt;
        fmt.setForeground(runColor);
        const QString text = runLines.join(QLatin1Char('\n'));
        cursor.insertText(hasExisting ? QStringLiteral("\n") + text : text, fmt);
        hasExisting = true;
        runLines.clear();
    };
    for (const LogEntry &entry : batch) {
        const QColor color = colorForEntry(entry);
        if (haveColor && color != runColor)
            flushRun();
        runColor = color;
        haveColor = true;
        runLines.append(renderLine(entry));
    }
    flushRun();
    cursor.endEditBlock();
}

void ChargeConsolePanel::rebuildView(bool keepScrollPosition)
{
    m_rebuilding = true;
    m_programmaticScroll = true;
    m_pendingRender.clear();
    m_renderTimer->stop();
    QScrollBar *bar = m_view->verticalScrollBar();
    const int previous = bar->value();
    m_view->setUpdatesEnabled(false);
    m_view->clear();
    QList<LogEntry> visible;
    visible.reserve(int(m_entries.size()));
    for (const LogEntry &entry : std::as_const(m_entries)) {
        if (passesFilter(entry))
            visible.append(entry);
    }
    insertEntriesBatch(visible);
    updateSearchHighlights();
    m_view->setUpdatesEnabled(true);
    if (m_autoScrollCheck->isChecked() && m_stickToBottom) {
        scrollToBottom();
        QTimer::singleShot(0, this, [this]() {
            if (m_autoScrollCheck->isChecked() && m_stickToBottom)
                scrollToBottom();
        });
    } else if (keepScrollPosition) {
        bar->setValue(qMin(previous, bar->maximum()));
    }
    m_rebuilding = false;
    m_programmaticScroll = false;
    updateBottomFollowState();
}

void ChargeConsolePanel::updateSearchHighlights()
{
    const QString needle = m_searchEdit->text();
    QList<QTextEdit::ExtraSelection> extras;
    if (needle.isEmpty()) {
        m_view->setExtraSelections(extras);
        m_matchLabel->setText(QString());
        return;
    }

    const QString plain = m_view->toPlainText();
    const QColor highlight = Theme::withAlpha(Theme::instance().palette().accent, 0.22);
    int position = 0;
    int count = 0;
    constexpr int kMaxPaintHighlights = 300;
    while (position <= plain.size() - needle.size()) {
        const int idx = plain.indexOf(needle, position, Qt::CaseSensitive);
        if (idx < 0)
            break;
        if (count < kMaxPaintHighlights) {
            QTextCursor found(m_view->document());
            found.setPosition(idx);
            found.setPosition(idx + needle.size(), QTextCursor::KeepAnchor);
            QTextEdit::ExtraSelection extra;
            extra.cursor = found;
            extra.format.setBackground(highlight);
            extras.append(extra);
        }
        position = idx + qMax(1, needle.size());
        ++count;
        if (count >= 100000)
            break;
    }
    m_view->setExtraSelections(extras);
    m_matchLabel->setText(count >= 100000 ? QStringLiteral("10万+")
                                         : QStringLiteral("%1 处").arg(count));
}

void ChargeConsolePanel::findNextMatch(bool backward)
{
    const QString needle = m_searchEdit->text();
    if (needle.isEmpty())
        return;
    m_searchTimer->stop();
    updateSearchHighlights();
    const QTextDocument::FindFlags flags = backward ? QTextDocument::FindBackward : QTextDocument::FindFlags();
    if (m_view->find(needle, flags))
        return;
    QTextCursor cursor = m_view->textCursor();
    cursor.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
    m_view->setTextCursor(cursor);
    m_view->find(needle, flags);
}

void ChargeConsolePanel::copyText()
{
    const QTextCursor cursor = m_view->textCursor();
    const QString text = cursor.hasSelection() ? cursor.selectedText() : m_view->toPlainText();
    QGuiApplication::clipboard()->setText(text);
}

void ChargeConsolePanel::exportLog()
{
    const QString defaultPath =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
        + QStringLiteral("/charge_console_%1.log")
              .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出控制台日志"), defaultPath,
        QStringLiteral("日志文件 (*.log *.txt);;所有文件 (*)"));
    if (path.isEmpty())
        return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("导出失败"), file.errorString());
        return;
    }
    QTextStream stream(&file);
    stream << m_view->toPlainText();
    file.close();
    appendLocal(QStringLiteral("[日志] 已导出到 %1\n").arg(QDir::toNativeSeparators(path)));
}

void ChargeConsolePanel::clearAll()
{
    m_entries.clear();
    m_pendingRender.clear();
    m_rxPartial.clear();
    m_partialTimer->stop();
    m_renderTimer->stop();
    m_rxBytes = 0;
    m_txBytes = 0;
    m_stickToBottom = true;
    rebuildView(false);
    updateStatsLabel();
}

void ChargeConsolePanel::submitInput()
{
    const QString command = m_input->text().trimmed();
    if (command.isEmpty())
        return;
    pushHistory(command);
    m_historyIndex = -1;
    m_historyDraft.clear();
    flushPartialRx();
    if (onSendCommand && onSendCommand(command))
        m_input->clear();
    m_input->setFocus();
}

void ChargeConsolePanel::pushHistory(const QString &command)
{
    m_history.removeAll(command);
    m_history.prepend(command);
    while (m_history.size() > kMaxHistory)
        m_history.removeLast();
    rebuildHistoryCombo();
    persistHistory();
}

void ChargeConsolePanel::rebuildHistoryCombo()
{
    QSignalBlocker blocker(m_historyCombo);
    m_historyCombo->clear();
    m_historyCombo->addItem(QStringLiteral("历史命令"), QString());
    for (int i = 0; i < qMin(30, m_history.size()); ++i)
        m_historyCombo->addItem(m_history.at(i), m_history.at(i));
    m_historyCombo->setCurrentIndex(0);
}

void ChargeConsolePanel::persistHistory()
{
    SettingsStore::instance().setString(QStringLiteral("chargeConsole/history"),
                                        m_history.join(QLatin1Char('\n')));
}

void ChargeConsolePanel::recallHistory(int step)
{
    if (m_history.isEmpty())
        return;
    if (m_historyIndex < 0) {
        if (step >= 0)
            return;
        m_historyDraft = m_input->text();
        m_historyIndex = 0;
    } else {
        m_historyIndex += step;
    }
    if (m_historyIndex < 0) {
        m_historyIndex = -1;
        m_input->setText(m_historyDraft);
    } else if (m_historyIndex >= m_history.size()) {
        m_historyIndex = m_history.size() - 1;
    } else {
        m_input->setText(m_history.at(m_historyIndex));
    }
    m_input->setCursorPosition(m_input->text().size());
}

QString ChargeConsolePanel::currentStamp()
{
    const qint64 ms = QDateTime::currentMSecsSinceEpoch();
    if (ms != m_lastStampMs || m_cachedStamp.isEmpty()) {
        m_lastStampMs = ms;
        m_cachedStamp = QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("HH:mm:ss.zzz"));
    }
    return m_cachedStamp;
}

void ChargeConsolePanel::updateStatsLabel()
{
    if (!m_statsLabel)
        return;
    auto shortBytes = [](qint64 b) {
        if (b < 1024)
            return QStringLiteral("%1B").arg(b);
        if (b < 1024 * 1024)
            return QStringLiteral("%1K").arg(b / 1024.0, 0, 'f', 1);
        return QStringLiteral("%1M").arg(b / (1024.0 * 1024.0), 0, 'f', 2);
    };
    m_statsLabel->setText(QStringLiteral("RX %1 · TX %2")
                              .arg(shortBytes(m_rxBytes), shortBytes(m_txBytes)));
    m_statsLabel->setToolTip(QStringLiteral("本次清空以来累计：接收 %1，发送 %2")
                                 .arg(consoleByteText(m_rxBytes), consoleByteText(m_txBytes)));
}

void ChargeConsolePanel::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();
    auto setLabelColor = [](QLabel *label, const QColor &color) {
        QPalette p = label->palette();
        p.setColor(QPalette::WindowText, color);
        label->setPalette(p);
    };
    setLabelColor(m_titleLabel, palette.text);
    for (QLabel *label : std::as_const(m_mutedLabels))
        setLabelColor(label, palette.textMuted);

    const QColor placeholderColor = Theme::blend(palette.textMuted, palette.text, 0.18);
    for (QWidget *widget : {static_cast<QWidget *>(m_view), static_cast<QWidget *>(m_filterEdit),
                            static_cast<QWidget *>(m_searchEdit), static_cast<QWidget *>(m_input)}) {
        QPalette p = widget->palette();
        p.setColor(QPalette::PlaceholderText, placeholderColor);
        widget->setPalette(p);
    }
    rebuildView(true);
}

ChargeProtocolPage::ChargeProtocolPage(QWidget *parent)
    : QWidget(parent)
{
    setProperty("dsto_noFade", true);
    build();

    connect(&Theme::instance(), &Theme::changed, this, &ChargeProtocolPage::refreshTheme);

    m_statusText = QStringLiteral("未连接");
    m_waveStatusText = QStringLiteral("未选择分组");
    refreshTheme();
    applyDisconnectedUi(false);
}

ChargeProtocolPage::~ChargeProtocolPage()
{
    if (m_cdcClient) {
        ChargeCdcClient *client = m_cdcClient;
        m_cdcClient = nullptr;
        client->disconnect(this);
        if (client->isOpen())
            client->sendCommand(QByteArrayLiteral("wave off\n"));
        client->requestStop();
        if (!client->wait(1500)) {
            client->terminate();
            client->wait(500);
        }
        delete client;
    }
    if (m_usb3Client) {
        ChargeUsb3Client *client = m_usb3Client;
        m_usb3Client = nullptr;
        client->disconnect(this);
        if (client->isOpen())
            client->sendCommand(QByteArrayLiteral("wave off\n"));
        client->requestStop();
        if (!client->wait(1500)) {
            client->terminate();
            client->wait(500);
        }
        delete client;
    }
}

void ChargeProtocolPage::build()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(metrics.pagePadding, 14, metrics.pagePadding, 20);
    root->setSpacing(12);

    root->addWidget(buildConnectionBar(this));

    auto *switchRow = new QHBoxLayout;
    switchRow->setContentsMargins(0, 0, 0, 0);
    m_viewSwitch = new SegmentSwitcher({QStringLiteral("协议调试"), QStringLiteral("电压波形")},
                                       {QStringLiteral("sliders"), QStringLiteral("activity")}, 112, this);
    m_viewSwitch->setCurrentIndex(0);
    m_viewSwitch->onActivated = [this](int index) { selectView(index); };
    switchRow->addWidget(m_viewSwitch);
    switchRow->addStretch(1);
    m_leftPaneToggleButton = new PillButton(QStringLiteral("收起参数栏"), QString(), this);
    m_leftPaneToggleButton->setVariant(PillButton::Variant::Outline);
    m_leftPaneToggleButton->setPill(false);
    m_leftPaneToggleButton->setTextPixelSize(11);
    m_leftPaneToggleButton->setFixedHeight(28);
    m_leftPaneToggleButton->setMinimumWidth(104);
    m_leftPaneToggleButton->setToolTip(QStringLiteral("收起左侧参数栏，让右侧日志控制台占满整页宽度"));
    connect(m_leftPaneToggleButton, &QAbstractButton::clicked, this, [this]() {
        if (!m_controlScroll)
            return;
        const bool showLeft = !m_controlScroll->isVisible();
        m_controlScroll->setVisible(showLeft);
        m_leftPaneToggleButton->setText(showLeft ? QStringLiteral("收起参数栏")
                                                 : QStringLiteral("展开参数栏"));
        m_leftPaneToggleButton->setToolTip(
            showLeft ? QStringLiteral("收起左侧参数栏，让右侧日志控制台占满整页宽度")
                     : QStringLiteral("展开左侧参数栏"));
    });
    switchRow->addWidget(m_leftPaneToggleButton, 0, Qt::AlignVCenter);
    root->addLayout(switchRow);

    m_viewStack = new QStackedWidget(this);
    m_viewStack->setObjectName(QStringLiteral("chargeStack"));
    m_viewStack->addWidget(buildProtocolWorkbench());
    m_viewStack->addWidget(buildWaveView());
    root->addWidget(m_viewStack, 1);

    selectView(int(View::Protocol));
    selectProtocol(QStringLiteral("tfcp"), false);
    updateModeUi();
    refreshSerialPorts();
}

QLabel *ChargeProtocolPage::makeLabel(const QString &text, int pixelSize, QFont::Weight weight,
                                      Role role, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setFont(uiFont(pixelSize, weight));
    m_labels.append(LabelRef{label, role});
    return label;
}

QWidget *ChargeProtocolPage::buildConnectionBar(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(20, 14, 20, 14));
    card->setSpacing(0);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);

    m_deviceBadge = new QLabel(card);
    m_deviceBadge->setFixedSize(42, 42);
    m_deviceBadge->setAlignment(Qt::AlignCenter);
    row->addWidget(m_deviceBadge, 0, Qt::AlignVCenter);

    auto *titleBox = new QWidget(card);
    titleBox->setAttribute(Qt::WA_TranslucentBackground, true);
    auto *titleColumn = new QVBoxLayout(titleBox);
    titleColumn->setContentsMargins(0, 0, 0, 0);
    titleColumn->setSpacing(4);
    m_deviceTitle = makeLabel(QStringLiteral("充电协议调试"), 15, QFont::Bold, Role::Text, card);
    titleColumn->addWidget(m_deviceTitle);
    m_statusLabel = new StatusPill(card);
    m_statusLabel->setText(QStringLiteral("未连接"));
    m_statusLabel->setColor(Theme::instance().palette().textMuted);
    titleColumn->addWidget(m_statusLabel, 0, Qt::AlignLeft);
    row->addWidget(titleBox, 0, Qt::AlignVCenter);

    row->addSpacing(2);
    auto *divider = new QFrame(card);
    divider->setObjectName(QStringLiteral("chargeDivider"));
    divider->setFixedSize(1, 34);
    row->addWidget(divider, 0, Qt::AlignVCenter);
    row->addSpacing(2);

    m_modeSwitch = new SegmentSwitcher({QStringLiteral("CDC 串口"), QStringLiteral("USB3 设备")},
                                       {QStringLiteral("plug"), QStringLiteral("zap")}, 104, card);
    m_modeSwitch->setCurrentIndex(int(m_mode));
    m_modeSwitch->onActivated = [this](int index) {
        selectMode(index == 0 ? Mode::Cdc : Mode::Usb3);
    };
    row->addWidget(m_modeSwitch, 0, Qt::AlignVCenter);

    m_cdcControls = new QWidget(card);
    auto *cdcRow = new QHBoxLayout(m_cdcControls);
    cdcRow->setContentsMargins(0, 0, 0, 0);
    cdcRow->setSpacing(8);
    cdcRow->addWidget(makeLabel(QStringLiteral("串口"), 11, QFont::Normal, Role::Muted,
                                 m_cdcControls),
                      0, Qt::AlignVCenter);
    m_serialPortCombo = new ChevronComboBox(m_cdcControls);
    m_serialPortCombo->setMinimumWidth(180);
    m_serialPortCombo->setFixedHeight(34);
    m_serialPortCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_serialPortCombo->setMinimumContentsLength(18);
    m_serialPortCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_serialPortCombo->setToolTip(QStringLiteral("选择 USB CDC 虚拟串口，默认 115200 8N1"));
    cdcRow->addWidget(m_serialPortCombo, 1, Qt::AlignVCenter);

    m_refreshPortsButton = new PillButton(QStringLiteral("刷新"), QStringLiteral("refresh"),
                                          m_cdcControls);
    m_refreshPortsButton->setVariant(PillButton::Variant::Outline);
    m_refreshPortsButton->setPill(false);
    m_refreshPortsButton->setTextPixelSize(11);
    m_refreshPortsButton->setIconSize(13);
    m_refreshPortsButton->setFixedHeight(34);
    m_refreshPortsButton->setMinimumWidth(70);
    connect(m_refreshPortsButton, &QAbstractButton::clicked, this,
            &ChargeProtocolPage::refreshSerialPorts);
    cdcRow->addWidget(m_refreshPortsButton, 0, Qt::AlignVCenter);
    row->addWidget(m_cdcControls, 1, Qt::AlignVCenter);

    m_usb3Controls = new QWidget(card);
    auto *usb3Row = new QHBoxLayout(m_usb3Controls);
    usb3Row->setContentsMargins(0, 0, 0, 0);
    usb3Row->setSpacing(8);
    usb3Row->addWidget(makeLabel(QStringLiteral("设备序号"), 11, QFont::Normal, Role::Muted,
                                  m_usb3Controls),
                       0, Qt::AlignVCenter);
    m_deviceIndex = new QSpinBox(m_usb3Controls);
    m_deviceIndex->setRange(0, 15);
    m_deviceIndex->setValue(0);
    m_deviceIndex->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_deviceIndex->setAlignment(Qt::AlignCenter);
    m_deviceIndex->setFixedSize(62, 34);
    m_deviceIndex->setToolTip(QStringLiteral("CH375DLL 设备序号"));
    usb3Row->addWidget(m_deviceIndex, 0, Qt::AlignVCenter);
    usb3Row->addStretch(1);
    row->addWidget(m_usb3Controls, 1, Qt::AlignVCenter);

    m_connectButton = new PillButton(QStringLiteral("连接设备"), QStringLiteral("zap"), card);
    m_connectButton->setVariant(PillButton::Variant::Primary);
    m_connectButton->setTextPixelSize(12);
    m_connectButton->setIconSize(15);
    m_connectButton->setFixedHeight(36);
    m_connectButton->setMinimumWidth(116);
    connect(m_connectButton, &QAbstractButton::clicked, this, [this]() {
        if (hasClient())
            disconnectDevice();
        else
            connectDevice();
    });
    row->addWidget(m_connectButton, 0, Qt::AlignVCenter);

    card->body()->addLayout(row);
    return card;
}

void ChargeProtocolPage::selectView(int index)
{
    if (m_viewSwitch)
        m_viewSwitch->setCurrentIndex(index);
    if (m_viewStack)
        m_viewStack->setCurrentIndex(index);
    if (m_leftPaneToggleButton)
        m_leftPaneToggleButton->setVisible(index == int(View::Protocol));
}

QWidget *ChargeProtocolPage::buildProtocolWorkbench()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_workbenchSplitter = new QSplitter(Qt::Horizontal, page);
    m_workbenchSplitter->setObjectName(QStringLiteral("chargeWorkbenchSplitter"));
    m_workbenchSplitter->setChildrenCollapsible(false);
    m_workbenchSplitter->setHandleWidth(8);

    auto *scroll = new QScrollArea(m_workbenchSplitter);
    m_controlScroll = scroll;
    scroll->setObjectName(QStringLiteral("chargeControlScroll"));
    scroll->setMinimumWidth(400);
    scroll->setMaximumWidth(640);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->viewport()->setAutoFillBackground(false);

    auto *content = new QWidget(scroll);
    content->setObjectName(QStringLiteral("chargeScrollContent"));
    auto *column = new QVBoxLayout(content);
    column->setContentsMargins(0, 0, 4, 0);
    column->setSpacing(12);
    column->addWidget(buildProtocolWorkspaceCard(content));
    column->addWidget(buildParameterCard(content));
    column->addWidget(buildTfcpCard(content));
    column->addStretch(1);
    scroll->setWidget(content);

    m_console = new ChargeConsolePanel(m_workbenchSplitter);
    m_console->onSendCommand = [this](const QString &line) { return sendCommandLine(line); };

    m_workbenchSplitter->addWidget(scroll);
    m_workbenchSplitter->addWidget(m_console);
    m_workbenchSplitter->setStretchFactor(0, 0);
    m_workbenchSplitter->setStretchFactor(1, 1);
    m_workbenchSplitter->setSizes({460, 1240});

    SettingsStore &settings = SettingsStore::instance();
    const QByteArray savedState = settings.bytes(QStringLiteral("chargeConsole/splitterState"));
    if (!savedState.isEmpty())
        m_workbenchSplitter->restoreState(savedState);
    auto *saveSplitterTimer = new QTimer(this);
    saveSplitterTimer->setSingleShot(true);
    saveSplitterTimer->setInterval(400);
    connect(saveSplitterTimer, &QTimer::timeout, this, [this]() {
        if (m_workbenchSplitter)
            SettingsStore::instance().setBytes(QStringLiteral("chargeConsole/splitterState"),
                                               m_workbenchSplitter->saveState());
    });
    connect(m_workbenchSplitter, &QSplitter::splitterMoved, this, [saveSplitterTimer]() {
        saveSplitterTimer->start();
    });

    layout->addWidget(m_workbenchSplitter);
    return page;
}

QWidget *ChargeProtocolPage::buildProtocolWorkspaceCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(18);
    card->setContentMargins(QMargins(14, 12, 14, 13));
    card->setSpacing(10);
    card->setToolTip(QStringLiteral("点击协议卡片发送对应启动命令；VOOC/SVOOC 各自只保留一个单触发入口"));

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("协议与操作"), 14, QFont::Bold, Role::Text, card));
    header->addStretch(1);
    m_activeProtoLabel = makeLabel(QStringLiteral("当前：TFCP"), 11, QFont::DemiBold, Role::Accent, card);
    header->addWidget(m_activeProtoLabel);
    card->body()->addLayout(header);

    auto *actionGrid = new QGridLayout;
    actionGrid->setContentsMargins(0, 0, 0, 0);
    actionGrid->setHorizontalSpacing(7);
    actionGrid->setVerticalSpacing(7);
    for (int c = 0; c < 4; ++c)
        actionGrid->setColumnStretch(c, 1);

    auto addAction = [this, card](const QString &text, const QString &icon,
                                  PillButton::Variant variant, std::function<void()> action) {
        auto *btn = new PillButton(text, icon, card);
        btn->setVariant(variant);
        btn->setPill(false);
        btn->setTextPixelSize(11);
        btn->setIconSize(13);
        btn->setFixedHeight(32);
        btn->setMinimumWidth(0);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(btn, &QAbstractButton::clicked, this, [action]() { action(); });
        return btn;
    };

    actionGrid->addWidget(addAction(QStringLiteral("扫描"), QStringLiteral("zap"),
                                     PillButton::Variant::Primary,
                                     [this]() { sendCommandLine(QStringLiteral("scan")); }), 0, 0);
    auto *stopBtn = addAction(QStringLiteral("停止"), QStringLiteral("stop"),
                              PillButton::Variant::Outline,
                              [this]() { sendCommandLine(QStringLiteral("stop")); });
    stopBtn->setToolTip(QStringLiteral("发送 stop，停止当前协议"));
    actionGrid->addWidget(stopBtn, 0, 1);
    auto *capBtn = addAction(QStringLiteral("读档位"), QStringLiteral("layers"),
                             PillButton::Variant::Outline,
                             [this]() { sendCommandLine(QStringLiteral("cap")); });
    capBtn->setToolTip(QStringLiteral("发送 cap，读取当前协议档位"));
    actionGrid->addWidget(capBtn, 0, 2);
    m_readStatusButton = addAction(QStringLiteral("读状态"), QString(),
                                   PillButton::Variant::Outline,
                                   [this]() { sendQuickInfo(); });
    actionGrid->addWidget(m_readStatusButton, 0, 3);
    card->body()->addLayout(actionGrid);

    const struct {
        const char *proto;
        const char *title;
        const char *subtitle;
    } entries[] = {
        {"pd", "PD", "USB PD"},
        {"ufcs", "UFCS", "融合快充"},
        {"qc", "QC", "Quick Charge"},
        {"afc", "AFC", "三星自适应"},
        {"fcp", "FCP", "华为快充"},
        {"scp", "SCP", "华为超级快充"},
        {"sfcp", "SFCP", "超级快充"},
        {"tfcp", "TFCP", "精确设压"},
        {"vooc", "VOOC", "步进调压"},
        {"svooc", "SVOOC", "握手诱骗"},
        {"dcp", "DCP", "BC1.2 识别"},
        {"apple", "Apple", "Apple 2.4A"},
    };
    constexpr int kEntryCount = int(sizeof(entries) / sizeof(entries[0]));

    auto *protoGrid = new QGridLayout;
    protoGrid->setContentsMargins(0, 0, 0, 0);
    protoGrid->setHorizontalSpacing(7);
    protoGrid->setVerticalSpacing(6);
    for (int c = 0; c < 4; ++c)
        protoGrid->setColumnStretch(c, 1);

    for (int i = 0; i < kEntryCount; ++i) {
        const QString proto = QString::fromLatin1(entries[i].proto);
        auto *tile = new ActionTile(QString::fromUtf8(entries[i].title),
                                    QString::fromUtf8(entries[i].subtitle), QString(), card);
        tile->setMinimumHeight(52);
        tile->setMinimumWidth(64);
        tile->setToolTip(QStringLiteral("%1\n发送命令：%2")
                             .arg(QString::fromUtf8(entries[i].subtitle), proto));
        connect(tile, &QAbstractButton::clicked, this, [this, proto]() { selectProtocol(proto, true); });
        protoGrid->addWidget(tile, i / 4, i % 4);
        m_protoTiles.insert(proto, tile);
    }
    card->body()->addLayout(protoGrid);
    return card;
}

QWidget *ChargeProtocolPage::buildParameterCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(18);
    card->setContentMargins(QMargins(14, 12, 14, 13));
    card->setSpacing(10);

    card->body()->addWidget(makeLabel(QStringLiteral("调压控制"), 14, QFont::Bold, Role::Text, card));

    auto *fixBlock = new QFrame(card);
    fixBlock->setObjectName(QStringLiteral("chargeSettingBlock"));
    auto *fixRow = new QHBoxLayout(fixBlock);
    fixRow->setContentsMargins(8, 7, 8, 7);
    fixRow->setSpacing(5);
    fixRow->addWidget(makeLabel(QStringLiteral("固定档位"), 11, QFont::DemiBold, Role::Text, fixBlock));
    m_fixIndex = new QSpinBox(fixBlock);
    m_fixIndex->setRange(0, 13);
    m_fixIndex->setValue(0);
    m_fixIndex->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_fixIndex->setAlignment(Qt::AlignCenter);
    m_fixIndex->setFixedSize(54, 30);
    m_fixIndex->setToolTip(QStringLiteral("档位索引（0–13）；TFCP 仅 fix 0 有效（5.5V 安全钳位）"));
    fixRow->addWidget(m_fixIndex);
    fixRow->addStretch(1);
    m_fixButton = new PillButton(QStringLiteral("设档"), QString(), fixBlock);
    m_fixButton->setVariant(PillButton::Variant::Primary);
    m_fixButton->setPill(false);
    m_fixButton->setTextPixelSize(11);
    m_fixButton->setFixedHeight(30);
    m_fixButton->setMinimumWidth(58);
    connect(m_fixButton, &QAbstractButton::clicked, this, [this]() {
        sendCommandLine(QStringLiteral("fix %1").arg(m_fixIndex->value()));
    });
    fixRow->addWidget(m_fixButton);
    card->body()->addWidget(fixBlock);

    auto *adjBlock = new QFrame(card);
    adjBlock->setObjectName(QStringLiteral("chargeSettingBlock"));
    auto *adjRow = new QHBoxLayout(adjBlock);
    adjRow->setContentsMargins(8, 7, 8, 7);
    adjRow->setSpacing(5);
    adjRow->addWidget(makeLabel(QStringLiteral("步进调压"), 11, QFont::DemiBold, Role::Text, adjBlock));
    m_adjDir = new ChevronComboBox(adjBlock);
    m_adjDir->addItem(QStringLiteral("升压"), 1);
    m_adjDir->addItem(QStringLiteral("降压"), 0);
    m_adjDir->setFixedHeight(30);
    m_adjDir->setMinimumWidth(88);
    adjRow->addWidget(m_adjDir);
    m_adjMv = new QSpinBox(adjBlock);
    m_adjMv->setRange(10, 5000);
    m_adjMv->setSingleStep(10);
    m_adjMv->setValue(100);
    m_adjMv->setSuffix(QStringLiteral(" mV"));
    m_adjMv->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_adjMv->setFixedHeight(30);
    m_adjMv->setMinimumWidth(88);
    m_adjMv->setToolTip(QStringLiteral("调压步长，默认 100 mV"));
    adjRow->addWidget(m_adjMv);
    adjRow->addStretch(1);
    m_adjButton = new PillButton(QStringLiteral("调压"), QString(), adjBlock);
    m_adjButton->setVariant(PillButton::Variant::Primary);
    m_adjButton->setPill(false);
    m_adjButton->setTextPixelSize(11);
    m_adjButton->setFixedHeight(30);
    m_adjButton->setMinimumWidth(58);
    connect(m_adjButton, &QAbstractButton::clicked, this, [this]() {
        sendCommandLine(QStringLiteral("adj %1 %2")
                            .arg(m_adjDir->currentData().toInt())
                            .arg(m_adjMv->value()));
    });
    adjRow->addWidget(m_adjButton);
    card->body()->addWidget(adjBlock);

    m_protoHintLabel = makeLabel(QString(), 10, QFont::Normal, Role::Muted, card);
    m_protoHintLabel->setWordWrap(true);
    card->body()->addWidget(m_protoHintLabel);
    return card;
}

QWidget *ChargeProtocolPage::buildTfcpCard(QWidget *parent)
{
    m_tfcpPanel = new QWidget(parent);
    auto *outer = new QVBoxLayout(m_tfcpPanel);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addSpacing(0);

    auto *card = new GlassCard(m_tfcpPanel);
    card->setRadius(18);
    card->setContentMargins(QMargins(14, 12, 14, 13));
    card->setSpacing(10);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->addWidget(makeLabel(QStringLiteral("TFCP 专属命令"), 14, QFont::Bold, Role::Text, card));
    header->addStretch(1);
    header->addWidget(makeLabel(QStringLiteral("vset 需在 READY 状态"), 10, QFont::Normal, Role::Faint, card));
    card->body()->addLayout(header);

    auto *vsetBlock = new QFrame(card);
    vsetBlock->setObjectName(QStringLiteral("chargeSettingBlock"));
    auto *vsetLayout = new QVBoxLayout(vsetBlock);
    vsetLayout->setContentsMargins(12, 10, 12, 10);
    vsetLayout->setSpacing(8);

    auto *vRow = new QHBoxLayout;
    vRow->setContentsMargins(0, 0, 0, 0);
    vRow->setSpacing(8);
    vRow->addWidget(makeLabel(QStringLiteral("电压"), 11, QFont::Normal, Role::Muted, vsetBlock));
    m_vsetMv = new QSpinBox(vsetBlock);
    m_vsetMv->setRange(4200, 21000);
    m_vsetMv->setSingleStep(100);
    m_vsetMv->setValue(5500);
    m_vsetMv->setSuffix(QStringLiteral(" mV"));
    m_vsetMv->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_vsetMv->setFixedHeight(32);
    m_vsetMv->setMinimumWidth(110);
    m_vsetMv->setMaximumWidth(150);
    m_vsetMv->setToolTip(QStringLiteral("目标电压 4200–21000 mV（实际按充电头回报 cap 范围校验）"));
    vRow->addWidget(m_vsetMv);
    vRow->addStretch(1);
    auto *vsetBtn = new PillButton(QStringLiteral("发送 vset"), QString(), vsetBlock);
    vsetBtn->setVariant(PillButton::Variant::Primary);
    vsetBtn->setPill(false);
    vsetBtn->setTextPixelSize(11);
    vsetBtn->setFixedHeight(32);
    connect(vsetBtn, &QAbstractButton::clicked, this, &ChargeProtocolPage::sendTfcpVset);
    vRow->addWidget(vsetBtn);
    vsetLayout->addLayout(vRow);

    auto *iRow = new QHBoxLayout;
    iRow->setContentsMargins(0, 0, 0, 0);
    iRow->setSpacing(8);
    m_vsetUseMa = new QCheckBox(QStringLiteral("指定电流"), vsetBlock);
    m_vsetUseMa->setChecked(true);
    m_vsetUseMa->setToolTip(QStringLiteral("勾选指定目标电流；不勾选则只发 tfcp vset <mv>，沿用当前目标电流"));
    iRow->addWidget(m_vsetUseMa);
    m_vsetMa = new QSpinBox(vsetBlock);
    m_vsetMa->setRange(300, 9000);
    m_vsetMa->setSingleStep(100);
    m_vsetMa->setValue(2200);
    m_vsetMa->setSuffix(QStringLiteral(" mA"));
    m_vsetMa->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_vsetMa->setFixedHeight(32);
    m_vsetMa->setMinimumWidth(110);
    m_vsetMa->setMaximumWidth(150);
    m_vsetMa->setToolTip(QStringLiteral("目标电流 300–9000 mA（实际按充电头回报 cap 范围校验）"));
    iRow->addWidget(m_vsetMa);
    iRow->addStretch(1);
    vsetLayout->addLayout(iRow);
    connect(m_vsetUseMa, &QCheckBox::toggled, m_vsetMa, &QWidget::setEnabled);

    auto *optRow = new QHBoxLayout;
    optRow->setContentsMargins(0, 0, 0, 0);
    optRow->setSpacing(8);
    auto *openBtn = new PillButton(QStringLiteral("open 兼容启动"), QString(), vsetBlock);
    openBtn->setVariant(PillButton::Variant::Outline);
    openBtn->setPill(false);
    openBtn->setTextPixelSize(11);
    openBtn->setFixedHeight(32);
    openBtn->setToolTip(QStringLiteral("跳过 ABCDIP 前缀限制（仍校验 CRC/A6/A5/B2），发送 tfcp open"));
    connect(openBtn, &QAbstractButton::clicked, this, [this]() { sendCommandLine(QStringLiteral("tfcp open")); });
    optRow->addWidget(openBtn);
    optRow->addStretch(1);
    auto *advancedCheck = new QCheckBox(QStringLiteral("高级嗅探"), vsetBlock);
    advancedCheck->setToolTip(QStringLiteral("展开 TFCP 线序、嗅探电平和嗅探时长参数"));
    optRow->addWidget(advancedCheck);
    vsetLayout->addLayout(optRow);
    card->body()->addWidget(vsetBlock);

    auto *sniffBox = new QWidget(card);
    auto *sniffLayout = new QVBoxLayout(sniffBox);
    sniffLayout->setContentsMargins(0, 0, 0, 0);
    sniffLayout->setSpacing(8);

    auto *sniffTitle = makeLabel(QStringLiteral("线序嗅探（高电平 mV / 时长 ms，结束自动恢复默认线序）"),
                                 11, QFont::DemiBold, Role::Text, sniffBox);
    sniffTitle->setWordWrap(true);
    sniffLayout->addWidget(sniffTitle);

    auto *sniffSwapRow = new QHBoxLayout;
    sniffSwapRow->setContentsMargins(0, 0, 0, 0);
    sniffSwapRow->setSpacing(8);
    sniffSwapRow->addWidget(makeLabel(QStringLiteral("线序"), 11, QFont::Normal, Role::Muted, sniffBox));
    m_sniffSwap = new ChevronComboBox(sniffBox);
    m_sniffSwap->addItem(QStringLiteral("swap=0 反线序"), 0);
    m_sniffSwap->addItem(QStringLiteral("swap=1 正常线序"), 1);
    m_sniffSwap->setFixedHeight(32);
    m_sniffSwap->setMinimumWidth(120);
    m_sniffSwap->setToolTip(QStringLiteral("swap=0：SDA=DP / SCL=DM（默认反线序）\nswap=1：SDA=DM / SCL=DP（正常线序）"));
    sniffSwapRow->addWidget(m_sniffSwap, 1);
    sniffLayout->addLayout(sniffSwapRow);

    auto *sniffParamRow = new QHBoxLayout;
    sniffParamRow->setContentsMargins(0, 0, 0, 0);
    sniffParamRow->setSpacing(8);
    m_sniffMv = new QSpinBox(sniffBox);
    m_sniffMv->setRange(1000, 3600);
    m_sniffMv->setSingleStep(100);
    m_sniffMv->setValue(3300);
    m_sniffMv->setSuffix(QStringLiteral(" mV"));
    m_sniffMv->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_sniffMv->setFixedHeight(32);
    m_sniffMv->setMinimumWidth(88);
    m_sniffMv->setToolTip(QStringLiteral("总线高电平 mV（默认 3300）"));
    sniffParamRow->addWidget(m_sniffMv);

    m_sniffMs = new QSpinBox(sniffBox);
    m_sniffMs->setRange(50, 900);
    m_sniffMs->setSingleStep(50);
    m_sniffMs->setValue(400);
    m_sniffMs->setSuffix(QStringLiteral(" ms"));
    m_sniffMs->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_sniffMs->setFixedHeight(32);
    m_sniffMs->setMinimumWidth(82);
    m_sniffMs->setToolTip(QStringLiteral("嗅探时长 ms（50–900，默认 400）"));
    sniffParamRow->addWidget(m_sniffMs);
    sniffParamRow->addStretch(1);

    auto *sniffBtn = new PillButton(QStringLiteral("开始嗅探"), QStringLiteral("activity"), sniffBox);
    sniffBtn->setVariant(PillButton::Variant::Outline);
    sniffBtn->setPill(false);
    sniffBtn->setTextPixelSize(11);
    sniffBtn->setFixedHeight(32);
    sniffBtn->setMinimumWidth(96);
    sniffBtn->setToolTip(QStringLiteral("发送 tfcp sniff <swap> <mv> <ms>；固件执行期间会短暂阻塞，结束后自动恢复默认线序"));
    connect(sniffBtn, &QAbstractButton::clicked, this, &ChargeProtocolPage::sendTfcpSniff);
    sniffParamRow->addWidget(sniffBtn);
    sniffLayout->addLayout(sniffParamRow);

    sniffBox->setVisible(false);
    connect(advancedCheck, &QCheckBox::toggled, sniffBox, &QWidget::setVisible);
    card->body()->addWidget(sniffBox);

    outer->addWidget(card);
    return m_tfcpPanel;
}

void ChargeProtocolPage::selectProtocol(const QString &proto, bool sendLaunch)
{
    m_selectedProto = proto.toLower();
    for (auto it = m_protoTiles.begin(); it != m_protoTiles.end(); ++it)
        static_cast<ActionTile *>(it.value())->setHighlighted(it.key() == m_selectedProto);
    updateProtocolControls();
    if (sendLaunch)
        sendCommandLine(m_selectedProto);
}

void ChargeProtocolPage::updateProtocolControls()
{
    const QString proto = m_selectedProto;
    if (m_activeProtoLabel)
        m_activeProtoLabel->setText(QStringLiteral("当前：%1").arg(proto.toUpper()));

    const bool isTfcp = proto == QStringLiteral("tfcp");
    const bool isVooc = proto == QStringLiteral("vooc");
    const bool isSvooc = proto == QStringLiteral("svooc");
    const bool isPortOnly = proto == QStringLiteral("dcp") || proto == QStringLiteral("apple");
    const bool supportsInfo = isTfcp || isVooc || isSvooc;

    if (m_tfcpPanel)
        m_tfcpPanel->setVisible(isTfcp);

    if (m_readStatusButton) {
        m_readStatusButton->setEnabled(supportsInfo);
        m_readStatusButton->setToolTip(
            supportsInfo ? QStringLiteral("发送 %1 info，读取当前协议状态").arg(proto.toUpper())
                         : QStringLiteral("%1 暂不支持 info 查询").arg(proto.toUpper()));
    }

    const bool canFix = !isVooc && !isSvooc && !isPortOnly;
    if (m_fixIndex)
        m_fixIndex->setEnabled(canFix);
    if (m_fixButton) {
        m_fixButton->setEnabled(canFix);
        m_fixButton->setToolTip(canFix ? QStringLiteral("发送 fix <档位>")
                                       : QStringLiteral("%1 不支持 fix 固定档").arg(proto.toUpper()));
    }

    const bool canAdj = !isSvooc && !isPortOnly;
    if (m_adjDir)
        m_adjDir->setEnabled(canAdj);
    if (m_adjMv)
        m_adjMv->setEnabled(canAdj);
    if (m_adjButton) {
        m_adjButton->setEnabled(canAdj);
        m_adjButton->setToolTip(canAdj ? QStringLiteral("发送 adj <1|0> <mv>")
                                       : QStringLiteral("%1 不支持 adj 调压").arg(proto.toUpper()));
    }
    if ((isVooc || isTfcp) && m_adjMv)
        m_adjMv->setValue(100);

    if (m_protoHintLabel) {
        QString hint;
        if (isTfcp) {
            hint = QStringLiteral("TFCP：vset 精确设压，fix 0 执行 5.5 V 安全钳位；嗅探参数在“高级嗅探”中。");
        } else if (isVooc) {
            hint = QStringLiteral("VOOC：点击上方 VOOC 卡片单次触发，支持 adj 步进调压。");
        } else if (isSvooc) {
            hint = QStringLiteral("SVOOC：点击上方 SVOOC 卡片单次触发，进入固定档握手流程。");
        } else if (isPortOnly) {
            hint = QStringLiteral("%1：仅用于端口识别，不支持调压。").arg(proto.toUpper());
        } else {
            hint = QStringLiteral("%1：支持 fix 与 adj 调压；点击协议卡片启动。").arg(proto.toUpper());
        }
        m_protoHintLabel->setText(hint);
    }
}

QWidget *ChargeProtocolPage::buildWaveView()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    auto *controlCard = new GlassCard(page);
    controlCard->setRadius(20);
    controlCard->setContentMargins(QMargins(20, 12, 20, 12));
    controlCard->setSpacing(0);

    auto *toolbar = new QHBoxLayout;
    toolbar->setContentsMargins(0, 0, 0, 0);
    toolbar->setSpacing(10);
    toolbar->addWidget(makeLabel(QStringLiteral("采集分组"), 11, QFont::Normal, Role::Muted, controlCard), 0, Qt::AlignVCenter);

    m_waveGroupSwitch = new SegmentSwitcher(
        {QStringLiteral("VBUS"), QStringLiteral("CC1 + CC2"), QStringLiteral("D+ + D-")}, {}, 84, controlCard);
    m_waveGroupSwitch->onActivated = [this](int index) { setWaveGroup(index + 1); };
    toolbar->addWidget(m_waveGroupSwitch, 0, Qt::AlignVCenter);
    toolbar->addStretch(1);

    m_waveStatusLabel = new StatusPill(controlCard);
    m_waveStatusLabel->setText(QStringLiteral("未选择分组"));
    m_waveStatusLabel->setColor(Theme::instance().palette().textMuted);
    toolbar->addWidget(m_waveStatusLabel, 0, Qt::AlignVCenter);

    m_stopWaveButton = new PillButton(QStringLiteral("停止波形"), QStringLiteral("stop"), controlCard);
    m_stopWaveButton->setVariant(PillButton::Variant::Outline);
    m_stopWaveButton->setPill(false);
    m_stopWaveButton->setTextPixelSize(12);
    m_stopWaveButton->setIconSize(14);
    m_stopWaveButton->setFixedHeight(36);
    m_stopWaveButton->setMinimumWidth(112);
    m_stopWaveButton->setToolTip(QStringLiteral("发送 wave off 停止波形上传"));
    connect(m_stopWaveButton, &QAbstractButton::clicked, this, &ChargeProtocolPage::stopWave);
    toolbar->addWidget(m_stopWaveButton, 0, Qt::AlignVCenter);
    controlCard->body()->addLayout(toolbar);
    layout->addWidget(controlCard);

    auto *bodyRow = new QHBoxLayout;
    bodyRow->setContentsMargins(0, 0, 0, 0);
    bodyRow->setSpacing(14);

    auto *plotCard = new GlassCard(page);
    plotCard->setRadius(20);
    plotCard->setContentMargins(QMargins(20, 16, 20, 16));
    plotCard->setSpacing(12);

    auto *plotHeader = new QHBoxLayout;
    plotHeader->setContentsMargins(0, 0, 0, 0);
    plotHeader->setSpacing(8);
    plotHeader->addWidget(makeLabel(QStringLiteral("实时电压曲线"), 15, QFont::Bold, Role::Text, plotCard));
    plotHeader->addStretch(1);
    m_plotSubtitleLabel = makeLabel(QStringLiteral("200 Hz · 6s 窗口 · mV"), 10, QFont::DemiBold, Role::Faint, plotCard);
    m_plotSubtitleLabel->setObjectName(QStringLiteral("chargeChip"));
    m_plotSubtitleLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    plotHeader->addWidget(m_plotSubtitleLabel);
    plotCard->body()->addLayout(plotHeader);

    auto makeZoomButton = [plotCard](const QString &text, const QString &tooltip) {
        auto *button = new PillButton(text, QString(), plotCard);
        button->setVariant(PillButton::Variant::Outline);
        button->setPill(false);
        button->setTextPixelSize(11);
        button->setFixedHeight(30);
        button->setMinimumWidth(56);
        button->setToolTip(tooltip);
        return button;
    };

    auto *zoomRow = new QHBoxLayout;
    zoomRow->setContentsMargins(0, 0, 0, 0);
    zoomRow->setSpacing(8);
    zoomRow->addWidget(makeLabel(QStringLiteral("缩放轴"), 11, QFont::DemiBold, Role::Muted, plotCard), 0, Qt::AlignVCenter);
    m_zoomXAxisButton = makeZoomButton(QStringLiteral("X 轴"), QStringLiteral("选中 X 轴：Ctrl + 滚轮连续缩放时间轴，拖动或滚轮平移历史"));
    m_zoomYAxisButton = makeZoomButton(QStringLiteral("Y 轴"), QStringLiteral("选中 Y 轴：Ctrl + 滚轮连续缩放电压轴"));
    zoomRow->addWidget(m_zoomXAxisButton);
    zoomRow->addWidget(m_zoomYAxisButton);
    zoomRow->addSpacing(2);
    m_zoomResetButton = makeZoomButton(QStringLiteral("重置"), QStringLiteral("恢复默认 6 秒窗口、最新数据位置与自动 Y 轴范围"));
    m_zoomResetButton->setMinimumWidth(54);
    zoomRow->addWidget(m_zoomResetButton);
    m_zoomFitAllButton = makeZoomButton(QStringLiteral("全览"), QStringLiteral("缩放至显示全部已保存历史数据并恢复自动 Y 轴"));
    m_zoomFitAllButton->setMinimumWidth(54);
    zoomRow->addWidget(m_zoomFitAllButton);
    zoomRow->addStretch(1);
    zoomRow->addWidget(makeLabel(QStringLiteral("拖动平移 · Ctrl 缩放"), 11, QFont::Normal, Role::Faint, plotCard), 0, Qt::AlignVCenter);
    zoomRow->addSpacing(4);
    m_zoomStateLabel = makeLabel(QStringLiteral("X 1× · Y 1×"), 10, QFont::DemiBold, Role::Faint, plotCard);
    m_zoomStateLabel->setObjectName(QStringLiteral("chargeChip"));
    m_zoomStateLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    zoomRow->addWidget(m_zoomStateLabel);
    plotCard->body()->addLayout(zoomRow);

    m_plot = new ChargeWavePlot(plotCard);
    m_plot->setPeriodMs(5);
    m_plot->setToolTip(QStringLiteral("拖动平移历史 · 滚轮前后浏览 · Ctrl + 滚轮缩放所选轴 · 双击重置 · 悬停查看采样值 · 点击两点测量时间间隔 · 右键清除测距"));
    m_plot->setPlaceholder(wavePlaceholder());
    connect(m_plot, &ChargeWavePlot::zoomChanged, this, &ChargeProtocolPage::updateZoomUi);
    connect(m_zoomXAxisButton, &QAbstractButton::clicked, this, [this]() { selectZoomAxis(false); });
    connect(m_zoomYAxisButton, &QAbstractButton::clicked, this, [this]() { selectZoomAxis(true); });
    connect(m_zoomResetButton, &QAbstractButton::clicked, this, [this]() {
        if (m_plot)
            m_plot->resetZoom();
    });
    connect(m_zoomFitAllButton, &QAbstractButton::clicked, this, [this]() {
        if (m_plot)
            m_plot->fitAll();
    });
    selectZoomAxis(false);
    plotCard->body()->addWidget(m_plot, 1);

    m_waveHintLabel = makeLabel(QString(), 11, QFont::Normal, Role::Faint, plotCard);
    m_waveHintLabel->setWordWrap(true);
    plotCard->body()->addWidget(m_waveHintLabel);
    updateWaveHint(0);

    bodyRow->addWidget(plotCard, 1);

    auto *sidePane = new QWidget(page);
    sidePane->setFixedWidth(280);
    auto *sideLayout = new QVBoxLayout(sidePane);
    sideLayout->setContentsMargins(0, 0, 0, 0);
    sideLayout->setSpacing(12);
    sideLayout->addWidget(buildValueCard(sidePane));
    sideLayout->addWidget(buildStatusCard(sidePane));
    sideLayout->addStretch(1);
    bodyRow->addWidget(sidePane);

    layout->addLayout(bodyRow, 1);

    auto *cmdBar = new GlassCard(page);
    cmdBar->setRadius(16);
    cmdBar->setContentMargins(QMargins(16, 10, 16, 10));
    cmdBar->setSpacing(0);
    auto *cmdRow = new QHBoxLayout;
    cmdRow->setContentsMargins(0, 0, 0, 0);
    cmdRow->setSpacing(10);
    cmdRow->addWidget(makeLabel(QStringLiteral("命令"), 11, QFont::DemiBold, Role::Muted, cmdBar));
    auto *waveCmdEdit = new QLineEdit(cmdBar);
    waveCmdEdit->setPlaceholderText(QStringLiteral("波形采集时也可直接输入命令（如 tfcp info、cap、adj 1 100），Enter 发送"));
    waveCmdEdit->setMaxLength(127);
    waveCmdEdit->setFixedHeight(34);
    auto sendWaveCmd = [this, waveCmdEdit]() {
        if (sendCommandLine(waveCmdEdit->text()))
            waveCmdEdit->clear();
    };
    connect(waveCmdEdit, &QLineEdit::returnPressed, this, sendWaveCmd);
    cmdRow->addWidget(waveCmdEdit, 1);
    auto *sendWaveBtn = new PillButton(QStringLiteral("发送"), QString(), cmdBar);
    sendWaveBtn->setVariant(PillButton::Variant::Primary);
    sendWaveBtn->setPill(false);
    sendWaveBtn->setTextPixelSize(11);
    sendWaveBtn->setFixedHeight(34);
    sendWaveBtn->setMinimumWidth(76);
    connect(sendWaveBtn, &QAbstractButton::clicked, this, sendWaveCmd);
    cmdRow->addWidget(sendWaveBtn);
    cmdBar->body()->addLayout(cmdRow);
    layout->addWidget(cmdBar);

    return page;
}

QWidget *ChargeProtocolPage::buildValueCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(18, 14, 18, 16));
    card->setSpacing(10);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    header->addWidget(makeLabel(QStringLiteral("当前电压"), 14, QFont::DemiBold, Role::Text, card));
    header->addStretch(1);
    QLabel *chip = makeLabel(QStringLiteral("mV"), 10, QFont::DemiBold, Role::Faint, card);
    chip->setObjectName(QStringLiteral("chargeChip"));
    chip->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    header->addWidget(chip);
    card->body()->addLayout(header);

    m_valueEmptyLabel = makeLabel(QStringLiteral("选择分组后显示最新电压"), 11, QFont::Normal, Role::Faint, card);
    m_valueEmptyLabel->setWordWrap(true);
    card->body()->addWidget(m_valueEmptyLabel);

    for (int i = 0; i < 2; ++i) {
        auto *container = new QFrame(card);
        container->setObjectName(QStringLiteral("chargeChannelBox"));
        auto *vbox = new QVBoxLayout(container);
        vbox->setContentsMargins(12, 10, 12, 10);
        vbox->setSpacing(2);

        auto *topRow = new QHBoxLayout;
        topRow->setContentsMargins(0, 0, 0, 0);
        topRow->setSpacing(6);
        auto *dot = new QLabel(QStringLiteral("●"), container);
        dot->setFont(uiFont(10));
        dot->setFixedWidth(12);
        dot->setAlignment(Qt::AlignCenter);
        auto *name = makeLabel(QStringLiteral("—"), 12, QFont::DemiBold, Role::Muted, container);
        topRow->addWidget(dot);
        topRow->addWidget(name);
        topRow->addStretch(1);
        vbox->addLayout(topRow);

        auto *valueRow = new QHBoxLayout;
        valueRow->setContentsMargins(0, 0, 0, 0);
        valueRow->setSpacing(6);
        auto *value = makeLabel(QStringLiteral("--"), 28, QFont::Bold, Role::Text, container);
        auto *unit = makeLabel(QStringLiteral("mV"), 11, QFont::Normal, Role::Muted, container);
        valueRow->addWidget(value);
        valueRow->addWidget(unit, 0, Qt::AlignBottom);
        valueRow->addStretch(1);
        vbox->addLayout(valueRow);

        container->setVisible(false);
        card->body()->addWidget(container);
        m_channels.append(ChannelWidgets{container, dot, name, value});
    }

    return card;
}

QWidget *ChargeProtocolPage::buildStatusCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(18, 14, 18, 16));
    card->setSpacing(10);

    card->body()->addWidget(makeLabel(QStringLiteral("采集状态"), 14, QFont::DemiBold, Role::Text, card));

    auto *list = new QVBoxLayout;
    list->setContentsMargins(0, 0, 0, 0);
    list->setSpacing(8);

    auto addStat = [this, card, list](const QString &caption, const QString &initial, QLabel *&valueLabel) {
        auto *row = new QFrame(card);
        row->setObjectName(QStringLiteral("chargeStatTile"));
        auto *rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(12, 9, 12, 9);
        rowLayout->setSpacing(10);
        rowLayout->addWidget(makeLabel(caption, 11, QFont::Normal, Role::Muted, row), 0, Qt::AlignVCenter);
        rowLayout->addStretch(1);
        valueLabel = makeLabel(initial, 13, QFont::DemiBold, Role::Text, row);
        valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        rowLayout->addWidget(valueLabel, 0, Qt::AlignVCenter);
        list->addWidget(row);
    };
    addStat(QStringLiteral("采样周期"), QStringLiteral("5 ms · 200 Hz"), m_rateLabel);
    addStat(QStringLiteral("显示 / 总点数"), QStringLiteral("0 / 0"), m_pointsLabel);
    addStat(QStringLiteral("帧序号"), QStringLiteral("--"), m_seqLabel);
    addStat(QStringLiteral("丢帧"), QStringLiteral("0"), m_droppedLabel);

    card->body()->addLayout(list);
    return card;
}

void ChargeProtocolPage::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();

    const QString sunken = palette.surfaceSunken.name(QColor::HexArgb);
    const QString border = palette.border.name(QColor::HexArgb);
    const QString borderStrong = palette.borderStrong.name(QColor::HexArgb);
    const QString text = palette.text.name(QColor::HexRgb);
    const QString faint = palette.textMuted.name(QColor::HexRgb);
    const QString accent = palette.accent.name(QColor::HexRgb);
    const QString onAccent = palette.onAccent.name(QColor::HexRgb);
    const QString accentSoft = palette.accentSoft.name(QColor::HexArgb);
    const QString windowAlt = palette.windowAlt.name(QColor::HexRgb);
    const QString disabled = Theme::blend(palette.textMuted, palette.surfaceSunken, 0.35).name(QColor::HexRgb);

    QString qss = QStringLiteral(
        "QLineEdit, QSpinBox, QComboBox { background-color: @SUNKEN@; border: 1px solid @BORDER@;"
        " border-radius: 9px; padding: 4px 10px; color: @TEXT@; selection-background-color: @ACCENT@;"
        " selection-color: @ON_ACCENT@; }"
        "QComboBox { padding-right: 30px; }"
        "QLineEdit:hover, QSpinBox:hover, QComboBox:hover { border-color: @BORDER_STRONG@; }"
        "QLineEdit:focus, QSpinBox:focus, QComboBox:focus { border-color: @ACCENT@; }"
        "QLineEdit:disabled, QSpinBox:disabled, QComboBox:disabled { color: @DISABLED@; }"
        "QSpinBox::up-button, QSpinBox::down-button { width: 0px; border: none; background: transparent; }"
        "QComboBox::drop-down { border: none; width: 22px; }"
        "QComboBox QAbstractItemView { background-color: @WINDOW_ALT@; border: 1px solid @BORDER@; outline: none; padding: 4px; color: @TEXT@; }"
        "QComboBox QAbstractItemView::item { padding: 6px 10px; border-radius: 6px; color: @TEXT@; }"
        "QComboBox QAbstractItemView::item:selected { background-color: @ACCENT_SOFT@; color: @TEXT@; }"
        "QCheckBox { color: @TEXT@; spacing: 6px; background: transparent; }"
        "QPlainTextEdit#chargeLog { background-color: @SUNKEN@; border: 1px solid @BORDER@; border-radius: 12px; padding: 10px; color: @TEXT@; selection-background-color: @ACCENT@; selection-color: @ON_ACCENT@; }"
        "QStackedWidget#chargeStack { background: transparent; border: none; }"
        "QScrollArea#chargeControlScroll { background: transparent; border: none; }"
        "QSplitter#chargeWorkbenchSplitter::handle { background-color: transparent; }"
        "QWidget#chargeScrollContent { background: transparent; }"
        "QFrame#chargeDivider { background-color: @BORDER@; border: none; }"
        "QFrame#chargeSettingBlock { background-color: @SUNKEN@; border: 1px solid @BORDER@; border-radius: 14px; }"
        "QFrame#chargeChannelBox { background-color: @SUNKEN@; border: 1px solid @BORDER@; border-radius: 12px; }"
        "QFrame#chargeStatTile { background-color: @SUNKEN@; border: 1px solid @BORDER@; border-radius: 10px; }"
        "QFrame#chargeHairline { background-color: @BORDER@; border: none; }"
        "QLabel#chargeChip { background-color: @SUNKEN@; border: 1px solid @BORDER@; border-radius: 9px; padding: 2px 8px; color: @FAINT@; }");
    qss.replace(QStringLiteral("@SUNKEN@"), sunken);
    qss.replace(QStringLiteral("@BORDER_STRONG@"), borderStrong);
    qss.replace(QStringLiteral("@BORDER@"), border);
    qss.replace(QStringLiteral("@TEXT@"), text);
    qss.replace(QStringLiteral("@FAINT@"), faint);
    qss.replace(QStringLiteral("@ACCENT_SOFT@"), accentSoft);
    qss.replace(QStringLiteral("@ACCENT@"), accent);
    qss.replace(QStringLiteral("@ON_ACCENT@"), onAccent);
    qss.replace(QStringLiteral("@WINDOW_ALT@"), windowAlt);
    qss.replace(QStringLiteral("@DISABLED@"), disabled);
    setStyleSheet(qss);

    for (const LabelRef &entry : std::as_const(m_labels)) {
        QColor color;
        switch (entry.role) {
        case Role::Text: color = palette.text; break;
        case Role::Muted: color = Theme::blend(palette.textMuted, palette.text, 0.22); break;
        case Role::Faint: color = palette.textMuted; break;
        case Role::Accent: color = palette.accent; break;
        case Role::Success: color = palette.success; break;
        case Role::Warning: color = palette.warning; break;
        case Role::Danger: color = palette.danger; break;
        }
        QPalette labelPalette = entry.label->palette();
        labelPalette.setColor(QPalette::WindowText, color);
        entry.label->setPalette(labelPalette);
    }

    if (m_deviceBadge) {
        const QString iconName = m_mode == Mode::Cdc ? QStringLiteral("plug") : QStringLiteral("zap");
        m_deviceBadge->setPixmap(icons::pixmap(iconName, palette.accent, 21));
        m_deviceBadge->setStyleSheet(QStringLiteral("QLabel { background-color: %1; border: 1px solid %2; border-radius: 12px; }")
            .arg(accentSoft, Theme::withAlpha(palette.accent, 0.24).name(QColor::HexArgb)));
    }


    updateStatusColor();
    updateWaveStatusColor();
    refreshChannelColors();
    updateZoomUi();
}

void ChargeProtocolPage::updateStatusColor()
{
    if (!m_statusLabel)
        return;

    const Palette &palette = Theme::instance().palette();
    QColor color = palette.textMuted;
    if (m_statusError)
        color = palette.danger;
    else if (m_connected)
        color = palette.success;
    else if (m_connecting)
        color = palette.warning;

    m_statusLabel->setColor(color);
    m_statusLabel->setText(m_statusText);
    m_statusLabel->setToolTip(m_statusText);
}

void ChargeProtocolPage::updateWaveStatusColor()
{
    if (!m_waveStatusLabel)
        return;

    const Palette &palette = Theme::instance().palette();
    QColor color = palette.textMuted;
    switch (m_waveStatus) {
    case WaveStatus::Waiting:
        color = palette.warning;
        break;
    case WaveStatus::Streaming:
        color = palette.success;
        break;
    case WaveStatus::Idle:
    case WaveStatus::Stopped:
    default:
        color = palette.textMuted;
        break;
    }

    m_waveStatusLabel->setColor(color);
    m_waveStatusLabel->setText(m_waveStatusText);
    m_waveStatusLabel->setToolTip(m_waveStatusText);
}

void ChargeProtocolPage::setWaveStatus(WaveStatus status, const QString &text)
{
    if (m_waveStatus == status && m_waveStatusText == text)
        return;
    m_waveStatus = status;
    m_waveStatusText = text;
    updateWaveStatusColor();
}

void ChargeProtocolPage::updateGroupButtons()
{
    if (m_waveGroupSwitch) {
        m_waveGroupSwitch->setCurrentIndex(
            m_activeGroup >= kWaveGroupVbus && m_activeGroup <= kWaveGroupDpdm
                ? m_activeGroup - 1
                : -1);
    }
    if (m_stopWaveButton)
        m_stopWaveButton->setEnabled(true);
}

void ChargeProtocolPage::selectZoomAxis(bool yAxis)
{
    if (m_plot)
        m_plot->setZoomAxis(yAxis ? ChargeWavePlot::ZoomAxis::Y : ChargeWavePlot::ZoomAxis::X);
    if (m_zoomXAxisButton)
        m_zoomXAxisButton->setVariant(yAxis ? PillButton::Variant::Outline : PillButton::Variant::Primary);
    if (m_zoomYAxisButton)
        m_zoomYAxisButton->setVariant(yAxis ? PillButton::Variant::Primary : PillButton::Variant::Outline);
}

void ChargeProtocolPage::updatePlotSubtitle()
{
    if (!m_plotSubtitleLabel || !m_plot)
        return;
    const int hz = qMax(1, int(qRound(1000.0 / double(m_periodMs))));
    const double windowSeconds = m_plot->visiblePoints() * double(m_periodMs) / 1000.0;
    QString text = QStringLiteral("%1 Hz · %2 窗口")
                       .arg(hz)
                       .arg(formatDurationCompact(windowSeconds));
    if (m_plot->sampleCount() > 0) {
        const double storedSeconds = m_plot->sampleCount() * double(m_periodMs) / 1000.0;
        text += QStringLiteral(" · 已存 %1").arg(formatDurationCompact(storedSeconds));
    }
    text += QStringLiteral(" · mV");
    if (m_plotSubtitleLabel->text() != text)
        m_plotSubtitleLabel->setText(text);
}

void ChargeProtocolPage::updateZoomUi()
{
    if (!m_plot)
        return;
    if (m_zoomStateLabel) {
        QString zoomText = QStringLiteral("X %1× · Y %2×")
                               .arg(formatZoomFactor(m_plot->zoomX()),
                                    formatZoomFactor(m_plot->zoomY()));
        if (m_plot->isViewingHistory())
            zoomText += QStringLiteral(" · 回看");
        if (m_zoomStateLabel->text() != zoomText)
            m_zoomStateLabel->setText(zoomText);
    }
    if (m_pointsLabel) {
        const QString text = QStringLiteral("%1 / %2")
                                 .arg(formatPointCount(qMin(m_plot->sampleCount(),
                                                            m_plot->visiblePoints())),
                                      formatPointCount(m_plot->sampleCount()));
        if (m_pointsLabel->text() != text)
            m_pointsLabel->setText(text);
    }
    updatePlotSubtitle();
}

void ChargeProtocolPage::refreshChannelColors()
{
    const Palette &palette = Theme::instance().palette();
    for (int i = 0; i < m_channels.size(); ++i) {
        QColor color = palette.accent;
        if (m_plot && m_plot->channelCount() > i)
            color = m_plot->seriesColor(i);
        QPalette dotPalette = m_channels[i].dot->palette();
        dotPalette.setColor(QPalette::WindowText, color);
        m_channels[i].dot->setPalette(dotPalette);
    }
}

void ChargeProtocolPage::updateChannelWidgets()
{
    const bool hasGroup = m_activeGroup >= kWaveGroupVbus && m_activeGroup <= kWaveGroupDpdm;
    if (m_valueEmptyLabel)
        m_valueEmptyLabel->setVisible(!hasGroup);

    for (int i = 0; i < m_channels.size(); ++i) {
        ChannelWidgets &channel = m_channels[i];
        bool visible = false;
        QString name;
        if (m_activeGroup == kWaveGroupVbus) {
            visible = (i == 0);
            name = QStringLiteral("VBUS");
        } else if (m_activeGroup == kWaveGroupCc) {
            visible = (i < 2);
            name = i == 0 ? QStringLiteral("CC1") : QStringLiteral("CC2");
        } else if (m_activeGroup == kWaveGroupDpdm) {
            visible = (i < 2);
            name = i == 0 ? QStringLiteral("D+") : QStringLiteral("D-");
        }
        channel.container->setVisible(visible);
        if (visible) {
            channel.name->setText(name);
            channel.value->setText(QStringLiteral("--"));
        }
    }
    refreshChannelColors();
}

void ChargeProtocolPage::updateWaveHint(int group)
{
    if (!m_waveHintLabel)
        return;
    QString hint;
    switch (group) {
    case kWaveGroupVbus:
        hint = QStringLiteral("VBUS：每 5ms 采样一次（200 Hz），默认 6 秒窗口；完整历史自动保留，可拖动平移、缩放或全览。");
        break;
    case kWaveGroupCc:
        hint = QStringLiteral("CC1 / CC2：来自 USBPD 比较器离散档位（0 / 220 / 450 / 550 / 660 / 950 / "
                              "1230 mV），完整保留采样记录。");
        break;
    case kWaveGroupDpdm:
        hint = QStringLiteral("D+ / D-：ADC2 平均电压，每 5ms 采样一次；默认 6 秒窗口，完整历史自动保留。");
        break;
    default:
        hint = QStringLiteral("每 5ms 采样一次（200 Hz），默认 6 秒窗口；完整历史自动保留，可拖动平移或缩放查看。");
        break;
    }
    m_waveHintLabel->setText(hint
                             + QStringLiteral(" 悬停查看采样值 · 点击两点测间隔（右键清除）。"));
}

void ChargeProtocolPage::resetWaveStats()
{
    m_periodMs = 5;
    if (m_plot) {
        m_plot->setPeriodMs(5);
    }
    if (m_rateLabel)
        m_rateLabel->setText(QStringLiteral("5 ms · 200 Hz"));
    if (m_seqLabel)
        m_seqLabel->setText(QStringLiteral("--"));
    if (m_droppedLabel)
        m_droppedLabel->setText(QStringLiteral("0"));
    m_labelClock.invalidate();
    updateZoomUi();
}

void ChargeProtocolPage::applyConnectedUi()
{
    if (m_deviceIndex)
        m_deviceIndex->setEnabled(false);
    if (m_serialPortCombo)
        m_serialPortCombo->setEnabled(false);
    if (m_refreshPortsButton)
        m_refreshPortsButton->setEnabled(false);
    if (m_connectButton) {
        m_connectButton->setText(QStringLiteral("断开设备"));
        m_connectButton->setIconName(QStringLiteral("close"));
        m_connectButton->setVariant(PillButton::Variant::Outline);
        m_connectButton->setEnabled(true);
    }
    updateGroupButtons();
}

void ChargeProtocolPage::applyDisconnectedUi(bool keepStatus)
{
    const bool hasPort = m_serialPortCombo && m_serialPortCombo->count() > 0
                         && !m_serialPortCombo->currentData().toString().isEmpty();
    if (m_deviceIndex)
        m_deviceIndex->setEnabled(m_mode == Mode::Usb3);
    if (m_serialPortCombo)
        m_serialPortCombo->setEnabled(m_mode == Mode::Cdc && hasPort);
    if (m_refreshPortsButton)
        m_refreshPortsButton->setEnabled(m_mode == Mode::Cdc);
    if (m_connectButton) {
        m_connectButton->setText(QStringLiteral("连接设备"));
        m_connectButton->setIconName(QStringLiteral("zap"));
        m_connectButton->setVariant(PillButton::Variant::Primary);
        m_connectButton->setEnabled(true);
    }

    m_activeGroup = 0;
    m_waveRunning = false;
    m_hasSeq = false;
    m_dropped = 0;
    m_latestValues.clear();
    if (m_plot) {
        m_plot->setChannels(QStringList());
        m_plot->clearData();
        m_plot->setPeriodMs(5);
        m_plot->setPlaceholder(wavePlaceholder());
    }
    updateChannelWidgets();
    resetWaveStats();
    updateGroupButtons();
    updateWaveHint(0);
    setWaveStatus(WaveStatus::Idle, QStringLiteral("未选择分组"));

    if (!keepStatus) {
        m_statusText = QStringLiteral("未连接");
        m_statusError = false;
        m_connecting = false;
    }
    updateStatusColor();
}

void ChargeProtocolPage::selectMode(Mode mode)
{
    if (mode == m_mode) {
        updateModeUi();
        return;
    }
    if (hasClient())
        disconnectDevice();

    m_mode = mode;
    if (m_mode == Mode::Cdc)
        refreshSerialPorts();
    applyDisconnectedUi(false);
    updateModeUi();
    appendLog(QStringLiteral("[模式] 已切换到 %1\n").arg(modeName()));
}

bool ChargeProtocolPage::hasClient() const
{
    return (m_usb3Client != nullptr) || (m_cdcClient != nullptr);
}

bool ChargeProtocolPage::isClientOpen() const
{
    if (m_cdcClient)
        return m_cdcClient->isOpen();
    if (m_usb3Client)
        return m_usb3Client->isOpen();
    return false;
}

bool ChargeProtocolPage::sendClientCommand(const QByteArray &data)
{
    if (m_cdcClient)
        return m_cdcClient->sendCommand(data);
    if (m_usb3Client)
        return m_usb3Client->sendCommand(data);
    return false;
}

QString ChargeProtocolPage::modeName() const
{
    return m_mode == Mode::Cdc ? QStringLiteral("CDC 串口") : QStringLiteral("USB3 设备");
}

QString ChargeProtocolPage::linkName() const
{
    return m_mode == Mode::Cdc ? QStringLiteral("CDC 虚拟串口") : QStringLiteral("USB3 EP3");
}

QString ChargeProtocolPage::notConnectedHint() const
{
    return m_mode == Mode::Cdc
               ? QStringLiteral("未连接，请先点击左上角「连接设备」（当前：CDC 虚拟串口）")
               : QStringLiteral("未连接，请先点击左上角「连接设备」（当前：USB3 设备）");
}

QString ChargeProtocolPage::wavePlaceholder() const
{
    return QStringLiteral("选择上方的波形分组开始采集\n通过 %1 实时接收 200 Hz 采样数据")
        .arg(linkName());
}

void ChargeProtocolPage::updateModeUi()
{
    if (m_modeSwitch)
        m_modeSwitch->setCurrentIndex(int(m_mode));
    if (m_usb3Controls)
        m_usb3Controls->setVisible(m_mode == Mode::Usb3);
    if (m_cdcControls)
        m_cdcControls->setVisible(m_mode == Mode::Cdc);
    if (m_console) {
        m_console->setPlaceholder(
            m_mode == Mode::Cdc
                ? QStringLiteral("连接 CDC 虚拟串口后，这里显示设备回显与发送记录\nCtrl + 滚轮缩放字号，可一键收起左侧参数栏")
                : QStringLiteral("连接 USB3 设备后，这里显示设备回显与发送记录\nCtrl + 滚轮缩放字号，可一键收起左侧参数栏"));
    }
    if (m_plot && !m_waveRunning)
        m_plot->setPlaceholder(wavePlaceholder());
    if (m_deviceBadge) {
        const Palette &palette = Theme::instance().palette();
        const QString iconName = m_mode == Mode::Cdc ? QStringLiteral("plug")
                                                     : QStringLiteral("zap");
        m_deviceBadge->setPixmap(icons::pixmap(iconName, palette.accent, 21));
    }
}

void ChargeProtocolPage::refreshSerialPorts()
{
    if (!m_serialPortCombo || hasClient())
        return;

    const QString previous = m_serialPortCombo->currentData().toString();
    QList<QSerialPortInfo> ports = QSerialPortInfo::availablePorts();
    auto isTarget = [](const QSerialPortInfo &info) {
        return info.hasVendorIdentifier() && info.hasProductIdentifier()
               && info.vendorIdentifier() == 0x1A86 && info.productIdentifier() == 0xFE0C;
    };
    std::sort(ports.begin(), ports.end(), [&isTarget](const QSerialPortInfo &a,
                                                      const QSerialPortInfo &b) {
        const bool targetA = isTarget(a);
        const bool targetB = isTarget(b);
        if (targetA != targetB)
            return targetA;
        const int cmp = a.portName().compare(b.portName(), Qt::CaseInsensitive);
        if (cmp != 0)
            return cmp < 0;
        return a.systemLocation() < b.systemLocation();
    });

    QSignalBlocker blocker(m_serialPortCombo);
    m_serialPortCombo->clear();
    int previousIndex = -1;
    int targetIndex = -1;
    for (const QSerialPortInfo &info : ports) {
        const QString port = info.portName();
        const QString desc = info.description().trimmed();
        QString label = port;
        if (isTarget(info)) {
            label = QStringLiteral("%1 · CH32H417 CDC").arg(port);
            if (targetIndex < 0)
                targetIndex = m_serialPortCombo->count();
        } else if (!desc.isEmpty()) {
            label = desc.contains(port, Qt::CaseInsensitive)
                        ? desc
                        : QStringLiteral("%1 · %2").arg(port, desc);
        }
        if (port == previous)
            previousIndex = m_serialPortCombo->count();
        m_serialPortCombo->addItem(label, port);

        QString tip = port;
        if (!desc.isEmpty())
            tip += QStringLiteral(" · %1").arg(desc);
        if (info.hasVendorIdentifier() && info.hasProductIdentifier()) {
            tip += QStringLiteral(" · VID:PID %1:%2")
                       .arg(info.vendorIdentifier(), 4, 16, QLatin1Char('0'))
                       .arg(info.productIdentifier(), 4, 16, QLatin1Char('0'));
        }
        m_serialPortCombo->setItemData(m_serialPortCombo->count() - 1, tip.toUpper(),
                                       Qt::ToolTipRole);
    }

    if (m_serialPortCombo->count() == 0) {
        m_serialPortCombo->addItem(QStringLiteral("未检测到串口，点击刷新"), QString());
        m_serialPortCombo->setEnabled(false);
        m_serialPortCombo->setToolTip(QStringLiteral("请确认 CH32H417 CDC 已枚举为 COM 口后点击刷新"));
        return;
    }

    const int select = previousIndex >= 0 ? previousIndex : (targetIndex >= 0 ? targetIndex : 0);
    m_serialPortCombo->setCurrentIndex(select);
    m_serialPortCombo->setEnabled(m_mode == Mode::Cdc);
    m_serialPortCombo->setToolTip(QStringLiteral("选择 USB CDC 虚拟串口，固定 115200 8N1"));
}

void ChargeProtocolPage::connectDevice()
{
    if (hasClient())
        return;

    QString cdcPort;
    if (m_mode == Mode::Cdc) {
        cdcPort = m_serialPortCombo ? m_serialPortCombo->currentData().toString() : QString();
        if (cdcPort.isEmpty()) {
            m_statusError = true;
            m_statusText = QStringLiteral("连接失败");
            updateStatusColor();
            appendLog(QStringLiteral("[CDC] 未检测到可用串口，请检查设备连接后点击刷新\n"));
            return;
        }
    }

    m_statusError = false;
    m_connecting = true;
    m_statusText = QStringLiteral("正在连接…");
    updateStatusColor();
    if (m_deviceIndex)
        m_deviceIndex->setEnabled(false);
    if (m_serialPortCombo)
        m_serialPortCombo->setEnabled(false);
    if (m_refreshPortsButton)
        m_refreshPortsButton->setEnabled(false);
    if (m_connectButton)
        m_connectButton->setEnabled(false);
    if (m_mode == Mode::Cdc) {
        auto *client = new ChargeCdcClient(cdcPort, this);
        m_cdcClient = client;
        connect(client, &ChargeCdcClient::deviceOpened, this, &ChargeProtocolPage::onDeviceOpened);
        connect(client, &ChargeCdcClient::logText, this, &ChargeProtocolPage::onLogText);
        connect(client, &ChargeCdcClient::waveBatch, this, &ChargeProtocolPage::onWaveBatch);
        connect(client, &ChargeCdcClient::errorOccurred, this, &ChargeProtocolPage::onError);
        connect(client, &QThread::finished, this, [this, client]() {
            if (m_cdcClient != client)
                return;
            m_cdcClient = nullptr;
            client->deleteLater();
            if (m_connected) {
                m_connected = false;
                m_connecting = false;
                appendLog(QStringLiteral("[CDC] 连接已断开\n"));
                applyDisconnectedUi(false);
            } else {
                m_connecting = false;
                applyDisconnectedUi(true);
            }
        });
        client->start();
        return;
    }

    auto *client = new ChargeUsb3Client(m_deviceIndex->value(), this);
    m_usb3Client = client;
    connect(client, &ChargeUsb3Client::deviceOpened, this, &ChargeProtocolPage::onDeviceOpened);
    connect(client, &ChargeUsb3Client::logText, this, &ChargeProtocolPage::onLogText);
    connect(client, &ChargeUsb3Client::waveBatch, this, &ChargeProtocolPage::onWaveBatch);
    connect(client, &ChargeUsb3Client::errorOccurred, this, &ChargeProtocolPage::onError);
    connect(client, &QThread::finished, this, [this, client]() {
        if (m_usb3Client != client)
            return;
        m_usb3Client = nullptr;
        client->deleteLater();
        if (m_connected) {
            m_connected = false;
            m_connecting = false;
            appendLog(QStringLiteral("[USB3] 连接已断开\n"));
            applyDisconnectedUi(false);
        } else {
            m_connecting = false;
            applyDisconnectedUi(true);
        }
    });
    client->start();
}

void ChargeProtocolPage::disconnectDevice()
{
    if (m_cdcClient) {
        ChargeCdcClient *client = m_cdcClient;
        m_cdcClient = nullptr;
        m_connected = false;
        m_connecting = false;
        client->disconnect(this);
        if (client->isOpen())
            client->sendCommand(QByteArrayLiteral("wave off\n"));
        client->requestStop();
        if (!client->wait(1500)) {
            client->terminate();
            client->wait(500);
        }
        delete client;

        appendLog(QStringLiteral("[CDC] 已断开\n"));
        applyDisconnectedUi(false);
        return;
    }

    if (!m_usb3Client)
        return;

    ChargeUsb3Client *client = m_usb3Client;
    m_usb3Client = nullptr;
    m_connected = false;
    m_connecting = false;
    client->disconnect(this);
    if (client->isOpen())
        client->sendCommand(QByteArrayLiteral("wave off\n"));
    client->requestStop();
    if (!client->wait(1500)) {
        client->terminate();
        client->wait(500);
    }
    delete client;

    appendLog(QStringLiteral("[USB3] 已断开\n"));
    applyDisconnectedUi(false);
}

bool ChargeProtocolPage::releaseForLeave(QString *reason)
{
    Q_UNUSED(reason);
    const bool hadClient = hasClient();
    disconnectDevice();
    if (hadClient)
        appendLog(QStringLiteral("[资源释放] 离开充电协议页，已自动断开设备连接\n"));
    return true;
}

bool ChargeProtocolPage::sendCommandLine(const QString &line)
{
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty())
        return false;

    if (!isClientOpen()) {
        appendLog(QStringLiteral("[未连接] %1（命令已记入历史，连接后按 ↑ 可直接重发）\n").arg(notConnectedHint()));
        return false;
    }

    const bool queued = sendClientCommand((trimmed + QLatin1Char('\n')).toUtf8());
    if (m_console) {
        if (queued)
            m_console->appendTx(trimmed);
        else
            m_console->appendLocal(QStringLiteral("[错误] 命令发送失败（设备未就绪或发送队列已满）\n"));
    }
    return queued;
}


void ChargeProtocolPage::sendQuickInfo()
{
    if (m_selectedProto == QStringLiteral("tfcp"))
        sendCommandLine(QStringLiteral("tfcp info"));
    else if (m_selectedProto == QStringLiteral("vooc"))
        sendCommandLine(QStringLiteral("vooc info"));
    else if (m_selectedProto == QStringLiteral("svooc"))
        sendCommandLine(QStringLiteral("svooc info"));
    else
        appendLog(QStringLiteral("[提示] %1 不支持 info 子命令（支持 TFCP / VOOC / SVOOC）\n").arg(m_selectedProto.toUpper()));
}

void ChargeProtocolPage::sendTfcpVset()
{
    if (!m_vsetMv)
        return;
    QString cmd = QStringLiteral("tfcp vset %1").arg(m_vsetMv->value());
    if (m_vsetUseMa && m_vsetUseMa->isChecked() && m_vsetMa)
        cmd += QStringLiteral(" %1").arg(m_vsetMa->value());
    sendCommandLine(cmd);
}

void ChargeProtocolPage::sendTfcpSniff()
{
    const int swap = m_sniffSwap ? m_sniffSwap->currentData().toInt() : 0;
    const int mv = m_sniffMv ? m_sniffMv->value() : 3300;
    const int ms = m_sniffMs ? m_sniffMs->value() : 400;
    sendCommandLine(QStringLiteral("tfcp sniff %1 %2 %3").arg(swap).arg(mv).arg(ms));
}

void ChargeProtocolPage::setWaveGroup(int group)
{
    if (!isClientOpen()) {
        appendLog(QStringLiteral("[未连接] %1\n").arg(notConnectedHint()));
        return;
    }
    if (group < kWaveGroupVbus || group > kWaveGroupDpdm)
        return;

    m_activeGroup = group;
    m_waveRunning = true;
    m_hasSeq = false;
    m_dropped = 0;
    m_latestValues.clear();

    QStringList names;
    if (group == kWaveGroupVbus)
        names << QStringLiteral("VBUS");
    else if (group == kWaveGroupCc)
        names << QStringLiteral("CC1") << QStringLiteral("CC2");
    else
        names << QStringLiteral("D+") << QStringLiteral("D-");

    if (m_plot) {
        m_plot->setPeriodMs(5);
        m_plot->setChannels(names);
        m_plot->setPlaceholder(
            QStringLiteral("等待 %1 数据…").arg(waveGroupName(group)));
    }
    updateChannelWidgets();
    resetWaveStats();
    updateGroupButtons();
    updateWaveHint(group);
    setWaveStatus(WaveStatus::Waiting, QStringLiteral("等待 %1 数据…").arg(waveGroupName(group)));
    sendCommandLine(waveGroupCommand(group));
}

void ChargeProtocolPage::stopWave()
{
    if (!m_waveRunning)
        return;
    m_waveRunning = false;
    m_hasSeq = false;
    updateGroupButtons();
    if (isClientOpen())
        sendCommandLine(QStringLiteral("wave off"));
    if (m_plot && m_plot->sampleCount() == 0)
        m_plot->setPlaceholder(QStringLiteral("波形已停止"));
    setWaveStatus(WaveStatus::Stopped, QStringLiteral("波形已停止"));
}

void ChargeProtocolPage::onDeviceOpened(const QString &libraryName)
{
    m_connected = true;
    m_connecting = false;
    m_statusError = false;
    m_statusText = QStringLiteral("已连接");
    if (m_mode == Mode::Cdc) {
        appendLog(QStringLiteral("[CDC] 已连接 %1（115200 8N1）\n").arg(libraryName));
    } else {
        appendLog(QStringLiteral("[USB3] 已连接 %1（设备 #%2）\n")
                      .arg(libraryName)
                      .arg(m_deviceIndex->value()));
    }
    if (isClientOpen())
        sendClientCommand(QByteArrayLiteral("wave off\n"));
    applyConnectedUi();
    updateStatusColor();
}

void ChargeProtocolPage::onError(const QString &message)
{
    m_statusError = true;
    m_statusText = m_connecting ? QStringLiteral("连接失败") : QStringLiteral("连接异常");
    appendLog(QStringLiteral("[错误] %1\n").arg(message));
    updateStatusColor();
}

void ChargeProtocolPage::onLogText(const QString &text)
{
    if (!text.isEmpty() && m_console)
        m_console->appendRx(text);
}

void ChargeProtocolPage::onWaveBatch(quint8 group, quint8 channels, quint16 periodMs,
                                     const QVector<quint32> &timestampsMs,
                                     const QVector<quint16> &seqs,
                                     const QVector<quint16> &values)
{
    Q_UNUSED(timestampsMs)
    if (!m_connected || !m_waveRunning || int(group) != m_activeGroup)
        return;
    if (!m_plot || channels == 0 || values.isEmpty())
        return;
    if (m_plot->channelCount() != int(channels))
        return;

    const int channelCount = int(channels);
    const int frames = values.size() / channelCount;
    if (frames <= 0)
        return;

    const int seqCount = qMin(frames, seqs.size());
    for (int i = 0; i < seqCount; ++i) {
        const quint16 seq = seqs.at(i);
        if (m_hasSeq) {
            const quint16 expected = quint16(m_lastSeq + 1);
            if (seq != expected)
                m_dropped += quint16(seq - expected);
        }
        m_lastSeq = seq;
        m_hasSeq = true;
    }

    if (periodMs > 0 && periodMs != m_periodMs) {
        m_periodMs = periodMs;
        m_plot->setPeriodMs(periodMs);
        const int hz = qMax(1, int(qRound(1000.0 / double(periodMs))));
        if (m_rateLabel)
            m_rateLabel->setText(QStringLiteral("%1 ms · %2 Hz").arg(periodMs).arg(hz));
        updatePlotSubtitle();
    }

    m_plot->appendBatch(channelCount, values);

    m_latestValues.resize(channelCount);
    const int lastBase = (frames - 1) * channelCount;
    for (int c = 0; c < channelCount; ++c)
        m_latestValues[c] = int(values.at(lastBase + c));

    // 数值与统计标签按 10Hz 刷新，避免高频 setText 反复触发布局；曲线仍按 ~30fps 平滑更新
    const bool refreshText = !m_labelClock.isValid() || m_labelClock.elapsed() >= 100;
    if (refreshText) {
        m_labelClock.restart();
        for (int c = 0; c < m_channels.size() && c < channelCount; ++c) {
            if (m_channels[c].container->isVisible())
                m_channels[c].value->setText(QString::number(m_latestValues.at(c)));
        }
        updateZoomUi();
        if (m_seqLabel)
            m_seqLabel->setText(QStringLiteral("#%1").arg(m_lastSeq));
        if (m_droppedLabel)
            m_droppedLabel->setText(QString::number(m_dropped));
    }

    const int hz = qMax(1, int(qRound(1000.0 / double(m_periodMs))));
    setWaveStatus(WaveStatus::Streaming,
                  QStringLiteral("正在采集 %1 · %2 Hz").arg(waveGroupName(m_activeGroup)).arg(hz));
}

void ChargeProtocolPage::appendLog(const QString &text)
{
    if (!text.isEmpty() && m_console)
        m_console->appendLocal(text);
}

} // namespace dsto
