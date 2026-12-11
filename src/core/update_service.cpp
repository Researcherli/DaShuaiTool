#include "update_service.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <QVersionNumber>
#include <QXmlStreamReader>

namespace dsto {
namespace {

const QString kRepoSlug = QStringLiteral("Researcherli/DaShuaiTool");
const QString kLatestApi = QStringLiteral("https://api.github.com/repos/%1/releases/latest");
const QString kFeedUrl = QStringLiteral("https://github.com/%1/releases.atom");
const QString kUserAgent = QStringLiteral("DaSTo-Updater/1.0");

QString stripLeadingV(const QString &text)
{
    QString out = text.trimmed();
    if (out.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
        out.remove(0, 1);
    return out;
}

bool looksLikeAsset(const QString &name, const QString &suffix)
{
    return name.endsWith(suffix, Qt::CaseInsensitive);
}

/// 默认走 GitHub 官方 API；设置 DSTO_UPDATE_API 可指向自建更新服务
/// 把 GitHub 返回的 Markdown / HTML 说明整理成适合展示的富文本
QString simplifyNotes(const QString &raw)
{
    if (raw.trimmed().isEmpty())
        return QString();

    QString text = raw;

    // Atom feed 的说明是转义后的 HTML，先去掉标签
    text.remove(QRegularExpression(QStringLiteral("<[^>]*>")));
    text.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    text.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    text.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    text.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    text.replace(QStringLiteral("&nbsp;"), QStringLiteral(" "));
    text.replace(QStringLiteral("&amp;"), QStringLiteral("&"));

    QStringList lines;
    const QStringList rawLines = text.split(QLatin1Char('\n'));
    for (const QString &rawLine : rawLines) {
        QString line = rawLine.trimmed();
        if (line.isEmpty())
            continue;

        // 链接 [文字](地址) 只留文字
        line.replace(QRegularExpression(QStringLiteral("\\[([^\\]]*)\\]\\([^)]*\\)")),
                     QStringLiteral("\\1"));

        if (line.startsWith(QLatin1Char('#'))) {
            const QString title = line.mid(line.lastIndexOf(QLatin1Char('#')) + 1).trimmed();
            if (!title.isEmpty()) {
                lines << QStringLiteral(
                             "<p style=\"margin-top:9px; margin-bottom:1px;\"><b>%1</b></p>")
                             .arg(title.toHtmlEscaped());
            }
            continue;
        }

        if (line.startsWith(QStringLiteral("- ")) || line.startsWith(QStringLiteral("* "))
            || line.startsWith(QStringLiteral("+ "))) {
            QString item = line.mid(2);
            // 列表项里的加粗、行内代码标记去掉，保留文字
            item.remove(QRegularExpression(QStringLiteral("\\*{1,2}")));
            item.remove(QLatin1Char('`'));
            lines << QStringLiteral(
                         "<p style=\"margin:0 0 0 2px;\">· %1</p>").arg(item.trimmed().toHtmlEscaped());
            continue;
        }

        if (line.startsWith(QStringLiteral(">"))) {
            line = line.mid(1).trimmed();
        }

        line.remove(QRegularExpression(QStringLiteral("\\*{1,2}")));
        line.remove(QLatin1Char('`'));
        lines << QStringLiteral("<p style=\"margin:0;\">%1</p>").arg(line.toHtmlEscaped());

        if (lines.size() >= 18)
            break;
    }

    return lines.join(QLatin1Char('\n'));
}

QString updateEndpoint()
{
    const QByteArray custom = qgetenv("DSTO_UPDATE_API");
    if (!custom.isEmpty())
        return QString::fromUtf8(custom);
    return kLatestApi.arg(kRepoSlug);
}

} // namespace

UpdateService::UpdateService(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

QString UpdateService::currentVersion()
{
    return QStringLiteral(DSTO_VERSION);
}

QString UpdateService::repositorySlug()
{
    return kRepoSlug;
}

QString UpdateService::repositoryUrl()
{
    return QStringLiteral("https://github.com/") + kRepoSlug;
}

void UpdateService::checkForUpdates()
{
    if (m_checkReply) {
        m_checkReply->abort();
        m_checkReply->deleteLater();
        m_checkReply = nullptr;
    }

    emit checkStarted();

    QNetworkRequest request{QUrl(updateEndpoint())};
    request.setHeader(QNetworkRequest::UserAgentHeader, kUserAgent);
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    m_checkReply = m_network->get(request);

    connect(m_checkReply, &QNetworkReply::finished, this, [this]() {
        QNetworkReply *reply = m_checkReply;
        m_checkReply = nullptr;
        if (reply)
            handleCheckReply(reply);
    });
}

void UpdateService::handleCheckReply(QNetworkReply *reply)
{
    reply->deleteLater();

    UpdateInfo info;
    info.checked = true;

    // 仓库还没有发布版本时 GitHub 返回 404，这不是错误
    if (reply->error() == QNetworkReply::ContentNotFoundError) {
        info.error = QStringLiteral("仓库还没有发布版本");
        emit checkFinished(info);
        return;
    }

    // 未认证的 GitHub API 有频率限制，超限时改走 Atom feed
    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (statusCode == 403) {
        fetchViaFeed();
        return;
    }

    if (reply->error() != QNetworkReply::NoError) {
        info.error = QStringLiteral("网络请求失败：%1").arg(reply->errorString());
        emit checkFinished(info);
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(reply->readAll());
    if (!document.isObject()) {
        info.error = QStringLiteral("返回内容无法解析");
        emit checkFinished(info);
        return;
    }

    const QJsonObject root = document.object();
    const QString tag = root.value(QStringLiteral("tag_name")).toString();
    if (tag.isEmpty()) {
        info.error = QStringLiteral("发布信息缺少版本号");
        emit checkFinished(info);
        return;
    }

    info.version = stripLeadingV(tag);
    info.notes = simplifyNotes(root.value(QStringLiteral("body")).toString());
    info.pageUrl = root.value(QStringLiteral("html_url")).toString();

    const QVersionNumber remote = QVersionNumber::fromString(info.version);
    const QVersionNumber local = QVersionNumber::fromString(currentVersion());
    if (!remote.isNull() && !local.isNull() && remote <= local) {
        info.available = false;
        emit checkFinished(info);
        return;
    }

    // 优先安装包，其次独立可执行文件，最后压缩包
    const QJsonArray assets = root.value(QStringLiteral("assets")).toArray();
    QJsonObject picked;
    for (const QJsonValue &value : assets) {
        const QJsonObject asset = value.toObject();
        if (looksLikeAsset(asset.value(QStringLiteral("name")).toString(),
                           QStringLiteral("-setup.exe"))) {
            picked = asset;
            break;
        }
    }
    if (picked.isEmpty()) {
        for (const QJsonValue &value : assets) {
            const QJsonObject asset = value.toObject();
            if (looksLikeAsset(asset.value(QStringLiteral("name")).toString(),
                               QStringLiteral(".exe"))) {
                picked = asset;
                break;
            }
        }
    }
    if (picked.isEmpty()) {
        for (const QJsonValue &value : assets) {
            const QJsonObject asset = value.toObject();
            if (looksLikeAsset(asset.value(QStringLiteral("name")).toString(),
                               QStringLiteral(".zip"))) {
                picked = asset;
                break;
            }
        }
    }

    if (picked.isEmpty()) {
        info.error = QStringLiteral("该版本没有可下载的更新包");
        emit checkFinished(info);
        return;
    }

    info.available = true;
    info.fileName = picked.value(QStringLiteral("name")).toString();
    info.downloadUrl = picked.value(QStringLiteral("browser_download_url")).toString();
    info.downloadSize = static_cast<qint64>(picked.value(QStringLiteral("size")).toDouble());

    emit checkFinished(info);
}

void UpdateService::fetchViaFeed()
{
    if (m_checkReply) {
        m_checkReply->abort();
        m_checkReply->deleteLater();
        m_checkReply = nullptr;
    }

    QNetworkRequest request{QUrl(kFeedUrl.arg(kRepoSlug))};
    request.setHeader(QNetworkRequest::UserAgentHeader, kUserAgent);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    m_checkReply = m_network->get(request);
    connect(m_checkReply, &QNetworkReply::finished, this, [this]() {
        QNetworkReply *reply = m_checkReply;
        m_checkReply = nullptr;
        if (reply)
            handleFeedReply(reply);
    });
}

void UpdateService::handleFeedReply(QNetworkReply *reply)
{
    reply->deleteLater();

    UpdateInfo info;
    info.checked = true;

    if (reply->error() != QNetworkReply::NoError) {
        info.error = QStringLiteral("网络请求失败：%1").arg(reply->errorString());
        emit checkFinished(info);
        return;
    }

    QXmlStreamReader xml(reply->readAll());
    QString tag;
    QString content;
    bool inEntry = false;

    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            if (xml.name() == QLatin1String("entry")) {
                inEntry = true;
            } else if (inEntry && xml.name() == QLatin1String("title")) {
                tag = xml.readElementText();
            } else if (inEntry && xml.name() == QLatin1String("content")) {
                content = xml.readElementText();
            }
        } else if (xml.isEndElement() && xml.name() == QLatin1String("entry")) {
            break; // 只要最新的一条
        }
    }

    if (tag.isEmpty()) {
        info.error = QStringLiteral("无法解析发布信息");
        emit checkFinished(info);
        return;
    }

    const QString version = stripLeadingV(tag);
    info.version = version;
    info.pageUrl = QStringLiteral("https://github.com/%1/releases/tag/%2").arg(kRepoSlug, tag);
    info.notes = simplifyNotes(content);

    const QVersionNumber remote = QVersionNumber::fromString(version);
    const QVersionNumber local = QVersionNumber::fromString(currentVersion());
    if (!remote.isNull() && !local.isNull() && remote <= local) {
        info.available = false;
        emit checkFinished(info);
        return;
    }

    // 资产名遵循发布脚本的固定规则，可直接拼出下载地址
    info.fileName = QStringLiteral("DaSTo-%1-setup.exe").arg(version);
    info.downloadUrl = QStringLiteral("https://github.com/%1/releases/download/%2/%3")
                           .arg(kRepoSlug, tag, info.fileName);
    info.available = true;

    emit checkFinished(info);
}

void UpdateService::download(const UpdateInfo &info)
{
    if (m_downloadReply)
        return;

    if (info.downloadUrl.isEmpty()) {
        emit downloadFailed(QStringLiteral("下载地址为空"));
        return;
    }

    // 依次尝试系统临时目录、应用数据目录、程序目录，选第一个真正可写的
    QStringList candidates;
    const QString tempBase = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (!tempBase.isEmpty())
        candidates << QDir(tempBase).filePath(QStringLiteral("DaSToUpdate"));
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!appData.isEmpty())
        candidates << QDir(appData).filePath(QStringLiteral("updates"));
    candidates << QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("updates"));

    QString directory;
    for (const QString &candidate : candidates) {
        if (!QDir().mkpath(candidate))
            continue;
        QFile probe(QDir(candidate).filePath(QStringLiteral(".probe")));
        if (probe.open(QIODevice::WriteOnly)) {
            probe.close();
            probe.remove();
            directory = candidate;
            break;
        }
    }

    if (directory.isEmpty()) {
        emit downloadFailed(QStringLiteral("找不到可写的更新目录"));
        return;
    }

    m_downloadPath = QDir(directory).filePath(info.fileName.isEmpty()
                                                 ? QStringLiteral("DaSTo-update.exe")
                                                 : info.fileName);

    m_downloadFile = new QFile(m_downloadPath, this);
    if (!m_downloadFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete m_downloadFile;
        m_downloadFile = nullptr;
        emit downloadFailed(QStringLiteral("无法写入更新文件：%1")
                                .arg(QDir::toNativeSeparators(m_downloadPath)));
        return;
    }

    QNetworkRequest request{QUrl(info.downloadUrl)};
    request.setHeader(QNetworkRequest::UserAgentHeader, kUserAgent);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);

    m_downloadReply = m_network->get(request);

    connect(m_downloadReply, &QNetworkReply::readyRead, this, [this]() {
        if (m_downloadReply && m_downloadFile)
            m_downloadFile->write(m_downloadReply->readAll());
    });

    connect(m_downloadReply, &QNetworkReply::downloadProgress, this,
            [this](qint64 received, qint64 total) { emit downloadProgress(received, total); });

    connect(m_downloadReply, &QNetworkReply::finished, this, [this]() {
        QNetworkReply *reply = m_downloadReply;
        m_downloadReply = nullptr;

        if (!reply)
            return;

        if (m_downloadFile) {
            m_downloadFile->write(reply->readAll());
            m_downloadFile->close();
            m_downloadFile->deleteLater();
            m_downloadFile = nullptr;
        }

        if (reply->error() != QNetworkReply::NoError) {
            QFile::remove(m_downloadPath);
            emit downloadFailed(QStringLiteral("下载失败：%1").arg(reply->errorString()));
        } else {
            emit downloadFinished(m_downloadPath);
        }

        reply->deleteLater();
    });
}

} // namespace dsto
