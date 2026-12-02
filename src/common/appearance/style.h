// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

class QStyle;

namespace Chengyu
{
enum class Application { Terminal, Settings, Dolphin, Shell, Suite };

QStyle *createAppearanceStyle(Application application);
}
