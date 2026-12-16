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
  . = 0x111b0;
  .fxlo5 : { *(.text.fx_pick_fn .text.fx_use_fn .text.fx_cmd_ioctl .text.own_answer) }
  ASSERT(. <= 0x1151b, "USB interface choice does not fit")
  /* 1.0.1: the payload SDK's own syscall stubs (ktrace .. 0x171d0, before _start) are
   * never called (libc comes through the GOT); dup at 0x163d0 is exported, so it stays. */
  . = 0x163e0;
  .fxlo6 : { *(.text.fx_route) }
  ASSERT(. <= 0x171d0, "Web routes do not fit")
  . = 0x20500;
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
