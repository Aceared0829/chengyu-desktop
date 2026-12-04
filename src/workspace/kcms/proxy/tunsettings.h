// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

namespace Chengyu::Tun
{
inline constexpr auto service = "org.chengyu.ProxyTun";
inline constexpr auto path = "/org/chengyu/ProxyTun";
inline constexpr auto device = "chengyu-tun0";
inline constexpr auto ipv4 = "198.19.255.1/30";
inline constexpr auto ipv6 = "fd76:6368:656e:6779::1/126";
inline constexpr int mtu = 1400;
inline constexpr int childDescriptor = 198;
}
