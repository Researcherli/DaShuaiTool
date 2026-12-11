#include "settings_store.h"

namespace dsto {

SettingsStore::SettingsStore()
    : m_settings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("DaSTo"),
                 QStringLiteral("DaSTo"))
{
}

SettingsStore &SettingsStore::instance()
{
    static SettingsStore store;
    return store;
}

QString SettingsStore::string(const QString &key, const QString &fallback) const
{
    return m_settings.value(key, fallback).toString();
}

int SettingsStore::integer(const QString &key, int fallback) const
{
    return m_settings.value(key, fallback).toInt();
}

bool SettingsStore::boolean(const QString &key, bool fallback) const
{
    return m_settings.value(key, fallback).toBool();
}

QByteArray SettingsStore::bytes(const QString &key) const
{
    return m_settings.value(key).toByteArray();
}

void SettingsStore::setString(const QString &key, const QString &value)
{
    m_settings.setValue(key, value);
    m_settings.sync();
    emit valueChanged(key);
}

void SettingsStore::setInt(const QString &key, int value)
{
    m_settings.setValue(key, value);
    m_settings.sync();
    emit valueChanged(key);
}

void SettingsStore::setBool(const QString &key, bool value)
{
    m_settings.setValue(key, value);
    m_settings.sync();
    emit valueChanged(key);
}

void SettingsStore::setBytes(const QString &key, const QByteArray &value)
{
    m_settings.setValue(key, value);
    m_settings.sync();
    emit valueChanged(key);
}

void SettingsStore::sync()
{
    m_settings.sync();
}

} // namespace dsto
