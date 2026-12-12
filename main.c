#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <libpad.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <audsrv.h>
#include <sbv_patches.h>

extern unsigned char audsrv_irx[];
extern unsigned int size_audsrv_irx;

#define SEG 200.0f
#define LEN 2000
#define RW 1.5f /* largura da pista em relacao ao carro */
#define LAPS 2
#define NCARS 11
#define DIST 90
#define RGB(r,g,b) GS_SETREG_RGBAQ(r,g,b,0x80,0)
#define RGBA(r,g,b,a) GS_SETREG_RGBAQ(r,g,b,a,0) /* a: 0 transparente .. 128 opaco */

typedef struct { float z, x, v; int col; float bump, vx, lane, roll, yaw; } Car;
typedef struct { float x, y, w; int i; } Pt;
enum { TITLE, MENU, RACE, END };

static GSGLOBAL *gs;
static char padBuf[256] __attribute__((aligned(64)));
static float road[LEN], pz, px, speed, boost, raceTime, count;
static Car cars[NCARS];
static float steer, stick, knock, shake, drift, stun, draft, hitcool, vlat, slide;
static int paused;
static float dmg, tire = 1, dmgdir = 1, flash, lightT = 6, car_spray; /* dano, pneu, raio */
static float bgx, anim; /* paralaxe e tempo do cenario */
static int rain, rain_opt, car_sel;
/* dinamica do carro: molas da suspensao e giro */
static float c_roll, c_roll_v, c_pitch, c_pitch_v, c_bounce, c_bounce_v, c_yaw, c_spin_ph;
static float lat_acc, long_acc, prev_speed, spin_t, wheelspin, flame;
static float car_roll, car_pitch, car_bounce, car_yaw, car_spin, car_spd; /* parametros do carro que vai ser desenhado */
static int car_id; /* quem esta sendo desenhado: 0 = jogador, 1.. = rivais, 31 = previa (guarda se o 3D esta ligado) */
#define CAR3D 1 /* 1 = modelo 3D nas curvas; 0 = sempre o desenho 2D */
#define NIGHT (lvl >= 2) /* pistas noturnas: cidade e cidade na chuva */
static float snd_crash, snd_pop, snd_beep, snd_beep_f, snd_nitro, snd_thunder; /* eventos de som */

/* carros: equilibrado, veloz, aderente, resistente */
static const float CAR_MAX[4]  = {1.00f, 1.06f, .96f, .97f};
static const float CAR_ACC[4]  = {1.00f, 1.05f, 1.00f, .95f};
static const float CAR_GRIP[4] = {1.00f, .90f, 1.15f, 1.00f};
static const float CAR_WEAR[4] = {1.00f, 1.15f, .80f, .90f};
static const float CAR_DMG[4]  = {1.00f, 1.10f, 1.00f, .55f};
static const int CAR_COL[4]    = {0, 3, 5, 2};

static unsigned rng = 12345;
static float frand(void) { rng = rng * 1664525u + 1013904223u; return ((rng >> 8) & 0xFFFF) / 32768.0f - 1.0f; }
static void damage(float a) { dmg += a * CAR_DMG[car_sel]; if (dmg > 1) dmg = 1; }
/* poca d'agua: grupos de 6 segmentos, numa faixa de cada vez */
static int puddle_at(int seg, float x) {
    unsigned h = ((unsigned)(seg / 6) * 2654435761u) >> 24;
    float c = ((int)((h >> 3) % 3) - 1) * .5f;
    return h % 7 == 0 && fabsf(x - c) < .4f;
}
static int state = TITLE, lvl = 0, nitro, place = 12;
static int sel = 4, skill = 1; /* item do menu e dificuldade (0 facil, 1 normal, 2 dificil) */

/* tela logica 400x240 convertida para 640x448 */
static float SX(float x) { x *= 1.6f; return x < -1600 ? -1600 : x > 2200 ? 2200 : x; }
static float SY(float y) { y *= 448.0f / 240.0f; return y > 1800 ? 1800 : y; }

static float hs = 1, ax, ay;
static void tri(float x1, float y1, float x2, float y2, float x3, float y3, u64 c);
static void oval(float x, float y, float rx, float ry, u64 c);
static void glow(float x, float y, float rx, float ry, int r, int g, int b, int a);
static void gradq(float xa, float ya, float xb, float yb, u64 c1, u64 c2, u64 c3, u64 c4);
static void tri_g(float x1, float y1, float x2, float y2, float x3, float y3, u64 c1, u64 c2, u64 c3);
static int car_brake; /* luz de freio acesa no carro que esta sendo desenhado */ /* escala e ancora do HUD */
#define ANCHOR(x,y) (hs = .65f, ax = (x), ay = (y))

static void rect(float x, float y, float w, float h, u64 c) {
    x = ax + (x - ax) * hs; y = ay + (y - ay) * hs; w *= hs; h *= hs;
    gsKit_prim_sprite(gs, SX(x), SY(y), SX(x + w), SY(y + h), 0, c);
}

static void quad(float x1, float y1, float w1, float x2, float y2, float w2, u64 c) {
    gsKit_prim_quad(gs, SX(x1 - w1), SY(y1), SX(x2 - w2), SY(y2),
                    SX(x1 + w1), SY(y1), SX(x2 + w2), SY(y2), 0, c);
}

/* fonte 5x7 (colunas), em italico, com sombra e degrade */
static const unsigned char FONT[36][5] = {
    {0x3E,0x51,0x49,0x45,0x3E},
    {0x00,0x42,0x7F,0x40,0x00},
    {0x42,0x61,0x51,0x49,0x46},
    {0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},
    {0x27,0x45,0x45,0x45,0x39},
    {0x3C,0x4A,0x49,0x49,0x30},
    {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},
    {0x06,0x49,0x49,0x29,0x1E},
    {0x7E,0x11,0x11,0x11,0x7E},
    {0x7F,0x49,0x49,0x49,0x36},
    {0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C},
    {0x7F,0x49,0x49,0x49,0x41},
    {0x7F,0x09,0x09,0x09,0x01},
    {0x3E,0x41,0x49,0x49,0x7A},
    {0x7F,0x08,0x08,0x08,0x7F},
    {0x00,0x41,0x7F,0x41,0x00},
    {0x20,0x40,0x41,0x3F,0x01},
    {0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40},
    {0x7F,0x02,0x0C,0x02,0x7F},
    {0x7F,0x04,0x08,0x10,0x7F},
    {0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},
    {0x3E,0x41,0x51,0x21,0x5E},
    {0x7F,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01},
    {0x3F,0x40,0x40,0x40,0x3F},
    {0x1F,0x20,0x40,0x20,0x1F},
    {0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63},
    {0x07,0x08,0x70,0x08,0x07},
    {0x61,0x51,0x49,0x45,0x43} };
static const unsigned char SYM[8][5] = {
    {0x60,0x30,0x18,0x0C,0x06}, {0x00,0x36,0x36,0x00,0x00},
    {0x00,0x04,0x03,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00},
    {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x40,0x60,0x00,0x00,0x00} };

static int accent_cells(int acc, signed char c[4][2]) {
    static const signed char T[6][4][2] = {
        {{0,0}},
        {{3,-2},{2,-1},{0,0},{0,0}},          /* agudo */
        {{1,-1},{2,-2},{3,-1},{0,0}},         /* circunflexo */
        {{1,-1},{2,-2},{3,-2},{4,-1}},        /* til */
        {{2,7},{1,8},{0,0},{0,0}},            /* cedilha */
        {{1,-2},{2,-1},{0,0},{0,0}} };        /* grave */
    static const int N[6] = {0, 2, 3, 4, 2, 2};
    int i;
    for (i = 0; i < N[acc]; i++) { c[i][0] = T[acc][i][0]; c[i][1] = T[acc][i][1]; }
    return N[acc];
}

static void text(const char *s, float x, float y, float size, u64 c) {
    float p = size * .7f;
    int cr = c & 255, cg = (c >> 8) & 255, cb = (c >> 16) & 255;
    for (; *s; s++, x += 6 * p) {
        const unsigned char *g;
        int pass, i, j, acc = 0, na;
        signed char ac[4][2];
        char ch = *s;
        if ((unsigned char)ch == 0xC3 && s[1]) { /* UTF-8: letras acentuadas */
            switch ((unsigned char)*++s) {
                case 0x81: case 0x80: ch = 'A'; acc = 1; break;
                case 0x82: ch = 'A'; acc = 2; break;
                case 0x83: ch = 'A'; acc = 3; break;
                case 0x89: ch = 'E'; acc = 1; break;
                case 0x8A: ch = 'E'; acc = 2; break;
                case 0x8D: ch = 'I'; acc = 1; break;
                case 0x93: ch = 'O'; acc = 1; break;
                case 0x94: ch = 'O'; acc = 2; break;
                case 0x95: ch = 'O'; acc = 3; break;
                case 0x9A: ch = 'U'; acc = 1; break;
                case 0x87: ch = 'C'; acc = 4; break;
                default: ch = ' ';
            }
        }
        if (ch >= '0' && ch <= '9') g = FONT[ch - '0'];
        else if (ch >= 'A' && ch <= 'Z') g = FONT[10 + ch - 'A'];
        else if (ch == '/') g = SYM[0];
        else if (ch == ':') g = SYM[1];
        else if (ch == '\'') g = SYM[2];
        else if (ch == '"') g = SYM[3];
        else if (ch == '-') g = SYM[4];
        else if (ch == '.') g = SYM[5];
        else if (ch == '!') g = SYM[6];
        else if (ch == ',') g = SYM[7];
        else continue;
        na = acc ? accent_cells(acc, ac) : 0;
        for (pass = 0; pass < 2; pass++) {
            for (j = -2; j < 9; j++) {
                float off = pass ? 0 : p * .9f, slant = (6 - j) * p * .18f;
                int k = j < 4 ? 8 : 8 - (j - 3);   /* escurece embaixo */
                u64 col;
                if (k < 3) k = 3;
                col = pass ? RGB(cr * k / 8, cg * k / 8, cb * k / 8) : RGB(10,10,25);
                if (j >= 0 && j < 7)
                    for (i = 0; i < 5; i++)
                        if (g[i] & (1 << j))
                            rect(x + i * p + slant + off, y + j * p + off, p * 1.08f, p * 1.08f, col);
                for (i = 0; i < na; i++)
                    if (ac[i][1] == j)
                        rect(x + ac[i][0] * p + slant + off, y + j * p + off, p * 1.08f, p * 1.08f, col);
            }
        }
    }
}
static const int PAL[6][3] = {
    {220,25,35},{35,95,235},{30,170,80},{240,135,20},{215,218,225},{135,55,200} };

/* ================= carro 3D realista (low-poly com acabamento) =================
   Modelo (largura ~1, comprimento ~2,2, z para a frente) girado pelo yaw, projetado a cada quadro.
   - carroceria moldada por secoes (capo, ombros, porta-malas, soleira), cabine com colunas pretas e vidros com reflexo do ceu
   - rodas de 12 lados com pneu, aro, disco, pinça e raios que giram; arcos de roda escuros
   - so vistas de tras e das laterais (o yaw e limitado), sem frente do carro
   - lanternas traseiras com freio aceso e brilho, barra de led, placa, escapamentos duplos, aerofolio com luz de freio
   - luz depende da pista (dia, por do sol, noite, chuva) e superficies lisas refletem o ceu e brilham
   - sombra suave, fumaca de pneu e de motor batido, respingo na chuva, chama do nitro nos escapamentos
   As faces sao ordenadas de tras para frente (algoritmo do pintor). Detalhes colados (C3_DECAL) herdam a
   profundidade da face anterior e sao desenhados logo depois dela. */
#define C3_MAXF 900
#define C3_UNS 1   /* nao suspenso (roda): nao acompanha o balanco da carroceria */
#define C3_EMIT 2  /* luz propria: sem sombreamento */
#define C3_DECAL 4 /* desenhado logo depois da face anterior (detalhe colado nela) */
#define C3_GLOSS 8 /* superficie lisa: brilho especular e reflexo do ceu */
#define C3_PC .9689f /* camera olhando de cima: cos/sen de 0,25 rad */
#define C3_PS .2474f
#define C3_LZ .85f /* comprimento do carro 3D em relacao ao modelo */
#define C3_YAW_MAX .20f /* giro maximo do carro nas curvas, em radianos (~11 graus); aumente para girar mais */
#define CAR_SUSP 1 /* 1 = carroceria balanca (rolagem, cabecada, pancadas); 0 = parada */
#define CAR_ROLL_SIGN 1.0f /* troque para -1.0f se a carroceria inclinar para o lado errado */
typedef struct { float x[12], y[12]; int n; u64 c; float key; } C3Face;
static C3Face c3f[C3_MAXF];
static int c3_ord[C3_MAXF], c3_n;
static float c3_ox, c3_oy, c3_s, c3_cosy, c3_siny, c3_cosr, c3_sinr, c3_dy, c3_pit, c3_lastkey;
static float c3_amb, c3_tr, c3_tg, c3_tb; /* luz ambiente e cor da luz */
static int c3_sky[3];                      /* cor do ceu refletida */

static void c3_xf(float x, float y, float z, int uns, float *sx, float *sy, float *dep) {
    float rx = x * c3_cosr + y * c3_sinr, ry = -x * c3_sinr + y * c3_cosr;
    float X, Z, u, d, f;
    if (!uns) { ry += c3_dy + c3_pit * z; z *= C3_LZ; } /* roda (uns) ja vem com z final */
    X = rx * c3_cosy + z * c3_siny;
    Z = -rx * c3_siny + z * c3_cosy;
    u = ry * C3_PC + Z * C3_PS;
    d = Z * C3_PC - ry * C3_PS;
    f = 1.0f / (1.0f + d * .018f);
    *sx = c3_ox + X * c3_s * f; *sy = c3_oy - u * c3_s * f; *dep = d;
}

/* poligono convexo de n vertices (xyz) com normal para fora na direcao de (hx,hy,hz) */
static void c3_poly(int n, const float *v, float hx, float hy, float hz, int r, int g, int b, int fl) {
    float nx = 0, ny = 0, nz = 0, len, key = 0, rx, ry, X, Y, Z, cr, cg, cb;
    C3Face *f;
    int i;
    if (n > 12 || n < 3) return;
    for (i = 0; i < n; i++) { /* normal pelo metodo de Newell */
        const float *a = v + i * 3, *c = v + ((i + 1) % n) * 3;
        nx += (a[1] - c[1]) * (a[2] + c[2]);
        ny += (a[2] - c[2]) * (a[0] + c[0]);
        nz += (a[0] - c[0]) * (a[1] + c[1]);
    }
    len = sqrtf(nx * nx + ny * ny + nz * nz);
    if (c3_n >= C3_MAXF || len < 1e-9f) return;
    nx /= len; ny /= len; nz /= len;
    if (nx * hx + ny * hy + nz * hz < 0) { nx = -nx; ny = -ny; nz = -nz; }
    f = &c3f[c3_n];
    for (i = 0; i < n; i++) {
        float d;
        c3_xf(v[i*3], v[i*3+1], v[i*3+2], fl & C3_UNS, &f->x[i], &f->y[i], &d);
        key += d;
    }
    key /= n;
    if (fl & C3_DECAL) key = c3_lastkey - .02f; else c3_lastkey = key;
    rx = nx * c3_cosr + ny * c3_sinr; ry = -nx * c3_sinr + ny * c3_cosr;
    X = rx * c3_cosy + nz * c3_siny; Z = -rx * c3_siny + nz * c3_cosy; Y = ry;
    if (Z * C3_PC - Y * C3_PS >= 0) return; /* de costas para a camera */
    if (fl & C3_EMIT) { cr = r; cg = g; cb = b; }
    else {
        float dl = X * -.35f + Y * .70f + Z * -.62f, df = X * .55f + Y * .30f + Z * -.30f, sh;
        if (dl < 0) dl = 0;
        if (df < 0) df = 0;
        sh = c3_amb * (.34f + .56f * dl + .14f * df);
        cr = r * sh * c3_tr + 6 * (1 - sh); cg = g * sh * c3_tg + 10 * (1 - sh); cb = b * sh * c3_tb + 22 * (1 - sh);
        if (fl & C3_GLOSS) {
            float nv = Y * C3_PS - Z * C3_PC, fr = 1 - nv, t, sp = X * -.186f + Y * .503f + Z * -.844f;
            fr = fr * fr * fr; t = .42f * fr * c3_amb; /* reflexo do ceu, forte em angulo raso */
            cr += (c3_sky[0] - cr) * t; cg += (c3_sky[1] - cg) * t; cb += (c3_sky[2] - cb) * t;
            if (sp > 0) { /* brilho do sol */
                sp *= sp; sp *= sp; sp *= sp; sp *= sp; sp *= .85f * c3_amb;
                cr += (255 - cr) * sp; cg += (255 - cg) * sp; cb += (255 - cb) * sp;
            }
        }
    }
    f->n = n; f->key = key;
    f->c = RGB((int)fmaxf(0, fminf(255, cr)), (int)fmaxf(0, fminf(255, cg)), (int)fmaxf(0, fminf(255, cb)));
    c3_n++;
}
static void c3_q(int fl, int r, int g, int b, float hx, float hy, float hz,
                 float x0, float y0, float z0, float x1, float y1, float z1,
                 float x2, float y2, float z2, float x3, float y3, float z3) {
    float v[12];
    v[0]=x0; v[1]=y0; v[2]=z0; v[3]=x1; v[4]=y1; v[5]=z1; v[6]=x2; v[7]=y2; v[8]=z2; v[9]=x3; v[10]=y3; v[11]=z3;
    c3_poly(4, v, hx, hy, hz, r, g, b, fl);
}
static void c3_box(float cx, float cy, float cz, float hx, float hy, float hz, int r, int g, int b, int fl) {
    float x0 = cx - hx, x1 = cx + hx, y0 = cy - hy, y1 = cy + hy, z0 = cz - hz, z1 = cz + hz;
    c3_q(fl, r,g,b,  0, 1, 0, x0,y1,z0, x1,y1,z0, x1,y1,z1, x0,y1,z1);
    c3_q(fl, r,g,b,  0,-1, 0, x0,y0,z0, x1,y0,z0, x1,y0,z1, x0,y0,z1);
    c3_q(fl, r,g,b,  0, 0,-1, x0,y0,z0, x1,y0,z0, x1,y1,z0, x0,y1,z0);
    c3_q(fl, r,g,b,  0, 0, 1, x0,y0,z1, x1,y0,z1, x1,y1,z1, x0,y1,z1);
    c3_q(fl, r,g,b, -1, 0, 0, x0,y0,z0, x0,y1,z0, x0,y1,z1, x0,y0,z1);
    c3_q(fl, r,g,b,  1, 0, 0, x1,y0,z0, x1,y1,z0, x1,y1,z1, x1,y0,z1);
}
#define V3(i,x,y,z) (v[(i)*3] = (x), v[(i)*3+1] = (y), v[(i)*3+2] = (z))

/* disco (ou elipse) num plano x = const; ymin corta o que passaria do chao/da soleira */
static void c3_disc_x(float x, float yc, float zc, float ry, float rz, int n, float sf, float ymin, int r, int g, int b, int fl) {
    float v[36];
    int i;
    for (i = 0; i < n; i++) {
        float a = (i + .5f) * 6.2831853f / n, yy = yc + ry * cosf(a);
        V3(i, x, yy < ymin ? ymin : yy, zc + rz * sinf(a));
    }
    c3_poly(n, v, sf, 0, 0, r, g, b, fl);
}
/* disco no plano z = const (escapamento) */
static void c3_disc_z(float z, float xc, float yc, float rx, float ry, int n, float sz, int r, int g, int b, int fl) {
    float v[36];
    int i;
    for (i = 0; i < n; i++) {
        float a = (i + .5f) * 6.2831853f / n;
        V3(i, xc + rx * cosf(a), yc + ry * sinf(a), z);
    }
    c3_poly(n, v, 0, 0, sz, r, g, b, fl);
}

/* roda: pneu de 12 lados, aro com disco de freio, pinca e 5 raios que giram com car_spin; em alta vira borrao.
   Tudo e colado (DECAL) na lateral que ela pertence, entao e desenhada logo depois dela. */
static void c3_wheel(float sf, float zc, float w) {
    const float R = .17f, HW = .085f;
    int N = w >= 60 ? 12 : 8, i, fast = car_spd > 5200, fl = C3_UNS | C3_DECAL;
    float RR = R / cosf(3.14159265f / N), xc = sf * .445f, xo = xc + sf * HW, xi = xc - sf * HW;
    float py[12], pz[12];
    if (w < 22) { c3_box(xc, R, zc, HW, R * .97f, R * .97f, 22, 22, 26, fl); return; }
    for (i = 0; i < N; i++) {
        float a = (i + .5f) * 6.2831853f / N;
        py[i] = R + RR * cosf(a); pz[i] = zc + RR * sinf(a);
    }
    c3_disc_x(sf * .512f, R + .015f, zc, .222f, .222f, 12, sf, .10f, 5, 5, 7, fl); /* arco da roda, escuro */
    c3_disc_x(xi, R, zc, RR, RR, N, -sf, 0, 20, 20, 24, fl);                     /* face interna */
    for (i = 0; i < N; i++) {
        int j = (i + 1) % N, c = (fast || ((i + (int)(car_spin * N / 6.2831853f)) & 1)) ? 30 : 21;
        c3_q(fl, c, c, c + 4, 0, (py[i] + py[j]) * .5f - R, (pz[i] + pz[j]) * .5f - zc,
             xc - HW, py[i], pz[i], xc + HW, py[i], pz[i], xc + HW, py[j], pz[j], xc - HW, py[j], pz[j]);
    }
    c3_disc_x(xo, R, zc, RR, RR, N, sf, 0, 24, 24, 28, fl);                                 /* flanco do pneu */
    c3_disc_x(xo + sf * .004f, R, zc, R * .76f, R * .76f, N, sf, 0, 190, 194, 204, fl);   /* borda do aro */
    c3_disc_x(xo + sf * .006f, R, zc, R * .62f, R * .62f, N, sf, 0, 44, 46, 54, fl);      /* fundo do aro */
    if (w >= 60) {
        if (fast) c3_disc_x(xo + sf * .008f, R, zc, R * .56f, R * .56f, N, sf, 0, 112, 114, 122, fl); /* borrao */
        else {
            float ph = car_spin, ac = -1.05f, a0, a1;
            c3_disc_x(xo + sf * .008f, R, zc, R * .50f, R * .50f, N, sf, 0, 98, 100, 108, fl);        /* disco de freio */
            a0 = ac - .34f; a1 = ac + .34f;
            c3_q(fl, 205, 32, 36, sf, 0, 0,                                                          /* pinca */
                 xo + sf * .0095f, R + R * .30f * cosf(a0), zc + R * .30f * sinf(a0),
                 xo + sf * .0095f, R + R * .53f * cosf(a0), zc + R * .53f * sinf(a0),
                 xo + sf * .0095f, R + R * .53f * cosf(a1), zc + R * .53f * sinf(a1),
                 xo + sf * .0095f, R + R * .30f * cosf(a1), zc + R * .30f * sinf(a1));
            for (i = 0; i < 5; i++) { /* raios */
                float a = ph + i * 6.2831853f / 5, dy = cosf(a), dz = sinf(a), r0 = R * .15f, r1 = R * .70f, h0 = .026f, h1 = .052f;
                c3_q(fl, 178, 183, 194, sf, 0, 0,
                     xo + sf * .011f, R + dy * r0 - dz * h0, zc + dz * r0 + dy * h0,
                     xo + sf * .011f, R + dy * r1 - dz * h1, zc + dz * r1 + dy * h1,
                     xo + sf * .011f, R + dy * r1 + dz * h1, zc + dz * r1 - dy * h1,
                     xo + sf * .011f, R + dy * r0 + dz * h0, zc + dz * r0 - dy * h0);
            }
        }
    }
    c3_disc_x(xo + sf * .013f, R, zc, R * .15f, R * .15f, N, sf, 0, 64, 66, 76, fl); /* cubo */
}

static void c3_flush(void) {
    int i, j, k;
    for (i = 0; i < c3_n; i++) c3_ord[i] = i;
    for (i = 1; i < c3_n; i++) { /* insercao estavel: do mais longe para o mais perto */
        int t = c3_ord[i]; float key = c3f[t].key;
        j = i - 1;
        while (j >= 0 && c3f[c3_ord[j]].key < key) { c3_ord[j + 1] = c3_ord[j]; j--; }
        c3_ord[j + 1] = t;
    }
    for (i = 0; i < c3_n; i++) {
        C3Face *f = &c3f[c3_ord[i]];
        if (f->n == 4) { /* chaves: nas versoes novas do gsKit a funcao pode ser macro de varias instrucoes */
            gsKit_prim_quad(gs, SX(f->x[0]), SY(f->y[0]), SX(f->x[1]), SY(f->y[1]), SX(f->x[3]), SY(f->y[3]), SX(f->x[2]), SY(f->y[2]), 0, f->c);
        } else {
            for (k = 1; k < f->n - 1; k++) {
                gsKit_prim_triangle(gs, SX(f->x[0]), SY(f->y[0]), SX(f->x[k]), SY(f->y[k]), SX(f->x[k+1]), SY(f->y[k+1]), 0, f->c);
            }
        }
    }
}

/* ponto na lateral da cabine: t = 0 na base, t = 1 na linha do teto */
static void c3_gh(float z, float t, float sf, float *o) {
    float k, xt, yt, xb = .404f, yb = .49f;
    if (z < -.50f) { k = (z + .78f) / .28f; if (k < 0) k = 0; xt = xb + (.31f - xb) * k; yt = yb + (.665f - yb) * k; }
    else if (z > .10f) { k = (.50f - z) / .40f; if (k < 0) k = 0; xt = xb + (.31f - xb) * k; yt = yb + (.675f - yb) * k; }
    else { xt = .31f; yt = .665f + (z + .50f) / .60f * .01f; }
    o[0] = sf * (xb + (xt - xb) * t); o[1] = yb + (yt - yb) * t; o[2] = z;
}
static void c3_win(float sf, float za, float zb, float t0, float t1, int r, int g, int b) {
    float v[12];
    int i;
    c3_gh(za, t0, sf, v); c3_gh(zb, t0, sf, v + 3); c3_gh(zb, t1, sf, v + 6); c3_gh(za, t1, sf, v + 9);
    for (i = 0; i < 4; i++) v[i*3] += sf * .004f;
    c3_poly(4, v, sf, .35f, 0, r, g, b, C3_DECAL | C3_GLOSS);
}
/* lanterna traseira de um lado (plano do painel traseiro); lit: 0 dia, 1 acesa, 2 freio */
static void c3_tail(float sf, int lit, int detail) {
    const float Z = -1.123f;
    float v[12];
    int lr = lit == 2 ? 255 : lit == 1 ? 205 : 150, lg = lit == 2 ? 52 : lit == 1 ? 26 : 18, lb = lit == 2 ? 44 : lit == 1 ? 28 : 24;
    int fl = lit ? (C3_DECAL | C3_EMIT) : (C3_DECAL | C3_GLOSS);
    V3(0, sf*.12f, .29f, Z); V3(1, sf*.385f, .29f, Z); V3(2, sf*.376f, .396f, Z); V3(3, sf*.12f, .396f, Z);
    c3_poly(4, v, 0, 0, -1, 52, 6, 9, C3_DECAL | C3_GLOSS);
    V3(0, sf*.135f, .305f, Z - .002f); V3(1, sf*.37f, .305f, Z - .002f); V3(2, sf*.362f, .384f, Z - .002f); V3(3, sf*.135f, .384f, Z - .002f);
    c3_poly(4, v, 0, 0, -1, lr, lg, lb, fl);
    if (detail) {
        float xs[2] = {.215f, .29f};
        int i;
        for (i = 0; i < 2; i++) { /* divisorias da lente */
            V3(0, sf*(xs[i]-.005f), .305f, Z - .004f); V3(1, sf*(xs[i]+.005f), .305f, Z - .004f);
            V3(2, sf*(xs[i]+.005f), .384f, Z - .004f); V3(3, sf*(xs[i]-.005f), .384f, Z - .004f);
            c3_poly(4, v, 0, 0, -1, 60, 8, 10, C3_DECAL);
        }
        V3(0, sf*.30f, .305f, Z - .005f); V3(1, sf*.37f, .305f, Z - .005f); V3(2, sf*.37f, .326f, Z - .005f); V3(3, sf*.30f, .326f, Z - .005f);
        c3_poly(4, v, 0, 0, -1, 205, 118, 24, C3_DECAL | C3_EMIT);   /* seta */
        V3(0, sf*.135f, .305f, Z - .005f); V3(1, sf*.19f, .305f, Z - .005f); V3(2, sf*.19f, .328f, Z - .005f); V3(3, sf*.135f, .328f, Z - .005f);
        c3_poly(4, v, 0, 0, -1, 225, 229, 235, C3_DECAL | C3_EMIT);  /* re */
    }
}

/* nuvem suave barata (8 triangulos): fumaça e respingo */
static void c3_puff(float x, float y, float rx, float ry, int r, int g, int b, int a) {
    int i;
    float px0 = x + rx, py0 = y;
    u64 c = RGBA(r, g, b, a), e = RGBA(r, g, b, 0);
    if (a <= 0) return;
    for (i = 1; i <= 8; i++) {
        float t = i * .785398f, nx = x + cosf(t) * rx, ny = y + sinf(t) * ry;
        tri_g(x, y, px0, py0, nx, ny, c, e, e);
        px0 = nx; py0 = ny;
    }
}

static void car3d(float cx, float cy, float w, int p) {
    static const float BZ[10]  = {-1.12f,-1.06f,-.92f,-.54f,-.15f,.15f,.54f,.92f,1.06f,1.12f};
    static const float BHW[10] = { .400f, .450f, .485f,.505f,.510f,.510f,.505f,.485f,.450f,.400f};
    static const float BYB[10] = { .20f,  .16f,  .12f, .10f, .10f, .10f, .10f, .12f, .15f, .19f};
    static const float BYS[10] = { .385f, .405f, .415f,.425f,.425f,.425f,.42f, .385f,.32f, .29f};
    static const float BYT[10] = { .43f,  .455f, .48f, .495f,.495f,.49f, .48f, .435f,.365f,.335f};
    float v[36], th, phi, sf, sx, sy, sd;
    int r, g, b, i, side, lod, lampOn, brake, lit, night;
    if (w < 3.0f) return;
    if (p < 0) p = 0; if (p > 5) p = 5;
    r = PAL[p][0]; g = PAL[p][1]; b = PAL[p][2];
    lod = w < 12 ? 0 : (w < 30 ? 1 : 2);
    if (car_id != 0 && car_id != 31) { if (w < 24) lod = 0; else if (w < 55 && lod > 1) lod = 1; } /* rivais pequenos: menos detalhe, menos poligonos (largada tem 12 carros juntos) */
    brake = car_brake;
    th = (car_yaw < 0 ? -1.0f : 1.0f) * fminf(C3_YAW_MAX, fabsf(car_yaw) * .28f); /* gira so um pouco nas curvas */
    night = car_id != 31 && NIGHT;
    lampOn = car_id != 31 && (NIGHT || rain);
    lit = brake ? 2 : lampOn ? 1 : 0;

    /* luz da pista */
    c3_amb = 1; c3_tr = c3_tg = c3_tb = 1; c3_sky[0] = 135; c3_sky[1] = 182; c3_sky[2] = 230;
    if (car_id != 31) {
        if (lvl == 1) { c3_amb = .95f; c3_tr = 1.10f; c3_tg = .92f; c3_tb = .78f; c3_sky[0] = 232; c3_sky[1] = 150; c3_sky[2] = 108; }
        else if (lvl >= 2) { c3_amb = .82f; c3_tr = .62f; c3_tg = .68f; c3_tb = .95f; c3_sky[0] = 34; c3_sky[1] = 44; c3_sky[2] = 86; }
        if (rain) { c3_amb *= .88f; c3_sky[0] = c3_sky[0] * 2 / 3 + 40; c3_sky[1] = c3_sky[1] * 2 / 3 + 42; c3_sky[2] = c3_sky[2] * 2 / 3 + 46; }
    }

    c3_n = 0;
    c3_s = w * .56f;
    c3_cosy = cosf(th); c3_siny = sinf(th);
    phi = CAR_SUSP ? CAR_ROLL_SIGN * fmaxf(-.04f, fminf(.04f, car_roll * .03f)) : 0.0f;
    c3_cosr = cosf(phi); c3_sinr = sinf(phi);
    c3_pit = CAR_SUSP ? fmaxf(-.02f, fminf(.02f, car_pitch * .012f)) : 0.0f;
    c3_dy  = CAR_SUSP ? fmaxf(-.03f, fminf(.03f, car_bounce * .012f)) : 0.0f;
    c3_ox = cx; c3_oy = cy - 1.15f * C3_LZ * C3_PS * c3_s;

    /* sombra suave: camadas que ficam mais escuras e menores perto do carro */
    {
        static const float sw[4] = {.66f, .60f, .54f, .49f}, sl[4] = {1.14f, 1.06f, .99f, .92f};
        static const int sa[4] = {20, 28, 38, 58};
        float qx[4], qy[4], qd;
        int k;
        for (k = 0; k < (lod == 0 ? 2 : 4); k++) {
            float ex[4], ez[4];
            ex[0] = -sw[k]; ex[1] = sw[k]; ex[2] = sw[k]; ex[3] = -sw[k];
            ez[0] = -sl[k]; ez[1] = -sl[k]; ez[2] = sl[k]; ez[3] = sl[k];
            for (i = 0; i < 4; i++) c3_xf(ex[i], 0, ez[i], 1, &qx[i], &qy[i], &qd);
            gsKit_prim_quad(gs, SX(qx[0]), SY(qy[0]), SX(qx[1]), SY(qy[1]), SX(qx[3]), SY(qy[3]), SX(qx[2]), SY(qy[2]), 0, RGBA(0, 0, 0, sa[k]));
        }
    }

    if (lod == 0) { /* carro minusculo e distante: poucos poligonos */
        for (side = -1; side <= 1; side += 2) {
            c3_box(side * .445f, .17f, -.62f, .085f, .165f, .165f, 20, 20, 24, C3_UNS);
            c3_box(side * .445f, .17f,  .62f, .085f, .165f, .165f, 20, 20, 24, C3_UNS);
        }
        c3_box(0, .27f, 0, .50f, .15f, .98f, r, g, b, C3_GLOSS);
        c3_box(0, .52f, -.05f, .33f, .10f, .40f, 28, 44, 62, 0);
        c3_box(0, .65f, -.05f, .31f, .03f, .33f, r, g, b, C3_GLOSS);
        c3_box(-.30f, .34f, -1.12f, .12f, .05f, .02f, lit == 2 ? 255 : 190, lit == 2 ? 50 : 24, lit == 2 ? 44 : 26, C3_EMIT);
        c3_box( .30f, .34f, -1.12f, .12f, .05f, .02f, lit == 2 ? 255 : 190, lit == 2 ? 50 : 24, lit == 2 ? 44 : 26, C3_EMIT);
        c3_flush();
        return;
    }

    /* painel traseiro e seus detalhes */
    V3(0, -.40f, .20f, -1.12f); V3(1, .40f, .20f, -1.12f); V3(2, .40f, .385f, -1.12f);
    V3(3, .32f, .43f, -1.12f); V3(4, -.32f, .43f, -1.12f); V3(5, -.40f, .385f, -1.12f);
    c3_poly(6, v, 0, 0, -1, r, g, b, C3_GLOSS);
    c3_q(C3_DECAL | C3_GLOSS, 24, 25, 30, 0, 0, -1, -.395f, .20f, -1.123f, .395f, .20f, -1.123f, .395f, .262f, -1.123f, -.395f, .262f, -1.123f); /* difusor */
    c3_tail(-1, lit, lod >= 2);
    c3_tail( 1, lit, lod >= 2);
    c3_q(C3_DECAL | C3_EMIT, lit == 2 ? 255 : lit ? 150 : 96, lit == 2 ? 66 : lit ? 18 : 14, lit == 2 ? 56 : lit ? 20 : 16, 0, 0, -1,
         -.115f, .343f, -1.124f, .115f, .343f, -1.124f, .115f, .360f, -1.124f, -.115f, .360f, -1.124f); /* barra de led */
    /* placa */
    c3_q(C3_DECAL, 28, 28, 32, 0, 0, -1, -.108f, .242f, -1.124f, .108f, .242f, -1.124f, .108f, .316f, -1.124f, -.108f, .316f, -1.124f);
    c3_q(C3_DECAL | C3_GLOSS, 232, 234, 238, 0, 0, -1, -.100f, .250f, -1.126f, .100f, .250f, -1.126f, .100f, .308f, -1.126f, -.100f, .308f, -1.126f);
    c3_q(C3_DECAL, 22, 70, 160, 0, 0, -1, -.100f, .293f, -1.127f, .100f, .293f, -1.127f, .100f, .308f, -1.127f, -.100f, .308f, -1.127f);
    if (w >= 50) {
        for (i = 0; i < 7; i++) {
            float x0 = -.086f + i * .0255f + (i > 2 ? .012f : 0);
            c3_q(C3_DECAL, 34, 36, 42, 0, 0, -1, x0, .258f, -1.128f, x0 + .017f, .258f, -1.128f, x0 + .017f, .284f, -1.128f, x0, .284f, -1.128f);
        }
    } else c3_q(C3_DECAL, 70, 74, 84, 0, 0, -1, -.085f, .260f, -1.127f, .085f, .260f, -1.127f, .085f, .283f, -1.127f, -.085f, .283f, -1.127f);
    for (side = -1; side <= 1; side += 2) { /* escapamentos duplos e refletores */
        sf = (float)side;
        c3_disc_z(-1.126f, sf * .245f, .222f, .050f, .050f, 8, -1, 72, 74, 82, C3_DECAL | C3_GLOSS);
        c3_disc_z(-1.128f, sf * .245f, .222f, .042f, .042f, 8, -1, 150, 152, 160, C3_DECAL | C3_GLOSS);
        c3_disc_z(-1.130f, sf * .245f, .222f, .028f, .028f, 8, -1, 6, 6, 8, C3_DECAL);
        if (lod >= 2) c3_q(C3_DECAL | C3_EMIT, 150, 15, 16, 0, 0, -1, sf*.335f, .212f, -1.125f, sf*.375f, .212f, -1.125f, sf*.375f, .232f, -1.125f, sf*.335f, .232f, -1.125f);
    }
    /* corpo por secoes */
    for (i = 0; i < 9; i++) {
        float z0 = BZ[i], z1 = BZ[i+1], h0 = BHW[i], h1 = BHW[i+1];
        float b0 = BYB[i], b1 = BYB[i+1], s0 = BYS[i], s1 = BYS[i+1], t0 = BYT[i], t1 = BYT[i+1];
        float q0 = b0 + .06f, q1 = b1 + .06f;
        for (side = -1; side <= 1; side += 2) {
            sf = (float)side;
            V3(0, sf*h0, b0, z0); V3(1, sf*h0, q0, z0); V3(2, sf*h1, q1, z1); V3(3, sf*h1, b1, z1);
            c3_poly(4, v, sf, 0, 0, 26, 28, 34, 0);                       /* soleira escura */
            V3(0, sf*h0, q0, z0); V3(1, sf*h0, s0, z0); V3(2, sf*h1, s1, z1); V3(3, sf*h1, q1, z1);
            c3_poly(4, v, sf, 0, 0, r, g, b, C3_GLOSS);                   /* lateral */
            if (lod >= 2 && i >= 1 && i <= 7) { /* faixa esportiva */
                int sr = p == 4 ? 30 : 236, sg = p == 4 ? 34 : 238, sb = p == 4 ? 44 : 240;
                c3_q(C3_DECAL | C3_GLOSS, sr, sg, sb, sf, 0, 0, sf*(h0+.003f), .235f, z0, sf*(h0+.003f), .272f, z0,
                     sf*(h1+.003f), .272f, z1, sf*(h1+.003f), .235f, z1);
            }
            if (lod >= 2) {
                if (i == 4) { /* linha da porta e macaneta */
                    c3_q(C3_DECAL, 16, 16, 20, sf, 0, 0, sf*.513f, .15f, -.124f, sf*.513f, .425f, -.124f, sf*.513f, .425f, -.116f, sf*.513f, .15f, -.116f);
                    c3_q(C3_DECAL | C3_GLOSS, 36, 38, 44, sf, 0, 0, sf*.514f, .385f, .02f, sf*.514f, .399f, .02f, sf*.514f, .399f, .10f, sf*.514f, .385f, .10f);
                }
                if (i == 5) c3_q(C3_DECAL, 16, 16, 20, sf, 0, 0, sf*.509f, .15f, .436f, sf*.509f, .42f, .436f, sf*.509f, .42f, .444f, sf*.509f, .15f, .444f);
            }
            if (i == 2 || i == 6) c3_wheel(sf, (i == 2 ? -.73f : .73f) * C3_LZ, w);
        }
        for (side = -1; side <= 1; side += 2) { /* ombro e topo */
            sf = (float)side;
            V3(0, sf*h0, s0, z0); V3(1, sf*.80f*h0, t0, z0); V3(2, sf*.80f*h1, t1, z1); V3(3, sf*h1, s1, z1);
            c3_poly(4, v, sf*.5f, 1, 0, r, g, b, C3_GLOSS);
            V3(0, sf*.80f*h0, t0, z0); V3(1, 0, t0 + .012f, z0); V3(2, 0, t1 + .012f, z1); V3(3, sf*.80f*h1, t1, z1);
            c3_poly(4, v, 0, 1, 0, r, g, b, C3_GLOSS);
        }
        if (i == 2) { /* aerofolio sobre o porta-malas */
            for (side = -1; side <= 1; side += 2) {
                sf = (float)side;
                c3_box(sf * .30f, .54f, -.90f, .014f, .062f, .022f, 22, 23, 27, C3_DECAL);
                c3_box(sf * .5075f, .60f, -.97f, .008f, .048f, .105f, r, g, b, C3_DECAL | C3_GLOSS);
            }
            c3_box(0, .607f, -.97f, .50f, .011f, .09f, 30, 31, 36, C3_DECAL | C3_GLOSS);
            c3_box(0, .600f, -1.052f, .50f, .020f, .012f, 20, 21, 25, C3_DECAL | C3_GLOSS);
            c3_q(C3_DECAL | C3_EMIT, brake ? 255 : lampOn ? 150 : 96, brake ? 66 : lampOn ? 18 : 14, brake ? 56 : lampOn ? 20 : 16, 0, 0, -1,
                 -.14f, .594f, -1.066f, .14f, .594f, -1.066f, .14f, .612f, -1.066f, -.14f, .612f, -1.066f);
        }
        if (i == 6 && lod >= 2) { /* entradas de ar do capo */
            for (side = -1; side <= 1; side += 2) {
                sf = (float)side;
                c3_q(C3_DECAL, 12, 13, 16, 0, 1, 0, sf*.07f, .491f, .64f, sf*.17f, .488f, .64f, sf*.17f, .488f, .80f, sf*.07f, .491f, .80f);
            }
        }
    }
    /* cabine: colunas pretas, vidros com reflexo do ceu, teto */
    {
        float s0[3], s1[3], s2[3], s3[3];
        for (side = -1; side <= 1; side += 2) {
            sf = (float)side;
            c3_gh(-.78f, 0, sf, s0); c3_gh(-.50f, 1, sf, s1); c3_gh(.10f, 1, sf, s2); c3_gh(.50f, 0, sf, s3);
            V3(0, s0[0], s0[1], s0[2]); V3(1, s1[0], s1[1], s1[2]); V3(2, s2[0], s2[1], s2[2]); V3(3, s3[0], s3[1], s3[2]);
            c3_poly(4, v, sf, .35f, 0, 26, 28, 34, C3_GLOSS);
            c3_win(sf, -.04f, .42f, .08f, .52f, 18, 30, 44);
            c3_win(sf, -.04f, .42f, .52f, .90f, (c3_sky[0] + 40) / 3, (c3_sky[1] + 60) / 3, (c3_sky[2] + 90) / 3);
            c3_win(sf, -.60f, -.12f, .08f, .52f, 18, 30, 44);
            c3_win(sf, -.60f, -.12f, .52f, .90f, (c3_sky[0] + 40) / 3, (c3_sky[1] + 60) / 3, (c3_sky[2] + 90) / 3);
            /* retrovisor */
            if (lod >= 2) {
            c3_box(sf * .47f, .50f, .42f, .06f, .008f, .014f, 24, 25, 30, C3_DECAL);
            c3_box(sf * .56f, .54f, .40f, .045f, .030f, .040f, r, g, b, C3_DECAL | C3_GLOSS);
            c3_q(C3_DECAL | C3_GLOSS, 56, 80, 104, 0, 0, -1, sf*.52f, .515f, .356f, sf*.60f, .515f, .356f, sf*.60f, .56f, .356f, sf*.52f, .56f, .356f);
            }
        }
        /* vidro traseiro e para-brisa */
        {
            float mz, my, mh, k = .55f;
            int gr = (c3_sky[0] + 40) / 3, gg = (c3_sky[1] + 60) / 3, gb = (c3_sky[2] + 90) / 3;
            V3(0, -.404f, .49f, -.78f); V3(1, .404f, .49f, -.78f); V3(2, .31f, .665f, -.50f); V3(3, -.31f, .665f, -.50f);
            c3_poly(4, v, 0, .9f, -.42f, 26, 28, 34, C3_GLOSS);
            mz = -.755f + k * .23f; my = .50f + k * .155f; mh = .385f - k * .095f;
            c3_q(C3_DECAL | C3_GLOSS, 18, 30, 44, 0, .9f, -.42f, -.385f, .50f, -.755f, .385f, .50f, -.755f, mh, my, mz, -mh, my, mz);
            c3_q(C3_DECAL | C3_GLOSS, gr, gg, gb, 0, .9f, -.42f, -mh, my, mz, mh, my, mz, .29f, .655f, -.525f, -.29f, .655f, -.525f);
            if (w >= 50) for (i = 0; i < 3; i++) { /* desembacador */
                float kk = .12f + i * .13f, zz = -.755f + kk * .23f, yy = .50f + kk * .155f, hh = .385f - kk * .095f - .02f;
                c3_q(C3_DECAL, 10, 16, 24, 0, .9f, -.42f, -hh, yy + .004f, zz - .001f, hh, yy + .004f, zz - .001f, hh, yy + .010f, zz + .0f, -hh, yy + .010f, zz + .0f);
            }
            V3(0, -.404f, .49f, .50f); V3(1, .404f, .49f, .50f); V3(2, .31f, .675f, .10f); V3(3, -.31f, .675f, .10f);
            c3_poly(4, v, 0, .9f, .55f, 26, 28, 34, C3_GLOSS);
            mz = .475f - k * .34f; my = .50f + k * .16f; mh = .385f - k * .095f;
            c3_q(C3_DECAL | C3_GLOSS, 18, 30, 44, 0, .9f, .55f, -.385f, .50f, .475f, .385f, .50f, .475f, mh, my, mz, -mh, my, mz);
            c3_q(C3_DECAL | C3_GLOSS, gr, gg, gb, 0, .9f, .55f, -mh, my, mz, mh, my, mz, .29f, .66f, .135f, -.29f, .66f, .135f);
        }
        /* teto com leve abaulamento e antena */
        for (side = -1; side <= 1; side += 2) {
            sf = (float)side;
            V3(0, 0, .673f, -.50f); V3(1, sf*.31f, .665f, -.50f); V3(2, sf*.31f, .675f, .10f); V3(3, 0, .683f, .10f);
            c3_poly(4, v, 0, 1, 0, r, g, b, C3_GLOSS);
        }
        c3_box(0, .692f, -.36f, .022f, .012f, .06f, 20, 22, 26, C3_DECAL | C3_GLOSS);
    }

    c3_flush();

    /* ---- efeitos por cima do carro ---- */
    if (lod >= 1) {
        int k;
        float sc = w;
        /* brilho das lanternas e reflexo na pista molhada */
        if (lit && w >= 20) {
            for (side = -1; side <= 1; side += 2) {
                c3_xf(side * .255f, .345f, -1.14f, 0, &sx, &sy, &sd);
                glow(sx, sy, sc * (brake ? .11f : .075f), sc * (brake ? .075f : .05f), 255, 40, 30, brake ? 80 : 40);
                if (rain) {
                    c3_xf(side * .255f, 0, -1.35f, 0, &sx, &sy, &sd);
                    glow(sx, sy, sc * .05f, sc * .10f, 255, 36, 28, brake ? 50 : 26);
                }
            }
        }
        /* chama do nitro e da troca de marcha nos escapamentos (so o jogador) */
        if (car_id == 0 && (boost > 0 || flame > 0)) {
            for (side = -1; side <= 1; side += 2) {
                float fl = boost > 0 ? 1.0f : fminf(1.0f, flame * 4), j = .85f + .15f * sinf(anim * 90 + side);
                c3_xf(side * .245f, .222f, -1.15f, 0, &sx, &sy, &sd);
                if (boost > 0) {
                    glow(sx, sy + sc * .06f, sc * .06f, sc * .12f * j, 70, 190, 255, 120);
                    tri(sx - sc * .03f, sy, sx + sc * .03f, sy, sx, sy + sc * .20f * j, RGB(120, 230, 255));
                    tri(sx - sc * .015f, sy, sx + sc * .015f, sy, sx, sy + sc * .13f * j, RGB(255, 255, 255));
                } else {
                    glow(sx, sy + sc * .04f, sc * .07f * fl, sc * .09f * fl * j, 255, 150, 30, 130);
                    tri(sx - sc * .025f, sy, sx + sc * .025f, sy, sx, sy + sc * .12f * fl * j, RGB(255, 190, 60));
                }
            }
        }
        /* fumaca de pneu na arrancada e na derrapagem, e respingo na chuva */
        if (lod >= 2) {
            float smoke = car_id == 0 ? fmaxf(wheelspin * 1.2f, slide > .25f ? slide : 0) : 0, spr = (rain && car_spray > .2f && car_spd > 2000) ? car_spray : 0;
            if (smoke > .05f || spr > 0) {
                for (side = -1; side <= 1; side += 2)
                    for (k = 0; k < 2; k++) {
                        float t = fmodf(anim * 1.7f + k * .5f + (side > 0 ? .17f : 0), 1.0f);
                        c3_xf(side * .445f, .06f, -.75f * C3_LZ - .2f, 1, &sx, &sy, &sd);
                        sx += side * t * sc * .10f + sinf(anim * 5 + k * 2 + side) * sc * .02f; sy += t * sc * .02f - t * sc * .10f * (spr > 0 ? .4f : 1.0f);
                        if (smoke > .05f) c3_puff(sx, sy, sc * (.05f + .10f * t), sc * (.04f + .07f * t), 215, 215, 220, (int)((1 - t) * 78 * fminf(1.0f, smoke)));
                        if (spr > 0) c3_puff(sx, sy, sc * (.06f + .09f * t), sc * (.05f + .06f * t), 205, 215, 228, (int)((1 - t) * 40 * spr));
                    }
            }
            /* motor batido: fumaca escura saindo do capo e fogo quando esta muito ruim */
            if (car_id == 0 && dmg > .5f) {
                c3_xf(0, .52f, .75f, 0, &sx, &sy, &sd);
                for (k = 0; k < 5; k++) {
                    float t = fmodf(anim * 1.3f + k * .2f, 1.0f), a = (1 - t) * 90 * fminf(1.0f, (dmg - .4f) * 1.6f);
                    int gc = dmg > .85f ? 26 : 62;
                    glow(sx + sinf(anim * 3 + k * 2.1f) * sc * .04f * t, sy - t * sc * .45f, sc * (.045f + .10f * t), sc * (.04f + .09f * t), gc, gc, gc + 2, (int)a);
                }
                if (dmg > .85f) glow(sx, sy - sc * .02f, sc * .07f, sc * .05f * (.8f + .2f * sinf(anim * 40)), 255, 120, 20, 110);
            }
        }
    }
}

static void car(float cx, float cy, float w, int p, float lean_unused) {
    (void)lean_unused;
    /* O mesmo modelo 3D aparece em qualquer trecho da pista e gira com a fisica. */
    car3d(cx, cy, w, p);
}

/* mini mapa: transforma as curvas da pista em um circuito fechado */
static float mapx[LEN], mapy[LEN];

static void build_map(void) {
    float x = 0, y = 0, ang = 0, x0 = 0, x1 = 0, y0 = 0, y1 = 0, sc;
    int i;
    for (i = 0; i < LEN; i++) {
        mapx[i] = x; mapy[i] = y;
        ang += 6.28318f / LEN + road[i] * .007f;
        x += cosf(ang); y += sinf(ang);
    }
    for (i = 0; i < LEN; i++) {
        mapx[i] -= x * i / LEN; mapy[i] -= y * i / LEN;
        if (mapx[i] < x0) x0 = mapx[i];
        if (mapx[i] > x1) x1 = mapx[i];
        if (mapy[i] < y0) y0 = mapy[i];
        if (mapy[i] > y1) y1 = mapy[i];
    }
    sc = 70 / ((x1 - x0) > (y1 - y0) ? (x1 - x0) : (y1 - y0));
    for (i = 0; i < LEN; i++) {
        mapx[i] = 50 + (mapx[i] - (x0 + x1) / 2) * sc;
        mapy[i] = 50 + (mapy[i] - (y0 + y1) / 2) * sc;
    }
}

static void dot(float z, float size, u64 c) {
    int i = (int)(z / SEG) % LEN;
    rect(mapx[i] - size / 2, mapy[i] - size / 2, size, size, c);
}

static float fuel = 1;
/* forca do motor em cada marcha: as primeiras puxam mais, as ultimas mais devagar */
static const float GEAR_TQ[5] = {1.0f, .82f, .68f, .57f, .48f};
static int gear_of(float sp) { int g = 1 + (int)(sp / 2200); return g > 5 ? 5 : g; }
static int pitting, last_gear = 1;
#define PIT 80 /* segmentos da zona de box */
#define IN_PIT(i) ((i) % LEN >= 120 && (i) % LEN < 120 + PIT)

static void draw_map(void) {
    int i;
    for (i = 0; i < LEN; i += 2) rect(mapx[i] - 3.5f, mapy[i] - 3.5f, 7, 7, RGB(10,10,10));
    for (i = 0; i < LEN; i += 2) rect(mapx[i] - 2, mapy[i] - 2, 4, 4, RGB(255,255,255));
    dot(0, 4, RGB(20,20,20));
    for (i = 0; i < NCARS; i++) dot(cars[i].z, 3.5f, RGB(60,130,255));
    dot(pz, 6, RGB(220,20,30));
}

static void big(const char *t, float x, float y, float size, u64 c) {
    text(t, x, y, size, c);
}

static void digit7(int d, float x, float y) {
    static const unsigned char M[10] = {0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F};
    static const float R[7][4] = { {2,0,10,3}, {12,2,3,7}, {12,11,3,7}, {2,17,10,3},
                                   {0,11,3,7}, {0,2,3,7}, {2,8.5f,10,3} };
    int i;
    for (i = 0; i < 7; i++)
        rect(x + R[i][0], y + R[i][1], R[i][2], R[i][3],
             (M[d] >> i) & 1 ? RGB(240,30,30) : RGB(60,8,8));
}

static void draw_hud(void) {
    u64 white = RGB(255,255,255), black = RGB(0,0,0);
    int i, kmh = (int)(speed / 33), cs = (int)(raceTime * 100);
    int gear = gear_of(speed);
    char buf[24];

    ANCHOR(0, 0);
    draw_map();

    ANCHOR(400, 0);
    /* barra de velocidade curva */
    for (i = 0; i < 24; i++) {
        float x = i < 5 ? 268 + i * 5 : 293 + (i - 5) * 5.2f;
        float y = i < 5 ? 38 - i * 6 : 9;
        int on = i < kmh * 24 / 450;
        int r = i * 11, g = 255 - i * 10;
        if (r > 240) r = 240;
        if (!on) { r /= 4; g /= 4; }
        rect(x - 1, y - 1, 5.5f, 11, black);
        rect(x, y, 3.5f, 9, RGB(r, g, 0));
    }

    /* velocimetro digital */
    rect(293, 22, 102, 26, black);
    digit7(kmh / 100 % 10, 297, 25);
    digit7(kmh / 10 % 10, 315, 25);
    digit7(kmh % 10, 333, 25);
    text("KMH", 354, 35, 2, RGB(240,30,30));

    sprintf(buf, "%02d'%02d\"%02d", cs / 6000, cs / 100 % 60, cs % 100);
    big(buf, 300, 53, 2.8f, white);

    /* combustivel */
    if (state == RACE && fuel < .15f && ((int)(raceTime * 4)) % 2) {
        hs = 1; ax = ay = 0;
        big("COMBUSTÍVEL BAIXO", 132, 44, 2, RGB(255,60,40));
    }
    if (state == RACE && draft > 0 && boost <= 0) {
        hs = 1; ax = ay = 0;
        big("VÁCUO", 172, 76, 2, RGB(120,200,255));
    }
    if (state == RACE && (tire < .18f || dmg > .7f) && ((int)(raceTime * 3)) % 2) {
        hs = 1; ax = ay = 0;
        big(tire < .18f ? "PNEUS GASTOS" : "CARRO DANIFICADO", tire < .18f ? 145 : 133, 30, 2, RGB(255,170,30));
    }
    if (state == RACE && pitting) {
        hs = 1; ax = ay = 0;
        big(fuel < 1 ? "ABASTECENDO" : "REPARANDO", fuel < 1 ? 156 : 162, 60, 2, RGB(60,255,120));
    }
    ANCHOR(400, 140);
    rect(376, 74, 18, 146, black);
    big("F", 381, 77, 2.5f, white);
    big("E", 381, 204, 2.5f, white);
    for (i = 0; i < 24; i++) {
        int on = i < (int)(fuel * 24 + .99f);
        int r = i < 12 ? 230 : 230 - (i - 11) * 18;
        int g = i < 12 ? i * 19 : 230;
        if (!on) { r /= 5; g /= 5; }
        rect(379, 198 - i * 4.5f, 12, 3, RGB(r, g, 0));
    }

    ANCHOR(0, 240);
    for (i = 0; i < 2; i++) { /* pneu e dano */
        float v = i ? dmg : tire, y = 146 + i * 18;
        int rr = i ? 80 + (int)(v * 175) : (int)((1 - v) * 255), gg = i ? 255 - (int)(v * 255) : (int)(v * 255);
        rect(8, y - 3, 84, 16, black);
        big(i ? "DANO" : "PNEU", 12, y, 1.6f, white);
        rect(48, y + 1, 40, 6, RGB(40,40,40));
        rect(48, y + 1, 40 * v, 6, RGB(rr > 255 ? 255 : rr, gg < 0 ? 0 : gg, 0));
    }
    sprintf(buf, "NX%d", nitro);
    big(buf, 14, 190, 3, white);
    big("AUTO:", 14, 218, 3, white);
    sprintf(buf, "%d", gear > 5 ? 5 : gear);
    big(buf, 76, 208, 5, white);

    ANCHOR(400, 240);
    sprintf(buf, "%d", place);
    big(buf, place > 9 ? 302 : 318, 208, 5, white);
    big(place == 1 ? "ST" : place == 2 ? "ND" : place == 3 ? "RD" : "TH", 343, 218, 3, white);

    ANCHOR(200, 0);
    sprintf(buf, "VOLTA %d/%d", pz >= LEN * SEG ? 2 : 1, LAPS);
    big(buf, 164, 10, 2, white);
    hs = 1; ax = ay = 0;
}

static u32 held_now;
static float hit_time;
static int hit_seg, hit_side;

static void new_race(void) {
    static const float AMP[4] = {1.0f, 1.5f, 2.0f, 1.7f};
    static const float shape[4][10] = {
        {0, .6f, 0, -.8f, 0, 1, -1, 0, -.5f, 0},
        {1, -.7f, .8f, 0, -1, .9f, 0, 1, -.6f, 0},
        {0, 1, 1, -.5f, 0, -1, .7f, 0, 1, -.8f},
        {0, .9f, -.7f, .5f, 0, -1, .8f, -.6f, 0, .7f} };
    int i;
    rain = rain_opt || lvl == 3; /* a quarta pista e sempre na chuva */
    for (i = 0; i < LEN; i++)
        road[i] = shape[lvl][(i / 200) % 10] * AMP[lvl] * sinf((i % 200) / 200.0f * 3.14159f);
    build_map();
    for (i = 0; i < NCARS; i++) {
        cars[i].z = 900 + (i / 2) * 850 + (i % 2) * 300;
        cars[i].x = (i % 2) ? .5f : -.5f;
        cars[i].v = (7300 + i * 220) * (.93f + skill * .07f);
        cars[i].col = 1 + i % 5;
        cars[i].bump = cars[i].vx = 0;
        cars[i].lane = cars[i].x;
        cars[i].roll = cars[i].yaw = 0;
    }
    pz = px = speed = boost = raceTime = 0;
    steer = knock = shake = drift = stun = draft = hitcool = vlat = slide = 0;
    paused = 0;
    dmg = flash = 0; tire = 1; dmgdir = 1; lightT = 6;
    c_roll = c_roll_v = c_pitch = c_pitch_v = c_bounce = c_bounce_v = c_yaw = lat_acc = long_acc = prev_speed = spin_t = wheelspin = 0;
    snd_crash = snd_pop = snd_beep = snd_nitro = snd_thunder = 0;
    px = .5f; /* na faixa da direita */
    hit_time = 0;
    fuel = 1;
    flame = 0; pitting = 0; last_gear = 1;
    nitro = 3; count = 3; place = 12; state = RACE;
}

static void update(float dt, u32 held, u32 hit) {
    float max, r, curve;
    int i;
    if (state == TITLE) {
        if (hit & (PAD_CROSS | PAD_START)) state = MENU;
        return;
    }
    if (state == MENU) {
        int dir = (hit & PAD_RIGHT) ? 1 : (hit & PAD_LEFT) ? 2 : 0;
        if (hit & PAD_UP) sel = (sel + 4) % 5;
        if (hit & PAD_DOWN) sel = (sel + 1) % 5;
        if (dir && sel == 0) { lvl = (lvl + (dir == 1 ? 1 : 3)) % 4; new_race(); state = MENU; }
        if (dir && sel == 1) skill = (skill + dir) % 3;
        if (dir && sel == 2) car_sel = (car_sel + (dir == 1 ? 1 : 3)) % 4;
        if (dir && sel == 3) { rain_opt = !rain_opt; new_race(); state = MENU; }
        if (hit & (PAD_CROSS | PAD_START)) {
            if (sel == 4) new_race();
            else sel++;
        }
        return;
    }
    if (state == END) {
        if (hit & PAD_START) {
            if (place <= 3 && lvl < 3) { lvl++; new_race(); }
            else { new_race(); state = MENU; }
        }
        return;
    }
    if (hit & PAD_START) paused = !paused;
    if (paused) {
        if (hit & PAD_TRIANGLE) { paused = 0; new_race(); state = MENU; }
        return;
    }
    if (count > 0) {
        float oc = count;
        count -= dt;
        if ((int)floorf(oc) != (int)floorf(count)) { snd_beep = .22f; snd_beep_f = count > 0 ? 440 : 880; }
        return;
    }
    raceTime += dt; boost -= dt; stun -= dt; hitcool -= dt;
    if ((hit & PAD_CIRCLE) && nitro > 0 && boost <= 0 && stun <= 0) { nitro--; boost = 2.5f; snd_nitro = 1; }
    curve = road[(int)(pz / SEG) % LEN];
    if (rain) {
        lightT -= dt;
        if (lightT <= 0) { flash = 1; snd_thunder = 1; lightT = 9 + (frand() + 1) * 6; }
    }
    flash -= dt * 2.5f;
    if (flash < 0) flash = 0;

    /* vacuo: logo atras de um rival, na mesma faixa, o carro ganha folego */
    draft = 0;
    for (i = 0; i < NCARS; i++) {
        float d = cars[i].z - pz;
        if (d > 150 && d < 1400 && fabsf(cars[i].x - px) < .35f && speed > 6000) draft = 1;
    }
    max = (boost > 0 ? 14500 : 11000) * CAR_MAX[car_sel] * (1 - .15f * dmg);
    if (draft && boost <= 0) max += 700;
    r = speed / 11000;
    wheelspin = ((held & PAD_CROSS) && speed < 3500 && stun <= 0) ? (rain ? .8f : .25f) * (1 - speed / 3500) : 0; /* patina na largada */
    /* arrancada forte, perde forca perto da maxima; troca de marcha tira um pouco de forca */
    if (stun > 0) speed -= (800 + speed * .25f) * dt;
    else if (boost > 0) speed += 5500 * (1 - .3f * dmg) * dt;
    else if (held & PAD_CROSS) speed += 1500 * GEAR_TQ[gear_of(speed) - 1] * (1 - .55f * r) * (flame > 0 ? .55f : 1) * CAR_ACC[car_sel] * (1 - .45f * dmg) * (1 - .3f * wheelspin) * dt;
    else speed -= (700 + speed * .08f) * dt; /* freio motor */
    if (held & PAD_SQUARE) speed -= (fabsf(steer) > .5f ? 2800 : 6500) * (rain ? .8f : 1.0f) * dt;
    if (fabsf(px) > 1.05f) { /* areia: quanto mais rapido, mais freia */
        if (speed > 4000) speed -= (1500 + (speed - 4000) * 1.8f) * dt;
        shake = speed > 500 ? .1f : 0;
    }
    if (speed > max) speed -= 6000 * dt;
    if (speed < 0) speed = 0;
    r = speed / 10000;

    /* volante, pneus e inercia lateral */
    {
        float target = (held & PAD_LEFT) ? -1 : (held & PAD_RIGHT) ? 1 : stick;
        float rate = (target == 0 || target * steer < 0 ? 9.0f : 5.0f) * (1 - .3f * (r > 1.2f ? 1.2f : r)) * dt;
        float auth = r > .4f ? 1 : r * 2.5f;                 /* parado o volante quase nao vira */
        float surf = fabsf(px) > 1.05f ? .45f : 1.0f;        /* areia: pouca aderencia */
        float gmax = 3.2f * surf, kgrip = 4.0f * (surf < 1 ? .6f : 1.0f);
        int puddle = rain && puddle_at((int)(pz / SEG), px);
        gmax *= (!rain ? 1.0f : puddle ? .5f : .72f) * CAR_GRIP[car_sel] * (.55f + .45f * tire); /* chuva, carro e pneu gasto */
        kgrip *= (rain ? .85f : 1.0f) * (.7f + .3f * tire);
        if (puddle) speed -= speed * .25f * dt;
        float ac = -curve * r * r * 3.2f;                    /* forca centrifuga da curva */
        float want, slip, bt = fmaxf(-1.0f, fminf(1.0f, -long_acc / 4000)); /* bt > 0: freando */
        int skid = (held & PAD_SQUARE) && fabsf(target) > .5f && r > .5f;
        if (r > 1) auth /= 1 + .35f * (r - 1);               /* em alta o carro abre a curva */
        if (stun > 0) { auth *= .35f; kgrip *= .5f; }        /* depois da batida o carro nao obedece */
        if (steer < target) steer = steer + rate > target ? target : steer + rate;
        else steer = steer - rate < target ? target : steer - rate;
        if (spin_t > 0) { auth *= .25f; speed -= speed * .6f * dt; spin_t -= dt; } /* rodou depois da batida */
        if (skid) { auth *= 1.35f; gmax *= .6f; }            /* derrapagem: vira mais, aderencia menor */
        else if (bt > 0) { auth *= 1 + .25f * bt; gmax *= 1 - .15f * bt; }   /* freando: peso vai para frente, traseira fica leve */
        else { auth *= 1 + .12f * bt; if (r > .6f) gmax *= 1 + .06f * bt; }  /* acelerando: o carro abre a curva */
        want = steer * 2.3f * auth;
        slip = (fabsf(ac) / gmax - .8f) / .6f;               /* comeca a escorregar perto do limite, de forma progressiva */
        if (slip > 0) {
            if (slip > 1) slip = 1;
            kgrip *= 1 - .55f * slip;                        /* o carro escorrega para fora da curva */
            speed -= speed * slip * .45f * dt;               /* e perde velocidade */
        } else slip = 0;
        slide = slip;
        /* desgaste do pneu: escorregar, derrapar e frear gastam mais */
        tire -= dt * CAR_WEAR[car_sel] * (.0028f + .006f * fabsf(steer) * r + .05f * slide
                + (skid ? .02f : 0) + ((held & PAD_SQUARE) ? .003f : 0)) * (rain ? .8f : 1.0f);
        if (tire < 0) tire = 0;
        lat_acc = (want - vlat) * kgrip + ac;                /* aceleracao lateral: faz a carroceria rolar */
        vlat += lat_acc * dt;
        if (vlat > 5) vlat = 5;
        if (vlat < -5) vlat = -5;
        px += vlat * dt;
        if (r > .4f) speed -= speed * fabsf(steer) * .06f * dt; /* esterçar gasta velocidade */
        if (skid) {                                          /* na derrapagem continua escorregando */
            drift += steer * 5.0f * dt;
            if (drift > 1.8f) drift = 1.8f;
            if (drift < -1.8f) drift = -1.8f;
            speed -= speed * .25f * dt;
        }
        drift -= drift * 2.2f * dt;
        px += drift * .5f * dt;
        if (dmg > .3f) px += dmgdir * (dmg - .3f) * .35f * r * dt; /* carro batido puxa para um lado */
    }
    px += knock * dt;
    knock -= knock * 4.5f * dt; /* o empurrao da batida precisa acabar */
    /* na areia: volante continua firme e ajuda a voltar */
    if (fabsf(px) > 1.05f && speed > 200) {
        float dir = px > 0 ? 1.0f : -1.0f;
        px -= dir * .45f * dt;
        if (steer * dir < 0) px += steer * 1.2f * dt;
    }
    /* batida na arvore: quanto mais rapido, pior */
    {
        static int last_seg;
        int seg = (int)((pz + speed * dt + 600) / SEG);
        if (seg != last_seg && seg % 12 == 0 && fabsf(fabsf(px) - 1.5f) < .24f) {
            hit_seg = seg; hit_side = px > 0 ? 1 : -1; hit_time = 1.2f;
            speed *= speed > 3000 ? .4f : .7f;
            knock = -hit_side * (2.0f + r * 2.0f);
            shake = .5f; stun = .5f; boost = 0;
            damage(.12f + r * .1f); dmgdir = -hit_side; snd_crash = 1;
            c_bounce_v += 3; if (r > .5f) spin_t = .9f;
        }
        last_seg = seg;
        hit_time -= dt;
    }
    /* gasta mais acelerando e no nitro; abastece no box, a esquerda */
    {
        float use = (held & PAD_CROSS) ? 1.0f : .35f;
        int gear = gear_of(speed);
        if (boost > 0) use = 1.0f;
        /* corrida inteira pisando fundo gasta uns 80% do tanque */
        fuel -= use * speed * dt / (LEN * SEG * LAPS * 1.25f);
        pitting = IN_PIT((int)(pz / SEG)) && px < -.4f && px > -1.1f && (fuel < 1 || tire < 1 || dmg > 0);
        if (pitting) {
            fuel += .8f * dt;
            tire += .25f * dt;
            dmg -= .12f * dt;
            if (tire > 1) tire = 1;
            if (dmg < 0) dmg = 0;
        }
        if (fuel > 1) fuel = 1;
        if (fuel <= 0) {
            fuel = 0; boost = 0;
            if (speed > 2500) speed -= 7000 * dt;
        }
        if (gear > last_gear) { flame = .25f; snd_pop = 1; }
        else if (gear < last_gear) { flame = .1f; snd_pop = .6f; }
        last_gear = gear;
        flame -= dt;
    }
    shake -= dt;
    /* borda da pista: raspa e e empurrado de volta */
    if (px > 1.8f) { px = 1.8f; knock = -1.5f; speed -= speed * 1.2f * dt; damage(.04f * speed / 10000 * dt); }
    if (px < -1.8f) { px = -1.8f; knock = 1.5f; speed -= speed * 1.2f * dt; damage(.04f * speed / 10000 * dt); }
    /* suspensao: rolagem, cabecada, pancadas na pista e giro do carro */
    {
        static int prev_seg;
        int seg = (int)(pz / SEG);
        unsigned hh = ((unsigned)seg * 2654435761u) >> 24;
        float la = (speed - prev_speed) / dt, tr, tp, yt, sp = speed / 11000;
        if (dt > 0) long_acc += (la - long_acc) * fminf(1.0f, 10 * dt);
        prev_speed = speed;
        if (seg != prev_seg) {
            prev_seg = seg;
            if (speed > 1500 && hh % 19 == 0) c_bounce_v += 1.2f * sp;                 /* remendo no asfalto */
            if (fabsf(px) > 1.0f && fabsf(px) < 1.16f && speed > 1500) c_bounce_v += ((seg & 1) ? 1 : -1) * 1.4f * sp; /* zebra */
            if (fabsf(px) >= 1.16f && speed > 1000) c_bounce_v += ((hh & 1) ? 1 : -1) * .8f * sp;                      /* areia */
        }
        tr = fmaxf(-1.2f, fminf(1.2f, -lat_acc * .14f));
        c_roll_v += ((tr - c_roll) * 70 - c_roll_v * 8.5f) * dt;   c_roll += c_roll_v * dt;
        tp = fmaxf(-1.0f, fminf(1.0f, long_acc / 3000));
        c_pitch_v += ((tp - c_pitch) * 55 - c_pitch_v * 7) * dt;   c_pitch += c_pitch_v * dt;
        c_bounce_v += (-c_bounce * 140 - c_bounce_v * 10) * dt;    c_bounce += c_bounce_v * dt;
        c_roll = fmaxf(-1.3f, fminf(1.3f, c_roll));
        c_pitch = fmaxf(-1.2f, fminf(1.2f, c_pitch));
        if (c_bounce > 2) c_bounce = 2;
        if (c_bounce < -2) c_bounce = -2;
        yt = steer * .42f + vlat * .10f + drift * .26f;
        if (spin_t > 0) yt = sinf(spin_t * 14) * 1.2f * spin_t / .9f;
        c_yaw += (yt - c_yaw) * fminf(1.0f, 9 * dt);
        c_spin_ph = fmodf(c_spin_ph + speed * dt / 520, 1000.0f);
    }
    pz += speed * dt;
    place = 1;
    for (i = 0; i < NCARS; i++) {
        Car *o = &cars[i];
        float d, dx, ramp = raceTime < 14 ? 1 - (1 - raceTime / 14) * (1 - raceTime / 14) : 1;
        float rv = o->v * (1 - .08f * fabsf(road[(int)(o->z / SEG) % LEN])) * (rain ? .96f : 1.0f); /* alivia nas curvas e na chuva */
        float cl = road[(int)((o->z + 800) / SEG) % LEN], tx, bl_x = 0, bl_v = 0, bl_d = 1e9f, push = 0;
        int j, bl = 0;
        if (cl > 1) cl = 1;
        if (cl < -1) cl = -1;
        tx = o->lane + .25f * cl;                       /* faz a curva por dentro */
        if (o->z - pz < -2500) rv *= 1.05f; /* quem ficou muito para tras acelera um pouco */
        /* olha a frente: o jogador e os outros rivais */
        for (j = -1; j < NCARS; j++) {
            float bz = j < 0 ? pz : cars[j].z, bx = j < 0 ? px : cars[j].x, bv = j < 0 ? speed : cars[j].v;
            float dd = bz - o->z;
            if (j == i) continue;
            if (dd > 0 && dd < 900 && fabsf(bx - o->x) < .5f && dd < bl_d) { bl = 1; bl_d = dd; bl_x = bx; bl_v = bv; }
            if (fabsf(dd) < 260 && fabsf(bx - o->x) < .6f) push += o->x >= bx ? 1.0f : -1.0f; /* lado a lado: abre espaco */
        }
        if (bl) { /* ultrapassa pelo lado com espaco */
            float side = fabsf(bl_x - o->x) < .1f ? (o->x > 0 ? -1.0f : 1.0f) : (bl_x > o->x ? -1.0f : 1.0f);
            tx = bl_x + side * .62f;
            if (fabsf(tx) > .85f) tx = bl_x - side * .62f;
            if (fabsf(tx) > .85f) { if (bl_d < 500 && bl_v < rv) rv = bl_v * .98f; }  /* sem espaco: segue atras */
            else rv *= 1.03f;
        } else if (skill == 2 && i % 3 == 0 && o->z - pz > 150 && o->z - pz < 650 && speed > o->v)
            tx = px * .9f;                              /* no dificil, alguns rivais fecham a porta */
        tx += push * .35f;
        if (tx > .85f) tx = .85f;
        if (tx < -.85f) tx = -.85f;
        {
            float mv = fmaxf(-1.0f, fminf(1.0f, (tx - o->x) * 2.5f)), rr = rv / 10000;
            float lat = -road[(int)(o->z / SEG) % LEN] * rr * rr * 3.2f + mv * 2.0f;
            o->x += mv * dt;
            o->roll += (fmaxf(-1.0f, fminf(1.0f, -lat * .14f)) - o->roll) * fminf(1.0f, 6 * dt);
            o->yaw += (fmaxf(-.6f, fminf(.6f, mv * .5f)) - o->yaw) * fminf(1.0f, 8 * dt);
        }
        o->bump -= o->bump * 1.5f * dt;
        o->z += (rv + o->bump) * ramp * dt;
        o->x += o->vx * dt;
        o->vx -= o->vx * 4 * dt;
        if (o->x > .9f) { o->x = .9f; o->vx = 0; }
        if (o->x < -.9f) { o->x = -.9f; o->vx = 0; }
        d = o->z - pz; dx = o->x - px;
        if (d > -40 && d < 200 && fabsf(dx) < .34f && hitcool <= 0) {
            float rel = speed - o->v, dir = dx > 0 ? 1.0f : dx < 0 ? -1.0f : (px > 0 ? -1.0f : 1.0f);
            if (rel > 0 && d > 0) { /* bateu na traseira: perde velocidade e empurra o rival */
                speed = o->v + rel * .2f;
                o->bump = rel * .5f;
                stun = .25f; boost = 0;
                damage(.05f + rel / 25000);
            } else damage(.02f);
            c_bounce_v += 2; if (rel > 3500) spin_t = .6f;
            snd_crash = .45f + (rel > 0 ? rel / 12000 : 0);
            if (snd_crash > 1) snd_crash = 1;
            knock = -dir * (1.5f + (rel > 0 ? rel : 0) / 5000);
            o->vx = dir * 1.6f;
            shake = .3f; hitcool = .4f;
        }
        if (o->z > pz) place++;
    }
    if (pz >= LEN * SEG * LAPS) { speed = 0; state = END; }
}

/* palmeira no litoral, pinheiro na serra, poste na cidade */
static void tree(float x, float y, float h, float sway) {
    int j;
    if (h < 3) return;
    oval(x + h * .12f, y, h * .34f, h * .045f, RGBA(0,0,0,60)); /* sombra no chao */
    quad(x, y + h * .02f, h * .22f, x, y - h * .03f, h * .18f, RGB(40,40,35));
    if (lvl == 0) {
        for (j = 0; j < 6; j++)
            rect(x - h * .045f + sway * j / 6, y - (j + 1) * h * .15f, h * .09f, h * .155f,
                 j % 2 ? RGB(150,100,55) : RGB(115,75,40));
        x += sway; y -= h * .9f;
        for (j = -1; j <= 1; j += 2) {
            gsKit_prim_triangle(gs, SX(x), SY(y - h*.06f), SX(x + j*h*.48f), SY(y + h*.12f),
                                SX(x), SY(y + h*.07f), 0, RGB(30,125,50));
            gsKit_prim_triangle(gs, SX(x), SY(y), SX(x + j*h*.42f), SY(y - h*.18f),
                                SX(x), SY(y - h*.13f), 0, RGB(65,165,60));
        }
        rect(x - h * .07f, y, h * .07f, h * .08f, RGB(110,60,25));
        rect(x + h * .01f, y, h * .07f, h * .08f, RGB(135,75,30));
    } else if (lvl == 1) {
        rect(x - h * .05f, y - h * .3f, h * .1f, h * .3f, RGB(95,60,35));
        for (j = 0; j < 3; j++) {
            float by = y - h * (.22f + j * .27f), hw = h * (.34f - j * .07f);
            float tx = x + sway * (j + 1) / 3;
            gsKit_prim_triangle(gs, SX(tx - hw), SY(by), SX(tx), SY(by - h*.4f),
                                SX(tx), SY(by), 0, RGB(45,130,60));
            gsKit_prim_triangle(gs, SX(tx), SY(by), SX(tx), SY(by - h*.4f),
                                SX(tx + hw), SY(by), 0, RGB(22,90,45));
        }
    } else {
        rect(x - h * .02f, y - h, h * .04f, h, RGB(48,52,70));
        rect(x + sway - h * .12f, y - h * 1.06f, h * .24f, h * .08f, RGB(60,65,85));
        rect(x + sway - h * .08f, y - h * .98f, h * .16f, h * .05f, RGB(255,235,130));
        if (h > 8) {
            tri_g(x + sway, y - h * .98f, x - h * .32f, y, x + h * .32f, y, RGBA(255,235,130,rain ? 70 : 42), RGBA(255,235,130,0), RGBA(255,235,130,0));
            glow(x + sway, y - h * 1.02f, h * .38f, h * .32f, 255, 235, 130, 90);
            glow(x, y - h * .02f, h * .8f, h * .09f, 255, 235, 130, 55);
        }
    }
}


static void tri(float x1, float y1, float x2, float y2, float x3, float y3, u64 c) {
    gsKit_prim_triangle(gs, SX(x1), SY(y1), SX(x2), SY(y2), SX(x3), SY(y3), 0, c);
}

static void oval(float x, float y, float rx, float ry, u64 c) {
    int i;
    float px0 = x + rx, py0 = y;
    for (i = 1; i <= 20; i++) {
        float a = i * 6.28318f / 20, nx = x + cosf(a) * rx, ny = y + sinf(a) * ry;
        tri(x, y, px0, py0, nx, ny, c);
        px0 = nx; py0 = ny;
    }
}

static float wrap(float x) {
    x = fmodf(x, 520);
    return (x < 0 ? x + 520 : x) - 60;
}

static void grad(float y1, float y2, u64 top, u64 bottom) {
    gsKit_prim_quad_gouraud(gs, 0, SY(y1), 0, SY(y2), 640, SY(y1), 640, SY(y2), 0,
                            top, bottom, top, bottom);
}

static void background(void) {
    int i, j;
    if (lvl == 0) grad(0, 121, RGB(25,105,215), RGB(180,228,255));
    else if (lvl == 1) {
        grad(0, 70, RGB(70,50,130), RGB(240,110,90));
        grad(70, 121, RGB(240,110,90), RGB(255,205,120));
    } else grad(0, 121, RGB(5,5,28), RGB(55,40,105));

    if (lvl == 2) { /* estrelas e lua */
        for (i = 0; i < 70; i++)
            if ((i + (int)(anim * 3)) % 17)
                rect((i * 97) % 400, (i * 53) % 90, 1, 1, RGB(255,255,255));
        oval(280, 34, 13, 14, RGB(235,235,215));
        oval(285, 31, 11, 12, RGB(14,12,45));
    } else if (lvl < 2) { /* sol com halo e raios */
        float sy = lvl ? 78 : 36;
        for (i = 0; i < 12; i++) {
            float a = i * .5236f + anim * .15f;
            tri(250 + cosf(a - .07f) * 20, sy + sinf(a - .07f) * 20,
                250 + cosf(a) * 32, sy + sinf(a) * 32,
                250 + cosf(a + .07f) * 20, sy + sinf(a + .07f) * 20, RGB(255,225,140));
        }
        oval(250, sy, 19, 20, RGB(255,215,110));
        oval(250, sy, 15, 16, RGB(255,240,160));
        oval(250, sy, 10, 11, RGB(255,255,225));
    }

    for (i = 0; i < 5; i++) { /* nuvens fofas com sombra embaixo */
        float x = wrap(i * 107 + anim * (3 + i % 3) - bgx * .3f);
        float y = 30 + (i * 29) % 46, k = .7f + (i % 3) * .2f;
        u64 shade = lvl == 0 ? RGB(190,215,240) : lvl == 1 ? RGB(200,100,120) : RGB(40,38,80);
        u64 light = lvl == 0 ? RGB(255,255,255) : lvl == 1 ? RGB(255,180,150) : RGB(70,65,115);
        for (j = 0; j < 2; j++) {
            float dy = j ? 0 : 3 * k;
            u64 c = j ? light : shade;
            oval(x, y + dy, 24*k, 6*k, c);
            oval(x - 10*k, y - 4*k + dy, 11*k, 7*k, c);
            oval(x + 6*k, y - 6*k + dy, 14*k, 10*k, c);
        }
    }

    if (!NIGHT) /* bando de passaros batendo asas */
        for (i = 0; i < 6; i++) {
            float x = wrap(120 + i * 13 + (i % 2) * 5 + anim * 14);
            float y = 52 + (i % 3) * 7 + sinf(anim * 2 + i) * 3;
            float wing = sinf(anim * 9 + i * 1.7f) * 3.5f;
            u64 c = RGB(30,35,55);
            tri(x, y, x - 7, y - wing, x - 1, y + 2, c);
            tri(x, y, x + 7, y - wing, x + 1, y + 2, c);
        }

    if (lvl >= 2) { /* cidade viva */
        static const int NEON[4][3] = { {255,60,160}, {60,220,255}, {255,230,60}, {120,255,120} };
        int storm = lvl == 3;
        if (storm) gradq(0, 0, 400, 121, RGBA(8,8,22,105), RGBA(8,8,22,35), RGBA(8,8,22,105), RGBA(8,8,22,35)); /* ceu de tempestade */
        /* brilho alaranjado da cidade no horizonte */
        gradq(0, 66, 400, 121, RGBA(255,130,70,0), RGBA(255,130,70,storm ? 40 : 58), RGBA(255,130,70,0), RGBA(255,130,70,storm ? 40 : 58));
        if (!storm) { /* aviao piscando e holofotes varrendo o ceu */
            float ax = wrap(anim * 9), ay = 22 + sinf(anim * .3f) * 4;
            rect(ax, ay, 2, 1, RGB(230,230,255));
            if (((int)(anim * 2)) % 2) rect(ax + 2, ay - 1, 1, 1, RGB(255,40,40));
            for (i = 0; i < 2; i++) {
                float sx = wrap(i * 180 + 40 - bgx), tx = sx + sinf(anim * .5f + i * 2) * 90;
                tri_g(sx - 2, 118, tx - 9, 4, tx + 9, 4, RGBA(220,235,255,60), RGBA(220,235,255,0), RGBA(220,235,255,0));
            }
        }
        /* camada de longe: predios baixos e escuros */
        for (i = 0; i < 18; i++) {
            float x = wrap(i * 29 - bgx * .55f), h = 14 + (i * 19) % 26;
            rect(x, 121 - h, 22, h, RGB(16,14,42));
            for (j = 0; j < 8; j++)
                if ((i * 5 + j * 7) % 6 < 2) rect(x + 3 + (j % 3) * 6, 121 - h + 3 + (j / 3) * 7, 2, 3, RGB(130,150,200));
        }
        /* camada do meio: janelas que acendem e apagam, neon, antenas e telao */
        for (i = 0; i < 14; i++) {
            float x = wrap(i * 37 - bgx), h = 22 + (i * 31) % 42;
            rect(x, 121 - h, 29, h, i % 2 ? RGB(20,18,48) : RGB(30,26,62));
            for (j = 0; j < 20; j++) {
                int on = (i * 7 + j * 3) % 5 < 2, w2 = (i + j) % 7;
                if (((int)(anim * .8f + i * 1.7f + j * .53f)) % 13 == 0) on = !on; /* acende e apaga */
                if (on && 6 + (j / 4) * 8 < h)
                    rect(x + 3 + (j % 4) * 7, 121 - h + 4 + (j / 4) * 8, 3, 4,
                         w2 == 0 ? RGB(150,210,255) : w2 == 1 ? RGB(255,170,200) : RGB(255,215,100));
            }
            if (h > 50) { /* antena com luz vermelha piscando */
                rect(x + 14, 121 - h - 8, 1, 8, RGB(70,70,100));
                if (sinf(anim * 3 + i) > .4f) {
                    rect(x + 13, 121 - h - 10, 3, 3, RGB(255,40,40));
                    glow(x + 14.5f, 121 - h - 8, 7, 7, 255, 40, 40, 70);
                }
            }
            if (i % 3 == 1) { /* letreiro de neon pulsando */
                const int *nc = NEON[(i / 3) % 4];
                float b = .75f + .25f * sinf(anim * 4 + i);
                rect(x + 4, 121 - h - 4, 20, 4, RGB((int)(nc[0] * b), (int)(nc[1] * b), (int)(nc[2] * b)));
                glow(x + 14, 121 - h - 2, 24, 11, nc[0], nc[1], nc[2], (int)(45 + 25 * b));
            }
            if (i == 5) { /* telao trocando de cor */
                static const int TV[4][3] = { {255,90,60}, {70,140,255}, {255,210,60}, {90,230,140} };
                const int *tc = TV[((int)(anim * .6f)) % 4];
                rect(x + 5, 121 - h + 6, 19, 12, RGB(tc[0], tc[1], tc[2]));
                glow(x + 14, 121 - h + 12, 26, 14, tc[0], tc[1], tc[2], 60);
            }
        }
        /* via elevada com carros passando */
        rect(0, 119, 400, 2, RGB(18,16,40));
        for (i = 0; i < 22; i++) {
            int dir = i % 2 ? 1 : -1;
            float x = wrap(i * 19 + dir * anim * (14 + (i % 5) * 3));
            rect(x, 119, 2, 1, dir > 0 ? RGB(255,245,200) : RGB(255,50,40));
        }
        return;
    }
    /* duas camadas de montanhas */
    for (i = 0; i < 7; i++) {
        float x = wrap(i * 83 - bgx * .5f), h = 24 + (i * 23) % 24;
        tri(x - 65, 121, x, 121 - h, x + 65, 121, lvl ? RGB(140,85,130) : RGB(115,160,200));
        if (lvl) tri(x - 15, 121 - h * .77f, x, 121 - h, x + 15, 121 - h * .77f, RGB(255,225,225));
    }
    if (lvl == 0) { /* mar com reflexo */
        grad(106, 121, RGB(20,100,175), RGB(60,185,205));
        for (i = 0; i < 24; i++)
            rect(wrap(i * 61 + sinf(anim + i) * 6), 108 + (i * 5) % 12, 9, 1, RGB(210,245,255));
    } else
        for (i = 0; i < 9; i++) {
            float x = wrap(i * 59 - bgx);
            oval(x, 123, 44, 12 + (i * 7) % 9, RGB(55,75,65));
        }
}

/* ---- efeitos de realismo: transparencia, neblina, luzes ---- */
static void tri_g(float x1, float y1, float x2, float y2, float x3, float y3, u64 c1, u64 c2, u64 c3) {
    gsKit_prim_triangle_gouraud(gs, SX(x1), SY(y1), SX(x2), SY(y2), SX(x3), SY(y3), 0, c1, c2, c3);
}

static void gradq(float xa, float ya, float xb, float yb, u64 c1, u64 c2, u64 c3, u64 c4) {
    gsKit_prim_quad_gouraud(gs, SX(xa), SY(ya), SX(xa), SY(yb), SX(xb), SY(ya), SX(xb), SY(yb), 0, c1, c2, c3, c4);
}

/* brilho: centro mais forte que a borda (degrade radial) */
static void glow(float x, float y, float rx, float ry, int r, int g, int b, int a) {
    int i;
    float px0 = x + rx, py0 = y;
    u64 c = RGBA(r, g, b, a), e = RGBA(r, g, b, 0);
    for (i = 1; i <= 16; i++) {
        float t = i * 6.28318f / 16, nx = x + cosf(t) * rx, ny = y + sinf(t) * ry;
        tri_g(x, y, px0, py0, nx, ny, c, e, e);
        px0 = nx; py0 = ny;
    }
}

/* cor com a luz de cada pista: por do sol quente, noite escura e azulada */
static u64 tone(int r, int g, int b) {
    if (lvl == 1) { r = r * 21 / 20; g = g * 8 / 9; b = b * 3 / 4; }
    else if (lvl >= 2) { r = r * 9 / 20; g = g * 9 / 20; b = b * 13 / 20; }
    if (r > 255) r = 255;
    return RGB(r, g, b);
}

/* neblina no horizonte: o que esta longe fica esmaecido */
static void haze(void) {
    static const int H[4][3] = { {205,232,250}, {255,190,150}, {45,35,90}, {35,40,70} };
    int r = H[lvl][0], g = H[lvl][1], b = H[lvl][2];
    u64 c0, c1;
    if (rain) { /* tempo fechado: neblina cinza e mais densa */
        r = NIGHT ? 30 : 150; g = NIGHT ? 35 : 158; b = NIGHT ? 55 : 170;
        c0 = RGBA(r, g, b, 0); c1 = RGBA(r, g, b, 125);
        gradq(0, 0, 400, 121, RGBA(r, g, b, 90), RGBA(r, g, b, 40), RGBA(r, g, b, 90), RGBA(r, g, b, 40));
        rect(0, 0, 400, 240, RGBA(40, 50, 65, NIGHT ? 24 : 42)); /* asfalto e tudo mais escuro */
    } else {
        c0 = RGBA(r, g, b, 0); c1 = RGBA(r, g, b, 88);
    }
    gradq(0, 96, 400, 121, c0, c1, c0, c1);
    gradq(0, 121, 400, 175, c1, c0, c1, c0);
}

static void rain_fx(void) {
    int i;
    for (i = 0; i < (lvl == 3 ? 170 : 110); i++) {
        float x = fmodf(i * 97.0f + (i % 7) * 13, 400);
        float y = fmodf(anim * 420 + i * 53.0f, 250) - 10;
        rect(x, y, 1.2f, 7 + (i % 3) * 3, RGBA(205, 220, 240, 85));
    }
    if (flash > 0) rect(0, 0, 400, 240, RGBA(255, 255, 255, (int)(flash * 70)));
}

static void quad_g(float x1, float y1, float x2, float y2, float x3, float y3, float x4, float y4,
                   u64 c1, u64 c2, u64 c3, u64 c4) {
    gsKit_prim_quad_gouraud(gs, SX(x1), SY(y1), SX(x2), SY(y2), SX(x3), SY(y3), SX(x4), SY(y4), 0, c1, c2, c3, c4);
}

/* farois: dois feixes paralelos seguindo a direcao do carro, poca de luz no asfalto e brilho no capo */
static void night_lights(const Pt *p) {
    float bx = 200 + steer * 14;
    int n = 14, m = 6, k, a = rain ? 100 : 80;
    float fx = p[n].x + px * p[n].w, fy = p[n].y, fw = p[n].w;
    u64 near = RGBA(255, 246, 205, a), far = RGBA(255, 246, 205, 0);
    for (k = -1; k <= 1; k += 2) {
        quad_g(bx + k * 30, 192, bx + k * 14, 192, fx + k * fw * .45f, fy, fx + k * fw * .10f, fy, near, near, far, far);
        glow(bx + k * 24, 190, 30, 14, 255, 246, 205, rain ? 80 : 65);
    }
    glow(p[m].x + px * p[m].w, p[m].y, p[m].w * .55f, (p[m - 1].y - p[m + 1].y) * 1.4f + 3, 255, 246, 205, 70);
    glow(bx, 178, 72, 22, 255, 246, 205, 35);
}

static void post_fx(void) {
    float v = speed / 11000;
    int a, i;
    if (v > 1.2f) v = 1.2f;
    a = 26 + (int)(v * 50);
    /* vinheta que fecha com a velocidade */
    gradq(0, 0, 80, 240, RGBA(0,0,0,a), RGBA(0,0,0,a), RGBA(0,0,0,0), RGBA(0,0,0,0));
    gradq(320, 0, 400, 240, RGBA(0,0,0,0), RGBA(0,0,0,0), RGBA(0,0,0,a), RGBA(0,0,0,a));
    gradq(0, 0, 400, 34, RGBA(0,0,0,a * 2 / 3), RGBA(0,0,0,0), RGBA(0,0,0,a * 2 / 3), RGBA(0,0,0,0));
    if (boost > 0) { /* nitro: bordas azuis */
        gradq(0, 0, 60, 240, RGBA(60,150,255,60), RGBA(60,150,255,60), RGBA(60,150,255,0), RGBA(60,150,255,0));
        gradq(340, 0, 400, 240, RGBA(60,150,255,0), RGBA(60,150,255,0), RGBA(60,150,255,60), RGBA(60,150,255,60));
    }
    /* linhas de velocidade saindo do ponto de fuga */
    if (v > .55f || boost > 0) {
        int n = (int)((v - .55f) * 24) + (boost > 0 ? 8 : 0);
        for (i = 0; i < n; i++) {
            float ang = i * 2.399f + (int)(anim * 18) * 1.7f;
            float cs = cosf(ang), sn = sinf(ang);
            float r0 = 95 + ((i * 53 + (int)(anim * 30) * 17) % 60), r1 = r0 + 70 + v * 40;
            float x0 = 200 + cs * r0, y0 = 125 + sn * r0 * .7f, x1 = 200 + cs * r1, y1 = 125 + sn * r1 * .7f;
            if (sn > .45f) continue; /* nao cobre o carro */
            tri_g(x0, y0, x1 - sn * 1.3f, y1 + cs * 1.3f, x1 + sn * 1.3f, y1 - cs * 1.3f,
                  RGBA(255,255,255,0), RGBA(255,255,255,70), RGBA(255,255,255,70));
        }
    }
    /* ofuscamento do sol e reflexos na lente */
    if (!NIGHT) {
        float sx = 250, sy = lvl ? 78 : 36;
        glow(sx, sy, 130, 105, 255, 235, 170, 60);
        glow(sx, sy, 55, 45, 255, 250, 220, 55);
        for (i = 0; i < 3; i++) {
            float t = .9f + i * .55f;
            glow(sx + (200 - sx) * t, sy + (120 - sy) * t, 6 + i * 4, 6 + i * 4,
                 i % 2 ? 160 : 255, i % 2 ? 255 : 200, i == 2 ? 255 : 120, 38);
        }
    }
}

/* ---- telas de titulo e opcoes (estilo Top Gear) ---- */
static void ctext(const char *t, float y, float size, u64 c) {
    int n = 0;
    const char *q;
    for (q = t; *q; q++)
        if (((unsigned char)*q & 0xC0) != 0x80) n++; /* conta letras, nao bytes UTF-8 */
    text(t, 200 - n * 2.1f * size + size * .6f, y, size, c);
}

static void star(float cx, float cy, float r, u64 c) {
    int i;
    for (i = 0; i < 5; i++) {
        float a0 = (i * 72 - 90) * .017453f, a1 = (i * 72 - 54) * .017453f, a2 = (i * 72 - 18) * .017453f;
        float xo = cx + cosf(a0) * r, yo = cy + sinf(a0) * r;
        float xi = cx + cosf(a1) * r * .45f, yi = cy + sinf(a1) * r * .45f;
        float xn = cx + cosf(a2) * r, yn = cy + sinf(a2) * r;
        tri(cx, cy, xo, yo, xi, yi, c);
        tri(cx, cy, xi, yi, xn, yn, c);
    }
}

static void draw_title(void) {
    int i;
    u64 orange = RGB(255,120,70), white = RGB(255,255,255);
    grad(0, 240, RGB(0,0,40), RGB(10,110,255));
    /* logo */
    for (i = 0; i < 4; i++) /* listras de velocidade */
        rect(24 + i * 6, 118 + i * 5, 352 - i * 12, 2, i % 2 ? RGB(255,200,60) : orange);
    ctext("TURBO", 28, 8, orange);
    ctext("ESTRADA", 76, 7, orange);
    star(322, 44, 17, RGB(40,20,90));
    star(360, 44, 17, RGB(40,20,90));
    star(322, 44, 14, RGB(255,215,50));
    star(360, 44, 14, RGB(255,215,50));
    if (((int)(anim * 2)) % 2) ctext("APERTE START", 156, 3, white);
    ctext("CORRIDA ARCADE PARA PS2", 200, 2, white);
    ctext("2026", 218, 2, white);
}

static void draw_options(void) {
    static const char *names[4] = { "LITORAL", "SERRA", "CIDADE", "CIDADE CHUVA" };
    static const char *skills[3] = { "FÁCIL", "NORMAL", "DIFÍCIL" };
    static const char *cars_n[4] = { "EQUILIBRADO", "VELOZ", "ADERENTE", "RESISTENTE" };
    static const char *cars_d[4] = { "BOM EM TUDO", "MAIS RÁPIDO, MENOS ADERÊNCIA",
                                     "MAIS ADERÊNCIA, MENOS VELOCIDADE", "RESISTE A BATIDAS E GASTA POUCO" };
    u64 blue = RGB(30,50,225), pill = RGB(70,90,255), gold = RGB(255,204,31), white = RGB(255,255,255);
    char buf[40];
    int i;
    /* escurece o cenario com linhas, como a foto de fundo do Top Gear */
    for (i = 0; i < 240; i += 2) rect(0, i, 400, 1.3f, RGB(0,0,25));
    rect(22, 6, 356, 228, RGB(0,0,25));
    rect(22, 6, 356, 3, blue); rect(22, 231, 356, 3, blue);
    rect(22, 6, 3, 228, blue); rect(375, 6, 3, 228, blue);
    ctext("OPÇÕES", 16, 4, gold);
    car_brake = 0; car_spray = 0; car_roll = car_pitch = car_bounce = car_yaw = car_spd = 0; car_spin = 0; car_id = 31;
    car(340, 44, 44, CAR_COL[car_sel], 0);
    for (i = 0; i < 5; i++) {
        float y = 52 + i * 30;
        if (i == 0) sprintf(buf, "PISTA: %s", names[lvl]);
        else if (i == 1) sprintf(buf, "NÍVEL: %s", skills[skill]);
        else if (i == 2) sprintf(buf, "CARRO: %s", cars_n[car_sel]);
        else if (i == 3) sprintf(buf, "CLIMA: %s", rain ? "CHUVA" : "SECO");
        else sprintf(buf, "JOGAR");
        if (i == sel) {
            rect(40, y - 5, 320, 26, pill);
            oval(40, y + 8, 10, 13, pill);
            oval(360, y + 8, 10, 13, pill);
        }
        text(buf, 52, y, 3.2f, i == sel ? white : gold);
        if (i == sel && i < 4) tri(342, y + 8, 351, y + 1, 351, y + 15, white);
    }
    ctext(cars_d[car_sel], 202, 1.8f, white);
    ctext("CIMA/BAIXO ESCOLHE   ESQ/DIR MUDA   X OK", 218, 1.5f, white);
}

static void draw(void) {
    static Pt p[DIST];
    u64 gA[4] = { RGB(232,200,120), RGB(47,143,58), RGB(48,48,74), RGB(30,32,50) };
    u64 gB[4] = { RGB(220,184,102), RGB(39,124,49), RGB(40,40,62), RGB(24,26,42) };
    u64 white = RGB(255,255,255), yellow = RGB(255,204,31);
    int base = (int)(pz / SEG), n, k;
    float pct = fmodf(pz, SEG) / SEG, dx = -road[base % LEN] * pct, ox = 0;
    char buf[40];

    if (state == TITLE) { draw_title(); return; }
    gsKit_set_primalpha(gs, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);
    gs->PrimAlphaEnable = GS_SETTING_ON;
    background();
    rect(0, 120, 400, 120, gA[lvl]);

    for (n = 0; n < DIST; n++) {
        float d = (n + 1 - pct) * SEG, s = 160 / (d + 120);
        p[n].x = 200 + (ox - px * 1000 * RW) * s;
        p[n].y = 120 + 630 * s;
        p[n].w = 1000 * RW * s;
        p[n].i = base + n;
        ox += dx * 22;
        dx += road[(base + n) % LEN] * .55f;
    }
    for (n = DIST - 2; n >= 0; n--) {
        Pt a = p[n], b = p[n + 1];
        int alt = (a.i / 3) % 2;
        unsigned hh = ((unsigned)a.i * 2654435761u) >> 24;
        rect(0, b.y, 400, a.y - b.y + 1, alt ? gA[lvl] : gB[lvl]);
        /* acostamento de cascalho, zebra, asfalto */
        quad(a.x, a.y + 1, a.w * 1.3f, b.x, b.y, b.w * 1.3f, alt ? tone(150,135,110) : tone(138,124,102));
        quad(a.x, a.y + 1, a.w * 1.14f, b.x, b.y, b.w * 1.14f, alt ? tone(230,30,30) : tone(240,240,240));
        quad(a.x, a.y + 1, a.w, b.x, b.y, b.w,
             alt ? tone(102,106,114) : tone(93,97,105));
        if (a.w > 6) {
            /* trilhas escuras dos pneus e remendos no asfalto */
            quad(a.x - a.w * .45f, a.y + 1, a.w * .16f, b.x - b.w * .45f, b.y, b.w * .16f, RGBA(0,0,0,24));
            quad(a.x + a.w * .45f, a.y + 1, a.w * .16f, b.x + b.w * .45f, b.y, b.w * .16f, RGBA(0,0,0,24));
            if (hh % 9 == 0)
                quad(a.x + a.w * ((int)(hh % 5) - 2) * .25f, a.y + 1, a.w * .3f,
                     b.x + b.w * ((int)(hh % 5) - 2) * .25f, b.y, b.w * .3f, RGBA(0,0,0,20));
            if (hh % 13 == 1)
                quad(a.x + a.w * ((int)(hh % 3) - 1) * .5f, a.y + 1, a.w * .12f,
                     b.x + b.w * ((int)(hh % 3) - 1) * .5f, b.y, b.w * .12f, RGBA(255,255,255,12));
            if (rain) {
                unsigned h2 = ((unsigned)(a.i / 6) * 2654435761u) >> 24;
                quad(a.x, a.y + 1, a.w * .55f, b.x, b.y, b.w * .55f, RGBA(200,215,235, alt ? 14 : 9)); /* reflexo do ceu */
                if (h2 % 7 == 0) {
                    float c = ((int)((h2 >> 3) % 3) - 1) * .5f;
                    quad(a.x + a.w * c, a.y + 1, a.w * .3f, b.x + b.w * c, b.y, b.w * .3f, RGBA(170,190,215,60));
                }
            }
            /* linhas laterais continuas */
            quad(a.x - a.w * .93f, a.y + 1, a.w * .018f, b.x - b.w * .93f, b.y, b.w * .018f, tone(235,235,235));
            quad(a.x + a.w * .93f, a.y + 1, a.w * .018f, b.x + b.w * .93f, b.y, b.w * .018f, tone(235,235,235));
        }
        if (a.w > 12 && hh % 3 == 0) { /* tufos e manchas no chao */
            float gx = a.w * (1.6f + (hh % 7) * .35f);
            rect(a.x - gx, a.y - a.w * .02f, a.w * .12f, a.w * .035f, RGBA(0,0,0,34));
            rect(a.x + gx * .9f, a.y - a.w * .02f, a.w * .1f, a.w * .03f, RGBA(255,255,255,18));
        }
        if (IN_PIT(a.i))
            quad(a.x - a.w * .7f, a.y + 1, a.w * .28f, b.x - b.w * .7f, b.y, b.w * .28f,
                 alt ? RGB(240,200,30) : RGB(40,90,220));
        if (alt) quad(a.x, a.y + 1, a.w * .025f, b.x, b.y, b.w * .025f, white);
        if (a.i % LEN == 1) {
            for (k = 0; k < 10; k++) {
                float u = -.9f + k * .2f;
                quad(a.x + a.w * u, a.y + 1, a.w * .1f, b.x + b.w * u, b.y, b.w * .1f,
                     (k + a.i) % 2 ? white : RGB(15,15,15));
            }
        }
        /* portico de largada */
        if (a.i % LEN == 8) {
            float w = a.w, top = a.y - w * 1.05f, sz = w * .032f;
            for (k = -1; k <= 1; k += 2) {
                rect(a.x + k * w * 1.25f - w * .05f, top, w * .1f, a.y - top, RGB(120,128,145));
                rect(a.x + k * w * 1.25f - w * .015f, top, w * .03f, a.y - top, RGB(200,205,215));
            }
            rect(a.x - w * 1.3f, top, w * 2.6f, w * .27f, RGB(25,30,55));
            rect(a.x - w * .7f, top + w * .03f, w * 1.4f, w * .21f, white);
            for (k = 0; k < 8; k++) {
                float q = w * .105f, off = (k % 4) < 2 ? 0 : q;
                float xx = (k < 4 ? -1.2f : .8f) * w + (k % 4) * q;
                rect(a.x + xx, top + w * .03f + off, q, q, white);
            }
            if (sz > .5f) text("LARGADA", a.x - sz * 13.5f, top + w * .135f - sz * 2.5f, sz, RGB(210,20,30));
        }
        if (a.i % 12 == 0)
            for (k = -1; k <= 1; k += 2) {
                float sway = 0;
                if (hit_time > 0 && a.i == hit_seg && k == hit_side)
                    sway = sinf(hit_time * 22) * hit_time * .18f;
                tree(a.x + a.w * 1.5f * k, a.y, a.w * .85f / RW, sway * a.w / RW);
            }
        for (k = 0; k < NCARS; k++) {
            float m = (cars[k].z - pz) / SEG + pct - 1;
            if (m >= n && m < n + 1) {
                float f = m - n, w = a.w + (b.w - a.w) * f;
                car_brake = fabsf(road[(int)(cars[k].z / SEG) % LEN]) > 1.1f;
                car_spray = raceTime > 1 ? 1.0f : 0;
                car_roll = 0; car_yaw = cars[k].yaw; car_pitch = 0; car_id = k + 1;
                car_bounce = 0; car_spin = fmodf(anim * cars[k].v / 520.0f, 6.2831853f); car_spd = cars[k].v;
                car(a.x + (b.x - a.x) * f + cars[k].x * w, a.y + (b.y - a.y) * f, w * .34f, cars[k].col, 0);
            }
        }
    }

    haze();
    if (state == MENU) {
        draw_options();
        return;
    }
    if (NIGHT || rain) night_lights(p);
    {
        float jolt = shake > 0 ? (((int)(raceTime * 30)) % 2 ? 3 : -3) : 0;
        float cx = 200 + steer * 14 + jolt;
        car_brake = (held_now & PAD_SQUARE) && speed > 800;
        car_spray = speed > 8000 ? 1.0f : speed / 8000;
        car_roll = c_roll; car_pitch = c_pitch; car_yaw = c_yaw; car_spin = c_spin_ph; car_spd = speed; car_id = 0;
        car_bounce = c_bounce;
        car(cx, 230 + fabsf(jolt) * .5f, 88, CAR_COL[car_sel], 0);
    }
    if (state == RACE) { post_fx(); if (rain) rain_fx(); }
    draw_hud();
    if (state == RACE && (count > 0 || raceTime < 1)) {
        int k, lit = count > 0 ? 3 - (int)count : 3;
        rect(160, 52, 80, 30, RGB(20,20,26));
        for (k = 0; k < 3; k++) {
            u64 c = count <= 0 ? RGB(40,255,80) : k < lit ? RGB(255,40,30) : RGB(70,20,20);
            rect(167 + k * 24, 58, 18, 18, c);
            rect(170 + k * 24, 55, 12, 24, c);
        }
        if (count <= 0) text("VAI", 178, 90, 4, yellow);
    }
    if (paused) {
        rect(0, 0, 400, 240, RGBA(0,0,0,70));
        rect(108, 70, 184, 100, RGB(18,20,45));
        rect(108, 70, 184, 3, yellow);
        rect(108, 167, 184, 3, yellow);
        ctext("PAUSA", 82, 4, yellow);
        ctext("START: CONTINUAR", 122, 2, white);
        ctext("TRIÂNGULO: SAIR", 142, 2, white);
    }
    if (state == END) {
        rect(108, 58, 184, 108, RGB(18,20,45));
        rect(108, 58, 184, 3, yellow);
        rect(108, 163, 184, 3, yellow);
        sprintf(buf, "%d LUGAR", place);
        text(buf, 144, 70, 4, yellow);
        text(place <= 3 ? "CLASSIFICADO" : "TENTE DE NOVO", 148, 110, 2, white);
        text("APERTE START", 152, 140, 2, white);
    }
}

/* ---- som: tudo sintetizado por codigo e enviado ao audsrv ---- */
#define AR 22050
static int audio_ok;
static float e_ph, e_lp, n_lp, n_lp2, w_ph, b_ph;

static void audio_frame(float dt, u32 held) {
    short buf[1100];
    int n, i, base, gear, run = state == RACE && !paused;
    float rpm, f, eng, skidv, sandv;
    if (!audio_ok) return;
    base = (int)(AR * dt + .5f);
    n = base + (AR / 30 - audsrv_queued() / 2) / 6;   /* tenta manter uns 2 quadros na fila */
    if (n < base / 2) n = base / 2;
    if (n > base * 2) n = base * 2;
    if (n > 1000) n = 1000;
    if (n * 2 > audsrv_available()) n = audsrv_available() / 2;
    if (n <= 0) return;

    gear = gear_of(speed);
    rpm = gear == 5 ? (speed - 8800) / 2600.0f : (speed - (gear - 1) * 2200) / 2200.0f;
    if (rpm < 0) rpm = 0;
    if (rpm > 1) rpm = 1;
    f = (34 + 85 * rpm + 14 * (gear - 1)) * (boost > 0 ? 1.08f : 1.0f);
    eng = !run ? 0 : count > 0 ? .10f : .14f + ((held & PAD_CROSS) ? .12f : 0) - .05f * dmg;
    skidv = 0; sandv = 0;
    if (run && count <= 0) {
        if (slide > .1f) skidv = .15f + slide * .6f;
        if (fabsf(drift) > .3f && speed > 2000) skidv = fmaxf(skidv, fminf(fabsf(drift) * .3f, .5f));
        if (fabsf(px) >= 1.79f) skidv = fmaxf(skidv, .5f);
        if (fabsf(px) > 1.05f && speed > 500) sandv = .25f * fminf(1.0f, speed / 6000);
    }
    for (i = 0; i < n; i++) {
        float nz = frand(), hp, sm = 0;
        e_ph += f / AR; if (e_ph >= 1) e_ph -= 1;
        e_lp += ((e_ph * 2 - 1) - e_lp) * .30f;
        n_lp += (nz - n_lp) * .35f;  hp = nz - n_lp;      /* ruido agudo */
        n_lp2 += (nz - n_lp2) * .06f;                      /* ruido grave */
        sm += eng * (e_lp * .8f + sinf(6.2832f * e_ph) * .5f + sinf(12.566f * e_ph) * .25f + nz * .05f);
        sm += skidv * hp * .6f + sandv * n_lp2 * 3;
        if (snd_crash > .001f) { sm += snd_crash * (nz * .45f + n_lp2 * 2.5f); snd_crash *= .9998f; }
        if (snd_pop > .001f)   { sm += snd_pop * nz * .3f; snd_pop *= .995f; }
        if (snd_nitro > .001f) { sm += snd_nitro * hp * .9f; snd_nitro *= .99992f; }
        if (snd_thunder > .001f) { sm += snd_thunder * n_lp2 * 3; snd_thunder *= .99995f; }
        if (run && boost > 0) { w_ph += 640.0f / AR; if (w_ph >= 1) w_ph -= 1; sm += .07f * sinf(6.2832f * w_ph) + .06f * hp; }
        if (run && rain) sm += .05f * n_lp2 * 3;
        if (snd_beep > 0) { b_ph += snd_beep_f / AR; if (b_ph >= 1) b_ph -= 1; sm += .22f * sinf(6.2832f * b_ph); }
        sm *= .6f;
        if (sm > 1) sm = 1;
        if (sm < -1) sm = -1;
        buf[i] = (short)(sm * 30000);
    }
    if (snd_beep > 0) snd_beep -= dt;
    audsrv_play_audio((char *)buf, n * 2);
}

int main(void) {
    struct padButtonStatus btn;
    u32 held = 0, old = 0;
    int analog = 0;

    SifInitRpc(0);
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    sbv_patch_enable_lmb();
    SifLoadModule("rom0:LIBSD", 0, NULL);
    {   /* audsrv embutido no ELF; se algo falhar, o jogo roda sem som */
        int mres = 0, id = SifExecModuleBuffer(audsrv_irx, size_audsrv_irx, 0, NULL, &mres);
        if (id >= 0 && mres != 1 && audsrv_init() == 0) {
            audsrv_fmt_t fmt;
            fmt.freq = AR; fmt.bits = 16; fmt.channels = 1;
            if (audsrv_set_format(&fmt) == 0) { audsrv_set_volume(MAX_VOLUME); audio_ok = 1; }
        }
    }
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
    new_race();
    state = TITLE;

    while (1) {
        int st = padGetState(0, 0);
        held = 0;
        stick = 0;
        if (st == PAD_STATE_STABLE && !analog) {
            padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
            analog = 1;
        }
        if ((st == PAD_STATE_STABLE || st == PAD_STATE_FINDCTP1) && padRead(0, 0, &btn))
        {
            held = 0xffff ^ btn.btns;
            if ((btn.mode >> 4) == 7) {
                float v = (btn.ljoy_h - 128) / 127.0f;
                if (fabsf(v) > .25f) stick = v > 1 ? 1 : v < -1 ? -1 : v;
            }
        }
        held_now = held;
        {
            float dt = 1.0f / (gs->Mode == GS_MODE_PAL ? 50 : 60);
            update(dt, held, held & ~old);
            audio_frame(dt, held);
        }
        old = held;
        if (!paused) anim += 1.0f / 60;
        if (!paused) bgx += road[(int)(pz / SEG) % LEN] * speed / 10000 * .8f;
        draw();
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
