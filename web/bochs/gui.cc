// A display for Bochs that hands everything to JavaScript.
//
// Bochs emulates the whole PC. It expects a "GUI" that shows the screen and
// passes on key presses, and has one for Windows, X11 and so on. This is the
// one for web pages. It takes the place of Bochs' own gui/nogui.cc, which does
// nothing. See worker.js for the other side.

#define BX_PLUGGABLE

#include "bochs.h"
#include "gui.h"
#include "plugin.h"
#include "param_names.h"
#include "pc_system.h"
#include "cpu/cpu.h"
#include "iodev.h"

#include <emscripten.h>

#if BX_WITH_NOGUI

#define EXPORT extern "C" EMSCRIPTEN_KEEPALIVE

#define COLS 80
#define ROWS 25

class bx_nogui_gui_c : public bx_gui_c {
public:
  bx_nogui_gui_c(void) {}
  DECLARE_GUI_VIRTUAL_METHODS()
  virtual void beep_on(float frequency);
  virtual void beep_off();
  const Bit8u *font() { return vga_charmap[0]; }
};

static bx_nogui_gui_c *theGui = NULL;
IMPLEMENT_GUI_PLUGIN_CODE(nogui)

#define LOG_THIS theGui->

// ---- What JavaScript reads --------------------------------------------------

static Bit8u screen[COLS * ROWS * 2]; // character, color, character, color...
static int cursor = -1;               // position on the screen, or -1 if hidden
static int frame = 0;                 // goes up whenever the screen changes
static float frequency = 0;           // of the speaker, 0 when it's silent

EXPORT const Bit8u *darkos_screen() { return screen; }
EXPORT int darkos_cursor() { return cursor; }
EXPORT int darkos_frame() { return frame; }
EXPORT float darkos_sound() { return frequency; }
EXPORT const Bit8u *darkos_font() { return theGui->font(); } // 256 characters, 32 bytes each

void bx_nogui_gui_c::text_update(Bit8u *old_text, Bit8u *new_text,
    unsigned long cursor_x, unsigned long cursor_y, bx_vga_tminfo_t *info)
{
  for (int row = 0; row < ROWS; row++) {
    memcpy(screen + row * COLS * 2, new_text + row * info->line_offset, COLS * 2);
  }

  // Bochs also marks the cursor as hidden every time it blinks. The page does
  // its own blinking, so only believe that while it would be visible.
  static bool hidden = false;
  if (info->blink_flags & BX_TEXT_BLINK_STATE) {
    hidden = info->cs_start > info->cs_end;
  }
  bool visible = !hidden && cursor_x < COLS && cursor_y < ROWS;
  cursor = visible ? (int) (cursor_y * COLS + cursor_x) : -1;
  frame++;
}

void bx_nogui_gui_c::beep_on(float new_frequency) { frequency = new_frequency; }
void bx_nogui_gui_c::beep_off() { frequency = 0; }

// ---- What JavaScript calls --------------------------------------------------

// DarkOS and web pages both think in terms of scancodes. Bochs has its own
// numbers. Keys that send an extra 0xE0 byte first have 0x80 added.
static const struct { int scancode, key; } keys[] = {
  {0x01, BX_KEY_ESC}, {0x02, BX_KEY_1}, {0x03, BX_KEY_2}, {0x04, BX_KEY_3}, {0x05, BX_KEY_4},
  {0x06, BX_KEY_5}, {0x07, BX_KEY_6}, {0x08, BX_KEY_7}, {0x09, BX_KEY_8}, {0x0A, BX_KEY_9},
  {0x0B, BX_KEY_0}, {0x0C, BX_KEY_MINUS}, {0x0D, BX_KEY_EQUALS}, {0x0E, BX_KEY_BACKSPACE},
  {0x0F, BX_KEY_TAB}, {0x10, BX_KEY_Q}, {0x11, BX_KEY_W}, {0x12, BX_KEY_E}, {0x13, BX_KEY_R},
  {0x14, BX_KEY_T}, {0x15, BX_KEY_Y}, {0x16, BX_KEY_U}, {0x17, BX_KEY_I}, {0x18, BX_KEY_O},
  {0x19, BX_KEY_P}, {0x1A, BX_KEY_LEFT_BRACKET}, {0x1B, BX_KEY_RIGHT_BRACKET},
  {0x1C, BX_KEY_ENTER}, {0x1D, BX_KEY_CTRL_L}, {0x1E, BX_KEY_A}, {0x1F, BX_KEY_S},
  {0x20, BX_KEY_D}, {0x21, BX_KEY_F}, {0x22, BX_KEY_G}, {0x23, BX_KEY_H}, {0x24, BX_KEY_J},
  {0x25, BX_KEY_K}, {0x26, BX_KEY_L}, {0x27, BX_KEY_SEMICOLON}, {0x28, BX_KEY_SINGLE_QUOTE},
  {0x29, BX_KEY_GRAVE}, {0x2A, BX_KEY_SHIFT_L}, {0x2B, BX_KEY_BACKSLASH}, {0x2C, BX_KEY_Z},
  {0x2D, BX_KEY_X}, {0x2E, BX_KEY_C}, {0x2F, BX_KEY_V}, {0x30, BX_KEY_B}, {0x31, BX_KEY_N},
  {0x32, BX_KEY_M}, {0x33, BX_KEY_COMMA}, {0x34, BX_KEY_PERIOD}, {0x35, BX_KEY_SLASH},
  {0x36, BX_KEY_SHIFT_R}, {0x38, BX_KEY_ALT_L}, {0x39, BX_KEY_SPACE}, {0x3A, BX_KEY_CAPS_LOCK},
  {0x9C, BX_KEY_KP_ENTER}, {0x9D, BX_KEY_CTRL_R}, {0xC7, BX_KEY_HOME}, {0xC8, BX_KEY_UP},
  {0xC9, BX_KEY_PAGE_UP}, {0xCB, BX_KEY_LEFT}, {0xCD, BX_KEY_RIGHT}, {0xCF, BX_KEY_END},
  {0xD0, BX_KEY_DOWN}, {0xD1, BX_KEY_PAGE_DOWN}, {0xD3, BX_KEY_DELETE},
};

EXPORT void darkos_key(int scancode, int pressed)
{
  for (const auto &entry : keys) {
    if (entry.scancode == scancode) {
      DEV_kbd_gen_scancode(entry.key | (pressed ? BX_KEY_PRESSED : BX_KEY_RELEASED));
    }
  }
}

static void time_is_up(void *)
{
  bx_pc_system.kill_bochs_request = 1;
  BX_CPU(0)->async_event = 1; // or it won't look until the next interrupt
}

// Runs the PC until that much time has passed for it, then returns so the page
// can do other things. Bochs' main loop normally never ends (see build.sh).
EXPORT void darkos_run(double microseconds)
{
  static int timer = -1;
  Bit32u length = (Bit32u) microseconds;

  if (timer < 0) {
    timer = bx_pc_system.register_timer(NULL, time_is_up, length, false, false, "web");
  }
  bx_pc_system.kill_bochs_request = 0;
  bx_pc_system.activate_timer(timer, length, false);
  while (!bx_pc_system.kill_bochs_request) {
    BX_CPU(0)->cpu_loop();
  }
}

// ---- Parts DarkOS doesn't need ----------------------------------------------

void bx_nogui_gui_c::specific_init(int, char **, unsigned) { put("WEB"); }
void bx_nogui_gui_c::handle_events(void) {}
void bx_nogui_gui_c::flush(void) {}
void bx_nogui_gui_c::clear_screen(void) {}
void bx_nogui_gui_c::graphics_tile_update(Bit8u *, unsigned, unsigned) {}
bool bx_nogui_gui_c::palette_change(Bit8u, Bit8u, Bit8u, Bit8u) { return false; }
int bx_nogui_gui_c::get_clipboard_text(Bit8u **, Bit32s *) { return 0; }
int bx_nogui_gui_c::set_clipboard_text(char *, Bit32u) { return 0; }
unsigned bx_nogui_gui_c::create_bitmap(const unsigned char *, unsigned, unsigned) { return 0; }
unsigned bx_nogui_gui_c::headerbar_bitmap(unsigned, unsigned, void (*)(void)) { return 0; }
void bx_nogui_gui_c::replace_bitmap(unsigned, unsigned) {}
void bx_nogui_gui_c::show_headerbar(void) {}
void bx_nogui_gui_c::mouse_enabled_changed_specific(bool) {}
void bx_nogui_gui_c::exit(void) {}

void bx_nogui_gui_c::dimension_update(unsigned x, unsigned y, unsigned fheight, unsigned, unsigned bpp)
{
  guest_textmode = fheight > 0;
  guest_xres = x;
  guest_yres = y;
  guest_bpp = bpp;
}

#endif
