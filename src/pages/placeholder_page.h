#pragma once

#include <QWidget>

namespace dsto {

class Module;

/// 占位页：模块尚未实现时的统一落点，同时也是「新模块接入」的样板。
class PlaceholderPage : public QWidget
{
    Q_OBJECT

public:
    explicit PlaceholderPage(Module *module, QWidget *parent = nullptr);

signals:
    void backRequested();

private:
    Module *m_module = nullptr;
};

} // namespace dsto
