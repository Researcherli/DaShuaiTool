#pragma once

#include <QWidget>

namespace dsto {

/// 启动画面：在字体系统初始化完成前先给用户一个反馈。
/// 只画图形和 logo，不依赖任何字体，因此能在进程启动后立刻显示。
class Splash : public QWidget
{
    Q_OBJECT

public:
    explicit Splash();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QPixmap m_logo;
};

} // namespace dsto
