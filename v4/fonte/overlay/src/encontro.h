/*
 * AnyPad overlay: onde as duas threads se encontram, a que recebe as mensagens e a da interface do
 * PS5. Sem chamadas do PS5 aqui: os testes no PC usam este mesmo arquivo.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <unistd.h>

/*
 * A thread da interface nunca espera por nós: se a outra estiver no meio de uma mensagem, ela
 * desenha com o que já sabia. Na v2 era uma trava comum, e a tela do PS5 inteira ficava parada
 * enquanto a nossa thread não soltava.
 */
class Meeting {
public:
    bool try_enter() { return !__atomic_test_and_set(&busy_, __ATOMIC_ACQUIRE); }
    void enter() {
        while (!try_enter())
            usleep(200);
    }
    void leave() { __atomic_clear(&busy_, __ATOMIC_RELEASE); }

private:
    bool busy_ = false;
};
