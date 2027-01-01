/*
 * AnyPad overlay: a hora de pegar emprestada a thread principal da interface.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <sys/types.h>
#include <unistd.h>

/*
 * Espera até meio segundo por um instante em que ela só esteja esperando o próximo quadro. Pega no
 * meio de outra coisa, ela pode estar segurando uma trava, e a interface não anda nunca mais.
 * Volta 0 se a hora não veio: quem chamou tenta depois.
 */
static inline int wait_calm(int (*calm)(pid_t), pid_t pid)
{
    for (int i = 0; i < 250; ++i) {
        if (!calm || calm(pid))
            return 1;
        usleep(2000);
    }
    return 0;
}
