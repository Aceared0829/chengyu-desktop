// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "theme.h"

#include <QApplication>

namespace Chengyu
{
inline void setupWidgetApplicationMaterial()
{
    if (isSession()) {
        QApplication::setStyle(QStringLiteral("ChengyuShell"));
    }
}
}
