#include "file_association.h"

#include <QCoreApplication>
#include <QSettings>

#include <windows.h>
#include <shlobj.h>

namespace dsto {
namespace md_assoc {
namespace {

const QString kProgId = QStringLiteral("DaSTo.md");

QString openCommand()
{
    return QStringLiteral("\"%1\" \"%2\"")
        .arg(QCoreApplication::applicationFilePath(), QStringLiteral("%1"));
}

QSettings &classes()
{
    static QSettings settings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes"),
                              QSettings::NativeFormat);
    return settings;
}

void notifyShell()
{
    ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

} // namespace

bool isRegistered()
{
    return classes()
               .value(kProgId + QStringLiteral("/shell/open/command/Default"))
               .toString()
        == openCommand();
}

bool registerAsDefault()
{
    QSettings &s = classes();
    s.setValue(kProgId + QStringLiteral("/Default"), QStringLiteral("Markdown 文档"));
    s.setValue(kProgId + QStringLiteral("/shell/open/command/Default"), openCommand());
    s.setValue(QStringLiteral(".md/Default"), kProgId);
    s.setValue(QStringLiteral(".md/OpenWithProgids/") + kProgId, QString());
    s.setValue(QStringLiteral(".markdown/Default"), kProgId);
    s.setValue(QStringLiteral(".markdown/OpenWithProgids/") + kProgId, QString());
    s.sync();
    notifyShell();
    return s.status() == QSettings::NoError;
}

bool unregister()
{
    QSettings &s = classes();
    if (s.value(QStringLiteral(".md/Default")).toString() == kProgId)
        s.remove(QStringLiteral(".md/Default"));
    if (s.value(QStringLiteral(".markdown/Default")).toString() == kProgId)
        s.remove(QStringLiteral(".markdown/Default"));
    s.remove(QStringLiteral(".md/OpenWithProgids/") + kProgId);
    s.remove(QStringLiteral(".markdown/OpenWithProgids/") + kProgId);
    s.remove(kProgId);
    s.sync();
    notifyShell();
    return s.status() == QSettings::NoError;
}

} // namespace md_assoc
} // namespace dsto
