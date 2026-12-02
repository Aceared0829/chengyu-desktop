// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "style.h"

class QColor;
class QPainter;
class QRect;
class QStyleOption;
class QStyleOptionViewItem;
class QWidget;

namespace Chengyu
{
class SidebarStyle
{
public:
    explicit SidebarStyle(Application application);

    bool isEnabled() const { return m_enabled; }
    bool isRoot(const QWidget *widget) const;
    const QWidget *rootFor(const QWidget *widget) const;
    bool usesInsetTabs(const QWidget *widget) const;

    int inset() const;
    QRect insetRect(const QRect &rect) const;
    void saveAutoFillBackground(QWidget *widget) const;
    void polish(QWidget *widget) const;
    void unpolish(QWidget *widget) const;

    void drawSurface(QPainter &painter, const QStyleOption &option, const QColor &tint, bool glass) const;
    bool drawItemBackground(QPainter &painter, const QStyleOption &item) const;
    bool drawRow(QPainter &painter, const QStyleOptionViewItem &item, const QWidget *widget) const;

private:
    const Application m_application;
    const bool m_enabled;
};
}
