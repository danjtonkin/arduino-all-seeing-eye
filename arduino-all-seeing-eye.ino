// ============================================================
// All-Seeing Eye: a fiery eye with a slit pupil, for a
// round GC9A01 display on an ESP32-C3 Super Mini (same hardware
// and wiring as clock, statusled and arduino-space-display).
//
// The show runs in a loop:
//   DARK     nothing at all
//   KINDLE   a thin ember line appears and flickers
//   OPEN     the lids snap open and the fire catches
//   BLAZE    the eye in full flame, slit pupil, burning iris
//   LOOK     it looks to one side, sweeps to the other, comes back
//   DIE      the fire gutters, the lids sink, the last ember fades
//
// Nothing is stored as a picture. Every frame is worked out pixel
// by pixel from a few small tables built at startup. There is no
// WiFi and nothing to configure: plug it in and it runs.
// ============================================================
#pragma GCC optimize ("O2")     // the per-pixel loop wants speed more than small code
#include <Arduino.h>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

// ============================================================
// Settings
// ============================================================
// How long each part of the show lasts, in milliseconds
const uint32_t DARK_MS   = 1500;
const uint32_t KINDLE_MS = 3000;
const uint32_t OPEN_MS   = 2200;
const uint32_t BLAZE_MS  = 5000;
const uint32_t TURN_MS   = 600;     // centre to one side, and back again at the end
const uint32_t HOLD_MS   = 1600;    // how long it stares each way
const uint32_t SWEEP_MS  = 900;     // one side across to the other
const uint32_t SETTLE_MS = 1500;    // looking straight ahead again before it dies
const uint32_t DIE_MS    = 5000;

// The look
const float LOOK_PIXELS     = 30.0f;   // how far the pupil travels to each side
const bool  LOOK_LEFT_FIRST = true;
const float EYE_HALF_W      = 94.0f;   // size of the eye, pixels
const float EYE_HALF_H      = 40.0f;
const float PUPIL_HALF_H    = 33.0f;
const float PUPIL_SLIT      = 6.0f;    // pupil half-width in full flame
const float PUPIL_WIDE      = 15.0f;   // pupil half-width when the fire is low
const float FLAME_REACH     = 46.0f;   // how far the flames lick out from the lids

// Set to false if the picture looks like a photo negative (white
// background, dark eye). Some GC9A01 panels are wired one way, some the other.
const bool INVERT_COLORS = true;
// Set to true if the fire looks blue instead of red.
const bool SWAP_RED_BLUE = false;

// Pressing the BOOT button starts the show again from the dark
const int BUTTON_PIN = 9;

// ============================================================
// Display configuration (same wiring as clock / statusled)
// ============================================================
class LGFX : public lgfx::LGFX_Device
{
    lgfx::Panel_GC9A01 _panel_instance;
    lgfx::Bus_SPI _bus_instance;

public:
    LGFX(void)
    {
        {
            auto cfg = _bus_instance.config();
            cfg.spi_host = SPI2_HOST;
            cfg.spi_mode = 0;
            cfg.freq_write = 40000000;
            cfg.freq_read  = 16000000;
            cfg.spi_3wire = false;
            cfg.use_lock = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;
            cfg.pin_sclk = 4;
            cfg.pin_mosi = 6;
            cfg.pin_miso = -1;
            cfg.pin_dc   = 3;
            _bus_instance.config(cfg);
            _panel_instance.setBus(&_bus_instance);
        }
        {
            auto cfg = _panel_instance.config();
            cfg.pin_cs   = 7;
            cfg.pin_rst  = 2;
            cfg.pin_busy = -1;
            cfg.panel_width  = 240;
            cfg.panel_height = 240;
            cfg.memory_width  = 240;
            cfg.memory_height = 240;
            cfg.offset_x = 0;
            cfg.offset_y = 0;
            cfg.offset_rotation = 0;
            cfg.dummy_read_pixel = 8;
            cfg.dummy_read_bits = 1;
            cfg.readable = false;
            cfg.invert = INVERT_COLORS;
            cfg.rgb_order = SWAP_RED_BLUE;
            cfg.dlen_16bit = false;
            cfg.bus_shared = false;
            _panel_instance.config(cfg);
        }
        setPanel(&_panel_instance);
    }
};

LGFX display;

// Each frame is drawn in two halves ("bands"): top half drawn and sent to
// the screen, then the bottom half. That halves the frame buffer, which
// leaves room for the lookup tables. bandY is the screen row where the
// band being drawn starts.
const int W = 240;
const int BAND_H = 120;
uint16_t frameMemory[W * BAND_H];
uint16_t* const fbuf = frameMemory;   // raw pixels (byte-swapped RGB565)
int bandY = 0;

// ============================================================
// Types (kept up here so Arduino's auto-prototypes can see them)
// ============================================================
enum Phase { PH_DARK, PH_KINDLE, PH_OPEN, PH_BLAZE, PH_LOOK, PH_DIE };
const char* const PHASE_NAMES[] = { "dark", "kindle", "open", "blaze", "look", "die" };

// Everything about the eye at one moment
struct EyeState
{
    Phase phase;
    float energy;    // brightness of the fire: 0 = out, 1 = full
    float open;      // how far the lids are open, 0..1
    float wide;      // width of the eye, 0..1 (the ember line grows sideways)
    float reach;     // flame length, pixels
    float gaze;      // pupil offset, pixels (negative = left)
    float pupil;     // pupil half-width, pixels
};

// ============================================================
// Lookup tables, filled in once at startup. The ESP32-C3 has no
// floating-point hardware, so the pixel loop only uses integers
// and these tables.
// ============================================================
const int LID_N = 128;                 // lid table: one quarter of the eye
const int POL_W = 160, POL_H = 120;    // angle/distance tables: one quarter of the screen
const int TEX_W = 512, TEX_H = 64;     // flame noise

int8_t   lidTab[LID_N * LID_N];        // distance outside the lids, in half pixels (negative = inside)
uint8_t  angTab[POL_W * POL_H];        // angle inside one quarter turn, 0..255
uint8_t  radTab[POL_W * POL_H];        // distance from the middle, pixels
uint8_t  tex[TEX_W * TEX_H];           // flame noise, wraps round both ways
uint16_t palette[256];                 // heat -> colour (byte-swapped RGB565)
int16_t  heatBase[128];                // rebuilt every frame: how flames cool with distance
int16_t  irisBase[256];
int16_t  rimTab[128];
uint8_t  edgeFade[256];

static inline uint32_t hash8(uint32_t x, uint32_t y, uint32_t o)
{
    uint32_t h = x * 374761393u + y * 668265263u + o * 1274126177u;
    h ^= h >> 13;
    h *= 1274126177u;
    h ^= h >> 16;
    return h & 255;
}

// One texel of the flame noise before it is stretched to 0..255: four
// layers of smooth random blobs, each twice as fine as the last.
uint32_t noiseSum(int u, int v)
{
    uint32_t sum = 0;
    for (int o = 0; o < 4; o++)
    {
        int sw = 5 - o, sh = 4 - o;                    // cells of 32x16, 16x8, 8x4, 4x2
        int nx = TEX_W >> sw, ny = TEX_H >> sh;
        int xi = u >> sw, yi = v >> sh;
        int xf = ((u & ((1 << sw) - 1)) << 8) >> sw;
        int yf = ((v & ((1 << sh) - 1)) << 8) >> sh;
        xf = (xf * xf * (768 - 2 * xf)) >> 16;
        yf = (yf * yf * (768 - 2 * yf)) >> 16;
        int x1 = (xi + 1) % nx, y1 = (yi + 1) % ny;
        int a = hash8(xi, yi, o), b = hash8(x1, yi, o);
        int c = hash8(xi, y1, o), d = hash8(x1, y1, o);
        int top = a * 256 + (b - a) * xf;
        int bot = c * 256 + (d - c) * xf;
        int val = (top * 256 + (bot - top) * yf) >> 16;     // 0..255
        sum += (uint32_t)val << (3 - o);
    }
    return sum;
}

void initTables()
{
    // Lids: the eye is the overlap of two big circles, which gives an
    // oval with a point at each end.
    const float R = (EYE_HALF_W * EYE_HALF_W + EYE_HALF_H * EYE_HALF_H) / (2.0f * EYE_HALF_H);
    const float c = R - EYE_HALF_H;
    for (int y = 0; y < LID_N; y++)
    {
        for (int x = 0; x < LID_N; x++)
        {
            float fx = x + 0.5f, fy = y + 0.5f;
            long d = lroundf((sqrtf(fx * fx + (fy + c) * (fy + c)) - R) * 2.0f);
            if (d > 127) d = 127;
            if (d < -127) d = -127;
            lidTab[y * LID_N + x] = (int8_t)d;
        }
    }

    for (int y = 0; y < POL_H; y++)
    {
        for (int x = 0; x < POL_W; x++)
        {
            float fx = x + 0.5f, fy = y + 0.5f;
            int a = (int)(atan2f(fy, fx) * (256.0f / HALF_PI));
            angTab[y * POL_W + x] = a > 255 ? 255 : a;
            long r = lroundf(sqrtf(fx * fx + fy * fy));
            radTab[y * POL_W + x] = r > 255 ? 255 : r;
        }
    }

    // Flame noise, stretched to use the full 0..255 range. Two passes
    // (find the range, then fill) so no temporary buffer is needed.
    uint32_t lo = 0xFFFFFFFF, hi = 0;
    for (int v = 0; v < TEX_H; v++)
    {
        for (int u = 0; u < TEX_W; u++)
        {
            uint32_t s = noiseSum(u, v);
            if (s < lo) lo = s;
            if (s > hi) hi = s;
        }
    }
    for (int v = 0; v < TEX_H; v++)
        for (int u = 0; u < TEX_W; u++)
            tex[v * TEX_W + u] = (uint8_t)((noiseSum(u, v) - lo) * 255 / (hi - lo));

    // Heat -> colour: black, deep red, orange, yellow, nearly white
    static const uint8_t stops[7][4] = {
        {   0,   0,   0,   0 }, {  40,  70,   0,   0 }, {  90, 190,  20,   0 }, { 140, 255,  80,   0 },
        { 185, 255, 150,  10 }, { 225, 255, 220,  70 }, { 255, 255, 250, 190 },
    };
    for (int i = 0; i < 256; i++)
    {
        int k = 0;
        while (k < 5 && i > stops[k + 1][0]) k++;
        const uint8_t* s0 = stops[k];
        const uint8_t* s1 = stops[k + 1];
        float f = (float)(i - s0[0]) / (s1[0] - s0[0]);
        uint32_t r = lroundf(s0[1] + (s1[1] - s0[1]) * f);
        uint32_t g = lroundf(s0[2] + (s1[2] - s0[2]) * f);
        uint32_t b = lroundf(s0[3] + (s1[3] - s0[3]) * f);
        uint32_t col = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
        palette[i] = (uint16_t)((col >> 8) | (col << 8));
    }

    for (int i = 0; i < 256; i++)
    {
        // the iris is hottest round the pupil and cools toward the corners
        float v = 236 - i * 0.95f;
        irisBase[i] = v < 120 ? 120 : lroundf(v);
        // flames fade out just before the edge of the round screen
        edgeFade[i] = i <= 106 ? 255 : i >= 120 ? 0 : lroundf(255.0f * (120 - i) / 14);
    }
    for (int i = 0; i < 128; i++)
    {
        // a bright line just inside each lid (i is the depth in half pixels)
        int v = 70 - i * 9;
        rimTab[i] = v > 0 ? v : 0;
    }
}

// ============================================================
// The show: what the eye is doing at time t
// ============================================================
static inline float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

static inline float smooth(float t)
{
    t = clamp01(t);
    return t * t * (3 - 2 * t);
}

static inline float mix(float a, float b, float t) { return a + (b - a) * t; }

const uint32_t LOOK_MS = TURN_MS + HOLD_MS + SWEEP_MS + HOLD_MS + TURN_MS + SETTLE_MS;
const uint32_t SHOW_MS = DARK_MS + KINDLE_MS + OPEN_MS + BLAZE_MS + LOOK_MS + DIE_MS;

// t  = milliseconds since this run of the show began
// ms = milliseconds since the first run began (keeps the flicker from repeating)
EyeState eyeAt(uint32_t t, uint32_t ms)
{
    EyeState e = { PH_DARK, 0, 0.03f, 1, 4, 0, PUPIL_WIDE };
    // slow and fast flicker, 0..1, read out of the noise texture
    float slow = tex[(ms >> 5) & 511] / 255.0f;
    float fast = tex[TEX_W * 9 + ((ms >> 2) & 511)] / 255.0f;

    if (t < DARK_MS) return e;
    t -= DARK_MS;

    if (t < KINDLE_MS)
    {
        // a thin ember line that grows and flickers
        float k = (float)t / KINDLE_MS;
        e.phase = PH_KINDLE;
        e.energy = (0.22f + 0.55f * k * k) * (0.55f + 0.45f * fast);
        e.open = 0.035f + 0.035f * k;
        e.wide = 0.12f + 0.88f * smooth(k * 1.15f);
        e.reach = 3 + 5 * k;
        return e;
    }
    t -= KINDLE_MS;

    if (t < OPEN_MS)
    {
        // the lids snap open and the fire catches, with a flash on the way
        float k = (float)t / OPEN_MS;
        float s = smooth(k * 1.6f);
        e.phase = PH_OPEN;
        e.open = mix(0.07f, 1.0f, s) + 0.06f * sinf(clamp01(k * 1.6f) * PI);
        e.energy = mix(0.60f, 1.0f, s) + 0.30f * sinf(clamp01(k * 1.25f) * PI);
        e.reach = mix(8, FLAME_REACH * 0.8f, smooth(k));
        e.pupil = mix(PUPIL_WIDE, PUPIL_SLIT, smooth((k - 0.25f) * 1.6f));
        return e;
    }
    t -= OPEN_MS;

    // from here on the eye is fully alight
    e.open = 1.0f;
    e.energy = 1.0f + 0.07f * (slow - 0.5f);
    e.reach = FLAME_REACH * (0.92f + 0.16f * slow);
    e.pupil = PUPIL_SLIT + 0.8f * sinf(ms * 0.0021f);

    if (t < BLAZE_MS)
    {
        e.phase = PH_BLAZE;
        e.reach *= mix(0.8f, 1.0f, smooth(t / 1500.0f));
        return e;
    }
    t -= BLAZE_MS;

    if (t < LOOK_MS)
    {
        // g runs 0 -> 1 (first side) -> -1 (other side) -> 0
        float g;
        e.phase = PH_LOOK;
        if (t < TURN_MS) g = smooth((float)t / TURN_MS);
        else if ((t -= TURN_MS) < HOLD_MS) g = 1;
        else if ((t -= HOLD_MS) < SWEEP_MS) g = 1 - 2 * smooth((float)t / SWEEP_MS);
        else if ((t -= SWEEP_MS) < HOLD_MS) g = -1;
        else if ((t -= HOLD_MS) < TURN_MS) g = -1 + smooth((float)t / TURN_MS);
        else g = 0;
        e.gaze = (LOOK_LEFT_FIRST ? -g : g) * LOOK_PIXELS;
        return e;
    }
    t -= LOOK_MS;

    // dying: the fire gutters, the lids sink, the last ember fades
    float k = clamp01((float)t / DIE_MS);
    float gutter = 1 - k * 0.75f * (1 - fast) * (1 - fast);
    e.phase = PH_DIE;
    e.energy = powf(1 - k, 1.4f) * gutter * 1.05f;
    e.reach = mix(FLAME_REACH, 3, smooth(k * 1.3f));
    e.open = mix(1.0f, 0.04f, smooth((k - 0.25f) / 0.6f));
    e.wide = mix(1.0f, 0.25f, smooth((k - 0.7f) / 0.3f));
    e.pupil = mix(PUPIL_SLIT, PUPIL_WIDE, smooth(k * 2.5f));
    return e;
}

// ============================================================
// Drawing one band of the eye
// ============================================================
static inline int isqrt(int v)
{
    int r = 0;
    for (int bit = 1 << 14; bit; bit >>= 2)
    {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
    }
    return r;
}

// Every pixel gets a "heat" from 0 to 255, which the palette turns into
// a colour. Outside the lids the heat falls away with distance and is
// broken up by noise that slides outward: flames. Inside, the heat is
// highest round the pupil, with noise stretched into streaks: the iris.
void renderBand(const EyeState& e, uint32_t ms)
{
    const int AMP = 190;          // how ragged the flames are
    const int IRIS_AMP = 120;     // how strong the streaks in the iris are

    int energy = (int)(e.energy * 256);                // 256 = full
    int invX = (int)(256 / e.wide);
    int invY = (int)(256 / e.open);
    int gazeH = (int)lroundf(e.gaze * 2);              // half pixels
    // no pupil while the eye is only a slit
    int pupilH = e.open < 0.12f ? 0 : (int)(PUPIL_HALF_H * e.open);   // rows
    int pupilW = (int)(e.pupil * 16);                  // 1/16 pixel
    int reach2 = (int)(e.reach * 2);
    if (reach2 < 1) reach2 = 1;

    if (bandY == 0)
        for (int i = 0; i < 128; i++) heatBase[i] = 215 - i * 215 / reach2;

    // How the noise slides: outward through the flames (two layers at
    // different speeds, one slowly turning) and outward along the iris.
    uint32_t flowA = ms / 40, flowB = ms / 23, turnB = ms / 90, flowI = ms / 45;

    for (int y = bandY; y < bandY + BAND_H; y++)
    {
        uint16_t* out = &fbuf[(y - bandY) * W];
        int dyh = 2 * y - 239;                         // half pixels from the middle
        int ady = dyh < 0 ? -dyh : dyh;
        int h2 = 57600 - dyh * dyh;
        int hw = h2 > 0 ? isqrt(h2) >> 1 : 0;
        int xa = 120 - hw, xb = 119 + hw;              // the part of this row on the round screen
        for (int x = 0; x < xa; x++) out[x] = 0;
        for (int x = xb + 1; x < W; x++) out[x] = 0;

        int ly = (ady * invY) >> 9;
        if (ly > LID_N - 1) ly = LID_N - 1;
        const int8_t* lidRow = &lidTab[ly * LID_N];
        int polRow = (ady >> 1) * POL_W;

        // pupil half-width on this row, in 1/16 pixel (a slit with pointed ends)
        int pw = -100000;
        int rows = ady >> 1;
        if (rows < pupilH)
            pw = pupilW * (pupilH * pupilH - rows * rows) / (pupilH * pupilH);

        for (int x = xa; x <= xb; x++)
        {
            int dxh = 2 * x - 239;
            int adx = dxh < 0 ? -dxh : dxh;
            int lx = (adx * invX) >> 9;
            if (lx > LID_N - 1) lx = LID_N - 1;
            int d = lidRow[lx];
            int heat;

            if (d > 0)
            {
                // outside the lids: flames
                int hb = heatBase[d];
                if (hb <= -AMP) { out[x] = 0; continue; }
                int p = polRow + (adx >> 1);
                int a = angTab[p];
                if (dxh < 0) a = dyh < 0 ? 512 + a : 511 - a;
                else         a = dyh < 0 ? 1023 - a : a;
                int n = tex[(((d >> 2) - flowA) & 63) * TEX_W + (a & 511)]
                      + tex[(((d >> 1) - flowB) & 63) * TEX_W + (((a >> 1) + turnB) & 511)];
                heat = hb + (((n - 255) * AMP) >> 8);
                if (heat <= 0) { out[x] = 0; continue; }
                heat = (heat * edgeFade[radTab[p]]) >> 8;
            }
            else
            {
                // inside: the iris, with streaks running out from the pupil
                int gxh = dxh - gazeH;
                int agx = gxh < 0 ? -gxh : gxh;
                int p = polRow + (agx >> 1);
                int a = angTab[p];
                if (gxh < 0) a = dyh < 0 ? 512 + a : 511 - a;
                else         a = dyh < 0 ? 1023 - a : a;
                int r = radTab[p];
                int n = tex[(((r >> 1) - flowI) & 63) * TEX_W + (a & 511)];
                heat = irisBase[r] + (((n - 128) * IRIS_AMP) >> 7) + rimTab[-d];

                int edge = agx * 8 - pw;               // 1/16 pixel outside the slit
                if (edge < 16)
                {
                    if (edge <= -16) { out[x] = 0; continue; }
                    if (heat > 255) heat = 255;
                    heat = (heat * (edge + 16)) >> 5;  // soft edge, 2 pixels wide
                }
                else if (edge < 112) heat += (112 - edge) >> 1;   // white-hot rim round the slit
                if (heat <= 0) { out[x] = 0; continue; }
            }

            if (heat > 255) heat = 255;
            heat = (heat * energy) >> 8;
            if (heat > 255) heat = 255;
            out[x] = palette[heat];
        }
    }
}

// Sends the band to the screen. Only the pixels inside the round
// screen are sent.
void pushBand()
{
    display.startWrite();
    for (int y = bandY; y < bandY + BAND_H; y++)
    {
        int dyh = 2 * y - 239;
        int h2 = 57600 - dyh * dyh;
        if (h2 <= 0) continue;
        int hw = isqrt(h2) >> 1;
        int x0 = 120 - hw, x1 = 119 + hw;
        display.pushImage(x0, y, x1 - x0 + 1, 1, (const lgfx::swap565_t*)&fbuf[(y - bandY) * W + x0]);
    }
    display.endWrite();
}

// ============================================================
// Serial test commands (see tools/screenshot.ps1)
//   s            send a screenshot
//   r            restart the show
//   h            hold / release (freezes the show where it is)
//   T<ms>        jump to this many milliseconds into the show
//   i            print where the show is and how fast it is drawing
//   v            flip colour inversion
// ============================================================
uint32_t showStart = 0;      // millis() when the first run of the show began
bool     held = false;
uint32_t heldAt = 0;         // show time while held
bool     shotPending = false;
bool     inverted = INVERT_COLORS;
uint32_t frameCount = 0, frameTimeSum = 0, pushTimeSum = 0;

uint32_t showTime() { return held ? heldAt : millis() - showStart; }

void jumpTo(uint32_t t)
{
    showStart = millis() - t;
    heldAt = t;
}

// Sends the band that was just drawn, as hex
void sendBand()
{
    static const char hex[] = "0123456789abcdef";
    static char line[W * 4 + 2];
    for (int y = 0; y < BAND_H; y++)
    {
        char* p = line;
        for (int x = 0; x < W; x++)
        {
            uint16_t v = fbuf[y * W + x];
            uint16_t c = (v >> 8) | (v << 8);
            *p++ = hex[c >> 12]; *p++ = hex[(c >> 8) & 15]; *p++ = hex[(c >> 4) & 15]; *p++ = hex[c & 15];
        }
        *p++ = '\n';
        Serial.write((const uint8_t*)line, p - line);
    }
}

void printInfo()
{
    uint32_t ms = showTime();
    EyeState e = eyeAt(ms % SHOW_MS, ms);
    Serial.printf("INFO show %lu of %lu ms, %s%s\n", (unsigned long)(ms % SHOW_MS), (unsigned long)SHOW_MS,
                  PHASE_NAMES[e.phase], held ? " (held)" : "");
    Serial.printf("INFO energy %.2f open %.2f wide %.2f reach %.1f gaze %.1f pupil %.1f\n",
                  e.energy, e.open, e.wide, e.reach, e.gaze, e.pupil);
    Serial.printf("INFO avg frame %lu ms (of which screen push %lu ms)\n",
                  (unsigned long)(frameCount ? frameTimeSum / frameCount : 0),
                  (unsigned long)(frameCount ? pushTimeSum / frameCount : 0));
    Serial.printf("INFO free heap %u, min free %u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
}

void handleSerial()
{
    while (Serial.available())
    {
        int ch = Serial.read();
        if (ch == 's') shotPending = true;
        else if (ch == 'r') jumpTo(0);
        else if (ch == 'i') printInfo();
        else if (ch == 'h')
        {
            if (held) { held = false; jumpTo(heldAt); }
            else { heldAt = showTime(); held = true; }
            Serial.printf("%s at %lu ms\n", held ? "held" : "released", (unsigned long)heldAt);
        }
        else if (ch == 'T')
        {
            long t = Serial.parseInt();
            jumpTo(t < 0 ? 0 : (uint32_t)t);
            Serial.printf("show time now %ld ms\n", t);
        }
        else if (ch == 'v')
        {
            inverted = !inverted;
            display.invertDisplay(inverted);
            Serial.printf("inversion %s\n", inverted ? "on" : "off");
        }
    }
}

// ============================================================
// Setup / loop
// ============================================================
void setup()
{
    Serial.begin(115200);
    delay(300);
    Serial.println("\n=== All-Seeing Eye ===");

    pinMode(BUTTON_PIN, INPUT_PULLUP);

    display.init();
    display.setRotation(0);
    display.fillScreen(0);

    uint32_t t0 = millis();
    initTables();
    Serial.printf("Tables built in %lu ms, free heap %u\n", (unsigned long)(millis() - t0), (unsigned)ESP.getFreeHeap());

    showStart = millis();
}

void loop()
{
    handleSerial();

    // BOOT button: start again from the dark
    static bool wasDown = false;
    bool down = digitalRead(BUTTON_PIN) == LOW;
    if (down && !wasDown) { held = false; jumpTo(0); }
    wasDown = down;

    uint32_t frameStart = millis();
    uint32_t ms = showTime();
    EyeState e = eyeAt(ms % SHOW_MS, ms);

    bool shot = shotPending;
    shotPending = false;
    if (shot) Serial.println("SHOT 240 240");

    for (bandY = 0; bandY < W; bandY += BAND_H)
    {
        renderBand(e, ms);
        uint32_t p0 = millis();
        pushBand();
        pushTimeSum += millis() - p0;
        if (shot) sendBand();
    }
    bandY = 0;
    if (shot) Serial.println("END");

    frameTimeSum += millis() - frameStart;
    frameCount++;
    if (frameCount >= 100) { frameCount = 0; frameTimeSum = 0; pushTimeSum = 0; }

    delay(2);
}
