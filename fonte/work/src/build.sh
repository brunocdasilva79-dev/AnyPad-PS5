#!/bin/sh
set -eu
cd "$(dirname "$0")"
python3 -I lang/lang.py index.html ../build/lang
python3 -I visual/visual.py index.html ../build/lang
gcc-14 -I../build/lang -Wa,-I../build/lang -Wa,-I../../base -fcf-protection=none -fno-stack-clash-protection -U_FORTIFY_SOURCE -std=c11 -Wall -Wextra -Werror -Oz -fPIE -fvisibility=hidden -ffreestanding \
   -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables -mno-red-zone \
   -fno-jump-tables -ffunction-sections -fdata-sections -fno-strict-aliasing \
   -fno-toplevel-reorder -c inject.c -o ../build/controller.o
ld -static -T link.ld -e fx_generic_setup -o ../build/controller.elf ../build/controller.o \
  --defsym=got_memset=0x2bb50 --defsym=got_snprintf=0x2baf8 --defsym=got_fopen=0x2bb00 \
  --defsym=got_fclose=0x2bb08 --defsym=got_fgets=0x2bb68 --defsym=got_strchr=0x2bb60 \
  --defsym=got_strlen=0x2bb70 --defsym=got_strncmp=0x2bb78 --defsym=got_sscanf=0x2bb80 \
  --defsym=got_strcmp=0x2bb88 --defsym=got_remove=0x2bb18 --defsym=got_fwrite=0x2bb90 --defsym=got_clock_gettime=0x2baf0 \
  --defsym=fx6_now_ms=0x0 --defsym=fx6_log_line=0xf0 \
  --defsym=fx6_send_cmd=0x4dd0 --defsym=fx6_host_pairing_classic=0x5fe0 --defsym=fx6_le_poll=0xbc60 \
  --defsym=fx6_main_user=0x145d0 --defsym=fx6_respond=0x10120 --defsym=fx6_g_bind=0x98a40 --defsym=fx6_vpad_update=0x15070 --defsym=fx6_vpad_remove=0x15540 --defsym=fx6_host_set_output=0x9290 --defsym=fx6_g_host=0x99038 \
  --defsym=fx6_crc32_seal_output=0x3c0 --defsym=fx6_le_on_meta=0xbfe0 --defsym=got_usleep=0x2bcc8 \
  --defsym=fx6_pump=0x6f00 --defsym=fx6_ev_none=0x7000 --defsym=fx6_ev_cc=0x7886 --defsym=fx6_ev_cs=0x7b14 \
  --defsym=got_open=0x2bbe0 --defsym=got_read=0x2bbe8 --defsym=got_close=0x2bbf0 --defsym=got_socket=0x2bbf8 \
  --defsym=got_connect=0x2bca8 --defsym=got_fcntl=0x2bc18 --defsym=got___error=0x2bb98 --defsym=got_sysctl=0x2bc70 \
  --defsym=got_malloc=0x2bc48 --defsym=got_strstr=0x2bbd8 \
  --defsym=fx6_g_log_fd=0x64038 --defsym=fx6_g_pending=0x64014 --defsym=fx6_g_matches=0x99014 \
  --defsym=fx6_g_match_dev=0x99018 --defsym=fx6_g_t_match=0x99020 --defsym=fx6_g_slot=0x98a50 \
  --defsym=fx6_op_cmd=0x124b0 --defsym=fx6_op_acl_send=0x125e0 --defsym=fx6_notify=0x13fe0 --defsym=fx6_text=0x2befa --defsym=fx6_op_next_event=0x12880 --defsym=fx6_op_next_acl=0x12900 \
  --defsym=fx6_db_find=0x5490 --defsym=fx6_addr_str=0x4d50 --defsym=got_ioctl=0x2bcc0 --defsym=fx6_xfer_start=0x13400 \
  --defsym=fx6_g_ctx=0x646f0 --defsym=fx6_op_diag=0x12980 \
  --defsym=fx6_syscall=0x16320 --defsym=fx6_host_close=0xa0b0 --defsym=fx6_op_close=0x12470 --defsym=fx6_reap=0x13140 \
  --defsym=fx6_web_poll=0xf260 --defsym=fx6_g_log=0x64170 --defsym=got_fflush=0x2bb48 --defsym=got_signal=0x2bde8 \
  --defsym=got_bind=0x2bc08 --defsym=got_send=0x2bc20 \
  --defsym=got_memcpy=0x2bb58 --defsym=fx6_vpad_add=0x147a0 --defsym=fx6_host_pad_get=0x96c0 \
  --defsym=fx6_profile_find=0xf80 --defsym=fx6_k_profiles=0x2ab00 \
  --defsym=fx6_ktext_base=0x99280 --defsym=fx6_kdata_base=0x99288 --defsym=fx6_kallproc=0x992a0 \
  --defsym=fx6_krootvnode=0x992a8 --defsym=fx6_ksec_flags=0x992b0 \
  --defsym=fx6_kinit_tail=0x19ef1 --defsym=fx6_kinit_fail=0x1a0cb

python3 -I assemble.py ../../base/AnyPad-Controles-Fix23.elf ../build/controller.elf index.html ../build/AnyPad-PS5-v2.elf
