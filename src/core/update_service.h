#pragma once

#include <QObject>
#include <QString>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;

namespace dsto {

/// 一次版本检查的结果
struct UpdateInfo
{
    bool checked = false;    ///< 请求是否顺利完成（不代表有新版本）
    bool available = false;  ///< 远端版本是否高于当前版本
    QString version;         ///< 远端版本号，例如 0.2.0
    QString notes;           ///< 更新说明（Release body）
    QString pageUrl;         ///< 发布页面
    QString downloadUrl;     ///< 更新包下载地址
    QString fileName;        ///< 更新包文件名
    qint64 downloadSize = 0; ///< 更新包大小（字节）
    QString error;           ///< 失败原因，正常时为空
};

/// 在线更新：从 GitHub Release 检查版本、下载更新包。
/// 安装动作由调用方负责（替换正在运行的可执行文件需要退出后执行）。
class UpdateService : public QObject
{
    Q_OBJECT

public:
    explicit UpdateService(QObject *parent = nullptr);

    void checkForUpdates();
    void download(const UpdateInfo &info);

    bool isDownloading() const { return m_downloadReply != nullptr; }

    static QString currentVersion();
    static QString repositorySlug();
    static QString repositoryUrl();

signals:
    void checkStarted();
    void checkFinished(const UpdateInfo &info);
    void downloadProgress(qint64 received, qint64 total);
    void downloadFinished(const QString &filePath);
    void downloadFailed(const QString &reason);

private:
    void handleCheckReply(QNetworkReply *reply);
    /// API 被限流时改走 Atom feed（无需认证、不限流）
    void fetchViaFeed();
    void handleFeedReply(QNetworkReply *reply);

    QNetworkAccessManager *m_network = nullptr;
    QNetworkReply *m_checkReply = nullptr;
    QNetworkReply *m_downloadReply = nullptr;
    QFile *m_downloadFile = nullptr;
    QString m_downloadPath;
};

} // namespace dsto
