#include "pages/logic_timing_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/logic_transition_model.h"
#include "core/settings_store.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/icon_button.h"
#include "ui/widgets/logic_waveform_view.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/section_header.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QMimeData>
#include <QModelIndex>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSpinBox>
#include <QSplitter>
#include <QStringConverter>
#include <QTableView>
#include <QTextStream>
#include <QTimer>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include <utility>

namespace dsto {

namespace {

QString cssColor(const QColor &color)
{
    if (color.alpha() >= 255) {
        return color.name(QColor::HexRgb);
    }
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(color.alpha());
}

QString csvField(QString value)
{
    value.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    if (value.contains(QLatin1Char(','))
        || value.contains(QLatin1Char('"'))
        || value.contains(QLatin1Char('\n'))
        || value.contains(QLatin1Char('\r'))) {
        return QLatin1Char('"') + value + QLatin1Char('"');
    }
    return value;
}

class FolderFirstProxyModel : public QSortFilterProxyModel
{
public:
    explicit FolderFirstProxyModel(QObject *parent = nullptr)
        : QSortFilterProxyModel(parent)
    {
    }

protected:
    bool lessThan(const QModelIndex &sourceLeft,
                  const QModelIndex &sourceRight) const override
    {
        const auto *fsModel = qobject_cast<const QFileSystemModel *>(sourceModel());
        if (!fsModel) {
            return QSortFilterProxyModel::lessThan(sourceLeft, sourceRight);
        }

        const bool leftIsDir = fsModel->isDir(sourceLeft);
        const bool rightIsDir = fsModel->isDir(sourceRight);
        if (leftIsDir != rightIsDir) {
            return leftIsDir;
        }

        return QString::compare(fsModel->fileName(sourceLeft),
                                fsModel->fileName(sourceRight),
                                Qt::CaseInsensitive) < 0;
    }
};

} // namespace

LogicTimingPage::LogicTimingPage(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("logicTimingPage"));
    setAcceptDrops(true);
    // 页面包含大量自绘与文件系统模型，跳过路由淡入，避免透明窗口透出桌面空白帧。
    setProperty("dsto_noFade", true);

    build();
    connect(&Theme::instance(), &Theme::changed, this, &LogicTimingPage::refreshTheme);
    refreshTheme();

    const QString savedRoot =
        SettingsStore::instance().string(QStringLiteral("logicTiming/rootFolder"));
    if (!savedRoot.isEmpty() && QFileInfo(savedRoot).isDir()) {
        setRootFolder(savedRoot);
    }

    const QString lastFile =
        SettingsStore::instance().string(QStringLiteral("logicTiming/lastFile"));
    if (!lastFile.isEmpty() && QFileInfo(lastFile).isFile() && isSupportedFile(lastFile)) {
        QTimer::singleShot(0, this, [this, lastFile]() {
            openFile(lastFile, true);
        });
    }
}

void LogicTimingPage::openFile(const QString &filePath)
{
    openFile(filePath, true);
}

LogicTimingPage::~LogicTimingPage() = default;

void LogicTimingPage::build()
{
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(18, 12, 18, 16);
    rootLayout->setSpacing(10);

    auto *header = new SectionHeader(
        QStringLiteral("逻辑时序"),
        QStringLiteral("文件夹快速切换 · 数字波形 · 鼠标悬停自动测量"),
        this);
    rootLayout->addWidget(header);

    auto *contentLayout = new QHBoxLayout();
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(12);

    QWidget *filePanel = buildFilePanel();
    QWidget *waveWorkspace = buildWaveWorkspace();
    QWidget *measurePanel = buildMeasurePanel();

    contentLayout->addWidget(filePanel, 0);
    contentLayout->addWidget(waveWorkspace, 1);
    contentLayout->addWidget(measurePanel, 0);
    rootLayout->addLayout(contentLayout, 1);

    connect(m_view, &LogicWaveformView::hoverChanged,
            this, &LogicTimingPage::updateHoverReadout);
    connect(m_channelList, &QListWidget::itemChanged,
            this, [this](QListWidgetItem *item) {
        if (!item) {
            return;
        }
        const int channel = item->data(Qt::UserRole).toInt();
        m_view->setChannelVisible(channel, item->checkState() == Qt::Checked);
        if (m_hasHoverReading) {
            updateHoverReadout(false, m_lastHoverTimeNs, m_lastHoverChannel);
        }
    });
    connect(m_channelHeightSpin,
            static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this, [this](int height) {
        if (m_view) {
            m_view->setChannelHeight(height);
        }
    });

    m_view->setChannelHeight(m_channelHeightSpin->value());
}
QWidget *LogicTimingPage::buildFilePanel()
{
    m_fileCard = new GlassCard(this);
    m_fileCard->setVariant(GlassCard::Variant::Solid);
    m_fileCard->setContentMargins(QMargins(14, 12, 14, 12));
    m_fileCard->setSpacing(8);
    m_fileCard->setMinimumWidth(290);
    m_fileCard->setMaximumWidth(360);

    auto *header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(6);

    auto *title = new QLabel(QStringLiteral("文件"), m_fileCard);
    title->setFont(uiFont(15, QFont::DemiBold));
    header->addWidget(title);
    header->addStretch(1);

    m_chooseFolderButton = new PillButton(
        QStringLiteral("选择文件夹"), QStringLiteral("folder"), m_fileCard);
    m_chooseFolderButton->setVariant(PillButton::Variant::Soft);
    m_chooseFolderButton->setTextPixelSize(12);
    m_chooseFolderButton->setIconSize(15);
    m_chooseFolderButton->setToolTip(QStringLiteral("选择要浏览的根文件夹"));
    header->addWidget(m_chooseFolderButton);

    m_refreshFolderButton = new IconButton(
        QStringLiteral("refresh"), 28, 15, m_fileCard);
    m_refreshFolderButton->setToolTip(QStringLiteral("刷新当前文件夹"));
    header->addWidget(m_refreshFolderButton);

    m_openFileButton = new IconButton(
        QStringLiteral("file-text"), 28, 15, m_fileCard);
    m_openFileButton->setToolTip(QStringLiteral("打开 TXT / CSV 文件"));
    header->addWidget(m_openFileButton);
    m_fileCard->body()->addLayout(header);

    m_folderLabel = new QLabel(QStringLiteral("未选择文件夹"), m_fileCard);
    m_folderLabel->setObjectName(QStringLiteral("logicFolderLabel"));
    m_folderLabel->setFont(uiFont(10));
    m_folderLabel->setMinimumWidth(0);
    m_folderLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_fileCard->body()->addWidget(m_folderLabel);

    m_fileModel = new QFileSystemModel(this);
    m_fileModel->setReadOnly(true);
    m_fileModel->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot);
    m_fileModel->setNameFilters({QStringLiteral("*.txt"), QStringLiteral("*.csv")});
    m_fileModel->setNameFilterDisables(false);
    m_fileModel->setRootPath(QDir::homePath());

    m_fileProxy = new FolderFirstProxyModel(this);
    m_fileProxy->setSourceModel(m_fileModel);
    m_fileProxy->sort(0, Qt::AscendingOrder);

    m_fileTree = new QTreeView(m_fileCard);
    m_fileTree->setObjectName(QStringLiteral("logicFileTree"));
    m_fileTree->setModel(m_fileProxy);
    m_fileTree->setHeaderHidden(true);
    m_fileTree->hideColumn(1);
    m_fileTree->hideColumn(2);
    m_fileTree->hideColumn(3);
    m_fileTree->setRootIsDecorated(true);
    m_fileTree->setIndentation(14);
    m_fileTree->setUniformRowHeights(true);
    m_fileTree->setAnimated(true);
    m_fileTree->setFrameShape(QFrame::NoFrame);
    m_fileTree->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_fileTree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_fileTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_fileTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_fileTree->setFocusPolicy(Qt::StrongFocus);
    m_fileTree->setIconSize(QSize(16, 16));
    m_fileTree->setVisible(false);
    m_fileCard->body()->addWidget(m_fileTree, 1);

    m_fileEmptyLabel = new QLabel(
        QStringLiteral("选择文件夹后，这里只显示子文件夹和 TXT / CSV 文件。"),
        m_fileCard);
    m_fileEmptyLabel->setObjectName(QStringLiteral("logicFileEmpty"));
    m_fileEmptyLabel->setFont(uiFont(11));
    m_fileEmptyLabel->setWordWrap(true);
    m_fileEmptyLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_fileCard->body()->addWidget(m_fileEmptyLabel, 1);

    m_channelBox = new QWidget(m_fileCard);
    m_channelBox->setObjectName(QStringLiteral("logicChannelBox"));
    auto *channelLayout = new QVBoxLayout(m_channelBox);
    channelLayout->setContentsMargins(0, 4, 0, 0);
    channelLayout->setSpacing(6);

    auto *channelHeader = new QHBoxLayout();
    channelHeader->setContentsMargins(0, 0, 0, 0);
    channelHeader->setSpacing(6);
    auto *channelTitle = new QLabel(QStringLiteral("通道"), m_channelBox);
    channelTitle->setObjectName(QStringLiteral("logicSectionCaption"));
    channelTitle->setFont(uiFont(11, QFont::DemiBold));
    m_channelCountLabel = new QLabel(QStringLiteral("0 个"), m_channelBox);
    m_channelCountLabel->setObjectName(QStringLiteral("logicSecondary"));
    m_channelCountLabel->setFont(uiFont(10));
    channelHeader->addWidget(channelTitle);
    channelHeader->addStretch(1);
    channelHeader->addWidget(m_channelCountLabel);
    channelLayout->addLayout(channelHeader);

    m_channelList = new QListWidget(m_channelBox);
    m_channelList->setObjectName(QStringLiteral("logicChannelList"));
    m_channelList->setIconSize(QSize(16, 16));
    m_channelList->setSpacing(3);
    m_channelList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_channelList->setMinimumHeight(58);
    m_channelList->setMaximumHeight(150);
    channelLayout->addWidget(m_channelList);

    auto *heightRow = new QHBoxLayout();
    heightRow->setContentsMargins(0, 0, 0, 0);
    heightRow->setSpacing(6);
    auto *heightLabel = new QLabel(QStringLiteral("通道高度"), m_channelBox);
    heightLabel->setObjectName(QStringLiteral("logicSecondary"));
    heightLabel->setFont(uiFont(10));

    auto *minusButton = new IconButton(
        QStringLiteral("minimize"), 30, 14, m_channelBox);
    minusButton->setVariant(IconButton::Variant::Soft);
    minusButton->setToolTip(QStringLiteral("降低通道高度"));
    minusButton->setAutoRepeat(true);
    minusButton->setAutoRepeatDelay(350);
    minusButton->setAutoRepeatInterval(60);

    m_channelHeightSpin = new QSpinBox(m_channelBox);
    m_channelHeightSpin->setObjectName(QStringLiteral("logicChannelHeight"));
    m_channelHeightSpin->setRange(LogicWaveformView::MinimumChannelHeight,
                                  LogicWaveformView::MaximumChannelHeight);
    m_channelHeightSpin->setSingleStep(4);
    m_channelHeightSpin->setSuffix(QStringLiteral(" px"));
    m_channelHeightSpin->setAlignment(Qt::AlignCenter);
    m_channelHeightSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_channelHeightSpin->setKeyboardTracking(false);
    m_channelHeightSpin->setFixedWidth(88);
    m_channelHeightSpin->setValue(LogicWaveformView::DefaultChannelHeight);

    auto *plusButton = new IconButton(
        QStringLiteral("plus"), 30, 14, m_channelBox);
    plusButton->setVariant(IconButton::Variant::Soft);
    plusButton->setToolTip(QStringLiteral("增加通道高度"));
    plusButton->setAutoRepeat(true);
    plusButton->setAutoRepeatDelay(350);
    plusButton->setAutoRepeatInterval(60);

    connect(minusButton, &QAbstractButton::clicked, this, [this]() {
        m_channelHeightSpin->stepDown();
    });
    connect(plusButton, &QAbstractButton::clicked, this, [this]() {
        m_channelHeightSpin->stepUp();
    });

    heightRow->addWidget(heightLabel);
    heightRow->addStretch(1);
    heightRow->addWidget(minusButton);
    heightRow->addWidget(m_channelHeightSpin);
    heightRow->addWidget(plusButton);
    channelLayout->addLayout(heightRow);

    m_channelBox->setVisible(false);
    m_fileCard->body()->addWidget(m_channelBox, 0);

    connect(m_chooseFolderButton, &QAbstractButton::clicked,
            this, &LogicTimingPage::chooseRootFolder);
    connect(m_refreshFolderButton, &QAbstractButton::clicked,
            this, [this]() {
        if (!m_rootFolder.isEmpty()) {
            setRootFolder(m_rootFolder);
        }
    });
    connect(m_openFileButton, &QAbstractButton::clicked,
            this, &LogicTimingPage::chooseFile);
    connect(m_fileTree, &QTreeView::clicked,
            this, &LogicTimingPage::handleTreeClick);

    return m_fileCard;
}
QWidget *LogicTimingPage::buildWaveWorkspace()
{
    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->setObjectName(QStringLiteral("logicCenterSplitter"));
    splitter->setChildrenCollapsible(false);

    auto *waveCard = new GlassCard(splitter);
    waveCard->setVariant(GlassCard::Variant::Solid);
    waveCard->setContentMargins(QMargins(14, 12, 14, 10));
    waveCard->setSpacing(7);

    auto *titleRow = new QHBoxLayout();
    titleRow->setContentsMargins(0, 0, 0, 0);
    titleRow->setSpacing(6);

    m_fileTitleLabel = new QLabel(QStringLiteral("未打开文件"), waveCard);
    m_fileTitleLabel->setObjectName(QStringLiteral("logicFileTitle"));
    m_fileTitleLabel->setFont(uiFont(13, QFont::DemiBold));
    m_fileTitleLabel->setMinimumWidth(0);
    m_fileTitleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    titleRow->addWidget(m_fileTitleLabel, 1);

    const auto makeToolButton = [&](const QString &text,
                                    const QString &iconName,
                                    PillButton::Variant variant) {
        auto *button = new PillButton(text, iconName, waveCard);
        button->setVariant(variant);
        button->setTextPixelSize(12);
        button->setIconSize(14);
        titleRow->addWidget(button);
        return button;
    };

    m_fitButton = makeToolButton(QStringLiteral("适应"), QString(), PillButton::Variant::Ghost);
    m_zoomInButton = makeToolButton(QStringLiteral("放大"), QString(), PillButton::Variant::Ghost);
    m_zoomOutButton = makeToolButton(QStringLiteral("缩小"), QString(), PillButton::Variant::Ghost);
    m_exportPngButton = makeToolButton(QStringLiteral("PNG"), QStringLiteral("image"),
                                       PillButton::Variant::Outline);
    m_exportCsvButton = makeToolButton(QStringLiteral("CSV"), QStringLiteral("download"),
                                       PillButton::Variant::Outline);

    m_fitButton->setToolTip(QStringLiteral("显示完整时间范围"));
    m_zoomInButton->setToolTip(QStringLiteral("放大当前时间范围"));
    m_zoomOutButton->setToolTip(QStringLiteral("缩小当前时间范围"));
    m_exportPngButton->setToolTip(QStringLiteral("导出当前波形视图为 PNG"));
    m_exportCsvButton->setToolTip(QStringLiteral("导出全部跳变事件为 CSV"));
    waveCard->body()->addLayout(titleRow);

    m_fileMetaLabel = new QLabel(QStringLiteral("选择左侧文件后显示解析信息"), waveCard);
    m_fileMetaLabel->setObjectName(QStringLiteral("logicMetaLabel"));
    m_fileMetaLabel->setFont(uiFont(10));
    m_fileMetaLabel->setMinimumWidth(0);
    m_fileMetaLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    waveCard->body()->addWidget(m_fileMetaLabel);

    m_view = new LogicWaveformView(waveCard);
    m_view->setMinimumHeight(240);
    waveCard->body()->addWidget(m_view, 1);

    m_fitButton->setEnabled(false);
    m_zoomInButton->setEnabled(false);
    m_zoomOutButton->setEnabled(false);
    m_exportPngButton->setEnabled(false);
    m_exportCsvButton->setEnabled(false);

    connect(m_fitButton, &QAbstractButton::clicked, this, [this]() { m_view->fitAll(); });
    connect(m_zoomInButton, &QAbstractButton::clicked, this, [this]() { m_view->zoomIn(); });
    connect(m_zoomOutButton, &QAbstractButton::clicked, this, [this]() { m_view->zoomOut(); });
    connect(m_exportPngButton, &QAbstractButton::clicked, this, &LogicTimingPage::exportPng);
    connect(m_exportCsvButton, &QAbstractButton::clicked, this, &LogicTimingPage::exportCsv);

    auto *eventCard = new GlassCard(splitter);
    eventCard->setVariant(GlassCard::Variant::Glass);
    eventCard->setContentMargins(QMargins(14, 10, 14, 10));
    eventCard->setSpacing(6);

    auto *eventHeader = new QHBoxLayout();
    eventHeader->setContentsMargins(0, 0, 0, 0);
    eventHeader->setSpacing(6);
    m_eventTitle = new QLabel(QStringLiteral("跳变事件"), eventCard);
    m_eventTitle->setFont(uiFont(12, QFont::DemiBold));
    eventHeader->addWidget(m_eventTitle);
    eventHeader->addStretch(1);
    eventCard->body()->addLayout(eventHeader);

    m_model = new LogicTransitionTableModel(this);
    m_eventTable = new QTableView(eventCard);
    m_eventTable->setObjectName(QStringLiteral("logicEventTable"));
    m_eventTable->setModel(m_model);
    m_eventTable->setAlternatingRowColors(true);
    m_eventTable->setShowGrid(false);
    m_eventTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_eventTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_eventTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_eventTable->verticalHeader()->setVisible(false);
    m_eventTable->verticalHeader()->setDefaultSectionSize(28);
    m_eventTable->horizontalHeader()->setHighlightSections(false);
    m_eventTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_eventTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_eventTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_eventTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    eventCard->body()->addWidget(m_eventTable, 1);

    connect(m_eventTable, &QTableView::doubleClicked,
            this, [this](const QModelIndex &index) {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_model->rowCount()) {
            return;
        }
        const LogicTransitionEvent &event = m_model->eventAt(index.row());
        m_lastHoverTimeNs = event.timeNs;
        m_lastHoverChannel = event.channel;
        m_hasHoverReading = true;
        updateHoverReadout(false, event.timeNs, event.channel);
        m_view->centerOnTime(event.timeNs);
    });

    splitter->addWidget(waveCard);
    splitter->addWidget(eventCard);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setSizes({540, 185});
    return splitter;
}

QWidget *LogicTimingPage::buildMeasurePanel()
{
    m_measureCard = new GlassCard(this);
    m_measureCard->setVariant(GlassCard::Variant::Solid);
    m_measureCard->setContentMargins(QMargins(14, 12, 14, 12));
    m_measureCard->setSpacing(11);
    m_measureCard->setMinimumWidth(260);
    m_measureCard->setMaximumWidth(340);

    auto *title = new QLabel(QStringLiteral("时间与测量"), m_measureCard);
    title->setFont(uiFont(15, QFont::DemiBold));
    m_measureCard->body()->addWidget(title);

    auto *timeCard = new QWidget(m_measureCard);
    timeCard->setObjectName(QStringLiteral("logicTimeCard"));
    timeCard->setMinimumHeight(170);
    auto *timeLayout = new QVBoxLayout(timeCard);
    timeLayout->setContentsMargins(12, 10, 12, 11);
    timeLayout->setSpacing(6);

    auto *timeCaption = new QLabel(QStringLiteral("鼠标时间"), timeCard);
    timeCaption->setObjectName(QStringLiteral("logicSectionCaption"));
    timeCaption->setFont(uiFont(14, QFont::DemiBold));
    m_hoverTimeLabel = new QLabel(QStringLiteral("—"), timeCard);
    m_hoverTimeLabel->setObjectName(QStringLiteral("logicHoverTime"));
    m_hoverTimeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_hoverTimeLabel->setMinimumWidth(0);
    m_hoverTimeLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_hoverRelativeStartLabel = new QLabel(QStringLiteral("相对起点  —"), timeCard);
    m_hoverRelativeStartLabel->setObjectName(QStringLiteral("logicSecondary"));
    m_hoverRelativeStartLabel->setFont(uiFont(13));
    m_hoverRelativeStartLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto *currentRow = new QHBoxLayout();
    currentRow->setContentsMargins(0, 4, 0, 0);
    currentRow->setSpacing(6);
    auto *channelCaption = new QLabel(QStringLiteral("当前通道"), timeCard);
    channelCaption->setObjectName(QStringLiteral("logicMeasureLabel"));
    channelCaption->setFont(uiFont(13));
    m_measureChannelLabel = new QLabel(QStringLiteral("通道 —"), timeCard);
    m_measureChannelLabel->setObjectName(QStringLiteral("logicMeasureChannel"));
    m_measureChannelLabel->setFont(uiFont(14, QFont::DemiBold));
    auto *stateCaption = new QLabel(QStringLiteral("电平"), timeCard);
    stateCaption->setObjectName(QStringLiteral("logicMeasureLabel"));
    stateCaption->setFont(uiFont(13));
    m_measureStateLabel = new QLabel(QStringLiteral("—"), timeCard);
    m_measureStateLabel->setObjectName(QStringLiteral("logicStateBadge"));
    m_measureStateLabel->setFont(uiFont(14, QFont::DemiBold));
    m_measureStateLabel->setAlignment(Qt::AlignCenter);
    m_measureStateLabel->setMinimumWidth(44);
    currentRow->addWidget(channelCaption);
    currentRow->addWidget(m_measureChannelLabel);
    currentRow->addStretch(1);
    currentRow->addWidget(stateCaption);
    currentRow->addWidget(m_measureStateLabel);

    timeLayout->addWidget(timeCaption);
    timeLayout->addWidget(m_hoverTimeLabel);
    timeLayout->addWidget(m_hoverRelativeStartLabel);
    timeLayout->addLayout(currentRow);
    m_measureCard->body()->addWidget(timeCard);

    auto *stateHeader = new QLabel(QStringLiteral("通道状态"), m_measureCard);
    stateHeader->setObjectName(QStringLiteral("logicSectionCaption"));
    stateHeader->setFont(uiFont(14, QFont::DemiBold));
    m_measureCard->body()->addWidget(stateHeader);

    m_hoverStateList = new QListWidget(m_measureCard);
    m_hoverStateList->setObjectName(QStringLiteral("logicStateList"));
    m_hoverStateList->setSelectionMode(QAbstractItemView::NoSelection);
    m_hoverStateList->setFocusPolicy(Qt::NoFocus);
    m_hoverStateList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_hoverStateList->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_hoverStateList->setUniformItemSizes(true);
    m_hoverStateList->setFont(uiFont(15));
    m_hoverStateList->setIconSize(QSize(16, 16));
    m_hoverStateList->setMinimumHeight(96);
    m_hoverStateList->setMaximumHeight(150);
    m_measureCard->body()->addWidget(m_hoverStateList);

    auto *divider1 = new QFrame(m_measureCard);
    divider1->setObjectName(QStringLiteral("logicDivider"));
    divider1->setFrameShape(QFrame::NoFrame);
    divider1->setFixedHeight(1);
    m_measureCard->body()->addWidget(divider1);

    auto *measureCaption = new QLabel(QStringLiteral("自动测量"), m_measureCard);
    measureCaption->setObjectName(QStringLiteral("logicSectionCaption"));
    measureCaption->setFont(uiFont(14, QFont::DemiBold));
    m_measureCard->body()->addWidget(measureCaption);

    auto *metricGrid = new QGridLayout();
    metricGrid->setContentsMargins(0, 0, 0, 0);
    metricGrid->setHorizontalSpacing(0);
    metricGrid->setVerticalSpacing(8);
    metricGrid->setColumnStretch(0, 1);

    const auto makeMetricTile = [&](int row,
                                    const QString &captionText,
                                    QLabel **valueLabel,
                                    const QString &valueObjectName) {
        auto *tile = new QWidget(m_measureCard);
        tile->setObjectName(QStringLiteral("logicMetricTile"));
        tile->setMinimumHeight(64);
        auto *tileLayout = new QHBoxLayout(tile);
        tileLayout->setContentsMargins(12, 8, 12, 8);
        tileLayout->setSpacing(8);

        auto *caption = new QLabel(captionText, tile);
        caption->setObjectName(QStringLiteral("logicMetricCaption"));
        caption->setFont(uiFont(13));
        auto *value = new QLabel(QStringLiteral("—"), tile);
        value->setObjectName(valueObjectName);
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        value->setMinimumWidth(0);
        value->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        tileLayout->addWidget(caption);
        tileLayout->addStretch(1);
        tileLayout->addWidget(value);
        metricGrid->addWidget(tile, row, 0);
        *valueLabel = value;
    };

    makeMetricTile(0, QStringLiteral("脉宽"), &m_measurePulseLabel,
                   QStringLiteral("logicMetricValue"));
    makeMetricTile(1, QStringLiteral("周期"), &m_measurePeriodLabel,
                   QStringLiteral("logicMetricValue"));
    makeMetricTile(2, QStringLiteral("占空比"), &m_measureDutyLabel,
                   QStringLiteral("logicMetricAccent"));
    makeMetricTile(3, QStringLiteral("频率"), &m_measureFreqLabel,
                   QStringLiteral("logicMetricAccent"));
    m_measureCard->body()->addLayout(metricGrid);

    auto *divider2 = new QFrame(m_measureCard);
    divider2->setObjectName(QStringLiteral("logicDivider"));
    divider2->setFrameShape(QFrame::NoFrame);
    divider2->setFixedHeight(1);
    m_measureCard->body()->addWidget(divider2);

    auto *intervalCard = new QWidget(m_measureCard);
    intervalCard->setObjectName(QStringLiteral("logicTimeCard"));
    auto *intervalLayout = new QVBoxLayout(intervalCard);
    intervalLayout->setContentsMargins(12, 10, 12, 11);
    intervalLayout->setSpacing(5);

    auto *intervalCaption = new QLabel(QStringLiteral("当前脉冲区间"), intervalCard);
    intervalCaption->setObjectName(QStringLiteral("logicSectionCaption"));
    intervalCaption->setFont(uiFont(14, QFont::DemiBold));
    intervalLayout->addWidget(intervalCaption);

    auto *intervalGrid = new QGridLayout();
    intervalGrid->setContentsMargins(0, 0, 0, 0);
    intervalGrid->setHorizontalSpacing(10);
    intervalGrid->setVerticalSpacing(6);
    intervalGrid->setColumnStretch(1, 1);

    const auto addIntervalRow = [&](int row,
                                    const QString &captionText,
                                    QLabel **valueLabel) {
        auto *caption = new QLabel(captionText, intervalCard);
        caption->setObjectName(QStringLiteral("logicMeasureLabel"));
        caption->setFont(uiFont(13));
        auto *value = new QLabel(QStringLiteral("—"), intervalCard);
        value->setObjectName(QStringLiteral("logicIntervalValue"));
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        value->setMinimumWidth(0);
        value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        intervalGrid->addWidget(caption, row, 0);
        intervalGrid->addWidget(value, row, 1);
        *valueLabel = value;
    };

    addIntervalRow(0, QStringLiteral("起点"), &m_pulseStartLabel);
    addIntervalRow(1, QStringLiteral("终点"), &m_pulseEndLabel);
    intervalLayout->addLayout(intervalGrid);

    auto *intervalHint = new QLabel(
        QStringLiteral("波形中高亮区域对应当前脉冲区间"), intervalCard);
    intervalHint->setObjectName(QStringLiteral("logicSecondary"));
    intervalHint->setFont(uiFont(12));
    intervalHint->setWordWrap(true);
    intervalLayout->addWidget(intervalHint);
    m_measureCard->body()->addWidget(intervalCard);
    m_measureCard->body()->addStretch(1);
    return m_measureCard;
}
void LogicTimingPage::chooseRootFolder()
{
    const QString start = !m_rootFolder.isEmpty() ? m_rootFolder : QDir::homePath();
    const QString folder = QFileDialog::getExistingDirectory(
        this,
        QStringLiteral("选择包含 TXT / CSV 的文件夹"),
        start,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!folder.isEmpty()) {
        setRootFolder(folder);
    }
}

void LogicTimingPage::chooseFile()
{
    QString start = m_rootFolder;
    if (start.isEmpty() && !m_currentFile.isEmpty()) {
        start = QFileInfo(m_currentFile).absolutePath();
    }
    if (start.isEmpty()) {
        start = QDir::homePath();
    }

    const QString filePath = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("打开逻辑时序文件"),
        start,
        QStringLiteral("逻辑时序文件 (*.txt *.csv);;所有文件 (*.*)"));
    if (!filePath.isEmpty()) {
        openFile(filePath, true);
    }
}

void LogicTimingPage::setRootFolder(const QString &path)
{
    const QFileInfo info(path);
    if (!info.exists() || !info.isDir()) {
        return;
    }

    m_rootFolder = QDir(path).absolutePath();
    SettingsStore::instance().setString(QStringLiteral("logicTiming/rootFolder"), m_rootFolder);

    m_fileModel->setRootPath(m_rootFolder);
    const QModelIndex sourceRoot = m_fileModel->index(m_rootFolder);
    m_fileTree->setRootIndex(m_fileProxy->mapFromSource(sourceRoot));
    m_fileTree->setCurrentIndex(QModelIndex());
    m_fileTree->setVisible(true);
    m_fileEmptyLabel->setVisible(false);

    m_folderLabel->setText(QStringLiteral("文件夹：%1").arg(QDir(m_rootFolder).dirName()));
    m_folderLabel->setToolTip(QDir::toNativeSeparators(m_rootFolder));
}

void LogicTimingPage::selectFileInTree(const QString &filePath)
{
    if (m_rootFolder.isEmpty() || filePath.isEmpty()) {
        return;
    }

    const QModelIndex sourceIndex = m_fileModel->index(filePath);
    if (!sourceIndex.isValid()) {
        return;
    }

    const QModelIndex proxyIndex = m_fileProxy->mapFromSource(sourceIndex);
    if (!proxyIndex.isValid()) {
        return;
    }

    m_fileTree->setCurrentIndex(proxyIndex);
    m_fileTree->scrollTo(proxyIndex, QAbstractItemView::PositionAtCenter);
}

void LogicTimingPage::handleTreeClick(const QModelIndex &index)
{
    if (!index.isValid()) {
        return;
    }

    const QModelIndex sourceIndex = m_fileProxy->mapToSource(index);
    if (!sourceIndex.isValid()) {
        return;
    }

    if (m_fileModel->isDir(sourceIndex)) {
        m_fileTree->setExpanded(index, !m_fileTree->isExpanded(index));
        return;
    }

    const QString filePath = m_fileModel->filePath(sourceIndex);
    if (isSupportedFile(filePath)) {
        openFile(filePath, false);
    }
}

void LogicTimingPage::openFile(const QString &filePath, bool updateRoot)
{
    if (!isSupportedFile(filePath)) {
        QMessageBox::warning(this,
                             QStringLiteral("不支持的文件"),
                             QStringLiteral("逻辑时序只支持 .txt 和 .csv 文件。"));
        return;
    }

    LogicWaveformData loadedData;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const LogicWaveformData::LoadResult result = loadedData.loadFile(filePath);
    QApplication::restoreOverrideCursor();

    if (!result.ok) {
        QMessageBox::critical(this, QStringLiteral("打开失败"), result.error);
        return;
    }

    m_data = std::move(loadedData);
    m_currentFile = QFileInfo(filePath).absoluteFilePath();

    if (updateRoot) {
        setRootFolder(QFileInfo(m_currentFile).absolutePath());
    }

    SettingsStore::instance().setString(QStringLiteral("logicTiming/lastFile"), m_currentFile);
    populateData(result);

    const QString selectedFile = m_currentFile;
    QTimer::singleShot(0, this, [this, selectedFile]() {
        selectFileInTree(selectedFile);
    });

    if (result.issueCount > 0) {
        QString message = QStringLiteral("文件已加载，但有 %1 条数据问题被跳过。")
                              .arg(result.issueCount);
        const int shown = qMin<int>(8, result.warnings.size());
        for (int i = 0; i < shown; ++i) {
            const LogicWaveformData::LoadIssue &issue = result.warnings.at(i);
            message += QStringLiteral("\n第 %1 行：%2").arg(issue.line).arg(issue.message);
        }
        if (result.issueCount > shown) {
            message += QStringLiteral("\n其余 %1 条问题未展开。").arg(result.issueCount - shown);
        }
        QMessageBox::warning(this, QStringLiteral("加载警告"), message);
    }
}

void LogicTimingPage::populateData(const LogicWaveformData::LoadResult &)
{
    const QFileInfo fileInfo(m_data.filePath());
    m_fileTitleLabel->setText(fileInfo.fileName());
    m_fileTitleLabel->setToolTip(QDir::toNativeSeparators(m_data.filePath()));

    qint64 totalEdges = 0;
    for (const LogicChannel &channel : m_data.channels()) {
        totalEdges += channel.edgeCount;
    }

    m_fileMetaLabel->setText(
        QStringLiteral("%1  |  %2 通道  |  %3 条记录  |  时长 %4  |  跳变 %5")
            .arg(m_data.encoding())
            .arg(m_data.channelCount())
            .arg(m_data.recordCount())
            .arg(LogicWaveformData::formatTime(m_data.durationNs()))
            .arg(totalEdges));
    m_fileMetaLabel->setToolTip(QDir::toNativeSeparators(m_data.filePath()));

    m_channelCountLabel->setText(QStringLiteral("%1 个").arg(m_data.channelCount()));
    {
        const QSignalBlocker blocker(m_channelList);
        m_channelList->clear();
        for (int channel = 0; channel < m_data.channelCount(); ++channel) {
            const LogicChannel &info = m_data.channels().at(channel);
            auto *item = new QListWidgetItem(
                icons::icon(QStringLiteral("activity"), info.color, 15),
                QStringLiteral("%1   ·   %2 次").arg(info.name).arg(info.edgeCount),
                m_channelList);
            item->setData(Qt::UserRole, channel);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Checked);
            item->setSizeHint(QSize(0, 32));
            item->setToolTip(QStringLiteral("%1\n跳变次数：%2")
                                 .arg(info.name)
                                 .arg(info.edgeCount));
        }
        m_channelList->setFixedHeight(
            qBound(64, m_data.channelCount() * 34 + 10, 150));
    }
    m_channelBox->setVisible(true);

    {
        const QSignalBlocker blocker(m_hoverStateList);
        m_hoverStateList->clear();
        for (int channel = 0; channel < m_data.channelCount(); ++channel) {
            const LogicChannel &info = m_data.channels().at(channel);
            auto *item = new QListWidgetItem(
                icons::icon(QStringLiteral("activity"), info.color, 14),
                QStringLiteral("%1    状态 —").arg(info.name),
                m_hoverStateList);
            item->setData(Qt::UserRole, channel);
            item->setSizeHint(QSize(0, 28));
        }
        m_hoverStateList->setFixedHeight(
            qBound(96, m_data.channelCount() * 42 + 14, 150));
    }

    m_model->setWaveform(&m_data);
    m_eventTitle->setText(QStringLiteral("跳变事件（%1）").arg(m_model->rowCount()));
    m_eventTable->scrollToTop();

    m_view->setData(&m_data);
    m_view->setChannelHeight(m_channelHeightSpin->value());

    m_fitButton->setEnabled(true);
    m_zoomInButton->setEnabled(true);
    m_zoomOutButton->setEnabled(true);
    m_exportPngButton->setEnabled(true);
    m_exportCsvButton->setEnabled(true);

    m_hasHoverReading = true;
    m_lastHoverTimeNs = m_data.startNs();
    m_lastHoverChannel = -1;
    updateHoverReadout(false, m_lastHoverTimeNs, m_lastHoverChannel);
}

void LogicTimingPage::updateHoverReadout(bool active, qint64 timeNs, int channel)
{
    if (m_data.isEmpty()) {
        m_hoverTimeLabel->setText(QStringLiteral("—"));
        m_hoverRelativeStartLabel->setText(QStringLiteral("相对起点  —"));
        m_measureChannelLabel->setText(QStringLiteral("通道 —"));
        m_measureStateLabel->setText(QStringLiteral("—"));
        m_measurePulseLabel->setText(QStringLiteral("—"));
        m_measurePeriodLabel->setText(QStringLiteral("—"));
        m_measureDutyLabel->setText(QStringLiteral("—"));
        m_measureFreqLabel->setText(QStringLiteral("—"));
        m_pulseStartLabel->setText(QStringLiteral("—"));
        m_pulseEndLabel->setText(QStringLiteral("—"));
        return;
    }

    if (active) {
        m_lastHoverTimeNs = qBound(m_data.startNs(), timeNs, m_data.endNs());
        m_lastHoverChannel = (channel >= 0 && channel < m_data.channelCount())
            ? channel
            : -1;
        m_hasHoverReading = true;
    } else if (!m_hasHoverReading) {
        m_lastHoverTimeNs = m_data.startNs();
        m_lastHoverChannel = -1;
        m_hasHoverReading = true;
    }

    const qint64 sampledTime = qBound(m_data.startNs(),
                                      m_lastHoverTimeNs,
                                      m_data.endNs());
    m_lastHoverTimeNs = sampledTime;

    m_hoverTimeLabel->setText(LogicWaveformData::formatTime(sampledTime));
    m_hoverRelativeStartLabel->setText(
        QStringLiteral("相对起点  %1")
            .arg(LogicWaveformData::formatSignedDuration(sampledTime - m_data.startNs())));

    const Palette &palette = Theme::instance().palette();
    for (int row = 0; row < m_hoverStateList->count(); ++row) {
        QListWidgetItem *item = m_hoverStateList->item(row);
        const int rowChannel = item->data(Qt::UserRole).toInt();
        if (rowChannel < 0 || rowChannel >= m_data.channelCount()) {
            continue;
        }

        const QString channelName = m_data.channels().at(rowChannel).name;
        if (!m_view->isChannelVisible(rowChannel)) {
            item->setText(QStringLiteral("%1    已隐藏").arg(channelName));
            item->setForeground(palette.textFaint);
            continue;
        }

        const quint8 state = m_data.stateAt(rowChannel, sampledTime);
        item->setText(QStringLiteral("%1    状态 %2")
                          .arg(channelName)
                          .arg(static_cast<int>(state)));
        item->setForeground(state ? palette.success : palette.text);
    }

    const int measureChannel = m_lastHoverChannel;
    const bool canMeasure = measureChannel >= 0
        && measureChannel < m_data.channelCount()
        && m_view->isChannelVisible(measureChannel);

    if (!canMeasure) {
        m_measureChannelLabel->setText(QStringLiteral("通道 —"));
        m_measureStateLabel->setText(QStringLiteral("—"));
        m_measurePulseLabel->setText(QStringLiteral("—"));
        m_measurePeriodLabel->setText(QStringLiteral("—"));
        m_measureDutyLabel->setText(QStringLiteral("—"));
        m_measureFreqLabel->setText(QStringLiteral("—"));
        m_pulseStartLabel->setText(QStringLiteral("—"));
        m_pulseEndLabel->setText(QStringLiteral("—"));
        return;
    }

    const LogicChannel &channelInfo = m_data.channels().at(measureChannel);
    const LogicMeasurement measurement = m_data.measureAt(measureChannel, sampledTime);

    m_measureChannelLabel->setText(channelInfo.name);
    m_measureStateLabel->setText(QString::number(static_cast<int>(measurement.state)));
    m_measurePulseLabel->setText(
        measurement.hasPulseWidth
            ? LogicWaveformData::formatDurationCompact(measurement.pulseWidthNs)
            : QStringLiteral("—"));
    m_measurePeriodLabel->setText(
        measurement.hasPeriod
            ? LogicWaveformData::formatDurationCompact(measurement.periodNs)
            : QStringLiteral("—"));
    m_measureDutyLabel->setText(
        measurement.hasDutyCycle
            ? QStringLiteral("%1 %")
                  .arg(QString::number(measurement.dutyCyclePercent, 'f', 2))
            : QStringLiteral("—"));
    m_measureFreqLabel->setText(
        measurement.hasPeriod
            ? LogicWaveformData::formatFrequency(measurement.periodNs)
            : QStringLiteral("—"));
    m_pulseStartLabel->setText(
        measurement.hasPulseWidth
            ? LogicWaveformData::formatTime(measurement.segmentStartNs)
            : QStringLiteral("—"));
    m_pulseEndLabel->setText(
        measurement.hasPulseWidth
            ? LogicWaveformData::formatTime(measurement.segmentEndNs)
            : QStringLiteral("—"));
}
void LogicTimingPage::refreshTheme()
{
    const Theme &theme = Theme::instance();
    const Palette &p = theme.palette();
    const bool dark = theme.isDark();

    QString qss = QStringLiteral(R"(
QTreeView#logicFileTree {
    background: transparent;
    border: none;
    outline: 0;
    color: @MUTED@;
}
QTreeView#logicFileTree::item {
    height: 28px;
    border-radius: 7px;
    padding-left: 2px;
}
QTreeView#logicFileTree::item:hover { background: @HOVER@; }
QTreeView#logicFileTree::item:selected {
    background: @SELECTED@;
    color: @ACCENT@;
}
QTreeView#logicFileTree::branch { background: transparent; }

QListWidget#logicChannelList,
QListWidget#logicStateList,
QTableView#logicEventTable {
    background: @CONTROLBG@;
    alternate-background-color: @ALT@;
    color: @FG@;
    border: 1px solid @BORDER@;
    border-radius: 10px;
    outline: 0;
    selection-background-color: @SELECTED@;
    selection-color: @FG@;
}
QListWidget#logicChannelList::item {
    height: 36px;
    border-radius: 6px;
    padding: 2px 5px;
}
QListWidget#logicStateList::item {
    height: 42px;
    border-radius: 7px;
    padding: 3px 6px;
    font-size: 15px;
}
QListWidget#logicChannelList::item:hover { background: @HOVER@; }
QListWidget#logicChannelList::item:selected { background: @SELECTED@; }
QListWidget#logicStateList::item:hover { background: transparent; }
QTableView#logicEventTable::item {
    padding: 4px 8px;
    border: 0;
}
QTableView#logicEventTable::item:hover { background: @HOVER@; }
QTableView#logicEventTable::item:selected {
    background: @SELECTED@;
    color: @FG@;
}
QHeaderView::section {
    background: @HEADERBG@;
    color: @MUTED@;
    border: 0;
    border-bottom: 1px solid @BORDER@;
    padding: 6px 8px;
    font-weight: 600;
}
QSpinBox#logicChannelHeight {
    background: @SPINBG@;
    color: @FG@;
    border: 1px solid @BORDER@;
    border-radius: 9px;
    padding: 5px 8px;
    min-width: 78px;
}
QSpinBox#logicChannelHeight:focus { border-color: @ACCENT@; }
QSpinBox#logicChannelHeight::up-button,
QSpinBox#logicChannelHeight::down-button {
    width: 0;
    height: 0;
    border: none;
    background: transparent;
}
QSpinBox#logicChannelHeight::up-arrow,
QSpinBox#logicChannelHeight::down-arrow {
    image: none;
}
QLabel#logicFolderLabel,
QLabel#logicFileEmpty,
QLabel#logicMetaLabel {
    color: @FAINT@;
}
QLabel#logicSecondary {
    color: @FAINT@;
    font-size: 13px;
}
QLabel#logicMeasureLabel {
    color: @FAINT@;
    font-size: 13px;
}
QLabel#logicSectionCaption {
    color: @MUTED@;
    font-size: 14px;
}
QLabel#logicFileTitle { color: @FG@; }
QWidget#logicTimeCard {
    background: @CONTROLBG@;
    border: 1px solid @BORDER@;
    border-radius: 12px;
}
QWidget#logicMetricTile {
    background: @CONTROLBG@;
    border: 1px solid @BORDER@;
    border-radius: 11px;
}
QLabel#logicMetricCaption {
    color: @FAINT@;
    font-size: 13px;
}
QLabel#logicMetricValue {
    color: @FG@;
    font-size: 21px;
    font-weight: 700;
}
QLabel#logicMetricAccent {
    color: @WARNING@;
    font-size: 21px;
    font-weight: 700;
}
QLabel#logicStateBadge {
    color: @ACCENT@;
    background: @ACCENTSOFT@;
    border: 1px solid @ACCENT@;
    border-radius: 10px;
    padding: 3px 10px;
    font-size: 14px;
    font-weight: 700;
}
QLabel#logicIntervalValue {
    color: @FG@;
    font-size: 15px;
    font-weight: 600;
}
QLabel#logicHoverTime {
    color: @ACCENT@;
    font-size: 29px;
    font-weight: 700;
}
QLabel#logicMeasureChannel {
    color: @ACCENT@;
    font-size: 14px;
    font-weight: 600;
}
QLabel#logicMeasureValue {
    color: @FG@;
    font-size: 14px;
    font-weight: 600;
}
QLabel#logicMeasureAccent {
    color: @WARNING@;
    font-size: 14px;
    font-weight: 700;
}
QFrame#logicDivider {
    background: @BORDER@;
    border: 0;
}
QSplitter#logicCenterSplitter::handle {
    background: @BORDER@;
    height: 3px;
}
)");

    const QString hover = dark ? QStringLiteral("rgba(255,255,255,0.06)")
                               : QStringLiteral("rgba(12,16,26,0.045)");
    const QString selected = Theme::withAlpha(p.accent, dark ? 0.17 : 0.11)
                                 .name(QColor::HexArgb);
    const QColor controlBg = dark ? QColor(0x11, 0x17, 0x23) : p.surface;
    const QColor controlAlt = dark ? QColor(0x15, 0x1c, 0x28) : QColor(0xF7, 0xF9, 0xFC);
    const QColor headerBg = dark ? QColor(0x19, 0x21, 0x2f) : p.surfaceSunken;
    const QColor spinBg = dark ? QColor(0x0d, 0x13, 0x1c) : p.surfaceSunken;

    qss.replace(QStringLiteral("@FG@"), cssColor(p.text));
    qss.replace(QStringLiteral("@MUTED@"), cssColor(p.textMuted));
    qss.replace(QStringLiteral("@FAINT@"), cssColor(p.textFaint));
    qss.replace(QStringLiteral("@ACCENT@"), cssColor(p.accent));
    qss.replace(QStringLiteral("@ACCENTSOFT@"), cssColor(p.accentSoft));
    qss.replace(QStringLiteral("@SURF@"), cssColor(p.surface));
    qss.replace(QStringLiteral("@SURFRAISED@"), cssColor(p.surfaceRaised));
    qss.replace(QStringLiteral("@CONTROLBG@"), cssColor(controlBg));
    qss.replace(QStringLiteral("@HEADERBG@"), cssColor(headerBg));
    qss.replace(QStringLiteral("@SPINBG@"), cssColor(spinBg));
    qss.replace(QStringLiteral("@BORDER@"), cssColor(p.borderStrong));
    qss.replace(QStringLiteral("@BORDERSTRONG@"), cssColor(p.borderStrong));
    qss.replace(QStringLiteral("@HOVER@"), hover);
    qss.replace(QStringLiteral("@SELECTED@"), selected);
    qss.replace(QStringLiteral("@WARNING@"), cssColor(p.warning));
    qss.replace(QStringLiteral("@ALT@"), cssColor(controlAlt));

    setStyleSheet(qss);

    if (m_eventTable) {
        m_eventTable->viewport()->update();
    }
    if (m_hoverStateList) {
        m_hoverStateList->viewport()->update();
    }
    if (m_fileTree) {
        m_fileTree->viewport()->update();
    }
    if (m_hasHoverReading) {
        updateHoverReadout(false, m_lastHoverTimeNs, m_lastHoverChannel);
    }
}

QString LogicTimingPage::suggestedExportPath(const QString &suffix) const
{
    if (m_currentFile.isEmpty()) {
        return QDir::home().filePath(QStringLiteral("logic_timing") + suffix);
    }
    const QFileInfo info(m_currentFile);
    return info.dir().filePath(info.completeBaseName() + suffix);
}

void LogicTimingPage::exportPng()
{
    if (m_data.isEmpty() || !m_view) {
        return;
    }

    QString filePath = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("导出当前波形视图"),
        suggestedExportPath(QStringLiteral("_view.png")),
        QStringLiteral("PNG 图片 (*.png)"));
    if (filePath.isEmpty()) {
        return;
    }
    if (QFileInfo(filePath).suffix().isEmpty()) {
        filePath += QStringLiteral(".png");
    }

    if (!m_view->grab().save(filePath, "PNG")) {
        QMessageBox::critical(this,
                              QStringLiteral("导出失败"),
                              QStringLiteral("无法写入图片：\n%1")
                                  .arg(QDir::toNativeSeparators(filePath)));
    }
}

void LogicTimingPage::exportCsv()
{
    if (m_data.isEmpty()) {
        return;
    }

    QString filePath = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("导出跳变事件"),
        suggestedExportPath(QStringLiteral("_edges.csv")),
        QStringLiteral("CSV 文件 (*.csv)"));
    if (filePath.isEmpty()) {
        return;
    }
    if (QFileInfo(filePath).suffix().isEmpty()) {
        filePath += QStringLiteral(".csv");
    }

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::critical(this,
                              QStringLiteral("导出失败"),
                              QStringLiteral("无法写入文件：\n%1\n%2")
                                  .arg(QDir::toNativeSeparators(filePath), file.errorString()));
        return;
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream << QChar(0xFEFF);
    stream << QStringLiteral("Time[s],Channel,PreviousState,State,Delta[s]\n");

    for (int row = 0; row < m_model->rowCount(); ++row) {
        const LogicTransitionEvent &event = m_model->eventAt(row);
        const QString channelName = event.channel >= 0 && event.channel < m_data.channelCount()
            ? m_data.channels().at(event.channel).name
            : QStringLiteral("通道 %1").arg(event.channel);

        stream << LogicWaveformData::formatSecondsNumber(event.timeNs) << QLatin1Char(',')
               << csvField(channelName) << QLatin1Char(',')
               << static_cast<int>(event.previousState) << QLatin1Char(',')
               << static_cast<int>(event.state) << QLatin1Char(',')
               << LogicWaveformData::formatSecondsNumber(event.deltaNs) << QLatin1Char('\n');
    }

    const bool streamOk = stream.status() == QTextStream::Ok;
    stream.flush();
    const bool committed = streamOk && file.commit();
    QApplication::restoreOverrideCursor();

    if (!committed) {
        if (!streamOk) {
            file.cancelWriting();
        }
        QMessageBox::critical(this,
                              QStringLiteral("导出失败"),
                              QStringLiteral("写入 CSV 时发生错误：\n%1")
                                  .arg(QDir::toNativeSeparators(filePath)));
    }
}

bool LogicTimingPage::isSupportedFile(const QString &filePath)
{
    const QString suffix = QFileInfo(filePath).suffix().toLower();
    return suffix == QStringLiteral("txt") || suffix == QStringLiteral("csv");
}

void LogicTimingPage::dragEnterEvent(QDragEnterEvent *event)
{
    if (!event->mimeData()->hasUrls()) {
        event->ignore();
        return;
    }

    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile() && isSupportedFile(url.toLocalFile())) {
            event->acceptProposedAction();
            return;
        }
    }
    event->ignore();
}

void LogicTimingPage::dropEvent(QDropEvent *event)
{
    for (const QUrl &url : event->mimeData()->urls()) {
        if (!url.isLocalFile()) {
            continue;
        }
        const QString filePath = url.toLocalFile();
        if (QFileInfo(filePath).isFile() && isSupportedFile(filePath)) {
            openFile(filePath, true);
            event->acceptProposedAction();
            return;
        }
    }
    event->ignore();
}

} // namespace dsto