#pragma once

#include "core/module.h"

namespace dsto {

/// Markdown 预览：左侧编辑、右侧实时渲染，可导出 HTML。
class MarkdownModule : public Module
{
public:
    QString id() const override { return QStringLiteral("markdown"); }
    QString title() const override { return QStringLiteral("Markdown"); }
    QString description() const override
    {
        return QStringLiteral("左边写 Markdown，右边实时预览，随时导出干净的 HTML。");
    }
    QString iconName() const override { return QStringLiteral("file-text"); }
    int order() const override { return 80; }
    QColor tint() const override { return QColor(0x22, 0xA5, 0x5E); }
    bool available() const override { return true; }

    QWidget *createPage(QWidget *parent) override;
};

} // namespace dsto
