/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AP31_RADIO_H
#define AP31_RADIO_H
#include "hid.h"
/* Controle sem botões: avisar e deixar descansar antes de chamar de novo. */
void radio_accept(const Hid *);
void radio_refuse(const Hid *, unsigned vid, unsigned pid);
/* Uma passada do laço, com a hora em milissegundos. */
void queue_tick(uint8_t *host, int64_t now);
/* Verdadeiro quando um relatório deste controle pode ter ido para o PS5. */
int queue_missing(int slot);
/* Reinicia a contagem da fila de dados quando 0x81 volta a ser armado. */
void queue_data_armed(void);
/* Captura resposta HIDP 0xa3 de calibração DS4 (0x05/0x02) no canal de controle. */
void radio_bt_acl(const uint8_t *d, int n);
int radio_bt_factory(int slot, Factory *out);
#endif
