#pragma once
// DemoPaint.h — Touch Paint for remote_GFX_Demo (from Web_Multi4_TftTouchPaint3).
// Included by remote_GFX_Demo.ino after the shared helpers (display, ts, text(), button(), inRect()).
//
// The sketch keeps the picture as a list of dots, so a display that joins later gets the whole
// picture again, and so does going back to the start screen and returning.

#define PT_HEADER_H     30
#define PT_SWATCH_H     30
#define PT_SWATCH_W     30
#define PT_NUM_SWATCHES  7
#define PT_PENRADIUS     3

static const uint16_t PT_SWATCHES[PT_NUM_SWATCHES] = { RED, YELLOW, GREEN, CYAN, BLUE, MAGENTA, WHITE };
static const Rect     PT_MENU = { 238, 3, 76, 24 };

// Every dot painted (oldest dropped when full), 6 bytes each.
struct PtDot { int16_t x; int16_t y; uint8_t c; };
#define PT_MAX_DOTS 4000
static PtDot    ptDots[PT_MAX_DOTS];
static uint16_t ptNext  = 0;
static uint16_t ptCount = 0;

static uint8_t ptColor = 0;           // index into PT_SWATCHES
static int16_t ptLastX = -1, ptLastY = -1;

static void ptAddDot(int16_t x, int16_t y, uint8_t c)
{
    ptDots[ptNext] = { x, y, c };
    ptNext = (ptNext + 1) % PT_MAX_DOTS;
    if (ptCount < PT_MAX_DOTS) ptCount++;
}

static void ptSelection()
{
    display.fillRect(0, DISP_H - PT_SWATCH_H - 4, DISP_W, 4, BLACK);
    display.drawRect(ptColor * PT_SWATCH_W, DISP_H - PT_SWATCH_H - 4, PT_SWATCH_W, 4, PT_SWATCHES[ptColor]);
}

static void ptChrome()
{
    display.fillRect(0, 0, DISP_W, PT_HEADER_H, DKGREY);
    text(8, 8, 2, WHITE, "Touch Paint");
    button(PT_MENU, RED, WHITE, 2, "MENU");

    for (int i = 0; i < PT_NUM_SWATCHES; i++)
        display.fillRect(i * PT_SWATCH_W, DISP_H - PT_SWATCH_H, PT_SWATCH_W, PT_SWATCH_H, PT_SWATCHES[i]);
    Rect clr = { PT_NUM_SWATCHES * PT_SWATCH_W, DISP_H - PT_SWATCH_H, DISP_W - PT_NUM_SWATCHES * PT_SWATCH_W, PT_SWATCH_H };
    button(clr, LTGREY, BLACK, 2, "CLR");
    ptSelection();
}

// Draw everything: used when Paint starts and whenever a display joins.
static void paintDraw()
{
    while (ts.available()) ts.getQueuedPoint();
    ptLastX = ptLastY = -1;

    display.begin(DISP_W, DISP_H);                 // displays reset, touch off
    display.setTitle("Touch Paint");
    display.clearButtons();
    display.setButton1("Menu");                    // toolbar button 1 = back to the start screen
    display.fillScreen(BLACK);
    ptChrome();

    uint16_t start = (ptNext + PT_MAX_DOTS - ptCount) % PT_MAX_DOTS;
    for (uint16_t i = 0; i < ptCount; i++) {
        const PtDot &d = ptDots[(start + i) % PT_MAX_DOTS];
        display.fillCircle(d.x, d.y, PT_PENRADIUS, PT_SWATCHES[d.c]);
        if ((i % 50) == 49) display.flush();
    }
    ptChrome();                                    // strokes may have been drawn over the bars
    display.flush();
    ts.begin(TOUCH_MODE_RESISTIVE, 16);            // LAST: touch on
}

static void paintStart() { paintDraw(); }

static void paintLoop()
{
    bool drew = false;
    while (ts.available()) {
        TSPoint p = ts.getQueuedPoint();

        if (p.z <= RemoteTouchScreen::MINPRESSURE) { ptLastX = ptLastY = -1; continue; }
        if (p.x == ptLastX && p.y == ptLastY) continue;
        bool newTouch = (ptLastX < 0);
        ptLastX = p.x; ptLastY = p.y;

        if (p.y < PT_HEADER_H) {                                    // header: only MENU does anything
            if (newTouch && inRect(PT_MENU, p.x, p.y)) menuRequested = true;
            continue;
        }
        if (p.y >= DISP_H - PT_SWATCH_H) {                          // swatch / CLR row
            int idx = p.x / PT_SWATCH_W;
            if (idx < PT_NUM_SWATCHES) {
                ptColor = (uint8_t)idx;
                ptSelection();
            } else {
                ptNext = 0; ptCount = 0;                            // CLEAR: forget the strokes too
                display.fillRect(0, PT_HEADER_H, DISP_W, DISP_H - PT_HEADER_H - PT_SWATCH_H, BLACK);
                ptSelection();
            }
            display.flush();
            continue;
        }
        display.fillCircle(p.x, p.y, PT_PENRADIUS, PT_SWATCHES[ptColor]);
        ptAddDot(p.x, p.y, ptColor);
        drew = true;
    }
    if (drew) display.flush();
    if (!drew) delay(5);
}
