#include "glassdialog.h"

#include "stellarui.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

GlassDialog::GlassDialog(const QString &title, QWidget *parent)
    : QDialog(parent)
{
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setModal(true);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(12);

    m_title = new QLabel(title);
    m_title->setObjectName(QStringLiteral("dialogTitle"));
    root->addWidget(m_title);

    m_content = new QVBoxLayout;
    m_content->setSpacing(8);
    root->addLayout(m_content);

    m_buttons = new QHBoxLayout;
    m_buttons->setSpacing(8);
    m_buttons->addStretch();
    root->addLayout(m_buttons);

    setStyleSheet(Stellar::Ui::dialogStyleSheet()
                  + QStringLiteral(R"(
        QPushButton#primaryButton {
            background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
                        stop:0 #59aaff, stop:1 #2a7cf0);
            border-color: #a9d7ff;
            font-weight: 600;
        }
        QPushButton#primaryButton:hover { background: #4b95f5; }
    )"));
}

QPushButton *GlassDialog::addButton(const QString &text, bool primary)
{
    auto *button = new QPushButton(text);
    if (primary)
        button->setObjectName(QStringLiteral("primaryButton"));
    m_buttons->addWidget(button);
    return button;
}

void GlassDialog::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRectF body = QRectF(rect()).adjusted(1, 1, -1, -1);
    Stellar::Ui::paintShadow(painter, body, 14, 10);
    Stellar::Ui::paintGlass(painter, body, 14, QColor(0x17, 0x4a, 0x8b),
                            QColor(0x0b, 0x24, 0x52), QColor(0x8f, 0xcf, 0xe7, 0xff));
}
