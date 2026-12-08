#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <libpad.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <math.h>
#include <stdio.h>

#define SEG 200.0f
#define LEN 700
#define LAPS 2
#define NCARS 11
#define DIST 90
#define RGB(r,g,b) GS_SETREG_RGBAQ(r,g,b,0x80,0)

typedef struct { float z, x, v; u64 col; } Car;
typedef struct { float x, y, w; int i; } Pt;
enum { MENU, RACE, END };

static GSGLOBAL *gs;
static char padBuf[256] __attribute__((aligned(64)));
static float road[LEN], pz, px, speed, boost, raceTime, count;
static Car cars[NCARS];
static int state = MENU, lvl = 0, nitro, place = 12;

/* tela logica 400x240 convertida para 640x448 */
static float SX(float x) { x *= 1.6f; return x < -600 ? -600 : x > 1240 ? 1240 : x; }
static float SY(float y) { y *= 448.0f / 240.0f; return y > 1000 ? 1000 : y; }

static void rect(float x, float y, float w, float h, u64 c) {
    gsKit_prim_sprite(gs, SX(x), SY(y), SX(x + w), SY(y + h), 0, c);
}

static void quad(float x1, float y1, float w1, float x2, float y2, float w2, u64 c) {
    gsKit_prim_quad(gs, SX(x1 - w1), SY(y1), SX(x2 - w2), SY(y2),
                    SX(x1 + w1), SY(y1), SX(x2 + w2), SY(y2), 0, c);
}

/* fonte 3x5: cada digito octal e uma linha */
static const unsigned short DIG[10] = {
    075557,026227,071747,071717,055711,074717,074757,071111,075757,075717 };
static const unsigned short LET[26] = {
    025755,065656,034443,065556,074647,074644,034553,055755,072227,011152,
    055655,044447,057755,065555,025552,065644,025563,065655,034216,072222,
    055557,055552,055775,055255,055222,071247 };

static void text(const char *s, float x, float y, float size, u64 c) {
    for (; *s; s++, x += 4 * size) {
        unsigned short g = 0;
        int i;
        if (*s >= '0' && *s <= '9') g = DIG[*s - '0'];
        else if (*s >= 'A' && *s <= 'Z') g = LET[*s - 'A'];
        else if (*s == '/') g = 011244;
        for (i = 0; i < 15; i++)
            if (g & (1 << (14 - i)))
                rect(x + (i % 3) * size, y + (i / 3) * size, size, size, c);
    }
}

static void car(float cx, float cy, float w, u64 col) {
    float h = w * 0.5f;
    u64 black = RGB(15,15,15), red = RGB(255,40,40);
    if (w < 2) return;
    rect(cx - .52f*w, cy - .35f*h, .20f*w, .35f*h, black);
    rect(cx + .32f*w, cy - .35f*h, .20f*w, .35f*h, black);
    rect(cx - .50f*w, cy - .65f*h, w, .45f*h, col);
    rect(cx - .30f*w, cy - h, .60f*w, .38f*h, col);
    rect(cx - .24f*w, cy - .93f*h, .48f*w, .27f*h, RGB(25,40,75));
    rect(cx - .52f*w, cy - .74f*h, 1.04f*w, .11f*h, black);
    rect(cx - .44f*w, cy - .52f*h, .22f*w, .13f*h, red);
    rect(cx + .22f*w, cy - .52f*h, .22f*w, .13f*h, red);
}

static void setup(void) {
    static const float shape[10] = {0, .6f, 0, -.8f, 0, 1, -1, 0, -.5f, 0};
    int i;
    for (i = 0; i < LEN; i++)
        road[i] = shape[(i / 70) % 10] * (1.0f + lvl * 0.5f) * sinf((i % 70) / 70.0f * 3.14159f);
    for (i = 0; i < NCARS; i++) {
        cars[i].z = 600 + i * 420;
        cars[i].x = (i % 2) ? .45f : -.45f;
        cars[i].v = 7000 + i * 190;
        cars[i].col = (i % 3 == 0) ? RGB(40,100,255) : (i % 3 == 1) ? RGB(30,190,90) : RGB(255,140,20);
    }
    pz = px = speed = boost = raceTime = 0;
    nitro = 3; count = 3; place = 12; state = RACE;
}

static void update(float dt, u32 held, u32 hit) {
    float max, r, curve;
    int i;
    if (state == MENU) {
        if (hit & PAD_LEFT) { lvl = (lvl + 2) % 3; setup(); state = MENU; }
        if (hit & PAD_RIGHT) { lvl = (lvl + 1) % 3; setup(); state = MENU; }
        if (hit & (PAD_CROSS | PAD_START)) setup();
        return;
    }
    if (state == END) {
        if (hit & PAD_START) {
            if (place <= 3 && lvl < 2) { lvl++; setup(); }
            else state = MENU;
        }
        return;
    }
    if (count > 0) { count -= dt; return; }
    raceTime += dt; boost -= dt;
    if ((hit & PAD_CIRCLE) && nitro > 0 && boost <= 0) { nitro--; boost = 2.5f; }
    max = boost > 0 ? 13500 : 10000;
    if ((held & PAD_CROSS) || boost > 0) speed += (boost > 0 ? 9000 : 3800) * dt;
    else speed -= 2000 * dt;
    if (held & PAD_SQUARE) speed -= 9000 * dt;
    if (fabsf(px) > 1.05f && speed > 4000) speed -= 9000 * dt;
    if (speed > max) speed -= 6000 * dt;
    if (speed < 0) speed = 0;
    r = speed / 10000;
    curve = road[(int)(pz / SEG) % LEN];
    if (held & PAD_LEFT) px -= 2.2f * dt * (r > .5f ? 1 : r * 2);
    if (held & PAD_RIGHT) px += 2.2f * dt * (r > .5f ? 1 : r * 2);
    px -= curve * r * r * dt * .9f;
    if (px > 2) px = 2;
    if (px < -2) px = -2;
    pz += speed * dt;
    place = 1;
    for (i = 0; i < NCARS; i++) {
        Car *o = &cars[i];
        float d;
        o->z += o->v * (raceTime < 4 ? raceTime / 4 : 1) * dt;
        d = o->z - pz;
        if (d > 0 && d < 220 && fabsf(o->x - px) < .42f && speed > o->v * .6f) {
            speed = o->v * .55f; o->z += 120; px += px < o->x ? -.2f : .2f;
        }
        if (o->z > pz) place++;
    }
    if (pz >= LEN * SEG * LAPS) { speed = 0; state = END; }
}

static void draw(void) {
    static Pt p[DIST];
    u64 sky[3] = { RGB(77,184,255), RGB(255,138,76), RGB(20,16,60) };
    u64 gA[3] = { RGB(232,200,120), RGB(47,143,58), RGB(48,48,74) };
    u64 gB[3] = { RGB(220,184,102), RGB(39,124,49), RGB(40,40,62) };
    u64 hill[3] = { RGB(42,127,184), RGB(107,58,110), RGB(7,6,28) };
    u64 white = RGB(255,255,255), yellow = RGB(255,204,31);
    const char *names[3] = { "LITORAL", "SERRA", "CIDADE" };
    int base = (int)(pz / SEG), n, k;
    float pct = fmodf(pz, SEG) / SEG, dx = -road[base % LEN] * pct, ox = 0;
    char buf[40];

    rect(0, 0, 400, 120, sky[lvl]);
    rect(300, 25, 24, 24, lvl == 2 ? white : RGB(255,230,107));
    for (n = 0; n < 9; n++) {
        float h = 18 + (n * 37) % 40;
        rect(n * 48, 120 - h, 36, h, hill[lvl]);
    }
    rect(0, 120, 400, 120, gA[lvl]);

    for (n = 0; n < DIST; n++) {
        float d = (n + 1 - pct) * SEG, s = 160 / (d + 120);
        p[n].x = 200 + (ox - px * 1000) * s;
        p[n].y = 120 + 630 * s;
        p[n].w = 1000 * s;
        p[n].i = base + n;
        ox += dx * 22;
        dx += road[(base + n) % LEN] * .55f;
    }
    for (n = DIST - 2; n >= 0; n--) {
        Pt a = p[n], b = p[n + 1];
        int alt = (a.i / 3) % 2;
        rect(0, b.y, 400, a.y - b.y + 1, alt ? gA[lvl] : gB[lvl]);
        quad(a.x, a.y + 1, a.w * 1.14f, b.x, b.y, b.w * 1.14f, alt ? RGB(230,30,30) : white);
        quad(a.x, a.y + 1, a.w, b.x, b.y, b.w,
             a.i % LEN < 3 ? white : alt ? RGB(102,106,114) : RGB(93,97,105));
        if (alt) quad(a.x, a.y + 1, a.w * .025f, b.x, b.y, b.w * .025f, white);
        if (a.i % 12 == 0) {
            for (k = -1; k <= 1; k += 2) {
                float tx = a.x + a.w * 1.5f * k, h = a.w * .7f;
                rect(tx - h * .05f, a.y - h, h * .1f, h, RGB(74,45,26));
                rect(tx - h * .25f, a.y - h * 1.3f, h * .5f, h * .4f, RGB(23,107,44));
            }
        }
        for (k = 0; k < NCARS; k++) {
            float m = (cars[k].z - pz) / SEG + pct - 1;
            if (m >= n && m < n + 1) {
                float f = m - n, w = a.w + (b.w - a.w) * f;
                car(a.x + (b.x - a.x) * f + cars[k].x * w, a.y + (b.y - a.y) * f, w * .55f, cars[k].col);
            }
        }
    }

    if (state == MENU) {
        text("TURBO ESTRADA", 96, 40, 4, yellow);
        text(names[lvl], 160, 100, 4, white);
        text("APERTE X", 152, 150, 3, yellow);
        return;
    }
    car(200, 230, 100, RGB(227,27,35));
    if (boost > 0) {
        rect(176, 224, 8, 12, RGB(60,255,255));
        rect(216, 224, 8, 12, RGB(60,255,255));
    }
    sprintf(buf, "POS %d/12", place);
    text(buf, 16, 14, 3, yellow);
    sprintf(buf, "VOLTA %d/%d", pz >= LEN * SEG ? 2 : 1, LAPS);
    text(buf, 160, 14, 2, white);
    sprintf(buf, "TEMPO %d", (int)raceTime);
    text(buf, 310, 14, 2, white);
    sprintf(buf, "%d KMH", (int)(speed / 40));
    text(buf, 300, 215, 3, white);
    sprintf(buf, "NITRO %d", nitro);
    text(buf, 16, 215, 3, RGB(60,255,255));
    if (count > 0) {
        sprintf(buf, "%d", (int)count + 1);
        text(buf, 190, 80, 8, yellow);
    }
    if (state == END) {
        sprintf(buf, "%d LUGAR", place);
        text(buf, 144, 70, 4, yellow);
        text(place <= 3 ? "CLASSIFICADO" : "TENTE DE NOVO", 148, 110, 2, white);
        text("APERTE START", 152, 140, 2, white);
    }
}

int main(void) {
    struct padButtonStatus btn;
    u32 held = 0, old = 0;

    SifInitRpc(0);
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    padInit(0);
    padPortOpen(0, 0, padBuf);

    gs = gsKit_init_global();
    gs->PSM = GS_PSM_CT24;
    gs->ZBuffering = GS_SETTING_OFF;
    gs->DoubleBuffering = GS_SETTING_ON;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);
    setup();
    state = MENU;

    while (1) {
        int st = padGetState(0, 0);
        held = 0;
        if ((st == PAD_STATE_STABLE || st == PAD_STATE_FINDCTP1) && padRead(0, 0, &btn))
            held = 0xffff ^ btn.btns;
        update(1.0f / (gs->Mode == GS_MODE_PAL ? 50 : 60), held, held & ~old);
        old = held;
        draw();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
