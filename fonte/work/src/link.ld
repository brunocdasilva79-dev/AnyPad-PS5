/* Retain the original four headers and the code regions used by Fix23. */
SECTIONS {
  . = 0x1e80;
  .fxlo : {
    *(.text.fx_generic_setup .text.parse_descriptor .text.put_field .text.put_array)
    *(.text.default_mapping .text.map_line .text.apply_text .text.builtin_map .text.load_map)
    *(.text.trim .text.item_value .text.field_range)
    *(.text.sys_acl .text.rep_count)
  }
  ASSERT(. <= 0x30e0, "HID setup does not fit")
  . = 0x30f0;
  .fxlo2 : {
    *(.text.fx_generic_parse .text.fxkl .text.kl_* .text.fx_kl_* .text.fx_log_* .text.memcpy_small)
    *(.text.field_in .text.get_raw .text.get_bits .text.to_byte .text.pressed)
    *(.text.window_signal .text.neutralize .text.verify_stopped)
  }
  ASSERT(. <= 0x47d0, "HID reader / pad identification does not fit")
  . = 0x47d0;
  .fxlo3 : { *(.text.fx_hci_event .text.fx_le_meta .text.st_load) }
  ASSERT(. <= 0x4d43, "HCI events do not fit")
  . = 0x14e26;
  .fxlo4 : { *(.text.fx_le_send_cmd .text.fx_scan_enable .text.wanted_mode) }
  ASSERT(. <= 0x1504a, "LE hooks do not fit")
  /* 1.0.3: from 0x10e80 on: config_defaults and config_parse_combo, called by nobody */
  . = 0x10e80;
  .fxlo5 : {
    *(.text.fx_pick_fn .text.fx_use_fn .text.fx_cmd_ioctl .text.own_answer)
    *(.text.fx_crash .text.fx_close .text.fx_op_close)
  }
  ASSERT(. <= 0x1151b, "USB interface choice / closing does not fit")
  /* 1.0.3: vpad_*physical and log_number, called by nobody; dlopen (0x15970) stays */
  . = 0x155c0;
  .fxlo7 : {
    *(.text.fx_pump_sleep .text.chip_wait .text.look .text.arrived .text.sel_off)
    *(.text.fx_log_flush .text.fx_web_poll .text.ps_stopped)
  }
  ASSERT(. <= 0x15970, "Waiting for the chip does not fit")
  /* 1.0.1: the payload SDK's own syscall stubs (ktrace .. 0x171d0, before _start) are
   * never called (libc comes through the GOT); dup at 0x163d0 is exported, so it stays. */
  . = 0x163e0;
  .fxlo6 : { *(.text.fx_route .text.api_lang .text.ov_gone) }
  ASSERT(. <= 0x171d0, "Web routes do not fit")
  /* v2: the payload SDK's own kernel helpers (kernel_get/set_ucred_*id .. get_proc_filedesc,
   * kernel_get_proc_file .. set_proc_jaildir, mdbg_*): nothing calls them (checked over the whole
   * image: no call, no address, no exported name) */
  . = 0x1b500;
  .fxlo8 : { *(.text.lo_open .text.ov_alive .text.ov_note .text.ov_load .text.ov_say .text.ov_feed .text.fx_le_poll .text.ov_ok) }
  ASSERT(. <= 0x1b9b0, "The overlay's feed does not fit")
  . = 0x1bd00;
  .fxlo9 : { *(.text.api_overlay .text.route .text.ov_close .text.api_note) }
  ASSERT(. <= 0x1c130, "The overlay's settings do not fit")
  . = 0x1f170;
  .fxloa : { *(.text.ov_launch .text.ov_tick) }
  ASSERT(. <= 0x1f510, "The overlay's launcher does not fit")
  . = 0x280000;
  .fx2 : {
    *(.text.usb_* .text.fx_bt_open .text.fx_host_pad_get .text.fx_profile_find .text.fx_cod_is_gamepad .text.fx_kernel_init_14xx)
  }
  ASSERT(. <= 0x2a0000, "USB / compatibility module exceeds .fx2")
  . = 0x1f620;
  .fx : { *(.text .text.*) }
  ASSERT(. <= 0x24000, "Controller changes exceed the text segment")
  .fxdata : { *(.data .data.*) }
  ASSERT(SIZEOF(.fxdata) == 0, "No initialized writable data")
  . = 0x99a80;
  .fxbss (NOLOAD) : { *(.bss .bss.* COMMON) }
  . = ALIGN(0x4000);
  .fxro : { *(.rodata .rodata.*) }
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.llvm_addrsig) }
}
