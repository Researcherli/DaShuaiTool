#include "base_converter_page.h"

#include "app/icons.h"
#include "app/theme.h"
#include "ui/widgets/bit_grid.h"
#include "ui/widgets/chevron_combo_box.h"
#include "ui/widgets/glass_card.h"
#include "ui/widgets/icon_button.h"
#include "ui/widgets/pill_button.h"

#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <cstring>

#include <algorithm>

namespace dsto {
namespace {

const QString kInputStyle = QStringLiteral(
    "QLineEdit { background-color: %1; border: 1px solid %2; border-radius: 10px;"
    " padding: 8px 12px; color: %3; selection-background-color: %4; }"
    "QLineEdit:focus { border-color: %5; }");

const QString kComboStyle = QStringLiteral(
    "QComboBox { background-color: %1; border: 1px solid %2; border-radius: 10px;"
    " padding: 7px 28px 7px 12px; color: %3; min-width: 64px; }"
    "QComboBox:hover { border-color: %4; }"
    "QComboBox:focus { border-color: %4; }"
    "QComboBox::drop-down { border: none; width: 24px; }"
    "QComboBox QAbstractItemView { background-color: %5; border: 1px solid %2; outline: none;"
    " padding: 4px; }"
    "QComboBox QAbstractItemView::item { padding: 6px 10px; border-radius: 6px; color: %3; }"
    "QComboBox QAbstractItemView::item:selected { background-color: %6; }");

const QString kSpinStyle = QStringLiteral(
    "QSpinBox { background-color: %1; border: 1px solid %2; border-radius: 10px;"
    " padding: 6px 10px; color: %3; min-width: 56px; }"
    "QSpinBox:focus { border-color: %4; }"
    "QSpinBox::up-button, QSpinBox::down-button { width: 0; height: 0; border: none; }"
    "QSpinBox::up-arrow, QSpinBox::down-arrow { image: none; }");

bool parseUnsignedNumber(const QString &raw, quint64 *out)
{
    QString text = raw.trimmed();
    text.remove(QLatin1Char(' '));
    text.remove(QLatin1Char('_'));
    if (text.isEmpty())
        return false;

    bool ok = false;
    quint64 value = 0;
    if (text.startsWith(QStringLiteral("0b"), Qt::CaseInsensitive)) {
        value = text.mid(2).toULongLong(&ok, 2);
    } else if (text.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive)) {
        value = text.mid(2).toULongLong(&ok, 16);
    } else if (text.startsWith(QStringLiteral("0o"), Qt::CaseInsensitive)) {
        value = text.mid(2).toULongLong(&ok, 8);
    } else {
        value = text.toULongLong(&ok, 10);
        if (!ok)
            value = text.toULongLong(&ok, 16);
    }
    if (!ok)
        return false;
    if (out)
        *out = value;
    return true;
}

} // namespace

BaseConverterPage::BaseConverterPage(QWidget *parent)
    : QWidget(parent)
{
    build();
    setValue(0x1A2B3C4DULL);
    refreshTheme();

    // 调试参数：--bits=64 --value=0x... 可直接指定初始状态
    for (const QString &argument : QCoreApplication::arguments()) {
        if (argument.startsWith(QStringLiteral("--bits="))) {
            const int bits = argument.mid(7).toInt();
            const int index = m_widthCombo ? m_widthCombo->findData(bits) : -1;
            if (index >= 0)
                m_widthCombo->setCurrentIndex(index);
        } else if (argument.startsWith(QStringLiteral("--value="))) {
            if (m_input)
                m_input->setText(argument.mid(8));
        }
    }

    connect(&Theme::instance(), &Theme::changed, this, &BaseConverterPage::refreshTheme);
}

void BaseConverterPage::build()
{
    const Metrics &metrics = Theme::instance().metrics();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    scroll->viewport()->setAutoFillBackground(false);
    root->addWidget(scroll);

    auto *content = new QWidget(scroll);
    m_contentLayout = new QVBoxLayout(content);
    m_contentLayout->setContentsMargins(metrics.pagePadding, 14, metrics.pagePadding, 26);
    m_contentLayout->setSpacing(14);
    scroll->setWidget(content);

    m_valueCard = buildValueCard(content);
    m_bitCard = buildBitCard(content);
    m_opCard = buildOpCard(content);
    m_fieldCard = buildFieldCard(content);
    m_byteCard = buildByteCard(content);
    m_floatCard = buildFloatCard(content);

    rebuildColumns();
}

void BaseConverterPage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    rebuildColumns();
}

void BaseConverterPage::rebuildColumns()
{
    if (!m_contentLayout || !m_valueCard)
        return;

    const bool wide = width() >= 1180;
    if (wide == m_wideLayout && m_contentLayout->count() > 0)
        return;
    m_wideLayout = wide;

    while (QLayoutItem *item = m_contentLayout->takeAt(0)) {
        if (QLayout *child = item->layout()) {
            while (QLayoutItem *sub = child->takeAt(0))
                delete sub;
            if (child != item)
                delete child;
        }
        delete item;
    }

    if (wide) {
        m_valueCard->setMinimumHeight(260);
        m_bitCard->setMinimumHeight(260);
        for (QWidget *card : {m_opCard, m_fieldCard, m_byteCard, m_floatCard})
            card->setMinimumHeight(150);

        auto *topRow = new QHBoxLayout;
        topRow->setContentsMargins(0, 0, 0, 0);
        topRow->setSpacing(14);
        topRow->addWidget(m_valueCard, 3);
        topRow->addWidget(m_bitCard, 2);

        auto *bottomRow = new QHBoxLayout;
        bottomRow->setContentsMargins(0, 0, 0, 0);
        bottomRow->setSpacing(14);
        bottomRow->addWidget(m_opCard, 1);
        bottomRow->addWidget(m_fieldCard, 1);

        auto *extraRow = new QHBoxLayout;
        extraRow->setContentsMargins(0, 0, 0, 0);
        extraRow->setSpacing(14);
        extraRow->addWidget(m_byteCard, 1);
        extraRow->addWidget(m_floatCard, 1);

        m_contentLayout->addLayout(topRow, 2);
        m_contentLayout->addLayout(bottomRow, 1);
        m_contentLayout->addLayout(extraRow, 1);
    } else {
        // 窄屏：单列堆叠，卡片按内容高度，避免大块留白
        m_valueCard->setMinimumHeight(0);
        m_bitCard->setMinimumHeight(0);
        for (QWidget *card : {m_opCard, m_fieldCard, m_byteCard, m_floatCard})
            card->setMinimumHeight(0);

        for (QWidget *card : {m_valueCard, m_bitCard, m_opCard, m_fieldCard, m_byteCard,
                              m_floatCard})
            m_contentLayout->addWidget(card);
        m_contentLayout->addStretch(1);
    }
}

QWidget *BaseConverterPage::buildValueCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 18, 22, 20));
    card->setSpacing(14);
    card->body()->addWidget(makeLabel(QStringLiteral("数值"), 15, QFont::Bold, Role::Text, card));

    // 输入行
    auto *inputRow = new QHBoxLayout;
    inputRow->setContentsMargins(0, 0, 0, 0);
    inputRow->setSpacing(10);
    inputRow->addWidget(makeLabel(QStringLiteral("输入"), 12, QFont::Normal, Role::Muted, card));

    m_input = makeLineEdit(QStringLiteral("0x1A2B3C4D 或 439041101 或 0b1010"), card);
    m_input->setFont(uiFont(14));
    m_input->setFixedHeight(40);
    m_input->setToolTip(QStringLiteral("支持十进制、0x 十六进制、0b 二进制、0o 八进制"));
    connect(m_input, &QLineEdit::textChanged, this, [this]() { parseInput(); });
    inputRow->addWidget(m_input, 1);

    m_widthCombo = new ChevronComboBox(card);
    m_widthCombo->setCursor(Qt::PointingHandCursor);
    m_widthCombo->setFixedHeight(40);
    for (int bits : {8, 16, 32, 64})
        m_widthCombo->addItem(QStringLiteral("%1 位").arg(bits), bits);
    m_widthCombo->setCurrentIndex(2);
    connect(m_widthCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        m_width = m_widthCombo->itemData(index).toInt();
        if (m_grid)
            m_grid->setBits(m_width);
        if (m_fieldStart)
            m_fieldStart->setMaximum(m_width - 1);
        if (m_fieldLength)
            m_fieldLength->setMaximum(m_width);
        setValue(m_value & mask());
    });
    inputRow->addWidget(m_widthCombo);
    card->body()->addLayout(inputRow);

    // 四个进制行
    auto addBaseRow = [this, card](const QString &name) {
        auto *row = new QWidget(card);
        row->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(12);

        auto *tag = makeLabel(name, 11, QFont::Bold, Role::Faint, row);
        tag->setFixedWidth(40);
        tag->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        line->addWidget(tag, 0);

        auto *value = makeLabel(QString(), 14, QFont::Normal, Role::Text, row);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        value->setWordWrap(true);
        value->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        line->addWidget(value, 1);

        auto *copy = new IconButton(QStringLiteral("copy"), 26, 13, row);
        copy->setVariant(IconButton::Variant::Ghost);
        copy->setRadius(7);
        copy->setToolTip(QStringLiteral("复制 %1").arg(name));
        connect(copy, &QAbstractButton::clicked, this, [value]() {
            QGuiApplication::clipboard()->setText(value->text());
        });
        line->addWidget(copy, 0);

        return std::make_pair(row, value);
    };

    auto hex = addBaseRow(QStringLiteral("HEX"));
    m_hexValue = hex.second;
    card->body()->addWidget(hex.first);

    auto dec = addBaseRow(QStringLiteral("DEC"));
    m_decValue = dec.second;
    card->body()->addWidget(dec.first);

    auto oct = addBaseRow(QStringLiteral("OCT"));
    m_octValue = oct.second;
    card->body()->addWidget(oct.first);

    auto bin = addBaseRow(QStringLiteral("BIN"));
    m_binValue = bin.second;
    card->body()->addWidget(bin.first);

    return card;
}

QWidget *BaseConverterPage::buildBitCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 18, 22, 20));
    card->setSpacing(12);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(10);
    header->addWidget(makeLabel(QStringLiteral("位编辑器"), 15, QFont::Bold, Role::Text, card));
    header->addStretch(1);
    header->addWidget(
        makeLabel(QStringLiteral("点击方块翻转对应的位"), 11, QFont::Normal, Role::Faint, card));
    card->body()->addLayout(header);

    m_grid = new BitGrid(card);
    connect(m_grid, &BitGrid::valueChanged, this, [this](quint64 value) { setValue(value); });
    card->body()->addWidget(m_grid, 0, Qt::AlignHCenter);
    card->body()->addStretch(1);

    return card;
}

QWidget *BaseConverterPage::buildOpCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 18, 22, 20));
    card->setSpacing(12);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(10);
    header->addWidget(makeLabel(QStringLiteral("位运算"), 15, QFont::Bold, Role::Text, card));
    header->addStretch(1);
    header->addWidget(makeLabel(QStringLiteral("输入后自动计算"), 11, QFont::Normal, Role::Faint, card));
    card->body()->addLayout(header);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);

    m_opA = makeLineEdit(QStringLiteral("A"), card);
    m_opA->setMinimumHeight(38);
    m_opA->setMinimumWidth(96);
    m_opA->setToolTip(QStringLiteral("操作数 A，支持 0x / 0b / 0o / 十进制"));
    row->addWidget(m_opA, 1);

    m_opType = new ChevronComboBox(card);
    m_opType->setCursor(Qt::PointingHandCursor);
    m_opType->setFixedWidth(118);
    m_opType->setFixedHeight(38);
    const QStringList ops = {QStringLiteral("AND"), QStringLiteral("OR"), QStringLiteral("XOR"),
                             QStringLiteral("NOT A"), QStringLiteral("A << B"),
                             QStringLiteral("A >> B")};
    m_opType->addItems(ops);
    row->addWidget(m_opType, 0);

    m_opB = makeLineEdit(QStringLiteral("B"), card);
    m_opB->setMinimumHeight(38);
    m_opB->setMinimumWidth(96);
    m_opB->setToolTip(QStringLiteral("操作数 B，支持 0x / 0b / 0o / 十进制"));
    m_opB->setText(QStringLiteral("0x0000000F"));
    row->addWidget(m_opB, 1);
    card->body()->addLayout(row);

    auto *resultRow = new QHBoxLayout;
    resultRow->setContentsMargins(0, 0, 0, 0);
    resultRow->setSpacing(10);
    resultRow->addWidget(makeLabel(QStringLiteral("结果"), 12, QFont::Normal, Role::Muted, card));
    m_opResult = makeLabel(QString(), 14, QFont::Bold, Role::Accent, card);
    m_opResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    resultRow->addWidget(m_opResult, 1);
    card->body()->addLayout(resultRow);
    card->body()->addStretch(1);

    auto recompute = [this]() {
        const QString textA = m_opA->text().trimmed();
        const QString textB = m_opB->text().trimmed();
        quint64 a = 0;
        quint64 b = 0;
        const bool okA = parseUnsignedNumber(textA, &a);
        const bool okB = parseUnsignedNumber(textB, &b);
        const int type = m_opType->currentIndex();

        if (textA.isEmpty()) {
            m_opResult->setText(QStringLiteral("—"));
            return;
        }
        if (!okA) {
            m_opResult->setText(QStringLiteral("A 无法解析"));
            return;
        }
        if (type != 3) {
            if (textB.isEmpty()) {
                m_opResult->setText(QStringLiteral("—"));
                return;
            }
            if (!okB) {
                m_opResult->setText(QStringLiteral("B 无法解析"));
                return;
            }
        }

        quint64 result = 0;
        switch (type) {
        case 0:
            result = a & b;
            break;
        case 1:
            result = a | b;
            break;
        case 2:
            result = a ^ b;
            break;
        case 3:
            result = ~a;
            break;
        case 4:
            result = (b >= quint64(m_width)) ? 0 : (a << b);
            break;
        case 5:
            result = (b >= quint64(m_width)) ? 0 : (a >> b);
            break;
        default:
            break;
        }

        m_opResult->setText(hexText(result & mask()));
    };

    connect(m_opA, &QLineEdit::textChanged, this, recompute);
    connect(m_opB, &QLineEdit::textChanged, this, recompute);
    connect(m_opType, QOverload<int>::of(&QComboBox::currentIndexChanged), this, recompute);
    recompute();

    return card;
}

QWidget *BaseConverterPage::buildFieldCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 18, 22, 22));
    card->setSpacing(12);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(10);
    header->addWidget(makeLabel(QStringLiteral("位域提取"), 15, QFont::Bold, Role::Text, card));
    header->addStretch(1);
    header->addWidget(makeLabel(QStringLiteral("从当前值截取"), 11, QFont::Normal, Role::Faint, card));
    card->body()->addLayout(header);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);

    row->addWidget(makeLabel(QStringLiteral("起始位"), 12, QFont::Normal, Role::Muted, card));
    m_fieldStart = new QSpinBox(card);
    m_fieldStart->setRange(0, m_width - 1);
    m_fieldStart->setValue(12);
    m_fieldStart->setFixedSize(78, 38);
    row->addWidget(m_fieldStart);

    row->addSpacing(4);
    row->addWidget(makeLabel(QStringLiteral("长度"), 12, QFont::Normal, Role::Muted, card));
    m_fieldLength = new QSpinBox(card);
    m_fieldLength->setRange(1, m_width);
    m_fieldLength->setValue(4);
    m_fieldLength->setFixedSize(78, 38);
    row->addWidget(m_fieldLength);

    row->addSpacing(4);
    row->addWidget(makeLabel(QStringLiteral("值"), 12, QFont::Normal, Role::Muted, card));

    m_fieldValue = makeLabel(QString(), 14, QFont::Bold, Role::Accent, card);
    m_fieldValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
    row->addWidget(m_fieldValue, 1);

    card->body()->addLayout(row);
    card->body()->addStretch(1);

    connect(m_fieldStart, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int) { refreshField(); });
    connect(m_fieldLength, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int) { refreshField(); });
    refreshField();

    return card;
}

QWidget *BaseConverterPage::buildByteCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 18, 22, 20));
    card->setSpacing(12);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(10);
    header->addWidget(makeLabel(QStringLiteral("字节视图"), 15, QFont::Bold, Role::Text, card));
    header->addStretch(1);

    m_byteOrder = new ChevronComboBox(card);
    m_byteOrder->setCursor(Qt::PointingHandCursor);
    m_byteOrder->setFixedHeight(34);
    m_byteOrder->setMinimumWidth(88);
    m_byteOrder->addItem(QStringLiteral("大端"), 0);
    m_byteOrder->addItem(QStringLiteral("小端"), 1);
    header->addWidget(m_byteOrder);
    card->body()->addLayout(header);

    m_bytesValue = makeLabel(QString(), 18, QFont::DemiBold, Role::Accent, card);
    m_bytesValue->setFont(uiFont(18, QFont::DemiBold));
    m_bytesValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_bytesValue->setWordWrap(true);
    card->body()->addWidget(m_bytesValue);

    auto *hint = makeLabel(QStringLiteral("按所选端序排列；抓包、寄存器对照时直接看这一行。"),
                           11, QFont::Normal, Role::Muted, card);
    hint->setWordWrap(true);
    card->body()->addWidget(hint);
    card->body()->addStretch(1);

    connect(m_byteOrder, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { refreshExtra(); });
    return card;
}

QWidget *BaseConverterPage::buildFloatCard(QWidget *parent)
{
    auto *card = new GlassCard(parent);
    card->setRadius(20);
    card->setContentMargins(QMargins(22, 18, 22, 20));
    card->setSpacing(12);
    card->body()->addWidget(
        makeLabel(QStringLiteral("浮点与字符"), 15, QFont::Bold, Role::Text, card));

    auto *floatRow = new QHBoxLayout;
    floatRow->setContentsMargins(0, 0, 0, 0);
    floatRow->setSpacing(10);
    QLabel *floatTag = makeLabel(QStringLiteral("float32"), 12, QFont::Normal, Role::Muted, card);
    floatTag->setFixedWidth(56);
    floatRow->addWidget(floatTag);
    m_floatValue = makeLabel(QStringLiteral("—"), 14, QFont::DemiBold, Role::Accent, card);
    m_floatValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
    floatRow->addWidget(m_floatValue, 1);
    card->body()->addLayout(floatRow);

    auto *charRow = new QHBoxLayout;
    charRow->setContentsMargins(0, 0, 0, 0);
    charRow->setSpacing(10);
    QLabel *charTag = makeLabel(QStringLiteral("字符"), 12, QFont::Normal, Role::Muted, card);
    charTag->setFixedWidth(56);
    charRow->addWidget(charTag);
    m_charValue = makeLabel(QStringLiteral("—"), 14, QFont::DemiBold, Role::Accent, card);
    m_charValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
    charRow->addWidget(m_charValue, 1);
    card->body()->addLayout(charRow);

    auto *hint = makeLabel(QStringLiteral("低 32 位按 IEEE 754 解释为 float32，同一数值按 Unicode 码点解释为字符。"),
                           11, QFont::Normal, Role::Muted, card);
    hint->setWordWrap(true);
    card->body()->addWidget(hint);
    card->body()->addStretch(1);
    return card;
}

void BaseConverterPage::refreshExtra()
{
    if (!m_bytesValue)
        return;

    const int bytes = m_width / 8;
    const bool little = m_byteOrder && m_byteOrder->currentIndex() == 1;
    QStringList parts;
    for (int i = 0; i < bytes; ++i) {
        const int shift = little ? i * 8 : (bytes - 1 - i) * 8;
        parts << QString::number((m_value >> shift) & 0xFF, 16)
                     .toUpper()
                     .rightJustified(2, QLatin1Char('0'));
    }
    m_bytesValue->setText(parts.join(QLatin1Char(' ')));

    const quint32 bits = quint32(m_value & 0xFFFFFFFF);
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    if (m_floatValue)
        m_floatValue->setText(QString::number(double(f), 'g', 7));

    if (m_charValue) {
        const uint cp = uint(m_value);
        if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
            m_charValue->setText(QStringLiteral("—"));
        } else {
            const char32_t c = char32_t(cp);
            m_charValue->setText(QString::fromUcs4(&c, 1));
        }
    }
}

QLabel *BaseConverterPage::makeLabel(const QString &text, int pixelSize, QFont::Weight weight,
                                     Role role, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setFont(uiFont(pixelSize, weight));
    m_labels.append({label, role});
    return label;
}

QLineEdit *BaseConverterPage::makeLineEdit(const QString &placeholder, QWidget *parent)
{
    auto *edit = new QLineEdit(parent);
    edit->setFont(uiFont(14));
    edit->setPlaceholderText(placeholder);
    return edit;
}

void BaseConverterPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    applyInputStyle();
    refreshAll();
}

void BaseConverterPage::applyInputStyle()
{
    const Palette &p = Theme::instance().palette();
    const QString inputStyle =
        kInputStyle.arg(p.surface.name(QColor::HexArgb), p.border.name(QColor::HexArgb),
                        p.text.name(QColor::HexRgb), p.accentSoft.name(QColor::HexArgb),
                        p.accent.name(QColor::HexRgb));
    const QString mainInputStyle =
        kInputStyle.arg(p.surface.name(QColor::HexArgb),
                        (m_inputError ? p.danger : p.border).name(QColor::HexArgb),
                        p.text.name(QColor::HexRgb), p.accentSoft.name(QColor::HexArgb),
                        (m_inputError ? p.danger : p.accent).name(QColor::HexRgb));
    const QString comboStyle =
        kComboStyle.arg(p.surface.name(QColor::HexArgb), p.border.name(QColor::HexArgb),
                        p.text.name(QColor::HexRgb), p.borderStrong.name(QColor::HexArgb),
                        p.surfaceRaised.name(QColor::HexArgb), p.accentSoft.name(QColor::HexArgb));
    const QString spinStyle =
        kSpinStyle.arg(p.surface.name(QColor::HexArgb), p.border.name(QColor::HexArgb),
                       p.text.name(QColor::HexRgb), p.accent.name(QColor::HexRgb));

    if (m_input)
        m_input->setStyleSheet(mainInputStyle);
    if (m_opA)
        m_opA->setStyleSheet(inputStyle);
    if (m_opB)
        m_opB->setStyleSheet(inputStyle);
    if (m_widthCombo)
        m_widthCombo->setStyleSheet(comboStyle);
    if (m_opType)
        m_opType->setStyleSheet(comboStyle);
    if (m_byteOrder)
        m_byteOrder->setStyleSheet(comboStyle);
    if (m_fieldStart)
        m_fieldStart->setStyleSheet(spinStyle);
    if (m_fieldLength)
        m_fieldLength->setStyleSheet(spinStyle);
}

void BaseConverterPage::parseInput()
{
    if (m_updating)
        return;

    const QString text = m_input->text().trimmed();
    if (text.isEmpty()) {
        if (m_inputError) {
            m_inputError = false;
            applyInputStyle();
        }
        setValue(0, false);
        return;
    }

    quint64 value = 0;
    if (!parseUnsignedNumber(text, &value)) {
        if (!m_inputError) {
            m_inputError = true;
            applyInputStyle();
        }
        return;
    }

    if (m_inputError) {
        m_inputError = false;
        applyInputStyle();
    }
    setValue(value, false);
}

void BaseConverterPage::setValue(quint64 value, bool syncInput)
{
    m_value = value & mask();

    if (syncInput && m_input) {
        m_updating = true;
        m_input->setText(hexText(m_value));
        m_updating = false;
    }

    if (m_grid)
        m_grid->setValue(m_value);
    if (m_opA) {
        m_opA->setText(hexText(m_value));
        if (m_opB)
            m_opB->setText(hexText(mask() & 0xF));
    }

    refreshAll();
}

quint64 BaseConverterPage::mask() const
{
    return (m_width >= 64) ? ~quint64(0) : ((quint64(1) << m_width) - 1);
}

QString BaseConverterPage::hexText(quint64 value) const
{
    const int digits = qMax(1, m_width / 4);
    return QStringLiteral("0x")
        + QString::number(value, 16).toUpper().rightJustified(digits, QLatin1Char('0'));
}

QString BaseConverterPage::binText(quint64 value) const
{
    // 每 32 位一行，避免 64 位时被 QLabel 自动换行拆得参差不齐
    QStringList lines;
    QString line;
    int emitted = 0;
    for (int i = m_width - 1; i >= 0; --i) {
        line.append(((value >> i) & 1ULL) ? QLatin1Char('1') : QLatin1Char('0'));
        ++emitted;
        if (i % 4 == 0 && i != 0)
            line.append(QLatin1Char(' '));
        if (emitted % 32 == 0 && i != 0) {
            lines << line.trimmed();
            line.clear();
        }
    }
    if (!line.trimmed().isEmpty())
        lines << line.trimmed();

    return lines.join(QLatin1Char('\n'));
}

void BaseConverterPage::refreshField()
{
    if (!m_fieldStart || !m_fieldLength || !m_fieldValue)
        return;

    const int start = qBound(0, m_fieldStart->value(), qMax(0, m_width - 1));
    const int maxLength = qMax(1, m_width - start);
    if (m_fieldLength->maximum() != maxLength || m_fieldLength->minimum() > maxLength) {
        const QSignalBlocker blocker(m_fieldLength);
        m_fieldLength->setMaximum(maxLength);
        if (m_fieldLength->value() > maxLength)
            m_fieldLength->setValue(maxLength);
    }
    const int length = qBound(1, m_fieldLength->value(), maxLength);
    const quint64 fieldMask =
        (length >= 64) ? ~quint64(0) : (((quint64(1) << length) - 1) << start);
    const quint64 field = (m_value & fieldMask) >> start;
    m_fieldValue->setText(
        QStringLiteral("%1    (%2)").arg(hexText(field)).arg(QString::number(field)));
}

void BaseConverterPage::refreshAll()
{
    if (!m_hexValue)
        return;

    m_hexValue->setText(hexText(m_value));
    m_decValue->setText(QString::number(m_value));
    m_octValue->setText(QStringLiteral("0o") + QString::number(m_value, 8));
    m_binValue->setText(binText(m_value));

    refreshField();
    refreshExtra();
}

void BaseConverterPage::refreshTheme()
{
    const Palette &palette = Theme::instance().palette();

    for (const auto &entry : std::as_const(m_labels)) {
        QColor color;
        switch (entry.second) {
        case Role::Text:
            color = palette.text;
            break;
        case Role::Muted:
            color = palette.textMuted;
            break;
        case Role::Faint:
            color = palette.textFaint;
            break;
        case Role::Accent:
            color = palette.accent;
            break;
        }

        QPalette labelPalette = entry.first->palette();
        labelPalette.setColor(QPalette::WindowText, color);
        entry.first->setPalette(labelPalette);
    }

    applyInputStyle();
}

} // namespace dsto
