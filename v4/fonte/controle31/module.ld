/* Adaptador fixo do AnyPad 3.0.1 fornecido. Confira a identificação em build.py. */
SECTIONS
{
  . = 0x288000;
  .apcode : { *(.text .text.*) }
  .apconst : ALIGN(16) { *(.rodata .rodata.*) }
  ASSERT(. <= 0x300000, "Modulo maior que o limite de carga")
  . = 0x240000;
  .apstate (NOLOAD) : { *(.bss .bss.* COMMON) }
  .apdata : { *(.data .data.* .got .got.*) }
  ASSERT(SIZEOF(.apdata) == 0, "Ponteiro absoluto ou estado inicializado")
  ASSERT(. <= 0x280000, "Estado invadiu o segmento de codigo")
  /DISCARD/ : { *(.comment .note* .eh_frame* .llvm_addrsig) }
}

legacy_slots = 0x98a50;
legacy_out = 0x9fea0;
legacy_test = 0x9fce0;
legacy_drain = 0x9fd20;
legacy_touch_mode = 0x9fd40;
legacy_usb_index = 0xab620;
legacy_usb_sub = 0xab624;
legacy_usb_devices = 0xa1980;
legacy_now = 0x1f620;
legacy_log = 0xf0;
legacy_add = 0x147a0;
legacy_remove = 0x15540;
legacy_update = 0x15070;
legacy_prec = 0x1f848;
legacy_mute = 0x1faed;
legacy_tp_clear = 0x1fcae;
legacy_tp_map = 0x1fcea;
legacy_tp_tick = 0x206d5;
legacy_out_put = 0x205cb;
legacy_out_send = 0x2045d;
legacy_overlay = 0x1b859;
legacy_setup = 0x2644;
legacy_parse = 0x30f0;
legacy_bt4 = 0x10e0;
legacy_bt5 = 0x1340;
legacy_bt_switch = 0x18b0;
legacy_usb4 = 0x28397b;
legacy_usb3 = 0x2837f9;
legacy_usb_switch = 0x283b39;
legacy_usb_steam = 0x2840c3;
legacy_usb_init = 0x284a3a;
legacy_usb_send = 0x2843dd;
legacy_control = 0x284445;
legacy_usb_match = 0x282e65;
legacy_usb_hid = 0x284e40;
legacy_usb_open = 0x285012;
legacy_usb_start = 0x284389;
legacy_usb_register = 0x2846ab;
legacy_usb_push = 0x28561e;
legacy_usb_report = 0x285670;
legacy_usb_fault = 0x285ca4;
legacy_usb_close = 0x284907;
legacy_usb_slot = 0x2845ea;
legacy_usb_scan = 0x2855d0;
legacy_scanning = 0xab638;
legacy_next_scan = 0xab628;
legacy_route = 0x1641c;
legacy_respond = 0x10120;
os_insert = 0x2bd80;
os_print = 0x2baf8;
os_open = 0x2bb00;
os_close = 0x2bb08;
os_read = 0x2bbc8;
os_write = 0x2bb90;
os_seek = 0x2bc50;
os_alloc = 0x2bc48;
os_free = 0x2bbd0;
os_rename = 0x2bb20;
os_remove = 0x2bb18;
os_cmp = 0x2bb88;
os_ncmp = 0x2bb78;
os_len = 0x2bb70;
os_copy = 0x2bb58;
os_fill = 0x2bb50;
legacy_host = 0x99038;
legacy_bt_generic = 0x2ac00;
legacy_profiles = 0x2ab00;
legacy_mode = 0x99a90;
legacy_pause_end = 0xa0430;
legacy_stream = 0x9cc40;
legacy_shared = 0x99a94;
legacy_scan_kind = 0x99a80;
legacy_scan_host = 0x99a88;
legacy_ms = 0x0;
legacy_send_cmd = 0x4dd0;
legacy_le_poll = 0xbc60;
legacy_le_meta = 0xbfe0;
legacy_le_frame = 0xccd0;
legacy_le_step = 0xdd80;
legacy_smp_step = 0xe140;
legacy_event = 0x11570;
legacy_data = 0x21d09;
legacy_scan_wanted = 0x14e26;
legacy_silence = 0x280263;
legacy_init_tick = 0x6020;
legacy_l2_send = 0x5810;
legacy_link_by_addr = 0x4e00;
legacy_profile_find = 0x286697;
legacy_notify = 0x13fe0;
legacy_text = 0x21f56;
legacy_bt_state = 0x20e10;
legacy_bt_stop = 0x20e70;
legacy_bt_start = 0x13400;
legacy_profile_switch = 0x281d75;
legacy_sticks = 0x9ccc0;
legacy_stick_filter = 0x1f711;
legacy_bt_idle_ok = 0x21d8f;
legacy_bt_stats = 0x2249c;
legacy_bt_wait = 0x155e0;
