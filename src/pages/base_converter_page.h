#pragma once

#include <QPair>
#include <QVector>
#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QSpinBox;

namespace dsto {

class BitGrid;

/// 进制与位域计算器：进制互转、位编辑器、位域提取、位运算与字节序。
class BaseConverterPage : public QWidget
{
    Q_OBJECT

public:
    explicit BaseConverterPage(QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    enum class Role { Text, Muted, Faint, Accent };

    void build();
    QWidget *buildValueCard(QWidget *parent);
    QWidget *buildBitCard(QWidget *parent);
    QWidget *buildOpCard(QWidget *parent);
    QWidget *buildFieldCard(QWidget *parent);

    QLabel *makeLabel(const QString &text, int pixelSize, QFont::Weight weight, Role role,
                      QWidget *parent);
    QLineEdit *makeLineEdit(const QString &placeholder, QWidget *parent);
    void applyInputStyle();

    void setValue(quint64 value, bool syncInput = true);
    void parseInput();
    void refreshAll();
    void refreshTheme();

    QString hexText(quint64 value) const;
    QString binText(quint64 value) const;
    quint64 mask() const;

    quint64 m_value = 0;
    int m_width = 32;
    bool m_updating = false;

    QLineEdit *m_input = nullptr;
    QComboBox *m_widthCombo = nullptr;
    QLabel *m_hexValue = nullptr;
    QLabel *m_decValue = nullptr;
    QLabel *m_octValue = nullptr;
    QLabel *m_binValue = nullptr;

    BitGrid *m_grid = nullptr;

    QLineEdit *m_opA = nullptr;
    QComboBox *m_opType = nullptr;
    QLineEdit *m_opB = nullptr;
    QLabel *m_opResult = nullptr;

    QSpinBox *m_fieldStart = nullptr;
    QSpinBox *m_fieldLength = nullptr;
    QLabel *m_fieldValue = nullptr;

    QVector<QPair<QLabel *, Role>> m_labels;
};

} // namespace dsto
