/*
 * AnyPad overlay: how the drawing gets called on every update of the PS5's interface.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

namespace anypad::gancho {

/* direct: called by the interface itself; otherwise the caller draws from its own thread */
bool install(bool& direct);

} // namespace anypad::gancho
