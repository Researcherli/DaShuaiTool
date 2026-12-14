#pragma once

namespace dsto {
namespace md_assoc {

/// 当前用户下 DaSTo 是否已登记为 .md / .markdown 的打开程序
bool isRegistered();

/// 把 DaSTo 写进 HKCU 的文件关联（ProgID + 打开命令 + OpenWithProgids）
bool registerAsDefault();

/// 撤销上面写入的关联
bool unregister();

} // namespace md_assoc
} // namespace dsto
