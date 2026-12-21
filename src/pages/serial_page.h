#pragma once

#include <QStringList>
#include <QVector>
#include <QWidget>

class QHBoxLayout;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSplitter;
class QStackedWidget;

namespace dsto {

class SerialPortPanel;

/// 串口助手：多标签串口 + 命令面板。
///
/// 每个标签都是一个自洽的 SerialPortPanel（端口、参数、收发、显示、搜索、保存），
/// 命令面板维护一份全局命令表（JSON 持久化），支持拖拽排序、双击发送、右键管理。
class SerialPage : public QWidget
{
    Q_OBJECT

public:
    explicit SerialPage(QWidget *parent = nullptr);
    ~SerialPage() override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct CommandEntry
    {
        QString command;
        QString label;
    };

    void build();
    QWidget *buildSerialTabBar();
    QWidget *buildMenuCard();
    QWidget *buildCommandPanel();

    void addSerialPanel();
    void removeSerialPanel(int index);
    void switchToSerialPanel(SerialPortPanel *panel);
    void updateSerialTab(SerialPortPanel *panel);
    SerialPortPanel *currentSerialPanel() const;

    void toggleCommandPanel();
    void applyHighlight(bool enabled);
    void showAutoReplyPanel();

    void loadCommands();
    void saveCommands();
    void rebuildCommandList();
    void updateTabStyles();
    void refreshTheme();
    void addCommandFromInput();
    void sendCommandAt(int index);
    void editCommandAt(int index);
    void removeCommandAt(int index);
    void moveCommand(int index, int delta);
    void showCommandMenu(const QPoint &pos);

    QSplitter *m_splitter = nullptr;
    QStackedWidget *m_serialStack = nullptr;
    QHBoxLayout *m_tabLayout = nullptr;
    QPushButton *m_addTabButton = nullptr;
    QVector<SerialPortPanel *> m_serialPanels;
    QVector<QWidget *> m_tabCards;
    QVector<QPushButton *> m_tabMainButtons;
    QVector<QPushButton *> m_tabCloseButtons;
    int m_nextSlot = 1;

    QWidget *m_commandPanel = nullptr;
    QListWidget *m_commandList = nullptr;
    QLineEdit *m_commandInput = nullptr;
    QPushButton *m_commandButton = nullptr;
    QPushButton *m_autoReplyButton = nullptr;
    QPushButton *m_highlightButton = nullptr;
    class PillButton *m_sendCommandButton = nullptr;
    QVector<CommandEntry> m_commands;

    bool m_highlight = false;
    QStringList m_autoReplyRules;
};

} // namespace dsto
