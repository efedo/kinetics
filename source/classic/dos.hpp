#pragma once
// The emulated PC that the classic interface runs on: 80x25 colour text
// mode, the Borland C++ console functions the original program used
// (conio), the keyboard as getch() saw it, and the subset of Borland's BGI
// graphics used for the plots, in VGA high resolution (640x480): the
// program called initgraph(DETECT) and shipped EGAVGA.BGI, so that is what
// it drew on a VGA PC. It never set a colour, so the plots are white
// (getmaxcolor()) on black.
//
// Coordinates follow Borland: text positions are 1-based (column, row),
// graphics pixels 0-based. There is no SDL here; host.cpp draws the screen.

#include <coroutine>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace classic {

enum Colors {
    BLACK, BLUE, GREEN, CYAN, RED, MAGENTA, BROWN, LIGHTGRAY,
    DARKGRAY, LIGHTBLUE, LIGHTGREEN, LIGHTCYAN, LIGHTRED, LIGHTMAGENTA, YELLOW, WHITE
};

constexpr int kCols = 80;
constexpr int kRows = 25;
constexpr int kGfxWidth = 640;
constexpr int kGfxHeight = 480;

// Borland conio / BGI constants.
enum { _NOCURSOR = 0, _SOLIDCURSOR = 1, _NORMALCURSOR = 2 };
enum { DETECT = 0, VGA = 9, VGAHI = 2 };
enum { DEFAULT_FONT = 0 };
enum { HORIZ_DIR = 0, VERT_DIR = 1 };
enum { LEFT_TEXT = 0, CENTER_TEXT = 1, RIGHT_TEXT = 2 };
enum { BOTTOM_TEXT = 0, TOP_TEXT = 2 };

// Key codes as getch() returned them: a special key is 0 followed by one of
// these scan codes (KEYSTROK.HPP).
namespace key {
inline constexpr uint8_t F1 = 0x3B, F10 = 0x44;
inline constexpr uint8_t HOME = 0x47, UP = 0x48, PGUP = 0x49, LEFT = 0x4B, MIDDLE = 0x4C, RIGHT = 0x4D,
                         END = 0x4F, DOWN = 0x50, PGDN = 0x51, INSERT = 0x52, DEL = 0x53;
inline constexpr uint8_t CTL_LEFT = 0x73, CTL_RIGHT = 0x74, CTL_END = 0x75, CTL_PGDN = 0x76,
                         CTL_HOME = 0x77, CTL_PGUP = 0x84;
inline constexpr uint8_t RETURN = 0x0D, BKSPACE = 0x08, TAB = 0x09, ESC = 0x1B, BELL = 0x07, SPECIAL = 0x00;
// Alt+letter scan codes, A..Z.
inline constexpr uint8_t kAlt[26] = {0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
                                     0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C};
// Not a DOS key: the special key a click on a place with a number types (see Mouse).
inline constexpr uint8_t CLICK = 0xFF;
}  // namespace key

// ---- mouse ------------------------------------------------------------------
// v3.51 had no mouse. Here a click types keys, so that the program's own code
// acts on it: whatever waits for a key lists the places that can be clicked
// meanwhile (with a MouseScope), and the host looks a click up there.

// Text cells, from (left, top) to (right, bottom), that can be clicked. On a
// plot, they are where the cells of the text screen would be.
struct ClickSpot {
    int left, top, right, bottom;
    uint8_t key;           // what a click types: this character,
    bool special = false;  // or 0 and this scan code
    int number = 0;        // with key::CLICK: Machine::clicked afterwards
    // The second click of a double click counts too: for what may be pressed
    // again and again (a toggle, a page), not for a choice, where it would
    // act on the next screen.
    bool repeat = false;
};

struct Mouse {
    std::vector<ClickSpot> spots;  // the first one under the mouse counts
    uint8_t elsewhere = 0;         // the character a click anywhere else types, or 0
    int wheel = 0;                 // the UP or DOWN keys that one notch of the wheel types
};

class Machine {
public:
    // ---- text mode: as at B800:0000, (character, attribute) per cell
    uint8_t vram[kRows * kCols * 2] = {};
    int attr = 0x07;
    int winLeft = 1, winTop = 1, winRight = kCols, winBottom = kRows;
    int curX = 1, curY = 1;  // relative to the window
    int cursorType = _NORMALCURSOR;

    // ---- graphics mode: the host shows pixels instead of vram while set
    bool graphics = false;
    uint8_t pixels[kGfxHeight][kGfxWidth] = {};  // 0 black, 1 white
    int color = 1;  // BGI's current colour, reduced to 0 or 1
    int textDir = HORIZ_DIR, textSize = 1, justH = LEFT_TEXT, justV = TOP_TEXT;

    // ---- keyboard: the bytes getch() would return, oldest first
    std::deque<uint8_t> keys;
    // The suspended innermost task, if any (one chain, so one waiter). Not
    // owned: they dangle once Host::stop() destroys the program, until
    // reset() clears them; only Host::pump() (gated on running) resumes them.
    std::coroutine_handle<> keyWaiter;
    std::coroutine_handle<> frameWaiter;  // a task that asked to let a frame be drawn

    // ---- mouse
    Mouse mouse;      // what can be clicked now; empty unless the program waits for a key
    int clicked = 0;  // the number of the spot clicked last, for key::CLICK

    int pendingBeeps = 0;
    uint64_t changes = 0;  // bumped on every change to the display

    Machine() { reset(); }
    void reset();

    // Host side: queue key bytes and wake a task waiting in getch().
    void push_key(uint8_t ascii);
    void push_special(uint8_t scan);
    // What a click on text cell (x, y) would type (key 0: nothing). Besides
    // the spots, the names of keys on the text screen, such as the ESC of
    // "Press ESC to activate MENU", type those keys.
    ClickSpot spot_at(int x, int y) const;
    // `again`: the second click of a double click. Clicks do nothing unless the program waits for a key.
    void click(int x, int y, bool again = false);
    void scroll(int notches);  // of the wheel, up if positive
    // Resumes whichever task is waiting and can run. Returns true if one ran.
    bool pump();
};

// The one machine the classic interface uses.
Machine& machine();

// Lists what can be clicked while it exists: make one just before waiting for
// a key, in the function that will act on it.
class MouseScope {
public:
    MouseScope() { machine().mouse = {}; }
    ~MouseScope() { machine().mouse = {}; }
    MouseScope(const MouseScope&) = delete;
    MouseScope& operator=(const MouseScope&) = delete;

    void add(const ClickSpot& s) { machine().mouse.spots.push_back(s); }
    // A click there is key::CLICK, a special key, and Machine::clicked is `number`.
    void place(int left, int top, int right, int bottom, int number) {
        add({left, top, right, bottom, key::CLICK, true, number});
    }
    void elsewhere(uint8_t character) { machine().mouse.elsewhere = character; }
    void wheel(int keys) { machine().mouse.wheel = keys; }
};

// ---- conio (text mode) -----------------------------------------------------
// gettext/puttext copy a screen rectangle as (character, attribute) pairs,
// row by row; a rectangle not wholly on the screen does nothing and gives 0.
int gettext(int left, int top, int right, int bottom, void* dest);
int puttext(int left, int top, int right, int bottom, const void* src);
void clrscr();
void textattr(int attribute);
void textcolor(int c);
void textbackground(int c);
void window(int left, int top, int right, int bottom);
void gotoxy(int x, int y);
int wherex();
int wherey();
void putch(int c);
void cputs(const char* s);
void _setcursortype(int type);
void beep();  // putchar(BELL)

// ---- keyboard ---------------------------------------------------------------
// `co_await getch()`: the next byte, as Borland's getch() returned it.
// Doesn't suspend when a byte is queued; Machine::pump() resumes a waiter
// only once a byte is there for await_resume.
struct GetchAwaiter {
    bool await_ready() const noexcept { return !machine().keys.empty(); }
    void await_suspend(std::coroutine_handle<> h) noexcept { machine().keyWaiter = h; }
    int await_resume() {
        auto& m = machine();
        const int k = m.keys.front();
        m.keys.pop_front();
        return k;
    }
};
inline GetchAwaiter getch() { return {}; }
inline bool kbhit() { return !machine().keys.empty(); }

// `co_await next_frame()`: let the host draw the screen and collect input,
// for long loops that poll kbhit(). The task resumes at the next pump: each
// frame, and also each SDL event.
struct FrameAwaiter {
    bool await_ready() const noexcept { return false; }
    void await_suspend(std::coroutine_handle<> h) noexcept { machine().frameWaiter = h; }
    void await_resume() noexcept {}
};
inline FrameAwaiter next_frame() { return {}; }

// ---- BGI graphics (VGA high resolution) -------------------------------------
void initgraph(int* driver, int* mode, const char* path);
void closegraph();
int getgraphmode();
void setgraphmode(int mode);
void restorecrtmode();
void cleardevice();
int getmaxx();
int getmaxy();
void setcolor(int c);
// Clipped to the screen. Doesn't bump Machine::changes (line and outtextxy do).
void putpixel(int x, int y, int c);
void line(int x1, int y1, int x2, int y2);
// The font is ignored: always the 8x8 DEFAULT_FONT, magnified by size (1..10).
void settextstyle(int font, int direction, int size);
void settextjustify(int horiz, int vert);
int textwidth(const char* s);
int textheight(const char* s);
// BGI text takes code page 437 bytes, as in DOS: pass cp437("...") for text
// with characters such as "┴".
void outtextxy(int x, int y, const char* s);

// Glyph rows for host rendering and BGI text.
const uint16_t* vga_glyph(uint8_t c);  // 16 rows, 9 bits each, MSB = left
const uint8_t* bios_glyph(uint8_t c);  // 8 rows, 8 bits each, MSB = left
const uint8_t* bgi_glyph(uint8_t c);   // BGI's DEFAULT_FONT, same layout

}  // namespace classic
