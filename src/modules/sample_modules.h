#pragma once

namespace dsto {

/// 注册一组占位模块，用来验证「新增模块 → 侧边栏 / 主页 / 路由自动出现」的完整链路。
/// 正式开发时把这些替换成真实模块即可。
void registerSampleModules();

} // namespace dsto
