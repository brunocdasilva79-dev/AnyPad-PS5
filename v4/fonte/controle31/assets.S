/* SPDX-License-Identifier: GPL-3.0-or-later */
.section .rodata.web,"a",@progbits
.balign 16
.global ap_js,ap_js_end,ap_css,ap_css_end
.hidden ap_js,ap_js_end,ap_css,ap_css_end
ap_js:
.incbin "build/perfis.js.gz"
ap_js_end:
.balign 16
ap_css:
.incbin "build/perfis.css.gz"
ap_css_end:
.balign 16
.global ap_text,ap_text_end
.hidden ap_text,ap_text_end
ap_text:
.incbin "build/perfis-text.js.gz"
ap_text_end:
.section .note.GNU-stack,"",@progbits
