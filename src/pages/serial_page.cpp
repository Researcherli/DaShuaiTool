#include "serial_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/settings_store.h"
#include "pages/serial_multi_view.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/icon_button.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/serial_highlight.h"

#include <QAbstractItemModel>
#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>

namespace dsto {
namespace {

constexpr int kMaxPanels = 4;
constexpr int kBadgeSize = 18;

/// 命令面板条目：左侧序号、中间命令、右侧说明。
class CommandItemDelegate : public QStyledItemDelegate
{
public:
    explicit CommandItemDelegate(QObject *parent = nullptr)
        : QStyledItemDelegate(parent)
    {
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(0, 34);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRect row = option.rect.adjusted(2, 2, -2, -2);
        const Palette &palette = Theme::instance().palette();
        const bool dark = palette.window.lightness() < 128;
        const bool selected = option.state & QStyle::State_Selected;
        if (selected) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(Theme::withAlpha(palette.accent, dark ? 0.18 : 0.12));
            painter->drawRoundedRect(row, 8, 8);
        } else if (option.state & QStyle::State_MouseOver) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(dark ? Theme::withAlpha(QColor(255, 255, 255), 0.06)
                                   : QColor(0xF4, 0xF5, 0xF8));
            painter->drawRoundedRect(row, 8, 8);
        }

        // 序号徽标
        const int number = index.row() + 1;
        const QRect badge(row.left() + 6, row.center().y() - kBadgeSize / 2, kBadgeSize,
                          kBadgeSize);
        painter->setPen(Qt::NoPen);
        painter->setBrush(palette.accentSoft);
        painter->drawRoundedRect(badge, 5, 5);
        painter->setPen(palette.accent);
        painter->setFont(uiFont(10, QFont::DemiBold));
        painter->drawText(badge, Qt::AlignCenter, QString::number(number));

        const QString command = index.data(Qt::UserRole).toString();
        const QString label = index.data(Qt::UserRole + 1).toString();

        const QRect textRect = row.adjusted(badge.width() + 14, 0, -8, 0);
        int labelWidth = 0;
        if (!label.isEmpty()) {
            const QFont labelFont = uiFont(10);
            const QFontMetrics labelMetrics(labelFont);
            labelWidth = qMin(labelMetrics.horizontalAdvance(label) + 6, 84);
            const QRect labelRect(textRect.right() - labelWidth, textRect.top(), labelWidth,
                                  textRect.height());
            painter->setFont(labelFont);
            painter->setPen(palette.textFaint);
            painter->drawText(labelRect, Qt::AlignVCenter | Qt::AlignRight,
                              labelMetrics.elidedText(label, Qt::ElideRight, labelWidth));
        }

        const QFont commandFont = uiFont(12);
        const QFontMetrics commandMetrics(commandFont);
        const int commandWidth = qMax(10, textRect.width() - labelWidth - 6);
        painter->setFont(commandFont);
        painter->setPen(palette.text);
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                          commandMetrics.elidedText(command, Qt::ElideRight, commandWidth));

        painter->restore();
    }
};

QString commandToLine(const QString &command, const QString &label)
{
    return label.isEmpty() ? command : command + QLatin1Char('|') + label;
}

} // namespace

SerialPage::SerialPage(QWidget *parent)
    : QWidget(parent)
{
    // 串口页控件多，切页时不做淡入更跟手
    setProperty("dsto_noFade", true);

    m_highlight = SettingsStore::instance().boolean(QStringLiteral("serial/highlight"), true);
    m_autoReplyRules = SettingsStore::instance()
                           .string(QStringLiteral("serial/autoReply"))
                           .split(QLatin1Char('\n'), Qt::SkipEmptyParts);

    build();
    refreshTheme();

    connect(&Theme::instance(), &Theme::changed, this, &SerialPage::refreshTheme);

    loadCommands();
    rebuildCommandList();
    addSerialPanel();

    if (QCoreApplication::arguments().contains(QStringLiteral("--serial-demo"))) {
        addSerialPanel();
        if (m_serialPanels.size() >= 2)
            switchToSerialPanel(m_serialPanels.at(1));
    }
}

SerialPage::~SerialPage() = default;

void SerialPage::build()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(metrics.pagePadding, 10, metrics.pagePadding, 14);
    root->setSpacing(8);

    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(8);
    topRow->addWidget(buildSerialTabBar());
    topRow->addStretch(1);
    topRow->addWidget(buildMenuCard());
    root->addLayout(topRow);

    // 串口区 / 命令面板之间用可拖动分隔条，用户自己决定命令栏占多宽
    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);
    m_splitter->setHandleWidth(8);

    m_serialStack = new QStackedWidget(m_splitter);
    m_splitter->addWidget(m_serialStack);
    m_splitter->addWidget(buildCommandPanel());
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 0);
    m_splitter->setSizes({960, 260});

    root->addWidget(m_splitter, 1);

    const bool commandVisible =
        SettingsStore::instance().boolean(QStringLiteral("serial/commandPanel"), true);
    if (m_commandButton)
        m_commandButton->setChecked(commandVisible);
    if (m_commandPanel)
        m_commandPanel->setVisible(commandVisible);

    // 接收区字号：Ctrl + / Ctrl -（与 Ctrl+滚轮等价），窗口内任意位置都生效
    auto addZoomShortcut = [this](const QKeySequence &sequence, int delta) {
        auto *shortcut = new QShortcut(sequence, this);
        shortcut->setContext(Qt::WindowShortcut);
        connect(shortcut, &QShortcut::activated, this, [this, delta]() {
            if (SerialPortPanel *panel = currentSerialPanel())
                panel->zoomFont(delta);
        });
    };
    addZoomShortcut(QKeySequence(QStringLiteral("Ctrl+=")), 1);
    addZoomShortcut(QKeySequence(QStringLiteral("Ctrl++")), 1);
    addZoomShortcut(QKeySequence(QStringLiteral("Ctrl+-")), -1);
    addZoomShortcut(QKeySequence(QStringLiteral("Ctrl+0")), -100);
}

QWidget *SerialPage::buildSerialTabBar()
{
    auto *wrapper = new QWidget(this);
    auto *row = new QHBoxLayout(wrapper);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    m_tabLayout = row;

    m_addTabButton = new QPushButton(QStringLiteral("+"), wrapper);
    m_addTabButton->setObjectName(QStringLiteral("serialAddTab"));
    m_addTabButton->setFixedSize(26, 26);
    m_addTabButton->setCursor(Qt::PointingHandCursor);
    m_addTabButton->setToolTip(QStringLiteral("添加串口（最多 4 个）"));
    connect(m_addTabButton, &QPushButton::clicked, this, [this]() { addSerialPanel(); });

    row->addWidget(m_addTabButton);
    row->addStretch(1);
    return wrapper;
}

QWidget *SerialPage::buildMenuCard()
{
    auto *menuCard = new GlassCard(this);
    menuCard->setObjectName(QStringLiteral("serialMenuBar"));
    menuCard->setRadius(14);
    menuCard->setContentMargins(QMargins(10, 4, 10, 4));
    menuCard->setSpacing(0);

    auto *menuRow = new QHBoxLayout;
    menuRow->setContentsMargins(0, 0, 0, 0);
    menuRow->setSpacing(4);

    auto makeMenuButton = [&](const QString &text, const QString &iconName, bool checkable) {
        auto *button = new QPushButton(text, menuCard);
        button->setObjectName(QStringLiteral("serialMenuButton"));
        button->setProperty("iconName", iconName);
        button->setFixedHeight(28);
        button->setCursor(Qt::PointingHandCursor);
        button->setCheckable(checkable);
        button->setIcon(icons::icon(iconName, Theme::instance().palette().text, 16));
        button->setIconSize(QSize(15, 15));
        return button;
    };

    auto *plotButton = makeMenuButton(QStringLiteral("绘图"), QStringLiteral("monitor"), false);
    connect(plotButton, &QPushButton::clicked, this, [this]() {
        if (SerialPortPanel *panel = currentSerialPanel())
            panel->showPlotPage();
    });
    menuRow->addWidget(plotButton);

    m_commandButton = makeMenuButton(QStringLiteral("命令"), QStringLiteral("terminal"), true);
    connect(m_commandButton, &QPushButton::clicked, this, &SerialPage::toggleCommandPanel);
    menuRow->addWidget(m_commandButton);

    m_autoReplyButton = makeMenuButton(QStringLiteral("自动应答"), QStringLiteral("zap"), true);
    m_autoReplyButton->setChecked(!m_autoReplyRules.isEmpty());
    connect(m_autoReplyButton, &QPushButton::clicked, this, &SerialPage::showAutoReplyPanel);
    menuRow->addWidget(m_autoReplyButton);

    m_highlightButton = makeMenuButton(QStringLiteral("高亮"), QStringLiteral("zap"), true);
    m_highlightButton->setChecked(m_highlight);
    connect(m_highlightButton, &QPushButton::clicked, this, [this]() {
        applyHighlight(!m_highlight);
        SettingsStore::instance().setBool(QStringLiteral("serial/highlight"), m_highlight);
        if (m_highlightButton)
            m_highlightButton->setChecked(m_highlight);
    });
    menuRow->addWidget(m_highlightButton);

    auto *highlightRulesButton = new IconButton(QStringLiteral("sliders"), 28, 14, menuCard);
    highlightRulesButton->setToolTip(QStringLiteral("高亮规则：时间戳 / RX / TX / 关键字配色"));
    connect(highlightRulesButton, &QAbstractButton::clicked, this, [this]() {
        QVector<HighlightRule> rules = loadHighlightRules();
        if (!editHighlightRules(this, &rules))
            return;
        for (SerialPortPanel *panel : m_serialPanels) {
            if (panel)
                panel->reloadHighlightRules();
        }
    });
    menuRow->addWidget(highlightRulesButton);

    auto *settingsButton = makeMenuButton(QStringLiteral("设置"), QStringLiteral("settings"), false);
    connect(settingsButton, &QPushButton::clicked, this, [this]() {
        if (SerialPortPanel *panel = currentSerialPanel())
            panel->showParameterDialog();
    });
    menuRow->addWidget(settingsButton);

    menuCard->body()->addLayout(menuRow);
    return menuCard;
}

QWidget *SerialPage::buildCommandPanel()
{
    auto *panel = new GlassCard(this);
    panel->setRadius(18);
    panel->setContentMargins(QMargins(12, 10, 12, 12));
    panel->setSpacing(8);
    panel->setMinimumWidth(220);
    panel->setMaximumWidth(420);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(6);
    auto *title = new QLabel(QStringLiteral("命令"), panel);
    title->setFont(uiFont(12, QFont::DemiBold));
    header->addWidget(title);
    header->addStretch(1);

    auto *menuButton = new IconButton(QStringLiteral("sliders"), 24, 12, panel);
    menuButton->setToolTip(QStringLiteral("更多：从剪贴板导入 / 全部清空"));
    connect(menuButton, &QAbstractButton::clicked, this, [this, menuButton]() {
        QMenu menu(this);
        QAction *importAction = menu.addAction(QStringLiteral("从剪贴板逐行导入"));
        QAction *clearAction = menu.addAction(QStringLiteral("清空全部命令"));
        QAction *chosen = menu.exec(menuButton->mapToGlobal(QPoint(0, menuButton->height())));
        if (!chosen)
            return;
        if (chosen == importAction) {
            const QStringList lines = QApplication::clipboard()->text().split(QLatin1Char('\n'));
            int added = 0;
            for (const QString &line : lines) {
                if (line.trimmed().isEmpty())
                    continue;
                m_commands.append({line.trimmed(), QString()});
                ++added;
            }
            if (added > 0) {
                saveCommands();
                rebuildCommandList();
            }
        } else if (chosen == clearAction) {
            m_commands.clear();
            saveCommands();
            rebuildCommandList();
        }
    });
    header->addWidget(menuButton);

    auto *hideButton = new IconButton(QStringLiteral("close"), 24, 12, panel);
    hideButton->setToolTip(QStringLiteral("隐藏命令面板"));
    connect(hideButton, &QAbstractButton::clicked, this, &SerialPage::toggleCommandPanel);
    header->addWidget(hideButton);
    panel->body()->addLayout(header);

    // 内联新增：回车即添加，支持 “命令|说明”
    auto *addRow = new QHBoxLayout;
    addRow->setContentsMargins(0, 0, 0, 0);
    addRow->setSpacing(6);
    m_commandInput = new QLineEdit(panel);
    m_commandInput->setPlaceholderText(QStringLiteral("添加命令，回车保存（可写 命令|说明）"));
    m_commandInput->setClearButtonEnabled(true);
    m_commandInput->setFixedHeight(28);
    connect(m_commandInput, &QLineEdit::returnPressed, this, &SerialPage::addCommandFromInput);
    addRow->addWidget(m_commandInput, 1);

    auto *addButton = new PillButton(QStringLiteral("添加"), QString(), panel);
    addButton->setPill(false);
    addButton->setTextPixelSize(12);
    addButton->setFixedHeight(28);
    connect(addButton, &QAbstractButton::clicked, this, &SerialPage::addCommandFromInput);
    addRow->addWidget(addButton);
    panel->body()->addLayout(addRow);

    m_commandList = new QListWidget(panel);
    m_commandList->setFrameShape(QFrame::NoFrame);
    m_commandList->setStyleSheet(
        QStringLiteral("QListWidget { background: transparent; border: none; }"));
    m_commandList->setItemDelegate(new CommandItemDelegate(m_commandList));
    m_commandList->setDragDropMode(QAbstractItemView::InternalMove);
    m_commandList->setDefaultDropAction(Qt::MoveAction);
    m_commandList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_commandList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_commandList->setMouseTracking(true);
    m_commandList->viewport()->installEventFilter(this);
    connect(m_commandList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
        sendCommandAt(m_commandList->row(item));
    });
    connect(m_commandList, &QListWidget::customContextMenuRequested, this,
            &SerialPage::showCommandMenu);
    connect(m_commandList->model(), &QAbstractItemModel::rowsMoved, this, [this]() {
        // 拖拽后把界面顺序写回数据
        QVector<CommandEntry> reordered;
        for (int i = 0; i < m_commandList->count(); ++i) {
            QListWidgetItem *item = m_commandList->item(i);
            reordered.append({item->data(Qt::UserRole).toString(),
                              item->data(Qt::UserRole + 1).toString()});
        }
        m_commands = reordered;
        saveCommands();
        m_commandList->viewport()->update();
    });
    panel->body()->addWidget(m_commandList, 1);

    auto *hint = new QLabel(QStringLiteral("双击发送 · 右键编辑/删除 · 拖拽排序"), panel);
    hint->setObjectName(QStringLiteral("serialMutedLabel"));
    hint->setFont(uiFont(11));

    m_sendCommandButton = new PillButton(QStringLiteral("发送选中"), QStringLiteral("arrow-up-right"),
                                         panel);
    m_sendCommandButton->setVariant(PillButton::Variant::Soft);
    m_sendCommandButton->setTextPixelSize(12);
    m_sendCommandButton->setFixedHeight(28);
    m_sendCommandButton->setEnabled(false);
    connect(m_sendCommandButton, &QAbstractButton::clicked, this, [this]() {
        if (!m_commandList)
            return;
        const QList<QListWidgetItem *> selected = m_commandList->selectedItems();
        if (!selected.isEmpty())
            sendCommandAt(m_commandList->row(selected.first()));
        else
            sendCommandAt(m_commandList->currentRow());
    });
    connect(m_commandList, &QListWidget::itemSelectionChanged, this, [this]() {
        if (!m_sendCommandButton || !m_commandList)
            return;
        m_sendCommandButton->setEnabled(!m_commandList->selectedItems().isEmpty());
    });

    auto *bottomRow = new QHBoxLayout;
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(6);
    bottomRow->addWidget(hint, 1);
    bottomRow->addWidget(m_sendCommandButton);
    panel->body()->addLayout(bottomRow);

    m_commandPanel = panel;
    return panel;
}

bool SerialPage::eventFilter(QObject *watched, QEvent *event)
{
    // 双击落在列表空白处不发送；只有命中的条目才处理（默认双击在条目上触发 itemDoubleClicked）
    if (m_commandList && watched == m_commandList->viewport()
        && event->type() == QEvent::MouseButtonDblClick) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (!m_commandList->indexAt(mouse->position().toPoint()).isValid())
            return true;
    }
    return QWidget::eventFilter(watched, event);
}

void SerialPage::addSerialPanel()
{
    if (!m_serialStack || !m_tabLayout)
        return;
    if (m_serialPanels.size() >= kMaxPanels)
        return;

    auto *panel = new SerialPortPanel(m_nextSlot++, m_serialStack);
    panel->setHighlightEnabled(m_highlight);
    panel->setAutoReplyRules(m_autoReplyRules);
    m_serialPanels.append(panel);
    m_serialStack->addWidget(panel);

    // 每个 COM 标签一张独立小卡片：COM1 ● + ×
    auto *card = new QWidget(this);
    card->setAttribute(Qt::WA_StyledBackground, true);
    auto *cardLayout = new QHBoxLayout(card);
    cardLayout->setContentsMargins(8, 2, 4, 2);
    cardLayout->setSpacing(4);

    auto *mainButton = new QPushButton(card);
    mainButton->setFlat(true);
    mainButton->setCursor(Qt::PointingHandCursor);
    mainButton->setStyleSheet(
        QStringLiteral("QPushButton { border:none; background:transparent; font-weight:600;"
                       " font-size:12px; padding:0; }"));
    auto *closeButton = new QPushButton(QStringLiteral("×"), card);
    closeButton->setObjectName(QStringLiteral("serialTabClose"));
    closeButton->setFlat(true);
    closeButton->setFixedSize(18, 18);
    closeButton->setCursor(Qt::PointingHandCursor);

    cardLayout->addWidget(mainButton);
    cardLayout->addWidget(closeButton);

    m_tabCards.append(card);
    m_tabMainButtons.append(mainButton);
    m_tabCloseButtons.append(closeButton);

    if (m_addTabButton)
        m_tabLayout->insertWidget(m_tabLayout->indexOf(m_addTabButton), card);
    else
        m_tabLayout->insertWidget(0, card);

    connect(mainButton, &QPushButton::clicked, this, [this, panel]() {
        switchToSerialPanel(panel);
    });
    connect(closeButton, &QPushButton::clicked, this, [this, panel]() {
        const int index = m_serialPanels.indexOf(panel);
        if (index >= 0)
            removeSerialPanel(index);
    });
    connect(panel, &SerialPortPanel::stateChanged, this, [this, panel]() {
        updateSerialTab(panel);
    });

    if (m_addTabButton)
        m_addTabButton->setEnabled(m_serialPanels.size() < kMaxPanels);

    updateSerialTab(panel);
    switchToSerialPanel(panel);
}

void SerialPage::switchToSerialPanel(SerialPortPanel *panel)
{
    const int index = m_serialPanels.indexOf(panel);
    if (index < 0)
        return;

    m_serialStack->setCurrentIndex(index);
    updateTabStyles();
}

void SerialPage::updateTabStyles()
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;
    const QString normalBg = dark ? Theme::withAlpha(QColor(255, 255, 255), 0.06).name(QColor::HexArgb)
                                  : QStringLiteral("#FFFFFF");
    const QString normalBorder = dark ? Theme::withAlpha(QColor(255, 255, 255), 0.10).name(QColor::HexArgb)
                                      : palette.border.name(QColor::HexArgb);
    const QString activeBg = dark ? Theme::withAlpha(palette.accent, 0.18).name(QColor::HexArgb)
                                  : QStringLiteral("#E3EFFB");
    const QString activeBorder = Theme::withAlpha(palette.accent, dark ? 0.55 : 0.75).name(QColor::HexArgb);

    const int current = m_serialStack ? m_serialStack->currentIndex() : -1;
    for (int i = 0; i < m_tabCards.size(); ++i) {
        const bool selected = (i == current);
        m_tabCards.at(i)->setStyleSheet(
            QStringLiteral("QWidget { background:%1; border:1px solid %2; border-radius:9px; }")
                .arg(selected ? activeBg : normalBg, selected ? activeBorder : normalBorder));
    }
}

void SerialPage::updateSerialTab(SerialPortPanel *panel)
{
    const int index = m_serialPanels.indexOf(panel);
    if (index < 0 || index >= m_tabMainButtons.size())
        return;

    const Palette &palette = Theme::instance().palette();
    const QString port = panel->portLabel().isEmpty()
                             ? QStringLiteral("串口 %1").arg(panel->slot())
                             : panel->portLabel();
    m_tabMainButtons.at(index)->setText(QStringLiteral("%1 ●").arg(port));
    m_tabMainButtons.at(index)->setStyleSheet(
        QStringLiteral("QPushButton { border:none; background:transparent; font-weight:600;"
                       " font-size:12px; padding:0; color:%1; }")
            .arg((panel->isOpen() ? palette.success : palette.danger).name(QColor::HexRgb)));
}

void SerialPage::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;

    const QString text = palette.text.name(QColor::HexRgb);
    const QString muted = Theme::blend(palette.textMuted, palette.text, 0.18).name(QColor::HexRgb);
    const QString faint = palette.textMuted.name(QColor::HexRgb);
    const QString accent = palette.accent.name(QColor::HexRgb);
    const QString accentSoft = palette.accentSoft.name(QColor::HexArgb);
    const QString onAccent = palette.onAccent.name(QColor::HexRgb);
    const QString border = palette.border.name(QColor::HexArgb);
    const QString borderStrong = palette.borderStrong.name(QColor::HexArgb);
    const QString sunken = palette.surfaceSunken.name(QColor::HexArgb);
    const QString logBg = (dark ? QColor(0x07, 0x0A, 0x11) : QColor(0xFF, 0xFF, 0xFF))
                              .name(QColor::HexRgb);
    const QString popupBg = (dark ? QColor(0x11, 0x15, 0x1F) : QColor(0xFF, 0xFF, 0xFF))
                                .name(QColor::HexRgb);
    const QString disabledBg = (dark ? QColor(0x1A, 0x20, 0x2B) : QColor(0xF3, 0xF4, 0xF6))
                                   .name(QColor::HexRgb);
    const QString danger = palette.danger.name(QColor::HexRgb);
    const QString success = palette.success.name(QColor::HexRgb);

    QString qss = QStringLiteral(R"(
        QComboBox { background-color: @SUNKEN@; border: 1px solid @BORDER@; border-radius: 9px;
                    padding: 4px 8px; color: @TEXT@; }
        QComboBox:hover { border-color: @BORDER_STRONG@; }
        QComboBox:focus { border-color: @ACCENT@; }
        QComboBox:disabled { color: @FAINT@; }
        QComboBox::drop-down { border: none; width: 22px; }
        QComboBox QAbstractItemView { background-color: @POPUP@; border: 1px solid @BORDER@;
                    outline: none; padding: 4px; color: @TEXT@; }
        QComboBox QAbstractItemView::item { padding: 6px 10px; border-radius: 6px; color: @TEXT@; }
        QComboBox QAbstractItemView::item:selected { background-color: @ACCENT_SOFT@; color: @TEXT@; }
        QLineEdit, QSpinBox { background-color: @SUNKEN@; border: 1px solid @BORDER@;
                    border-radius: 9px; padding: 4px 8px; color: @TEXT@;
                    selection-background-color: @ACCENT@; selection-color: @ON_ACCENT@; }
        QLineEdit:focus, QSpinBox:focus { border-color: @ACCENT@; }
        QLineEdit:disabled, QSpinBox:disabled { color: @FAINT@; }
        QPlainTextEdit#serialLogView, QPlainTextEdit#serialSendView {
                    background-color: @LOG_BG@; border: 1px solid @BORDER@; border-radius: 10px;
                    padding: 6px; color: @TEXT@; selection-background-color: @ACCENT@;
                    selection-color: @ON_ACCENT@; }
        QCheckBox { color: @TEXT@; spacing: 6px; }
        QPushButton#serialAddTab { background-color: @SUNKEN@; border: 1px solid @BORDER@;
                    border-radius: 9px; font-size: 15px; font-weight: 600; color: @TEXT@; }
        QPushButton#serialAddTab:hover { border-color: @BORDER_STRONG@; }
        QPushButton#serialAddTab:disabled { color: @FAINT@; }
        QPushButton#serialMenuButton { background: transparent; border: 1px solid transparent;
                    border-radius: 9px; padding: 0 10px; font-size: 12px; font-weight: 600;
                    color: @MUTED@; }
        QPushButton#serialMenuButton:hover { background: @ACCENT_SOFT@; color: @TEXT@; }
        QPushButton#serialMenuButton:checked { background: @ACCENT_SOFT@;
                    border-color: @ACCENT@; color: @ACCENT@; }
        QPushButton#serialPageTab { border: none; background: transparent; color: @FAINT@;
                    font-size: 12px; padding: 0 10px; border-bottom: 2px solid transparent; }
        QPushButton#serialPageTab:hover { color: @TEXT@; }
        QPushButton#serialPageTab:checked { color: @TEXT@; font-weight: 600;
                    border-bottom-color: @ACCENT@; }
        QFrame#serialPageRule { background-color: @BORDER@; border: none; }
        QPushButton#serialTabClose { border: none; background: transparent; color: @FAINT@;
                    font-size: 12px; }
        QPushButton#serialTabClose:hover { color: @DANGER@; }
        QPushButton#serialSendButton { background-color: @ACCENT@; color: @ON_ACCENT@;
                    border: none; border-radius: 10px; font-weight: 600; font-size: 13px; }
        QPushButton#serialSendButton:hover { background-color: @ACCENT_HOVER@; }
        QPushButton#serialSendButton:disabled { background-color: @DISABLED_BG@; color: @FAINT@; }
        QPushButton#serialClearButton { background-color: @POPUP@; color: @MUTED@;
                    border: 1px solid @BORDER@; border-radius: 10px; font-size: 13px; }
        QPushButton#serialClearButton:hover { border-color: @BORDER_STRONG@; color: @TEXT@; }
        QLabel#serialMutedLabel { color: @FAINT@; }
        QLabel#serialErrorLabel { color: @DANGER@; }
        QSplitter::handle { background: transparent; }
        QSplitter::handle:horizontal { width: 8px; }
    )");
    qss.replace(QStringLiteral("@SUNKEN@"), sunken);
    qss.replace(QStringLiteral("@BORDER_STRONG@"), borderStrong);
    qss.replace(QStringLiteral("@BORDER@"), border);
    qss.replace(QStringLiteral("@POPUP@"), popupBg);
    qss.replace(QStringLiteral("@LOG_BG@"), logBg);
    qss.replace(QStringLiteral("@TEXT@"), text);
    qss.replace(QStringLiteral("@MUTED@"), muted);
    qss.replace(QStringLiteral("@FAINT@"), faint);
    qss.replace(QStringLiteral("@ACCENT_SOFT@"), accentSoft);
    qss.replace(QStringLiteral("@ACCENT@"), accent);
    qss.replace(QStringLiteral("@ON_ACCENT@"), onAccent);
    qss.replace(QStringLiteral("@ACCENT_HOVER@"), palette.accentHover.name(QColor::HexRgb));
    qss.replace(QStringLiteral("@DISABLED_BG@"), disabledBg);
    qss.replace(QStringLiteral("@DANGER@"), danger);
    qss.replace(QStringLiteral("@SUCCESS@"), success);
    setStyleSheet(qss);

    // 菜单按钮图标随主题重新着色
    const QList<QPushButton *> menuButtons = findChildren<QPushButton *>(QStringLiteral("serialMenuButton"));
    for (QPushButton *button : menuButtons) {
        const QString iconName = button->property("iconName").toString();
        if (!iconName.isEmpty())
            button->setIcon(icons::icon(iconName, palette.text, 16));
    }

    updateTabStyles();
    for (SerialPortPanel *panel : m_serialPanels) {
        if (!panel)
            continue;
        updateSerialTab(panel);
        panel->refreshTheme();
    }
}

void SerialPage::removeSerialPanel(int index)
{
    if (!m_serialStack || index < 0 || index >= m_serialPanels.size())
        return;

    SerialPortPanel *panel = m_serialPanels.takeAt(index);
    panel->saveSettings();
    m_serialStack->removeWidget(panel);
    panel->deleteLater();

    QWidget *card = m_tabCards.takeAt(index);
    m_tabMainButtons.removeAt(index);
    m_tabCloseButtons.removeAt(index);
    m_tabLayout->removeWidget(card);
    card->deleteLater();

    if (m_addTabButton)
        m_addTabButton->setEnabled(m_serialPanels.size() < kMaxPanels);

    if (m_serialPanels.isEmpty()) {
        if (m_addTabButton)
            m_addTabButton->setEnabled(true);
        addSerialPanel();
    } else {
        switchToSerialPanel(m_serialPanels.at(qBound(0, index - 1, m_serialPanels.size() - 1)));
    }
}

SerialPortPanel *SerialPage::currentSerialPanel() const
{
    if (!m_serialStack)
        return nullptr;
    const int index = m_serialStack->currentIndex();
    if (index < 0 || index >= m_serialPanels.size())
        return nullptr;
    return m_serialPanels.at(index);
}

void SerialPage::toggleCommandPanel()
{
    if (!m_commandPanel)
        return;

    const bool visible = !m_commandPanel->isVisible();
    m_commandPanel->setVisible(visible);
    if (m_commandButton)
        m_commandButton->setChecked(visible);
    SettingsStore::instance().setBool(QStringLiteral("serial/commandPanel"), visible);
}

void SerialPage::applyHighlight(bool enabled)
{
    m_highlight = enabled;
    for (SerialPortPanel *panel : m_serialPanels) {
        if (panel)
            panel->setHighlightEnabled(enabled);
    }
}

// ---------------------------------------------------------------- 命令表

void SerialPage::loadCommands()
{
    m_commands.clear();
    SettingsStore &store = SettingsStore::instance();

    const QString json = store.string(QStringLiteral("serial/commandsJson"));
    if (!json.isEmpty()) {
        const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8());
        for (const QJsonValue &value : document.array()) {
            const QJsonObject object = value.toObject();
            const QString command = object.value(QStringLiteral("c")).toString();
            if (command.isEmpty())
                continue;
            m_commands.append({command, object.value(QStringLiteral("l")).toString()});
        }
        if (!m_commands.isEmpty())
            return;
    }

    // 兼容旧格式：每行 “命令|说明”
    const QStringList legacy = store.string(QStringLiteral("serial/commands"))
                                   .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : legacy) {
        const int separator = line.indexOf(QLatin1Char('|'));
        const QString command = separator >= 0 ? line.left(separator).trimmed() : line.trimmed();
        if (command.isEmpty())
            continue;
        m_commands.append({command, separator >= 0 ? line.mid(separator + 1).trimmed()
                                                   : QString()});
    }
}

void SerialPage::saveCommands()
{
    QJsonArray array;
    for (const CommandEntry &entry : m_commands) {
        QJsonObject object;
        object.insert(QStringLiteral("c"), entry.command);
        object.insert(QStringLiteral("l"), entry.label);
        array.append(object);
    }
    SettingsStore::instance().setString(
        QStringLiteral("serial/commandsJson"),
        QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)));
}

void SerialPage::rebuildCommandList()
{
    if (!m_commandList)
        return;

    m_commandList->clear();
    if (m_sendCommandButton)
        m_sendCommandButton->setEnabled(false);
    for (const CommandEntry &entry : m_commands) {
        auto *item = new QListWidgetItem(m_commandList);
        item->setData(Qt::UserRole, entry.command);
        item->setData(Qt::UserRole + 1, entry.label);
        item->setFlags(item->flags() | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
        item->setToolTip(entry.label.isEmpty() ? entry.command
                                               : entry.command + QStringLiteral("\n") + entry.label);
    }
}

void SerialPage::addCommandFromInput()
{
    if (!m_commandInput)
        return;

    const QString text = m_commandInput->text().trimmed();
    if (text.isEmpty())
        return;

    const int separator = text.indexOf(QLatin1Char('|'));
    const QString command = separator >= 0 ? text.left(separator).trimmed() : text;
    const QString label = separator >= 0 ? text.mid(separator + 1).trimmed() : QString();
    if (command.isEmpty())
        return;

    m_commands.append({command, label});
    m_commandInput->clear();
    saveCommands();
    rebuildCommandList();
    if (m_commandList)
        m_commandList->scrollToBottom();
}

void SerialPage::sendCommandAt(int index)
{
    if (index < 0 || index >= m_commands.size())
        return;
    SerialPortPanel *panel = currentSerialPanel();
    if (!panel)
        return;
    panel->sendText(m_commands.at(index).command);
    panel->focusInput();
}

void SerialPage::editCommandAt(int index)
{
    if (index < 0 || index >= m_commands.size())
        return;

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("编辑命令"));
    dialog.resize(360, 150);

    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);

    auto *form = new QFormLayout;
    form->setSpacing(8);
    auto *commandEdit = new QLineEdit(m_commands.at(index).command, &dialog);
    auto *labelEdit = new QLineEdit(m_commands.at(index).label, &dialog);
    labelEdit->setPlaceholderText(QStringLiteral("可留空"));
    form->addRow(QStringLiteral("命令"), commandEdit);
    form->addRow(QStringLiteral("说明"), labelEdit);
    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString command = commandEdit->text().trimmed();
    if (command.isEmpty())
        return;

    m_commands[index].command = command;
    m_commands[index].label = labelEdit->text().trimmed();
    saveCommands();
    rebuildCommandList();
}

void SerialPage::removeCommandAt(int index)
{
    if (index < 0 || index >= m_commands.size())
        return;
    m_commands.removeAt(index);
    saveCommands();
    rebuildCommandList();
}

void SerialPage::moveCommand(int index, int delta)
{
    const int target = index + delta;
    if (index < 0 || index >= m_commands.size() || target < 0 || target >= m_commands.size())
        return;
    m_commands.move(index, target);
    saveCommands();
    rebuildCommandList();
    if (m_commandList)
        m_commandList->setCurrentRow(target);
}

void SerialPage::showCommandMenu(const QPoint &pos)
{
    if (!m_commandList)
        return;

    const QModelIndex index = m_commandList->indexAt(pos);
    const int row = index.isValid() ? index.row() : -1;

    QMenu menu(this);
    QAction *sendAction = menu.addAction(QStringLiteral("发送到当前串口"));
    menu.addSeparator();
    QAction *editAction = menu.addAction(QStringLiteral("编辑…"));
    QAction *deleteAction = menu.addAction(QStringLiteral("删除"));
    menu.addSeparator();
    QAction *upAction = menu.addAction(QStringLiteral("上移"));
    QAction *downAction = menu.addAction(QStringLiteral("下移"));
    QAction *addAction = menu.addAction(QStringLiteral("新增命令…"));

    sendAction->setEnabled(row >= 0);
    editAction->setEnabled(row >= 0);
    deleteAction->setEnabled(row >= 0);
    upAction->setEnabled(row > 0);
    downAction->setEnabled(row >= 0 && row + 1 < m_commands.size());
    if (row < 0)
        menu.addSeparator();

    QAction *chosen = menu.exec(m_commandList->viewport()->mapToGlobal(pos));
    if (!chosen)
        return;

    if (chosen == sendAction)
        sendCommandAt(row);
    else if (chosen == editAction)
        editCommandAt(row);
    else if (chosen == deleteAction)
        removeCommandAt(row);
    else if (chosen == upAction)
        moveCommand(row, -1);
    else if (chosen == downAction)
        moveCommand(row, 1);
    else if (chosen == addAction) {
        if (m_commandInput)
            m_commandInput->setFocus();
    }
}

void SerialPage::showAutoReplyPanel()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("自动应答"));
    dialog.resize(520, 400);

    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);

    auto *hint = new QLabel(
        QStringLiteral("每行一条规则：关键字=回复内容（按 UTF-8 文本发送）。\n"
                       "收到包含关键字的 RX 数据时自动回复一次；保存后立即对当前串口生效。"),
        &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *edit = new QPlainTextEdit(&dialog);
    edit->setPlainText(m_autoReplyRules.join(QLatin1Char('\n')));
    edit->setPlaceholderText(QStringLiteral("例如：\nOK=AT+ACK\nVERSION=AT+VER?"));
    layout->addWidget(edit, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    if (dialog.exec() != QDialog::Accepted)
        return;

    m_autoReplyRules.clear();
    for (const QString &line : edit->toPlainText().split(QLatin1Char('\n'))) {
        if (!line.trimmed().isEmpty())
            m_autoReplyRules << line.trimmed();
    }
    SettingsStore::instance().setString(QStringLiteral("serial/autoReply"),
                                        m_autoReplyRules.join(QLatin1Char('\n')));
    for (SerialPortPanel *panel : m_serialPanels) {
        if (panel)
            panel->setAutoReplyRules(m_autoReplyRules);
    }
    if (m_autoReplyButton)
        m_autoReplyButton->setChecked(!m_autoReplyRules.isEmpty());
}

} // namespace dsto
