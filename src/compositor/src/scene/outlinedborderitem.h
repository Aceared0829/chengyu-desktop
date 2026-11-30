/*
    SPDX-FileCopyrightText: 2025 Vlad Zahorodnii <vlad.zahorodnii@kde.org>

    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
*/

#pragma once

#include "scene/borderoutline.h"
#include "scene/item.h"

namespace KWin
{

class KWIN_EXPORT OutlinedBorderItem : public Item
{
    Q_OBJECT

public:
    explicit OutlinedBorderItem(const RectF &frameRect, const BorderOutline &outline, bool inset, Item *parent = nullptr);

    bool isInset() const;
    void setFrameRect(const RectF &rect);

    BorderOutline outline() const;
    void setOutline(const BorderOutline &outline);

protected:
    WindowQuadList buildQuads(ItemRenderer *renderer) const override;

private:
    void updateGeometry();

    RectF m_frameRect;
    BorderOutline m_outline;
    const bool m_inset;
};

} // namespace KWin
