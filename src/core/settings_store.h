#pragma once

#include <QByteArray>
#include <QObject>
#include <QSettings>
#include <QString>

namespace dsto {

/// 全局配置读写。所有持久化键集中经由这里，避免散落各处。
class SettingsStore : public QObject
{
    Q_OBJECT

public:
    static SettingsStore &instance();

    QString string(const QString &key, const QString &fallback = QString()) const;
    int integer(const QString &key, int fallback = 0) const;
    bool boolean(const QString &key, bool fallback = false) const;
    QByteArray bytes(const QString &key) const;

    void setString(const QString &key, const QString &value);
    void setInt(const QString &key, int value);
    void setBool(const QString &key, bool value);
    void setBytes(const QString &key, const QByteArray &value);

    void sync();

signals:
    void valueChanged(const QString &key);

private:
    SettingsStore();

    QSettings m_settings;
};

} // namespace dsto
