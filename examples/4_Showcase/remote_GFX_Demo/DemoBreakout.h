#pragma once
// DemoBreakout.h — Breakout for remote_GFX_Demo, 320x480.
//
// Original sketch by Enrique Albertos (public domain), as ported in Web_Breakout.  Game logic is
// unchanged.  Differences: the screen is 320x480; the "touch to start" waits are a state machine
// (the sketch never blocks, so MENU and new displays keep working); a display that joins gets the
// current game redrawn instead of restarting it; MENU and AUTO are boxes in the header bar so
// they work on every display, including the TFT.

#define BO_SCORE_SIZE    30
#define BO_GAMES         16
#define BO_HEADER_COLOR  0x4016
#define BO_TOUCH_MS      30

struct BoGame {
    int ballsize, playerwidth, playerheight, exponent, top, rows, columns, brickGap, lives;
    int wall[8];
    int initVelx, initVely;
};

struct BoState {
    uint16_t ballx, bally, ballxold, ballyold;
    int velx, vely, playerx, playerxold;
    int wallState[8];
    int score, remainingLives, top, bottom, walltop, wallbottom, brickheight, brickwidth;
};

static const BoGame boGames[BO_GAMES] = {
    {10,60,8,6,40,8,8,3,3,{0x18,0x66,0xFF,0xDB,0xFF,0x7E,0x24,0x3C},28,-28},
    {10,50,8,6,40,8,8,3,3,{0xFF,0x99,0xFF,0xE7,0xBD,0xDB,0xE7,0xFF},28,-28},
    {10,50,8,6,40,8,8,3,3,{0xAA,0x55,0xAA,0x55,0xAA,0x55,0xAA,0x55},28,-28},
    { 8,50,8,6,40,8,8,3,3,{0xFF,0xC3,0xC3,0xC3,0xC3,0xC3,0xC3,0xFF},34,-34},
    {10,40,8,6,40,8,8,3,3,{0xFF,0xAA,0xAA,0xFF,0xFF,0xAA,0xAA,0xFF},28,-28},
    {10,40,8,6,40,8,8,3,3,{0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA},28,-28},
    {12,64,8,6,60,4,2,3,4,{0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF},20,-20},
    {12,60,8,6,60,5,3,3,4,{0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF},22,-22},
    {10,56,8,6,30,6,4,3,4,{0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF},24,-24},
    {10,52,8,6,30,7,5,3,4,{0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF},26,-26},
    { 8,48,8,6,30,8,6,3,3,{0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF},28,-28},
    { 8,44,8,6,30,8,7,3,3,{0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF},30,-30},
    { 8,40,8,6,30,8,8,3,3,{0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF},32,-32},
    { 8,36,8,6,40,8,8,3,3,{0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF},34,-34},
    { 8,36,8,6,40,8,8,3,3,{0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA,0xAA},34,-34},
    { 8,36,8,6,40,8,8,3,3,{0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF},36,-36},
};

enum BoPhase : uint8_t { BO_PLAY, BO_WAIT_START, BO_WAIT_OVER };

static const BoGame *boGame = &boGames[0];
static BoState       bo;
static int           boLevel      = 0;
static BoPhase       boPhase      = BO_WAIT_START;
static bool          boAuto       = false;
static bool          boWon        = false;       // the "game over" message says YOU WIN
static bool          boNeedRelease = false;      // a finger is still down from the last screen
static bool          boHeaderHeld  = false;      // MENU/AUTO already handled for this touch
static uint32_t      boWaitFrom   = 0;

// The ball and paddle are drawn at most 40 times a second, and only when they have moved a pixel
// or something drew over them.  The game itself runs as fast as before.
#define BO_FRAME_MS 25
static bool     boBallDirty = true, boPaddleDirty = true;
static int      boShownX, boShownY, boShownPadX;      // where they are on the screen
static uint32_t boFrameMs = 0;

static const Rect    BO_MENU = {  84, 3, 60, 24 };
static const Rect    BO_AUTO = { 150, 3, 60, 24 };
static const uint16_t BO_ROW_COLORS[8] = { RED, RED, BLUE, BLUE, YELLOW, YELLOW, GREEN, GREEN };
static const uint8_t  BO_POINTS[8]     = { 7, 7, 5, 5, 3, 3, 1, 1 };
static const uint8_t  BO_BIT[8]        = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 };

static inline void    boSetBrick(int w[], uint8_t x, uint8_t y)   { w[y] |=  BO_BIT[x]; }
static inline void    boUnsetBrick(int w[], uint8_t x, uint8_t y) { w[y] &= ~BO_BIT[x]; }
static inline bool    boIsBrick(const int w[], uint8_t x, uint8_t y) { return (w[y] & BO_BIT[x]) != 0; }

// ── Drawing ───────────────────────────────────────────────────────────────────

// Text with a background box, at x (or centred when x < 0), y.
static void boBoxed(int16_t x, int16_t y, const char *s, uint8_t size, uint16_t fg, uint16_t bg)
{
    int16_t w = (int16_t)strlen(s) * 6 * size, h = 8 * size;
    if (x < 0) x = (DISP_W - w) / 2;
    fillRectClip(x - 4, y - 2, w + 8, h + 4, bg);
    text(x, y, size, fg, s);
}

static void boLives()
{
    for (int i = 0; i < boGame->lives;      i++) display.fillCircle((1 + i) * 15, 15, 5, BLACK);
    for (int i = 0; i < bo.remainingLives;  i++) display.fillCircle((1 + i) * 15, 15, 5, YELLOW);
}

static void boScore()
{
    char b[8];
    snprintf(b, sizeof(b), "%04d", bo.score);
    boBoxed(DISP_W - 50, 6, b, 2, YELLOW, BO_HEADER_COLOR);
}

static void boAutoBox()
{
    button(BO_AUTO, boAuto ? GREEN : DKGREY, boAuto ? BLACK : WHITE, 2, "AUTO");
}

static void boHeader()
{
    fillRectClip(0, 0, DISP_W, BO_SCORE_SIZE, BO_HEADER_COLOR);
    boLives();
    button(BO_MENU, RED, WHITE, 2, "MENU");
    boAutoBox();
    boScore();
}

static void boBrick(int x, int row, uint16_t color)
{
    fillRectClip(bo.brickwidth * x + boGame->brickGap,
                     bo.walltop + bo.brickheight * row + boGame->brickGap,
                     bo.brickwidth  - boGame->brickGap * 2,
                     bo.brickheight - boGame->brickGap * 2, color);
}

static void boPlayer()
{
    fillRectClip(bo.playerx, bo.bottom, boGame->playerwidth, boGame->playerheight, YELLOW);
    if (bo.playerx < bo.playerxold)
        fillRectClip(bo.playerx + boGame->playerwidth, bo.bottom,
                         abs(bo.playerx - bo.playerxold), boGame->playerheight, BLACK);
    else
        fillRectClip(bo.playerxold, bo.bottom,
                         abs(bo.playerx - bo.playerxold), boGame->playerheight, BLACK);
}

static void boBall(int x, int y, int xold, int yold, int size)
{
    if      (xold <= x && yold <= y) { fillRectClip(xold, yold, size, y - yold, BLACK); fillRectClip(xold, yold, x - xold, size, BLACK); }
    else if (xold >= x && yold >= y) { fillRectClip(x + size, yold, xold - x, size, BLACK); fillRectClip(xold, y + size, size, yold - y, BLACK); }
    else if (xold <= x && yold >= y) { fillRectClip(xold, yold, x - xold, size, BLACK); fillRectClip(xold, y + size, size, yold - y, BLACK); }
    else                             { fillRectClip(xold, yold, size, y - yold, BLACK); fillRectClip(x + size, yold, xold - x, size, BLACK); }
    fillRectClip(x, y, size, size, YELLOW);
}

// The whole board from the game state: used for a new level, and when a display joins.
static void boDrawBoard()
{
    display.fillScreen(BLACK);
    boHeader();
    for (int r = 0; r < boGame->rows; r++)
        for (int c = 0; c < boGame->columns; c++)
            if (boIsBrick(bo.wallState, c, r)) boBrick(c, r, BO_ROW_COLORS[r]);
    bo.playerxold = bo.playerx;
    boPlayer();
    int bx = bo.ballx >> boGame->exponent, by = bo.bally >> boGame->exponent;
    fillRectClip(bx, by, boGame->ballsize, boGame->ballsize, YELLOW);
    boShownX    = bx;                                 // nothing old to erase
    boShownY    = by;
    boShownPadX = bo.playerx;
    boBallDirty = boPaddleDirty = false;
}

// Bring the ball and paddle on screen up to date.
static void boDrawMoved()
{
    const int size = boGame->ballsize;
    const int x = bo.ballx >> boGame->exponent, y = bo.bally >> boGame->exponent;
    bool drew = false;
    if (x != boShownX || y != boShownY || boBallDirty) {
        boBall(x, y, boShownX, boShownY, size);
        if (max(y, boShownY) + size > bo.bottom) boPaddleDirty = true;    // may have cut into it
        boShownX = x;
        boShownY = y;
        boBallDirty = false;
        drew = true;
    }
    if (bo.playerx != boShownPadX || boPaddleDirty) {
        if (bo.playerx != boShownPadX && boShownY + size > bo.bottom) boBallDirty = true;
        bo.playerxold = boShownPadX;                  // boPlayer() erases from here
        boPlayer();
        boShownPadX = bo.playerx;
        boPaddleDirty = false;
        drew = true;
    }
    if (drew) {
        display.flush();
        boFrameMs = millis();
    }
}

static void boMessage()
{
    if (boPhase == BO_WAIT_START) {
        boBoxed(-1, 300, "BREAKOUT",        3, YELLOW, BLACK);      // below the wall
        boBoxed(-1, 340, "TOUCH TO START",  2, RED,    BLACK);
    } else if (boPhase == BO_WAIT_OVER) {
        boBoxed(-1, 300, boWon ? "YOU WIN" : "GAME OVER", 3, YELLOW, BLACK);
        boBoxed(-1, 340, "TOUCH TO START",  2, RED,    BLACK);
    }
}

// ── Game set-up ───────────────────────────────────────────────────────────────

static void boSetupState()
{
    const BoGame *g = boGame;
    bo.bottom      = DISP_H - 30;
    bo.brickwidth  = DISP_W / g->columns;
    bo.brickheight = DISP_H / 24;
    bo.walltop     = g->top + 40;
    bo.wallbottom  = bo.walltop + g->rows * bo.brickheight;
    for (int i = 0; i < 8; i++) bo.wallState[i] = 0;
    for (int r = 0; r < g->rows; r++)
        for (int c = 0; c < g->columns; c++)
            if (boIsBrick(g->wall, c, r)) boSetBrick(bo.wallState, c, r);
    bo.playerx        = DISP_W / 2 - g->playerwidth / 2;
    bo.playerxold     = bo.playerx;
    bo.remainingLives = g->lives;
    bo.bally          = bo.bottom << g->exponent;
    bo.ballyold       = bo.bally;
    bo.ballx          = (uint16_t)((DISP_W / 2) << g->exponent);      // starts above the paddle
    bo.ballxold       = bo.ballx;
    bo.velx           = g->initVelx;
    bo.vely           = g->initVely;
}

static void boWait(BoPhase ph)
{
    boPhase       = ph;
    boWaitFrom    = millis();
    boNeedRelease = true;                         // ignore a finger that is still down
    boMessage();
    display.flush();
}

static void boNewGame(int level)
{
    boLevel = level;
    boGame  = &boGames[level];
    boSetupState();
    boDrawBoard();
    boWait(BO_WAIT_START);
}

// Full draw including the display set-up: used when Breakout starts, and when a display joins.
static void boDraw()
{
    while (ts.available()) ts.getQueuedPoint();
    boHeaderHeld = false;
    display.begin(DISP_W, DISP_H);
    display.setTitle("Breakout");
    display.clearButtons();
    display.setButton1("Menu");
    display.setButton2("Auto");
    boDrawBoard();
    boMessage();
    display.flush();
    ts.begin(TOUCH_MODE_RESISTIVE, BO_TOUCH_MS);  // LAST: touch on
}

static void boStart()
{
    autoRequested = false;
    boAuto = false;
    boWon  = false;
    boLevel = 0;
    boGame  = &boGames[0];
    boSetupState();
    bo.score = 0;
    boPhase = BO_WAIT_START;
    boWaitFrom = millis();
    boNeedRelease = true;
    boDraw();
}

// ── Game rules (unchanged from the original) ──────────────────────────────────

static void boHitBrick(int x, int row)
{
    bo.score += BO_POINTS[row];
    boBrick(x, row, WHITE);
    boBrick(x, row, BLUE);
    boBrick(x, row, BLACK);
    boUnsetBrick(bo.wallState, x, row);
    boScore();
    boBallDirty = true;                               // the erased brick may have cut into it
}

static int boCorner(uint16_t x, uint16_t y)
{
    if (y > (uint16_t)bo.walltop && y < (uint16_t)bo.wallbottom) {
        int row = (y - bo.walltop) / bo.brickheight;
        int col = x / bo.brickwidth;
        if (col > 7) col = 7;
        if (row > 7) row = 7;
        if (boIsBrick(bo.wallState, col, row)) { boHitBrick(col, row); return 1; }
    }
    return 0;
}

static void boBrickCollision(uint16_t x, uint16_t y)
{
    int x1 = x + boGame->ballsize, y1 = y + boGame->ballsize;
    int hits = boCorner(x, y) + boCorner(x1, y1) + boCorner(x, y1) + boCorner(x1, y);
    if (hits > 0) {
        bo.vely = -bo.vely;
        if (((x % bo.brickwidth == 0) && bo.velx < 0) ||
            (((x + boGame->ballsize) % bo.brickwidth == 0) && bo.velx > 0))
            bo.velx = -bo.velx;
    }
}

static void boBorderCollision(uint16_t x, uint16_t y)
{
    const BoGame *g = boGame;
    if (x + g->ballsize >= DISP_W) bo.velx = -abs(bo.velx);
    if (x == 0)                    bo.velx =  abs(bo.velx);
    if (y <= BO_SCORE_SIZE)        bo.vely =  abs(bo.vely);
    if ((y + g->ballsize) >= (uint16_t)bo.bottom
        && (y + g->ballsize) <= (uint16_t)(bo.bottom + g->playerheight)
        && x >= (uint16_t)bo.playerx
        && x <= (uint16_t)(bo.playerx + g->playerwidth)) {
        if      (x > (uint16_t)(bo.playerx + g->playerwidth - 6)) bo.velx--;
        else if (x < (uint16_t)(bo.playerx + 6))                  bo.velx++;
        bo.vely = -abs(bo.vely);
    }
}

static void boBallExit(uint16_t, uint16_t y)
{
    if ((y + boGame->ballsize) >= DISP_H) {
        bo.remainingLives--;
        boLives();
        display.flush();
        delay(500);
        bo.vely = -abs(bo.vely);
    }
}

static bool boNoBricks()
{
    for (int i = 0; i < boGame->rows; i++) if (bo.wallState[i]) return false;
    return true;
}

// ── Input ─────────────────────────────────────────────────────────────────────
// Returns 1 and the paddle x while a finger is on the playing field, 0 otherwise.
// A tap in the header bar works the MENU and AUTO boxes (once per touch).
static int boReadTouch(int &padX)
{
    TSPoint tp = ts.getPoint();
    if (tp.z <= RemoteTouchScreen::MINPRESSURE) { boHeaderHeld = false; return 0; }
    if (tp.y < BO_SCORE_SIZE) {
        if (!boHeaderHeld) {
            boHeaderHeld = true;
            if      (inRect(BO_MENU, tp.x, tp.y)) menuRequested = true;
            else if (inRect(BO_AUTO, tp.x, tp.y)) autoRequested = true;
        }
        return 0;
    }
    padX = tp.x;
    return 1;
}

// ── One pass of the main loop ─────────────────────────────────────────────────

static void boLoop()
{
    if (autoRequested) {                           // toolbar button 2 or the AUTO box
        autoRequested = false;
        boAuto = !boAuto;
        boAutoBox();
        display.flush();
        Serial.printf("[Breakout] auto-play %s\n", boAuto ? "ON" : "OFF");
    }

    int padX = 0;
    int touching = boReadTouch(padX);

    // Waiting for "touch to start" (or 2 s in auto-play)
    if (boPhase != BO_PLAY) {
        if (!touching) boNeedRelease = false;
        bool go = (touching && !boNeedRelease) || (boAuto && millis() - boWaitFrom >= 2000);
        if (!go) { delay(20); return; }
        if (boPhase == BO_WAIT_OVER) { bo.score = 0; boWon = false; boNewGame(0); return; }
        boPhase = BO_PLAY;
        boDrawBoard();                             // erase the message
        display.flush();
        return;
    }

    // Paddle
    const BoGame *g = boGame;
    bo.playerxold = bo.playerx;
    if (boAuto) {
        bo.playerx = (bo.ballx >> g->exponent) - g->playerwidth / 2;
        if (bo.playerx >= DISP_W - g->playerwidth) bo.playerx = DISP_W - g->playerwidth;
        if (bo.playerx < 0) bo.playerx = 0;
    } else if (touching) {
        int nx = padX - g->playerwidth / 2;
        if (nx < 0) nx = 0;
        if (nx >= DISP_W - g->playerwidth) nx = DISP_W - g->playerwidth;
        bo.playerx = nx;
    }

    int maxV = (1 << g->exponent) - 1;
    if (abs(bo.vely) > maxV) bo.vely = maxV * ((bo.vely > 0) - (bo.vely < 0));
    if (abs(bo.velx) > maxV) bo.velx = maxV * ((bo.velx > 0) - (bo.velx < 0));

    bo.ballx += bo.velx;
    bo.bally += bo.vely;

    boBrickCollision(bo.ballx >> g->exponent, bo.bally >> g->exponent);
    boBorderCollision(bo.ballx >> g->exponent, bo.bally >> g->exponent);
    boBallExit(bo.ballx >> g->exponent, bo.bally >> g->exponent);

    if (millis() - boFrameMs >= BO_FRAME_MS) boDrawMoved();

    bo.velx = (20 + (bo.score >> 3)) * ((bo.velx > 0) - (bo.velx < 0));
    bo.vely = (20 + (bo.score >> 3)) * ((bo.vely > 0) - (bo.vely < 0));

    if (boNoBricks()) {
        if (boLevel < BO_GAMES - 1) boNewGame(boLevel + 1);
        else { boWon = true; boWait(BO_WAIT_OVER); }
    } else if (bo.remainingLives <= 0) {
        boWon = false;
        boWait(BO_WAIT_OVER);
    }

    delay(5);
}
