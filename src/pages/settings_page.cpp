#include "settings_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "core/update_service.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/pill_button.h"
#include "ui/widgets/thin_progress_bar.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QScrollArea>
#include <QStringConverter>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>

#include <utility>

namespace dsto {
namespace {

const QColor kWhite(255, 255, 255);

/// 圆角图标底座
class IconBadge : public QWidget
{
public:
    IconBadge(const QString &iconName, const QColor &tint, int size, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_iconName(iconName)
        , m_tint(tint)
        , m_size(size)
    {
        setFixedSize(size, size);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(box, m_size * 0.30, m_size * 0.30);

        QLinearGradient gradient(box.topLeft(), box.bottomRight());
        gradient.setColorAt(0.0, Theme::withAlpha(m_tint, 0.26));
        gradient.setColorAt(1.0, Theme::withAlpha(m_tint, 0.10));
        painter.fillPath(path, gradient);
        painter.setPen(QPen(Theme::withAlpha(m_tint, 0.28), 1.0));
        painter.drawPath(path);

        const QPixmap pixmap = icons::pixmap(m_iconName, m_tint, qRound(m_size * 0.50));
        if (!pixmap.isNull()) {
            const QSize logical = pixmap.deviceIndependentSize().toSize();
            painter.drawPixmap(QPoint((width() - logical.width()) / 2,
                                      (height() - logical.height()) / 2),
                               pixmap);
        }
    }

private:
    QString m_iconName;
    QColor m_tint;
    int m_size = 40;
};

QString formatSize(qint64 bytes)
{
    if (bytes <= 0)
        return QString();
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(qMax<qint64>(1, bytes / 1024));
    return QStringLiteral("%1 MB").arg(QString::number(double(bytes) / 1024.0 / 1024.0, 'f', 1));
}

} // namespace

SettingsPage::SettingsPage(QWidget *parent)
    : QWidget(parent)
    , m_updater(new UpdateService(this))
{
    build();

    connect(m_updater, &UpdateService::checkStarted, this, [this]() {
        applyState(State::Checking);
    });
    connect(m_updater, &UpdateService::checkFinished, this, &SettingsPage::handleCheckFinished);

    connect(m_updater, &UpdateService::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (total <= 0)
            return;
        const qreal ratio = qreal(received) / qreal(total);
        if (m_progress)
            m_progress->setValue(ratio);
        m_updateState->setText(QStringLiteral("正在下载… %1%").arg(int(ratio * 100.0)));
    });

    connect(m_updater, &UpdateService::downloadFinished, this,
            [this](const QString &filePath) { installUpdate(filePath); });

    connect(m_updater, &UpdateService::downloadFailed, this, [this](const QString &reason) {
        applyState(State::Failed, reason);
    });

    connect(&Theme::instance(), &Theme::changed, this, &SettingsPage::refreshTheme);
    refreshTheme();

    // 调试/自动化：启动即检查一次更新
    const QStringList arguments = QCoreApplication::arguments();
    if (arguments.contains(QStringLiteral("--check-update"))
        || arguments.contains(QStringLiteral("--auto-install"))) {
        QTimer::singleShot(400, this, [this]() { m_updater->checkForUpdates(); });
    }
}

void SettingsPage::build()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->viewport()->setAutoFillBackground(false);
    root->addWidget(scroll);

    auto *content = new QWidget(scroll);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(metrics.pagePadding, 6, metrics.pagePadding + 4, 26);
    layout->setSpacing(14);
    scroll->setWidget(content);

    // ---------------------------------------------------------------- 更新
    auto *updateCard = new GlassCard(content);
    updateCard->setRadius(20);
    updateCard->setContentMargins(QMargins(24, 20, 24, 20));
    updateCard->setSpacing(13);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(13);
    header->addWidget(new IconBadge(QStringLiteral("refresh"),
                                    Theme::instance().palette().accent, 40, updateCard),
                      0, Qt::AlignVCenter);

    auto *headerText = new QVBoxLayout;
    headerText->setContentsMargins(0, 0, 0, 0);
    headerText->setSpacing(2);

    auto *title = new QLabel(QStringLiteral("在线更新"), updateCard);
    title->setFont(uiFont(15, QFont::Bold));
    headerText->addWidget(title);

    m_versionValue = new QLabel(
        QStringLiteral("当前版本 %1").arg(UpdateService::currentVersion()), updateCard);
    m_versionValue->setFont(uiFont(12));
    headerText->addWidget(m_versionValue);

    header->addLayout(headerText, 1);
    updateCard->body()->addLayout(header);

    m_updateState = new QLabel(updateCard);
    m_updateState->setFont(uiFont(12));
    m_updateState->setWordWrap(true);
    updateCard->body()->addWidget(m_updateState);

    m_updateNotes = new QLabel(updateCard);
    m_updateNotes->setFont(uiFont(11));
    m_updateNotes->setWordWrap(true);
    m_updateNotes->setVisible(false);
    updateCard->body()->addWidget(m_updateNotes);

    m_progress = new ThinProgressBar(updateCard);
    m_progress->setVisible(false);
    updateCard->body()->addWidget(m_progress);

    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(0, 0, 0, 0);
    actions->setSpacing(10);

    m_checkButton = new PillButton(QStringLiteral("检查更新"), QStringLiteral("refresh"), updateCard);
    m_checkButton->setVariant(PillButton::Variant::Primary);
    m_checkButton->setTextPixelSize(12);
    connect(m_checkButton, &QAbstractButton::clicked, this, [this]() {
        m_updater->checkForUpdates();
    });
    actions->addWidget(m_checkButton);

    m_installButton = new PillButton(QStringLiteral("下载并安装"), QStringLiteral("download"), updateCard);
    m_installButton->setVariant(PillButton::Variant::Soft);
    m_installButton->setTextPixelSize(12);
    m_installButton->setVisible(false);
    connect(m_installButton, &QAbstractButton::clicked, this, [this]() {
        if (m_state == State::Available) {
            applyState(State::Downloading);
            m_updater->download(m_info);
        }
    });
    actions->addWidget(m_installButton);
    actions->addStretch(1);

    updateCard->body()->addLayout(actions);
    layout->addWidget(updateCard);

    // ---------------------------------------------------------------- 外观
    auto *appearanceCard = new GlassCard(content);
    appearanceCard->setRadius(20);
    appearanceCard->setContentMargins(QMargins(24, 18, 24, 20));
    appearanceCard->setSpacing(12);

    auto *appearanceTitle = new QLabel(QStringLiteral("外观"), appearanceCard);
    appearanceTitle->setFont(uiFont(15, QFont::Bold));
    appearanceCard->body()->addWidget(appearanceTitle);

    auto *themeRow = new QHBoxLayout;
    themeRow->setContentsMargins(0, 0, 0, 0);
    themeRow->setSpacing(10);

    struct ThemeEntry {
        Theme::Mode mode;
        QString label;
        QString icon;
    };
    const ThemeEntry entries[] = {
        {Theme::Mode::Light, QStringLiteral("浅色"), QStringLiteral("sun")},
        {Theme::Mode::Dark, QStringLiteral("深色"), QStringLiteral("moon")},
        {Theme::Mode::System, QStringLiteral("跟随系统"), QStringLiteral("monitor")},
    };

    for (const ThemeEntry &entry : entries) {
        auto *button = new PillButton(entry.label, entry.icon, appearanceCard);
        button->setPill(false);
        button->setTextPixelSize(12);
        const Theme::Mode mode = entry.mode;
        connect(button, &QAbstractButton::clicked, this, [this, mode]() {
            Theme::instance().setMode(mode);
            refreshThemeButtons();
        });
        m_themeButtons.append(button);
        themeRow->addWidget(button);
    }
    themeRow->addStretch(1);
    appearanceCard->body()->addLayout(themeRow);
    layout->addWidget(appearanceCard);

    // ---------------------------------------------------------------- 关于
    auto *aboutCard = new GlassCard(content);
    aboutCard->setRadius(20);
    aboutCard->setContentMargins(QMargins(24, 20, 24, 22));
    aboutCard->setSpacing(12);

    auto *aboutHeader = new QHBoxLayout;
    aboutHeader->setContentsMargins(0, 0, 0, 0);
    aboutHeader->setSpacing(13);
    aboutHeader->addWidget(new IconBadge(QStringLiteral("logo"),
                                         Theme::instance().palette().accent, 44, aboutCard),
                           0, Qt::AlignVCenter);

    auto *aboutText = new QVBoxLayout;
    aboutText->setContentsMargins(0, 0, 0, 0);
    aboutText->setSpacing(2);
    auto *aboutName = new QLabel(QStringLiteral("DaSTo"), aboutCard);
    aboutName->setFont(uiFont(16, QFont::Bold));
    aboutText->addWidget(aboutName);
    auto *aboutTagline = new QLabel(QStringLiteral("一体化辅助工具箱"), aboutCard);
    aboutTagline->setFont(uiFont(12));
    aboutText->addWidget(aboutTagline);
    aboutHeader->addLayout(aboutText, 1);
    aboutCard->body()->addLayout(aboutHeader);

    auto addInfoRow = [aboutCard](const QString &key, QWidget *value) {
        auto *row = new QWidget(aboutCard);
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(8);
        auto *keyLabel = new QLabel(key, row);
        keyLabel->setFont(uiFont(12));
        keyLabel->setObjectName(QStringLiteral("infoKey"));
        line->addWidget(keyLabel);
        line->addStretch(1);
        line->addWidget(value);
        return row;
    };

    auto makeValue = [aboutCard](const QString &text) {
        auto *label = new QLabel(text, aboutCard);
        label->setFont(uiFont(12, QFont::Medium));
        label->setObjectName(QStringLiteral("infoValue"));
        return label;
    };

    aboutCard->body()->addWidget(
        addInfoRow(QStringLiteral("版本"), makeValue(UpdateService::currentVersion())));
    aboutCard->body()->addWidget(
        addInfoRow(QStringLiteral("界面"), makeValue(QStringLiteral("Qt %1").arg(QString::fromLatin1(qVersion())))));

    auto *repoLabel = makeValue(QString());
    repoLabel->setTextFormat(Qt::RichText);
    repoLabel->setText(QStringLiteral("<a href=\"%1\" style=\"text-decoration:none;\">%2</a>")
                           .arg(UpdateService::repositoryUrl(), UpdateService::repositorySlug()));
    repoLabel->setOpenExternalLinks(true);
    repoLabel->setObjectName(QStringLiteral("infoLink"));
    aboutCard->body()->addWidget(addInfoRow(QStringLiteral("仓库"), repoLabel));

    layout->addWidget(aboutCard);
    layout->addStretch(1);

    applyState(State::Idle);
    refreshTheme();
}

void SettingsPage::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();
    const bool dark = palette.window.lightness() < 128;

    const auto applyColor = [](QLabel *label, const QColor &color) {
        QPalette paletteOfLabel = label->palette();
        paletteOfLabel.setColor(QPalette::WindowText, color);
        label->setPalette(paletteOfLabel);
    };

    QList<QLabel *> all = findChildren<QLabel *>();
    for (QLabel *label : all) {
        const QString role = label->objectName();
        if (role == QLatin1String("infoKey"))
            applyColor(label, palette.textFaint);
        else if (role == QLatin1String("infoValue"))
            applyColor(label, palette.textMuted);
        else if (role == QLatin1String("infoLink"))
            label->setStyleSheet(QStringLiteral("a { color: %1; text-decoration: none; }")
                                     .arg(palette.accent.name(QColor::HexRgb)));
    }

    if (m_updateState) {
        const QColor color = m_state == State::Failed ? palette.danger
                             : m_state == State::Available ? palette.success
                                                           : palette.textMuted;
        applyColor(m_updateState, color);
    }

    if (m_updateNotes) {
        QPalette notesPalette = m_updateNotes->palette();
        notesPalette.setColor(QPalette::WindowText, palette.textFaint);
        m_updateNotes->setPalette(notesPalette);
    }

    refreshThemeButtons();
    Q_UNUSED(dark)
}

void SettingsPage::refreshThemeButtons()
{
    const Theme::Mode mode = Theme::instance().mode();
    for (PillButton *button : std::as_const(m_themeButtons)) {
        // 按钮顺序：浅色 / 深色 / 跟随系统
        const QString label = button->text();
        const bool active = (label == QStringLiteral("浅色") && mode == Theme::Mode::Light)
                            || (label == QStringLiteral("深色") && mode == Theme::Mode::Dark)
                            || (label == QStringLiteral("跟随系统") && mode == Theme::Mode::System);
        button->setVariant(active ? PillButton::Variant::Primary : PillButton::Variant::Ghost);
    }
}

void SettingsPage::applyState(State state, const QString &message)
{
    m_state = state;

    const bool showInstall = (state == State::Available || state == State::Downloading
                              || state == State::Ready);

    if (m_progress) {
        m_progress->setVisible(state == State::Downloading);
        if (state != State::Downloading)
            m_progress->setValue(0.0);
    }

    m_installButton->setVisible(showInstall);
    m_installButton->setEnabled(state == State::Available || state == State::Ready);
    m_installButton->setText(state == State::Downloading ? QStringLiteral("下载中…")
                                                         : QStringLiteral("下载并安装"));

    m_checkButton->setEnabled(state != State::Checking && state != State::Downloading);
    m_checkButton->setText(state == State::Checking ? QStringLiteral("正在检查…")
                                                    : (showInstall ? QStringLiteral("重新检查")
                                                                   : QStringLiteral("检查更新")));

    m_updateNotes->setVisible(false);

    switch (state) {
    case State::Idle:
        m_updateState->setText(QStringLiteral("点击「检查更新」获取最新版本"));
        break;
    case State::Checking:
        m_updateState->setText(QStringLiteral("正在检查更新…"));
        break;
    case State::UpToDate:
        m_updateState->setText(
            message.isEmpty()
                ? QStringLiteral("已是最新版本（%1）").arg(UpdateService::currentVersion())
                : message);
        break;
    case State::Available:
        m_updateState->setText(message);
        break;
    case State::Downloading:
        m_updateState->setText(QStringLiteral("正在下载… 0%"));
        break;
    case State::Ready:
        m_updateState->setText(QStringLiteral("下载完成，正在安装并重启…"));
        break;
    case State::Failed:
        m_updateState->setText(message.isEmpty() ? QStringLiteral("检查失败") : message);
        break;
    }

    refreshTheme();
}

void SettingsPage::handleCheckFinished(const UpdateInfo &info)
{
    m_info = info;

    if (!info.error.isEmpty() && !info.available) {
        applyState(State::Failed, info.error);
        return;
    }

    if (!info.available) {
        applyState(State::UpToDate);
        return;
    }

    QString message = QStringLiteral("发现新版本 %1").arg(info.version);
    const QString size = formatSize(info.downloadSize);
    if (!size.isEmpty())
        message += QStringLiteral("（%1）").arg(size);

    applyState(State::Available, message);

    if (!info.notes.isEmpty()) {
        QString notes = info.notes;
        if (notes.size() > 240)
            notes = notes.left(240) + QStringLiteral("…");
        m_updateNotes->setText(notes);
        m_updateNotes->setVisible(true);
    }

    // 自动化测试：自动走完下载 -> 安装
    if (QCoreApplication::arguments().contains(QStringLiteral("--auto-install"))) {
        QTimer::singleShot(400, this, [this]() {
            applyState(State::Downloading);
            m_updater->download(m_info);
        });
    }
}

void SettingsPage::installUpdate(const QString &filePath)
{
    QString source = filePath;

    const QString fileName = QFileInfo(source).fileName();
    const QString appPath = QCoreApplication::applicationFilePath();
    if (appPath.isEmpty()) {
        applyState(State::Failed, QStringLiteral("无法定位当前程序路径"));
        return;
    }

    // 安装包：静默安装后重启，交给安装器覆盖文件
    if (fileName.contains(QStringLiteral("setup"), Qt::CaseInsensitive)) {
        const QString scriptPath =
            QFileInfo(source).absolutePath() + QStringLiteral("/apply_update.bat");

        QFile script(scriptPath);
        if (!script.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            applyState(State::Failed, QStringLiteral("无法创建更新脚本"));
            return;
        }

        QTextStream stream(&script);
        stream.setEncoding(QStringConverter::Utf8);
        stream << "@echo off\r\n";
        stream << "timeout /t 2 /nobreak >nul\r\n";
        // 安装器需要管理员权限，用 runas 启动（会弹一次 UAC）
        stream << "powershell -NoProfile -WindowStyle Hidden -Command \"Start-Process -FilePath '"
               << QDir::toNativeSeparators(source)
               << "' -ArgumentList '/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART' -Verb RunAs -Wait\"\r\n";
        stream << "start \"\" \"" << QDir::toNativeSeparators(appPath) << "\"\r\n";
        stream << "del \"%~f0\"\r\n";
        script.close();

        applyState(State::Ready);

        QProcess::startDetached(QStringLiteral("cmd.exe"),
                                {QStringLiteral("/c"), QDir::toNativeSeparators(scriptPath)});

        // 不主动退出：安装器的 CloseApplications 会在开始时关闭本程序
        return;
    }

    // 压缩包先解压，再取里面的可执行文件
    if (source.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive)) {
        const QString unpackDir = QFileInfo(source).absolutePath() + QStringLiteral("/unpacked");
        QDir().mkpath(unpackDir);

        QProcess process;
        process.start(QStringLiteral("powershell.exe"),
                      {QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"),
                       QStringLiteral("Bypass"), QStringLiteral("-Command"),
                       QStringLiteral("Expand-Archive -LiteralPath '%1' -DestinationPath '%2' -Force")
                           .arg(source, unpackDir)});
        if (!process.waitForFinished(120000)) {
            applyState(State::Failed, QStringLiteral("解压更新包超时"));
            return;
        }

        const QStringList candidates =
            QDir(unpackDir).entryList({QStringLiteral("*.exe")}, QDir::Files);
        if (candidates.isEmpty()) {
            applyState(State::Failed, QStringLiteral("更新包里没有可执行文件"));
            return;
        }
        source = QDir(unpackDir).filePath(candidates.first());
    }

    const QString scriptPath = QFileInfo(source).absolutePath() + QStringLiteral("/apply_update.bat");
    const QString appName = QFileInfo(appPath).fileName();

    QFile script(scriptPath);
    if (!script.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        applyState(State::Failed, QStringLiteral("无法创建更新脚本"));
        return;
    }

    QTextStream stream(&script);
    stream.setEncoding(QStringConverter::Utf8);
    stream << "@echo off\r\n";
    stream << "timeout /t 2 /nobreak >nul\r\n";
    stream << ":waitloop\r\n";
    stream << "tasklist /FI \"IMAGENAME eq " << appName << "\" 2>nul | find /I \"" << appName
           << "\" >nul\r\n";
    stream << "if not errorlevel 1 (\r\n";
    stream << "  timeout /t 1 /nobreak >nul\r\n";
    stream << "  goto waitloop\r\n";
    stream << ")\r\n";
    stream << "copy /y \"" << QDir::toNativeSeparators(source) << "\" \""
           << QDir::toNativeSeparators(appPath) << "\" >nul\r\n";
    stream << "start \"\" \"" << QDir::toNativeSeparators(appPath) << "\"\r\n";
    stream << "del \"%~f0\"\r\n";
    script.close();

    applyState(State::Ready);

    QProcess::startDetached(QStringLiteral("cmd.exe"),
                            {QStringLiteral("/c"), QDir::toNativeSeparators(scriptPath)});

    // 关闭窗口，让脚本在进程退出后替换文件
    if (QWidget *top = window())
        top->close();
}

} // namespace dsto
