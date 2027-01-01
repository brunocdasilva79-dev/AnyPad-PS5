/*
 * AnyPad overlay: how the drawing gets called on every update of the PS5's interface.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

namespace anypad::gancho {

/*
 * Verdadeiro: a própria interface passa a chamar o desenho, na thread dela. Falso: não deu, e nada
 * mudou. Até a v2 havia um modo reserva para esse caso, que desligava o vigia da interface e
 * desenhava de outra thread, com as duas mexendo na tela ao mesmo tempo.
 */
bool install();

} // namespace anypad::gancho
