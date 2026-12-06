// Renders the eye on a PC, without a board, so the look and the timing
// can be tuned quickly. It is a line-for-line copy of the integer maths
// in arduino-all-seeing-eye.ino: if you change one, change the other.
//
//   node tools/preview.js                       contact sheet of the whole show
//   node tools/preview.js sheet out.png 16      ... with 16 frames
//   node tools/preview.js frame 9000 out.png    one frame, 9 s into the show
const fs = require('fs');
const path = require('path');
const { encodePNG } = require('./png');

// ---------------- settings (same names as the sketch) ----------------
const DARK_MS = 1500, KINDLE_MS = 3000, OPEN_MS = 2200, BLAZE_MS = 5000;
const TURN_MS = 600, HOLD_MS = 1600, SWEEP_MS = 900, SETTLE_MS = 1500;
const DIE_MS = 5000;
const LOOK_PIXELS = 30;
const LOOK_LEFT_FIRST = true;

const EYE_HALF_W = 94, EYE_HALF_H = 40;
const PUPIL_HALF_H = 33;
const PUPIL_SLIT = 6.0, PUPIL_WIDE = 15.0;
const FLAME_REACH = 46.0;

// ---------------- tables ----------------
const W = 240, BAND_H = 120;
const LID_N = 128;
const POL_W = 160, POL_H = 120;
const TEX_W = 512, TEX_H = 64;

const lidTab = new Int8Array(LID_N * LID_N);        // distance outside the lids, in half pixels
const angTab = new Uint8Array(POL_W * POL_H);       // angle inside one quadrant, 0..255
const radTab = new Uint8Array(POL_W * POL_H);       // distance from the middle, pixels
const tex = new Uint8Array(TEX_W * TEX_H);          // flame noise, wraps both ways
const palette = new Uint16Array(256);               // heat -> RGB565
const heatBase = new Int16Array(128);
const irisBase = new Int16Array(256);
const rimTab = new Int16Array(128);
const edgeFade = new Uint8Array(256);
const fbuf = new Uint16Array(W * BAND_H);
let bandY = 0;

function hash8(x, y, o)
{
    let h = (Math.imul(x, 374761393) + Math.imul(y, 668265263) + Math.imul(o, 1274126177)) >>> 0;
    h = (h ^ (h >>> 13)) >>> 0;
    h = Math.imul(h, 1274126177) >>> 0;
    h = (h ^ (h >>> 16)) >>> 0;
    return h & 255;
}

function initTables()
{
    // Lids: the eye is the overlap of two big circles (a pointed oval)
    const R = (EYE_HALF_W * EYE_HALF_W + EYE_HALF_H * EYE_HALF_H) / (2.0 * EYE_HALF_H);
    const c = R - EYE_HALF_H;
    for (let y = 0; y < LID_N; y++)
        for (let x = 0; x < LID_N; x++)
        {
            const fx = x + 0.5, fy = y + 0.5;
            let d = Math.round((Math.sqrt(fx * fx + (fy + c) * (fy + c)) - R) * 2.0);
            if (d > 127) d = 127;
            if (d < -127) d = -127;
            lidTab[y * LID_N + x] = d;
        }

    for (let y = 0; y < POL_H; y++)
        for (let x = 0; x < POL_W; x++)
        {
            const fx = x + 0.5, fy = y + 0.5;
            let a = Math.floor(Math.atan2(fy, fx) * (256.0 / (Math.PI / 2)));
            if (a > 255) a = 255;
            angTab[y * POL_W + x] = a;
            let r = Math.round(Math.sqrt(fx * fx + fy * fy));
            radTab[y * POL_W + x] = r > 255 ? 255 : r;
        }

    // Flame noise: four layers of smooth random blobs, each twice as fine
    let lo = 1 << 30, hi = 0;
    const tmp = new Uint16Array(TEX_W * TEX_H);
    for (let v = 0; v < TEX_H; v++)
        for (let u = 0; u < TEX_W; u++)
        {
            let sum = 0;
            for (let o = 0; o < 4; o++)
            {
                const sw = 5 - o, sh = 4 - o;                 // cell 32x16, 16x8, 8x4, 4x2
                const nx = TEX_W >> sw, ny = TEX_H >> sh;
                const xi = u >> sw, yi = v >> sh;
                let xf = ((u & ((1 << sw) - 1)) << 8) >> sw;
                let yf = ((v & ((1 << sh) - 1)) << 8) >> sh;
                xf = (xf * xf * (768 - 2 * xf)) >> 16;
                yf = (yf * yf * (768 - 2 * yf)) >> 16;
                const x1 = (xi + 1) % nx, y1 = (yi + 1) % ny;
                const a = hash8(xi, yi, o), b = hash8(x1, yi, o);
                const cc = hash8(xi, y1, o), d = hash8(x1, y1, o);
                const top = a * 256 + (b - a) * xf;
                const bot = cc * 256 + (d - cc) * xf;
                const val = (top * 256 + (bot - top) * yf) >> 16;      // 0..255
                sum += val << (3 - o);
            }
            tmp[v * TEX_W + u] = sum;
            if (sum < lo) lo = sum;
            if (sum > hi) hi = sum;
        }
    for (let i = 0; i < TEX_W * TEX_H; i++)
        tex[i] = Math.floor((tmp[i] - lo) * 255 / (hi - lo));

    // Heat -> colour: black, deep red, orange, yellow, nearly white
    const stops = [
        [0, 0, 0, 0], [40, 70, 0, 0], [90, 190, 20, 0], [140, 255, 80, 0],
        [185, 255, 150, 10], [225, 255, 220, 70], [255, 255, 250, 190],
    ];
    for (let i = 0; i < 256; i++)
    {
        let k = 0;
        while (k < stops.length - 2 && i > stops[k + 1][0]) k++;
        const s0 = stops[k], s1 = stops[k + 1];
        const f = (i - s0[0]) / (s1[0] - s0[0]);
        const r = Math.round(s0[1] + (s1[1] - s0[1]) * f);
        const g = Math.round(s0[2] + (s1[2] - s0[2]) * f);
        const b = Math.round(s0[3] + (s1[3] - s0[3]) * f);
        palette[i] = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
    }

    for (let i = 0; i < 256; i++)
    {
        // the iris is hottest round the pupil and cools toward the corners
        let v = 236 - i * 0.95;
        irisBase[i] = v < 120 ? 120 : Math.round(v);
        edgeFade[i] = i <= 106 ? 255 : i >= 120 ? 0 : Math.round(255 * (120 - i) / 14);
    }
    for (let i = 0; i < 128; i++)
    {
        // a bright line just inside each lid (i is depth in half pixels)
        const v = 70 - i * 9;
        rimTab[i] = v > 0 ? v : 0;
    }
}

// ---------------- the show ----------------
function clamp01(x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
function smooth(t) { t = clamp01(t); return t * t * (3 - 2 * t); }
function lerp(a, b, t) { return a + (b - a) * t; }

const LOOK_MS = TURN_MS + HOLD_MS + SWEEP_MS + HOLD_MS + TURN_MS + SETTLE_MS;
const SHOW_MS = DARK_MS + KINDLE_MS + OPEN_MS + BLAZE_MS + LOOK_MS + DIE_MS;

// Everything about the eye at one moment
function eyeAt(t, ms)
{
    const e = { energy: 0, open: 0.03, wide: 1, reach: 4, gaze: 0, pupil: PUPIL_WIDE, phase: 'dark' };
    // slow and fast flicker, 0..1, read out of the noise texture
    const slow = tex[(ms >> 5) & 511] / 255.0;
    const fast = tex[TEX_W * 9 + ((ms >> 2) & 511)] / 255.0;

    if (t < DARK_MS) return e;
    t -= DARK_MS;

    if (t < KINDLE_MS)
    {
        // a thin ember line that grows and flickers
        const k = t / KINDLE_MS;
        e.phase = 'kindle';
        e.energy = (0.22 + 0.55 * k * k) * (0.55 + 0.45 * fast);
        e.open = 0.035 + 0.035 * k;
        e.wide = 0.12 + 0.88 * smooth(k * 1.15);
        e.reach = 3 + 5 * k;
        return e;
    }
    t -= KINDLE_MS;

    if (t < OPEN_MS)
    {
        // the lids snap open and the fire catches
        const k = t / OPEN_MS;
        const s = smooth(k * 1.6);
        e.phase = 'open';
        e.open = lerp(0.07, 1.0, s) + 0.06 * Math.sin(clamp01(k * 1.6) * Math.PI);
        e.energy = lerp(0.60, 1.0, s) + 0.30 * Math.sin(clamp01(k * 1.25) * Math.PI);
        e.reach = lerp(8, FLAME_REACH * 0.8, smooth(k));
        e.pupil = lerp(PUPIL_WIDE, PUPIL_SLIT, smooth((k - 0.25) * 1.6));
        return e;
    }
    t -= OPEN_MS;

    // from here on the eye is fully alight
    e.open = 1.0;
    e.energy = 1.0 + 0.07 * (slow - 0.5);
    e.reach = FLAME_REACH * (0.92 + 0.16 * slow);
    e.pupil = PUPIL_SLIT + 0.8 * Math.sin(ms * 0.0021);

    if (t < BLAZE_MS)
    {
        e.phase = 'blaze';
        e.reach *= lerp(0.8, 1.0, smooth(t / 1500.0));
        return e;
    }
    t -= BLAZE_MS;

    if (t < LOOK_MS)
    {
        const side = LOOK_LEFT_FIRST ? -1 : 1;
        let g;
        e.phase = 'look';
        if (t < TURN_MS) g = smooth(t / TURN_MS);
        else if ((t -= TURN_MS) < HOLD_MS) g = 1;
        else if ((t -= HOLD_MS) < SWEEP_MS) g = 1 - 2 * smooth(t / SWEEP_MS);
        else if ((t -= SWEEP_MS) < HOLD_MS) g = -1;
        else if ((t -= HOLD_MS) < TURN_MS) g = -1 + smooth(t / TURN_MS);
        else g = 0;
        e.gaze = side * g * LOOK_PIXELS;
        return e;
    }
    t -= LOOK_MS;

    // dying: the fire gutters, the lids sink, the last ember fades
    const k = clamp01(t / DIE_MS);
    e.phase = 'die';
    const gutter = 1 - k * 0.75 * (1 - fast) * (1 - fast);
    e.energy = Math.pow(1 - k, 1.4) * gutter * 1.05;
    e.reach = lerp(FLAME_REACH, 3, smooth(k * 1.3));
    e.open = lerp(1.0, 0.04, smooth((k - 0.25) / 0.6));
    e.wide = lerp(1.0, 0.25, smooth((k - 0.7) / 0.3));
    e.pupil = lerp(PUPIL_SLIT, PUPIL_WIDE, smooth(k * 2.5));
    return e;
}

// ---------------- renderer (integers only inside the pixel loops) ----------------
function renderBand(e, ms)
{
    const energy = Math.floor(e.energy * 256);                 // 256 = full
    const invX = Math.floor(256 / e.wide);
    const invY = Math.floor(256 / e.open);
    const gazeH = Math.round(e.gaze * 2);                       // half pixels
    const pupilH = e.open < 0.12 ? 0 : Math.floor(PUPIL_HALF_H * e.open);           // rows
    const pupilW = Math.floor(e.pupil * 16);                    // 1/16 pixel
    let reach2 = Math.floor(e.reach * 2);
    if (reach2 < 1) reach2 = 1;
    const AMP = 190, IRIS_AMP = 120;

    if (bandY === 0)
        for (let i = 0; i < 128; i++) heatBase[i] = 215 - Math.floor(i * 215 / reach2);

    // how the noise slides: outward through the flames, slowly round, and
    // outward along the streaks of the iris
    const flowA = ms / 40 | 0, flowB = ms / 23 | 0, turnB = ms / 90 | 0, flowI = ms / 45 | 0;

    for (let y = bandY; y < bandY + BAND_H; y++)
    {
        const out = (y - bandY) * W;
        const dyh = 2 * y - 239;
        const ady = dyh < 0 ? -dyh : dyh;
        const h2 = 57600 - dyh * dyh;                           // (2*120)^2
        let hw = 0;
        if (h2 > 0) hw = Math.floor(Math.sqrt(h2)) >> 1;        // isqrt on the board
        const xa = 120 - hw, xb = 119 + hw;
        for (let x = 0; x < xa; x++) fbuf[out + x] = 0;
        for (let x = xb + 1; x < W; x++) fbuf[out + x] = 0;

        let ly = (ady * invY) >> 9;
        if (ly > LID_N - 1) ly = LID_N - 1;
        const lidRow = ly * LID_N;
        const polRow = (ady >> 1) * POL_W;

        // pupil half-width on this row, in 1/16 pixel (a pointed slit)
        let pw = -100000;
        const rows = ady >> 1;
        if (rows < pupilH)
            pw = Math.floor(pupilW * (pupilH * pupilH - rows * rows) / (pupilH * pupilH));

        for (let x = xa; x <= xb; x++)
        {
            const dxh = 2 * x - 239;
            const adx = dxh < 0 ? -dxh : dxh;
            let lx = (adx * invX) >> 9;
            if (lx > LID_N - 1) lx = LID_N - 1;
            const d = lidTab[lidRow + lx];
            let heat;

            if (d > 0)
            {
                // outside the lids: flames
                const hb = heatBase[d];
                if (hb <= -AMP) { fbuf[out + x] = 0; continue; }
                const p = polRow + (adx >> 1);
                let a = angTab[p];
                if (dxh < 0) a = dyh < 0 ? 512 + a : 511 - a;
                else         a = dyh < 0 ? 1023 - a : a;
                const n = tex[(((d >> 2) - flowA) & 63) * TEX_W + (a & 511)]
                        + tex[(((d >> 1) - flowB) & 63) * TEX_W + (((a >> 1) + turnB) & 511)];
                heat = hb + (((n - 255) * AMP) >> 8);
                if (heat <= 0) { fbuf[out + x] = 0; continue; }
                heat = (heat * edgeFade[radTab[p]]) >> 8;
            }
            else
            {
                // inside: the iris, with streaks running out from the pupil
                const gxh = dxh - gazeH;
                const agx = gxh < 0 ? -gxh : gxh;
                const p = polRow + (agx >> 1);
                let a = angTab[p];
                if (gxh < 0) a = dyh < 0 ? 512 + a : 511 - a;
                else         a = dyh < 0 ? 1023 - a : a;
                const r = radTab[p];
                const n = tex[(((r >> 1) - flowI) & 63) * TEX_W + (a & 511)];
                heat = irisBase[r] + (((n - 128) * IRIS_AMP) >> 7) + rimTab[-d];

                const edge = agx * 8 - pw;                      // 1/16 pixel outside the slit
                if (edge < 16)
                {
                    if (edge <= -16) { fbuf[out + x] = 0; continue; }
                    if (heat > 255) heat = 255;
                    heat = (heat * (edge + 16)) >> 5;           // soft edge, 2 pixels wide
                }
                else if (edge < 112) heat += (112 - edge) >> 1; // white-hot rim round the slit
                if (heat <= 0) { fbuf[out + x] = 0; continue; }
            }

            if (heat > 255) heat = 255;
            heat = (heat * energy) >> 8;
            if (heat > 255) heat = 255;
            fbuf[out + x] = palette[heat];
        }
    }
}

// ---------------- output ----------------
function renderFrame(showMs, rgb, stride, ox, oy)
{
    const e = eyeAt(showMs % SHOW_MS, showMs);
    for (bandY = 0; bandY < W; bandY += BAND_H)
    {
        renderBand(e, showMs);
        for (let y = 0; y < BAND_H; y++)
            for (let x = 0; x < W; x++)
            {
                const dx = x - 119.5, dy = bandY + y - 119.5;
                const o = ((oy + bandY + y) * stride + ox + x) * 3;
                if (dx * dx + dy * dy > 120 * 120) { rgb[o] = rgb[o + 1] = rgb[o + 2] = 24; continue; }
                const c = fbuf[y * W + x];
                rgb[o] = (c >> 11) * 255 / 31;
                rgb[o + 1] = ((c >> 5) & 63) * 255 / 63;
                rgb[o + 2] = (c & 31) * 255 / 31;
            }
    }
    bandY = 0;
    return e;
}

initTables();
const mode = process.argv[2] || 'sheet';
if (mode === 'frame')
{
    const ms = parseInt(process.argv[3] || '9000', 10);
    const file = process.argv[4] || 'frame.png';
    const rgb = new Uint8Array(W * W * 3);
    const e = renderFrame(ms, rgb, W, 0, 0);
    fs.writeFileSync(file, encodePNG(W, W, rgb));
    console.log(`${file}: ${ms} ms, ${e.phase}`);
}
else
{
    const file = process.argv[3] || path.join(__dirname, 'preview', 'sheet.png');
    const count = parseInt(process.argv[4] || '20', 10);
    const cols = 5, rowsN = Math.ceil(count / cols);
    const rgb = new Uint8Array(cols * W * rowsN * W * 3);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    for (let i = 0; i < count; i++)
    {
        const ms = Math.floor((i + 0.5) * SHOW_MS / count);
        const e = renderFrame(ms, rgb, cols * W, (i % cols) * W, Math.floor(i / cols) * W);
        console.log(`${i}: ${ms} ms ${e.phase} energy ${e.energy.toFixed(2)} open ${e.open.toFixed(2)}`);
    }
    fs.writeFileSync(file, encodePNG(cols * W, rowsN * W, rgb));
    console.log(`${file} (show is ${SHOW_MS} ms long)`);
}
