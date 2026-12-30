#include "pages/sbq_daq_page.h"

#include "app/theme.h"
#include "core/sbq_adc_client.h"
#include "core/sbq_daq_protocol.h"
#include "ui/widgets/chevron_combo_box.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/sbq_scope_plot.h"
#include "ui/widgets/status_pill.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QProgressBar>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QUrl>
#include <QVBoxLayout>

#include <cstring>

namespace dsto {
namespace {

QLabel *makeLabel(const QString &text, QWidget *parent, bool muted = true)
{
    auto *lbl = new QLabel(text, parent);
    lbl->setFont(uiFont(12));
    lbl->setProperty("sbqMuted", muted);
    if (muted)
        lbl->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::instance().palette().textMuted.name()));
    return lbl;
}

} // namespace

SbqDaqPage::SbqDaqPage(QWidget *parent)
    : QWidget(parent)
{
    m_defaultSaveDir = QCoreApplication::applicationDirPath() + QStringLiteral("/sbq_captures");
    m_client = new SbqAdcClient(this);
    build();

    connect(m_client, &SbqAdcClient::opened, this, [this](const QString &, const QString &linkHint) {
        m_connPill->setText(QStringLiteral("已连接"));
        m_connPill->setColor(Theme::instance().palette().success);
        m_connPill->setToolTip(linkHint);
        m_offlineView = false;
        refreshButtons();
    });
    connect(m_client, &SbqAdcClient::closed, this, [this]() {
        m_connPill->setText(QStringLiteral("未连接"));
        m_connPill->setColor(Theme::instance().palette().textFaint);
        m_connPill->setToolTip(QString());
        refreshButtons();
    });
    connect(m_client, &SbqAdcClient::captureStarted, this,
            [this](const QString &filePath, int sampleRateHz, int durationS) {
        m_lastFilePath = filePath;
        m_plannedDurationS = durationS;
        m_offlineView = false;
        m_plot->clearData();
        m_plot->setSampleRate(static_cast<double>(sampleRateHz));
        m_plot->reserveSamples(static_cast<qint64>(sampleRateHz) * durationS);
        m_followCheck->setChecked(true);
        m_plot->setFollow(true);
        double span = m_windowCombo->currentData().toDouble();
        if (span <= 0.0) {
            span = m_liveSpanS;
            selectWindowSeconds(span);
        }
        m_plot->showLatestSpan(span);
        m_progressBar->setValue(0);
        m_progressBar->setToolTip(QStringLiteral("采样对数：0\n传输速率：-- MB/s"));
        m_progressLabel->setText(QStringLiteral("0.0 / %1 s").arg(durationS));
        m_latestReadout.clear();
        m_hoveringPlot = false;
        m_cursorLabel->setText(QStringLiteral("移动鼠标测量"));
        setStatusMessage(QString());
        m_connPill->setText(QStringLiteral("采集中"));
        m_connPill->setColor(Theme::instance().palette().warning);
        refreshButtons();
    });
    connect(m_client, &SbqAdcClient::liveSamplesBatch, this,
            [this](const QVector<quint16> &interleavedRaw, double sampleRateHz) {
        if (m_plot->pairCount() == 0)
            m_plot->setSampleRate(sampleRateHz);
        m_plot->appendSamples(interleavedRaw, sampleRateHz);
        updateLatestReadout(interleavedRaw);
    });
    connect(m_client, &SbqAdcClient::captureProgress, this,
            [this](qint64 pairsReceived, qint64 targetPairs, double mbPerSecond,
                   int droppedBlocks, quint64 missingPairsFromGap) {
        const double sec = m_plot->sampleRateHz() > 0
                               ? static_cast<double>(pairsReceived) / m_plot->sampleRateHz()
                               : 0.0;
        const int pct = targetPairs > 0
                            ? static_cast<int>(qMin<qint64>(100, pairsReceived * 100 / targetPairs))
                            : 0;
        m_progressBar->setValue(pct);
        m_progressLabel->setText(QStringLiteral("%1 / %2 s")
                                     .arg(sec, 0, 'f', 1).arg(m_plannedDurationS));
        m_progressBar->setToolTip(QStringLiteral("采样对数：%1\n传输速率：%2 MB/s")
                                      .arg(pairsReceived).arg(mbPerSecond, 0, 'f', 2));
        if (droppedBlocks > 0 || missingPairsFromGap > 0) {
            setStatusMessage(QStringLiteral("采集警告：丢块 %1，跳点 %2")
                                 .arg(droppedBlocks).arg(missingPairsFromGap),
                             StatusTone::Warning);
        }
    });
    connect(m_client, &SbqAdcClient::captureCompleted, this,
            [this](const QString &filePath, qint64 receivedPairs, qint64 targetPairs,
                   int droppedBlocks, quint64 missingPairsFromGap, const QString &message) {
        Q_UNUSED(targetPairs);
        Q_UNUSED(message);
        m_lastFilePath = filePath;
        m_progressBar->setValue(100);
        m_progressLabel->setText(QStringLiteral("完成"));
        m_connPill->setText(QStringLiteral("已连接"));
        m_connPill->setColor(Theme::instance().palette().success);

        bool hasData = m_plot->pairCount() > 0;
        if (!hasData && QFile::exists(filePath) && receivedPairs <= 60000000LL) {
            QFile f(filePath);
            if (f.open(QIODevice::ReadOnly)) {
                const QByteArray all = f.readAll();
                QVector<quint16> vec(static_cast<qsizetype>(all.size() / 2));
                if (!vec.isEmpty()) {
                    std::memcpy(vec.data(), all.constData(),
                                static_cast<size_t>(vec.size()) * sizeof(quint16));
                    m_plot->setData(vec, m_plot->sampleRateHz());
                    hasData = true;
                }
            }
        }
        if (hasData) {
            m_offlineView = true;
            m_followCheck->setChecked(false);
            m_plot->setFollow(false);
            selectWindowSeconds(0.0);
            m_plot->fitAll();
        }

        const QString fileName = QFileInfo(filePath).fileName();
        if (droppedBlocks > 0 || missingPairsFromGap > 0) {
            setStatusMessage(QStringLiteral("已保存 %1 · 丢块 %2 · 跳点 %3")
                                 .arg(fileName).arg(droppedBlocks).arg(missingPairsFromGap),
                             StatusTone::Warning);
        } else {
            setStatusMessage(QStringLiteral("已保存 %1").arg(fileName), StatusTone::Neutral);
        }
        m_statusLabel->setToolTip(QStringLiteral("%1\n共 %2 对采样 · %3 s")
                                      .arg(filePath).arg(receivedPairs)
                                      .arg(m_plot->sampleRateHz() > 0
                                               ? receivedPairs / m_plot->sampleRateHz()
                                               : 0.0, 0, 'f', 3));
        refreshButtons();
    });
    connect(m_client, &SbqAdcClient::errorOccurred, this, [this](const QString &msg) {
        setStatusMessage(QStringLiteral("错误：%1").arg(msg), StatusTone::Error);
        m_statusLabel->setToolTip(msg);
        if (!m_client->isCapturing()) {
            m_progressLabel->setText(QStringLiteral("未采集"));
            m_connPill->setText(m_client->isOpen() ? QStringLiteral("已连接")
                                                   : QStringLiteral("未连接"));
            m_connPill->setColor(m_client->isOpen() ? Theme::instance().palette().success
                                                    : Theme::instance().palette().textFaint);
        }
        refreshButtons();
    });

    refreshTheme();
    connect(&Theme::instance(), &Theme::changed, this, [this]() { refreshTheme(); });
    refreshButtons();
    m_client->openDeviceAsync();
}

SbqDaqPage::~SbqDaqPage()
{
    m_client->closeDeviceSync(1200);
    m_client->requestStop();
    m_client->wait(2000);
}

bool SbqDaqPage::releaseForLeave(QString *reason)
{
    if (m_client->isCapturing()) {
        if (reason)
            *reason = QStringLiteral("正在采集电压数据，请先停止或等待本次采集结束。");
        return false;
    }
    m_client->closeDeviceSync(2000);
    return true;
}

void SbqDaqPage::build()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(12, 8, 12, 10);
    root->setSpacing(8);

    // 顶部采集控制条：只保留连接、采样率、时长、开始/停止、进度。
    m_topCard = new GlassCard(this);
    m_topCard->setVariant(GlassCard::Variant::Solid);
    m_topCard->setContentMargins(QMargins(12, 8, 12, 8));
    m_topCard->setSpacing(0);

    auto *controlRow = new QHBoxLayout();
    controlRow->setSpacing(8);

    m_connPill = new StatusPill(m_topCard);
    m_connPill->setText(QStringLiteral("未连接"));
    m_connPill->setColor(Theme::instance().palette().textFaint);
    controlRow->addWidget(m_connPill);

    m_connBtn = new PillButton(QStringLiteral("连接"), QString(), m_topCard);
    m_connBtn->setVariant(PillButton::Variant::Outline);
    m_connBtn->setTextPixelSize(12);
    m_connBtn->setFixedHeight(34);
    m_connBtn->setToolTip(QStringLiteral("连接或断开 CH372/CH375 设备"));
    controlRow->addWidget(m_connBtn);

    m_rateCombo = new ChevronComboBox(m_topCard);
    m_rateCombo->addItem(QStringLiteral("100 kSPS"), 100000);
    m_rateCombo->addItem(QStringLiteral("500 kSPS"), 500000);
    m_rateCombo->addItem(QStringLiteral("1 MSPS"), 1000000);
    m_rateCombo->addItem(QStringLiteral("2 MSPS"), 2000000);
    m_rateCombo->addItem(QStringLiteral("3 MSPS"), 3000000);
    m_rateCombo->setCurrentIndex(4);
    m_rateCombo->setFixedWidth(110);
    m_rateCombo->setToolTip(QStringLiteral("采样率（默认 3 MSPS，最快）"));
    controlRow->addWidget(m_rateCombo);

    m_durationCombo = new ChevronComboBox(m_topCard);
    m_durationCombo->addItem(QStringLiteral("1 s"), 1);
    m_durationCombo->addItem(QStringLiteral("5 s"), 5);
    m_durationCombo->addItem(QStringLiteral("10 s"), 10);
    m_durationCombo->addItem(QStringLiteral("30 s"), 30);
    m_durationCombo->addItem(QStringLiteral("60 s"), 60);
    m_durationCombo->setCurrentIndex(2);
    m_durationCombo->setFixedWidth(92);
    m_durationCombo->setToolTip(QStringLiteral("采集时长（默认 10 秒）"));
    controlRow->addWidget(m_durationCombo);

    m_runBtn = new PillButton(QStringLiteral("开始采集"), QStringLiteral("activity"), m_topCard);
    m_runBtn->setVariant(PillButton::Variant::Primary);
    m_runBtn->setTextPixelSize(13);
    m_runBtn->setFixedHeight(34);
    m_runBtn->setToolTip(QStringLiteral("开始连续采集；采集过程中可点击停止"));
    controlRow->addWidget(m_runBtn);

    m_progressBar = new QProgressBar(m_topCard);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setTextVisible(false);
    m_progressBar->setFixedHeight(6);
    m_progressBar->setMinimumWidth(80);
    controlRow->addWidget(m_progressBar, 1);

    m_progressLabel = makeLabel(QStringLiteral("就绪"), m_topCard, true);
    m_progressLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_progressLabel->setMinimumWidth(90);
    controlRow->addWidget(m_progressLabel);

    m_topCard->body()->addLayout(controlRow);
    root->addWidget(m_topCard);

    // 波形主区：工具条 + 几乎全部高度留给波形。
    m_plotCard = new GlassCard(this);
    m_plotCard->setVariant(GlassCard::Variant::Solid);
    m_plotCard->setContentMargins(QMargins(10, 8, 10, 10));
    m_plotCard->setSpacing(6);

    m_plot = new SbqScopePlot(m_plotCard);
    m_plot->setToolTip(QStringLiteral("滚轮缩放时间 · Ctrl/Shift+滚轮缩放电压 · 拖动平移 · 双击复位"));

    auto *scopeRow = new QHBoxLayout();
    scopeRow->setSpacing(6);

    m_ch1Check = new QCheckBox(QStringLiteral("CH1"), m_plotCard);
    m_ch1Check->setChecked(true);
    m_ch1Check->setToolTip(QStringLiteral("显示/隐藏 CH1（PC4）"));
    m_ch1Check->setStyleSheet(QStringLiteral("QCheckBox { color: %1; font-weight: 600; }")
                                  .arg(m_plot->seriesColor(0).name()));
    scopeRow->addWidget(m_ch1Check);

    m_ch2Check = new QCheckBox(QStringLiteral("CH2"), m_plotCard);
    m_ch2Check->setChecked(true);
    m_ch2Check->setToolTip(QStringLiteral("显示/隐藏 CH2（PC5）"));
    m_ch2Check->setStyleSheet(QStringLiteral("QCheckBox { color: %1; font-weight: 600; }")
                                  .arg(m_plot->seriesColor(1).name()));
    scopeRow->addWidget(m_ch2Check);

    m_followCheck = new QCheckBox(QStringLiteral("跟随"), m_plotCard);
    m_followCheck->setChecked(true);
    m_followCheck->setToolTip(QStringLiteral("实时跟随最新数据"));
    scopeRow->addWidget(m_followCheck);

    m_windowCombo = new ChevronComboBox(m_plotCard);
    m_windowCombo->addItem(QStringLiteral("10 ms"), 0.010);
    m_windowCombo->addItem(QStringLiteral("50 ms"), 0.050);
    m_windowCombo->addItem(QStringLiteral("200 ms"), 0.200);
    m_windowCombo->addItem(QStringLiteral("1 s"), 1.0);
    m_windowCombo->addItem(QStringLiteral("全览"), 0.0);
    m_windowCombo->setCurrentIndex(1);
    m_windowCombo->setFixedWidth(92);
    m_windowCombo->setToolTip(QStringLiteral("波形显示时间窗口"));
    scopeRow->addWidget(m_windowCombo);

    m_fitBtn = new PillButton(QStringLiteral("复位"), QString(), m_plotCard);
    m_fitBtn->setVariant(PillButton::Variant::Ghost);
    m_fitBtn->setTextPixelSize(12);
    m_fitBtn->setFixedHeight(30);
    m_fitBtn->setToolTip(QStringLiteral("复位时间窗口和电压范围（全览）"));
    scopeRow->addWidget(m_fitBtn);

    m_cursorLabel = makeLabel(QStringLiteral("移动鼠标测量"), m_plotCard, true);
    m_cursorLabel->setFont(uiFont(11));
    m_cursorLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_cursorLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_cursorLabel->setMinimumWidth(120);
    scopeRow->addWidget(m_cursorLabel, 1);

    m_moreBtn = new PillButton(QStringLiteral("更多"), QString(), m_plotCard);
    m_moreBtn->setVariant(PillButton::Variant::Ghost);
    m_moreBtn->setTextPixelSize(12);
    m_moreBtn->setFixedHeight(30);
    m_moreBtn->setToolTip(QStringLiteral("回放、导出和保存目录"));
    scopeRow->addWidget(m_moreBtn);

    m_plotCard->body()->addLayout(scopeRow);
    m_plotCard->body()->addWidget(m_plot, 1);
    root->addWidget(m_plotCard, 1);

    // 按需出现的单行状态：仅错误、丢块或文件保存后显示。
    m_statusLabel = makeLabel(QString(), this, true);
    m_statusLabel->setFont(uiFont(11));
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_statusLabel->setVisible(false);
    root->addWidget(m_statusLabel);

    connect(m_connBtn, &PillButton::clicked, this, &SbqDaqPage::onConnectionClicked);
    connect(m_runBtn, &PillButton::clicked, this, &SbqDaqPage::onRunClicked);
    connect(m_ch1Check, &QCheckBox::toggled, this,
            [this](bool on) { m_plot->setChannelVisible(0, on); });
    connect(m_ch2Check, &QCheckBox::toggled, this,
            [this](bool on) { m_plot->setChannelVisible(1, on); });
    connect(m_followCheck, &QCheckBox::toggled, this,
            [this](bool on) { m_plot->setFollow(on); });
    connect(m_windowCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        const double span = m_windowCombo->currentData().toDouble();
        if (span <= 0.0) {
            m_followCheck->setChecked(false);
            m_plot->setFollow(false);
            m_plot->fitAll();
        } else {
            m_liveSpanS = span;
            m_followCheck->setChecked(true);
            m_plot->showLatestSpan(span);
        }
    });
    connect(m_fitBtn, &PillButton::clicked, this, [this]() {
        m_followCheck->setChecked(false);
        m_plot->setFollow(false);
        selectWindowSeconds(0.0);
        m_plot->fitAll();
        m_plot->resetYRange();
    });
    connect(m_moreBtn, &PillButton::clicked, this, &SbqDaqPage::showMoreMenu);
    connect(m_plot, &SbqScopePlot::hoverInfoChanged, this, &SbqDaqPage::onHoverInfoChanged);
}

void SbqDaqPage::refreshTheme()
{
    const Palette &pal = Theme::instance().palette();
    const QList<QLabel *> labels = findChildren<QLabel *>();
    for (QLabel *lbl : labels) {
        if (lbl->property("sbqMuted").toBool())
            lbl->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
    }

    if (m_client && m_client->isCapturing()) {
        m_connPill->setColor(pal.warning);
    } else if (m_client && m_client->isOpen()) {
        m_connPill->setColor(pal.success);
    } else {
        m_connPill->setColor(pal.textFaint);
    }

    applyStatusTone();
    m_plot->update();
}

void SbqDaqPage::refreshButtons()
{
    const bool open = m_client->isOpen();
    const bool capturing = m_client->isCapturing();

    m_connBtn->setText(open ? QStringLiteral("断开") : QStringLiteral("连接"));
    m_connBtn->setEnabled(!capturing);
    m_rateCombo->setEnabled(!capturing);
    m_durationCombo->setEnabled(!capturing);

    m_runBtn->setEnabled(true);
    m_runBtn->setText(capturing ? QStringLiteral("停止采集") : QStringLiteral("开始采集"));
    m_runBtn->setIconName(capturing ? QStringLiteral("stop") : QStringLiteral("activity"));
    m_runBtn->setVariant(capturing ? PillButton::Variant::Danger : PillButton::Variant::Primary);
    m_runBtn->updateGeometry();
}

void SbqDaqPage::setStatusMessage(const QString &text, StatusTone tone)
{
    m_statusTone = tone;
    if (text.isEmpty()) {
        m_statusLabel->clear();
        m_statusLabel->setToolTip(QString());
        m_statusLabel->setVisible(false);
        return;
    }
    m_statusLabel->setText(text);
    m_statusLabel->setVisible(true);
    applyStatusTone();
}

void SbqDaqPage::applyStatusTone()
{
    const Palette &pal = Theme::instance().palette();
    switch (m_statusTone) {
    case StatusTone::Error:
        m_statusLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.danger.name()));
        break;
    case StatusTone::Warning:
        m_statusLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.warning.name()));
        break;
    case StatusTone::Neutral:
    default:
        m_statusLabel->setStyleSheet(QStringLiteral("color: %1;").arg(pal.textMuted.name()));
        break;
    }
}

void SbqDaqPage::updateLatestReadout(const QVector<quint16> &interleaved)
{
    const qsizetype pairCount = interleaved.size() / 2;
    if (pairCount <= 0)
        return;
    const qsizetype lastPair = pairCount - 1;
    const double v1 = sbq::rawToVolts(interleaved[lastPair * 2]);
    const double v2 = sbq::rawToVolts(interleaved[lastPair * 2 + 1]);
    m_latestReadout = QStringLiteral("CH1 %1 V   CH2 %2 V   ΔV %3 V")
                          .arg(v1, 0, 'f', 3).arg(v2, 0, 'f', 3)
                          .arg(v1 - v2, 0, 'f', 3);
    if (!m_hoveringPlot)
        m_cursorLabel->setText(m_latestReadout);
}

void SbqDaqPage::onHoverInfoChanged(const QString &info)
{
    if (!info.isEmpty()) {
        m_hoveringPlot = true;
        m_cursorLabel->setText(info);
    } else {
        m_hoveringPlot = false;
        m_cursorLabel->setText(m_latestReadout.isEmpty()
                                   ? QStringLiteral("移动鼠标测量")
                                   : m_latestReadout);
    }
}

void SbqDaqPage::selectWindowSeconds(double span)
{
    for (int i = 0; i < m_windowCombo->count(); ++i) {
        if (qAbs(m_windowCombo->itemData(i).toDouble() - span) < 1e-9) {
            QSignalBlocker blocker(m_windowCombo);
            m_windowCombo->setCurrentIndex(i);
            if (span > 0.0)
                m_liveSpanS = span;
            return;
        }
    }
}

void SbqDaqPage::showMoreMenu()
{
    QMenu menu(this);
    QAction *loadAction = menu.addAction(QStringLiteral("加载 .bin 回放"));
    QAction *pngAction = menu.addAction(QStringLiteral("导出 PNG"));
    QAction *csvAction = menu.addAction(QStringLiteral("导出视图 CSV"));
    menu.addSeparator();
    QAction *folderAction = menu.addAction(QStringLiteral("打开保存目录"));

    QAction *chosen = menu.exec(m_moreBtn->mapToGlobal(QPoint(0, m_moreBtn->height())));
    if (chosen == loadAction)
        onLoadBinClicked();
    else if (chosen == pngAction)
        onExportPngClicked();
    else if (chosen == csvAction)
        onExportCsvClicked();
    else if (chosen == folderAction)
        openSaveDirectory();
}

void SbqDaqPage::openSaveDirectory()
{
    QDir dir(m_defaultSaveDir);
    if (!dir.exists())
        dir.mkpath(QStringLiteral("."));
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir.absolutePath()));
}

void SbqDaqPage::onConnectionClicked()
{
    if (m_client->isCapturing()) {
        setStatusMessage(QStringLiteral("采集中不能断开设备"), StatusTone::Warning);
        return;
    }
    if (m_client->isOpen())
        m_client->closeDeviceSync(2000);
    else
        m_client->openDeviceAsync();
}

void SbqDaqPage::onRunClicked()
{
    if (m_client->isCapturing()) {
        m_client->stopCaptureAsync();
        m_progressLabel->setText(QStringLiteral("正在停止…"));
        return;
    }
    if (!m_client->isOpen()) {
        m_client->openDeviceAsync();
        setStatusMessage(QStringLiteral("正在连接设备…"), StatusTone::Neutral);
        return;
    }

    const int rateHz = m_rateCombo->currentData().toInt();
    const int durationS = m_durationCombo->currentData().toInt();
    m_plannedDurationS = durationS;
    m_offlineView = false;
    setStatusMessage(QString());
    m_progressLabel->setText(QStringLiteral("准备采集 %1 s…").arg(durationS));
    m_client->startCaptureAsync(durationS, rateHz, m_defaultSaveDir);
}

void SbqDaqPage::onLoadBinClicked()
{
    if (m_client->isCapturing()) {
        setStatusMessage(QStringLiteral("正在采集，结束后再加载回放"), StatusTone::Warning);
        return;
    }

    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择之前保存的原始采样 .bin 文件"),
        m_lastFilePath.isEmpty() ? m_defaultSaveDir : QFileInfo(m_lastFilePath).absolutePath(),
        QStringLiteral("原始采样 (*.bin);;所有文件 (*)"));
    if (path.isEmpty())
        return;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        setStatusMessage(QStringLiteral("无法读取文件"), StatusTone::Error);
        m_statusLabel->setToolTip(path);
        return;
    }
    const QByteArray all = f.readAll();
    if (all.size() < 4) {
        setStatusMessage(QStringLiteral("文件为空或不足一组双通道数据"), StatusTone::Warning);
        return;
    }
    QVector<quint16> vec(static_cast<qsizetype>(all.size() / 2));
    std::memcpy(vec.data(), all.constData(),
                static_cast<size_t>(vec.size()) * sizeof(quint16));

    double rateHz = m_rateCombo->currentData().toInt();
    QString jsonPath = path.left(path.size() - 4) + QStringLiteral(".json");
    QFile jf(jsonPath);
    if (jf.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(jf.readAll()).object();
        if (obj.contains(QStringLiteral("sample_rate_hz")))
            rateHz = obj.value(QStringLiteral("sample_rate_hz")).toDouble(rateHz);
    }

    m_plot->setData(vec, rateHz);
    m_followCheck->setChecked(false);
    m_plot->setFollow(false);
    m_offlineView = true;
    m_lastFilePath = path;
    selectWindowSeconds(0.0);
    m_plot->fitAll();
    m_progressBar->setValue(100);
    m_progressLabel->setText(QStringLiteral("回放"));
    setStatusMessage(QStringLiteral("已加载回放 %1").arg(QFileInfo(path).fileName()),
                     StatusTone::Neutral);
    m_statusLabel->setToolTip(QStringLiteral("%1\n%2 对采样 · %3 Hz")
                                  .arg(path).arg(vec.size() / 2).arg(rateHz));
}

void SbqDaqPage::onExportPngClicked()
{
    if (m_plot->pairCount() == 0) {
        setStatusMessage(QStringLiteral("暂无波形可导出"), StatusTone::Warning);
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出波形图片"), QStringLiteral("sbq_wave.png"),
        QStringLiteral("PNG 图片 (*.png)"));
    if (path.isEmpty())
        return;
    if (m_plot->grab().save(path))
        setStatusMessage(QStringLiteral("已导出 %1").arg(QFileInfo(path).fileName()),
                         StatusTone::Neutral);
    else
        setStatusMessage(QStringLiteral("导出 PNG 失败"), StatusTone::Error);
}

void SbqDaqPage::onExportCsvClicked()
{
    if (m_plot->pairCount() == 0) {
        setStatusMessage(QStringLiteral("暂无波形可导出"), StatusTone::Warning);
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出当前视图 CSV（最多 20 万点，超出自动等距抽稀）"),
        QStringLiteral("sbq_view.csv"), QStringLiteral("CSV 文件 (*.csv)"));
    if (path.isEmpty())
        return;

    QString err;
    if (m_plot->exportVisibleCsv(path, 200000, err))
        setStatusMessage(QStringLiteral("已导出 %1").arg(QFileInfo(path).fileName()),
                         StatusTone::Neutral);
    else
        setStatusMessage(QStringLiteral("导出 CSV 失败：%1").arg(err), StatusTone::Error);
}

} // namespace dsto