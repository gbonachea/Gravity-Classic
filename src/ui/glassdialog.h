#pragma once

#include <QDialog>

class QHBoxLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;

/*!
 * Diálogo con el mismo cristal azul que el resto del shell. Se usa desde el
 * escritorio y desde el panel para no depender de los diálogos nativos del
 * estilo Fusion, que rompen la estética XP.
 */
class GlassDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit GlassDialog(const QString &title, QWidget *parent = nullptr);

    QVBoxLayout *contentLayout() const { return m_content; }
    QHBoxLayout *buttonLayout() const { return m_buttons; }
    QLabel *titleLabel() const { return m_title; }

    QPushButton *addButton(const QString &text, bool primary = false);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QLabel *m_title = nullptr;
    QVBoxLayout *m_content = nullptr;
    QHBoxLayout *m_buttons = nullptr;
};
