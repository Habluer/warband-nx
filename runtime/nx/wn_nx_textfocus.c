/* The Switch keyboard opens by itself when one of the game's input fields takes focus. The game keeps the widget
 * with the keyboard focus at rgl_window_manager+0x18 (0x20b01f8): rglText_box::focus_obtained (0xdd8510) sets it,
 * and some windows (the character screen's name) set it directly, so it is looked at once per frame here.
 * wn_nx_input.c opens the keyboard (from its event loop, not inside the game's code) when an input field
 * (rglText_box or rglText_box_simple, told by the vtable) has newly taken the focus. */
#include "wn_decls.h"

#define FOCUS 0x20b01f8
#define VT_TEXT_BOX 0x1417b58           /* vtable for rglText_box + 0x10 */
#define VT_TEXT_BOX_SIMPLE 0x1417d48    /* vtable for rglText_box_simple + 0x10 */

/* the focused widget if it is an input field, else 0 */
uint64_t wnx_text_focus(void) {
    uint64_t w = *(volatile uint64_t *)(uintptr_t)S(FOCUS);
    if (!w) return 0;
    uint64_t vt = *(const uint64_t *)(uintptr_t)w;
    return vt == S(VT_TEXT_BOX) || vt == S(VT_TEXT_BOX_SIMPLE) ? w : 0;
}
