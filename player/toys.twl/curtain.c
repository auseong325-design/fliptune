// A Light Left On. The DSi startup model, its escapement and the pins
// of a single, finite score. No audio file, stream or allocation per note.
#include "curtain.h"
#include "toy.h"
#include "gen/curtain.h"
#include "../arm9/source/flow.h"

extern const uint8_t curtain_twl_bin[CURTAIN_BYTES];
_Static_assert((int)CURTAIN_PAGES == CURTAIN_CARDS, "each card needs a cue");

enum { PEN_FREE, PEN_KEY, PEN_LID, PEN_COMB, PEN_DRUM, PEN_CASE };
enum { TURN = 2160 };       // the drum makes one revolution in about nine seconds
static struct {
    int time, next, frame, page;
    int press, x, y, last_y, first_angle, begin, last_tooth;
    int desired, rest, key, wind, hand;
    uint8_t vibration[6];
    float yaw, lid, velocity;
    uint8_t hasp;  // 0..5 over the stud, then swings with the lid
    bool open, run, still, slid;
    uint8_t hidden;
    uint32_t clock, fraction;
    mt body, cover;
} c;

// Load only the rows that need restoring, straight into the compositor.
void curtain_backdrop(bool top, uint16_t *screen, int y, int rows)
{
    const uint16_t *palette = (const uint16_t *)(curtain_twl_bin + (top ? CURTAIN_TOP : CURTAIN_FLOOR));
    const uint16_t *offset = palette+256;
    const uint8_t *p = (const uint8_t *)(offset+192) + offset[y];
    uint16_t *to = screen + y*256, *end = to + rows*256;
    while (to < end)
    {
        int token = *p++, n = 1+(token&127);
        if (token & 128)
        {
            uint16_t v = palette[*p++];
            while (n--) *to++ = v;
        }
        else while (n--) *to++ = palette[*p++];
    }
}

static mt pose(const mt *parent, float x, float y, float z, int axis, float degrees)
{
    mt r = mt_turn(axis, degrees);
    r.m[0][3] = (int)(4096*x);
    r.m[1][3] = (int)(4096*y);
    r.m[2][3] = (int)(4096*z);
    return mt_mul(parent, &r);
}

static void place(void)
{
    // Perspective and target of the DSi icon. Pivot about the foot of
    // the case, not the centre of its projected silhouette.
    const mt camera = mt_move(0, 0, -58);
    gx_look(&camera, 40, 76, .132f);
    const mt tilt = mt_turn(0, -53);
    const mt eye = pose(&tilt, 0, 0, 0, 2, 27);
    c.body = pose(&eye, .30f, -1.6f, -2.6f, 2, c.yaw);
    c.cover = pose(&c.body, 0, 3.40f, 2.72f, 0, -c.lid);
}

static void strike(int note, int strength, int lane)
{
    const float pan = ((float)note/(CURTAIN_TONES-1)-.5f)*.90f;
    snd_ring(CURTAIN_STRINGS, note, strength/127.f, pan, curtain_rings[note][0], curtain_rings[note][1]);
    c.vibration[lane] = 28;
}

static void pluck(int note, int strength, int lane)
{
    // Leave headroom for the notes still ringing under a fast sweep.
    // The cylinder has its own dynamics, independent of the stylus.
    strike(note, strength*512/(512 + c.hand), lane);
    c.hand += 128;
}

static void wind_up(int degrees)
{
    c.wind += degrees;
    if (c.wind > 720) c.wind = 720;
}

static void set_time(int t)
{
    c.time = t < 0 ? 0 : t > CURTAIN_END ? CURTAIN_END : t;
    c.next = c.page = 0;
    while (c.next < CURTAIN_NOTES && curtain_score[c.next].when < c.time) c.next++;
    while (c.page + 1 < CURTAIN_PAGES && c.time >= curtain_cues[c.page + 1]) c.page++;
}

int curtain_progress(void) { return c.time * 100 / CURTAIN_END; }
int curtain_page(void) { return c.page; }
bool curtain_turning(void) { return c.run && c.open; }

int curtain_light(void)
{
    if (c.still || !curtain_turning() || c.press == PEN_DRUM) return 255;
    int steps = c.time - curtain_cues[c.page];
    if (c.page+1 < CURTAIN_PAGES)
    {
        const int remaining = curtain_cues[c.page+1] - c.time;
        if (remaining < steps) steps = remaining;
    }
    return steps < 40 ? steps*6+15 : 255;
}

void curtain_open(bool still)
{
    memset(&c, 0, sizeof(c));
    c.open = c.run = true;
    c.lid = still ? 110 : 18;
    c.hasp = 5;
    c.still = still;
    c.hidden = 2;
    c.clock = ms();
    c.wind = still ? 0 : 240;
    const bank_t bank = {curtain_clips, curtain_groups, curtain_twl_bin,
                         CURTAIN_TONES + 3, 4};
    snd_open(&bank, 0);
    snd_volume(app_gain()/32768.f);
    gx_stage();
    gx_skin(curtain_twl_bin, curtain_twl_bin + CURTAIN_TEXTURE, CURTAIN_TEXTURE_BYTES,
            curtain_twl_bin + CURTAIN_PALETTE, CURTAIN_PALETTE_BYTES);
    place();
}

void curtain_close(void)
{
    snd_quiet();
    gx_close();
    flow_restore();
}

void curtain_rest(void)
{
    snd_quiet();
    c.press = PEN_FREE;
    c.hand = c.wind = 0;
    c.clock = ms();
    c.fraction = 0;
    memset(c.vibration, 0, sizeof(c.vibration));
}

void curtain_rewind(void)
{
    curtain_rest();
    set_time(0);
    c.open = c.run = true;
    c.desired = 0;
    wind_up(320);
}

void curtain_play(void)
{
    if (c.time >= CURTAIN_END) { curtain_rewind(); return; }
    c.run = !curtain_turning();
    c.open = true;
    if (c.run) wind_up(90);
    else snd_exact(CURTAIN_CATCH, 0, .53f, .2f);
}

void curtain_lid(void)
{
    c.open = !c.open;
    snd_exact(CURTAIN_CATCH, 0, .59f, 0);
}

void curtain_wind(int degrees)
{
    if (c.time == CURTAIN_END) curtain_rewind();
    c.open = c.run = true;
    wind_up(degrees);
}

void curtain_turn(int degrees)
{
    c.desired += degrees;
    if (c.desired > 37) c.desired = 37;
    if (c.desired < -51) c.desired = -51;
}

// Pick in the current perspective, including at the two ends of the
// turn. The key is small, so its grip extends past the brass loops.
static int pick(int x, int y)
{
    float u, v;
    gx_where(&c.body, -6.10f, -.60f, 1.45f, &u, &v);
    if ((x-u)*(x-u)+(y-v)*(y-v) < 20*20) return PEN_KEY;
    // The swinging tab extends past the lid's regular hit plane.
    gx_where(&c.cover, 0, CURTAIN_HASP_Y, CURTAIN_HASP_Z, &u, &v);
    if ((x-u)*(x-u)+(y-v)*(y-v) < 12*12) return PEN_LID;
    if (!c.open || c.lid < 42)
        return gx_pick(&c.body, x,y,3.8f,&u,&v) && fabsf(u)<5.7f && fabsf(v)<4.5f ? PEN_LID : PEN_CASE;
    if (gx_pick(&c.body, x,y,2.44f,&u,&v) && u>=-2.65f && u<=3.35f && v>-2.84f && v<-.04f)
        return PEN_COMB;
    if (gx_pick(&c.body, x,y,3.22f,&u,&v) && u>=-2.75f && u<=3.35f && v>-.85f && v<2.56f)
        return PEN_DRUM;
    if (gx_pick(&c.cover, x,y,.9f,&u,&v) && fabsf(u)<5.16f && v<.16f && v>-7.3f)
        return PEN_LID;
    return PEN_CASE;
}

void curtain_pen(int x, int y, bool tap, bool lift)
{
    if (tap)
    {
        const int press = pick(x,y);
        if (press == PEN_KEY) curtain_wind(115);
        c.press = press;
        c.slid = false;
        c.x = x; c.y = c.last_y = y;
        c.last_tooth = -1;
        c.begin = c.time;
        c.first_angle = (int)c.yaw;
    }
    const int dx = x - c.x, dy = y - c.y;
    if (lift)
    {
        if (c.press == PEN_LID && !c.slid) curtain_lid();
        if (c.press == PEN_DRUM && !c.slid) curtain_play();
        if (c.time == CURTAIN_END) c.run = false;
        c.press = PEN_FREE;
        return;
    }
    if (c.press == PEN_KEY)
    {
        const int moved = abs(c.last_y-y);
        if (moved > 1) { curtain_wind(moved * 5); c.last_y = y; }
    }
    else if (c.press == PEN_COMB)
    {
        float u, v;
        if (gx_pick(&c.body, x,y,2.44f,&u,&v) && fabsf(u-.35f)<3.65f && v>-3.6f && v<1.1f)
        {
            int i = (int)((u+2.25f)*(6/5.2f));
            i = i < 0 ? 0 : i > 5 ? 5 : i;
            if (i != c.last_tooth) pluck(curtain_scale[i], 82, i);
            c.last_tooth = i;
        }
        else c.last_tooth = -1;
    }
    else if (c.press == PEN_DRUM && (c.slid || abs(dx) >= 6 || abs(dy) >= 6))
    {
        // Scrub by moving the cylinder, even while playback is paused.
        c.slid = true;
        const int before = c.next;
        set_time(c.begin + (dy + dx / 3) * (TURN / 96));
        if (c.next != before)
        {
            const int i = c.next > before ? c.next - 1 : c.next;
            pluck(curtain_score[i].tone, 63, curtain_score[i].lane);
        }
    }
    else if (c.press == PEN_CASE || (c.press == PEN_LID && (c.slid || abs(dx) >= 13 || abs(dy) >= 13)))
    {
        c.slid = true;
        c.desired = c.first_angle;
        curtain_turn(dx * 2 / 3);
    }
}

static void step(void)
{
    snd_tick();
    c.hand -= (c.hand+47)/48;
    if (!curtain_turning() || c.press == PEN_DRUM || c.time == CURTAIN_END) return;
    c.time++;
    if (c.time >= CURTAIN_END) c.run = false;
    while (c.next < CURTAIN_NOTES && c.time >= curtain_score[c.next].when)
    {
        const curtain_pin_t *p = curtain_score + c.next++;
        strike(p->tone, p->force, p->lane);
    }
    if (c.page + 1 < CURTAIN_PAGES && c.time >= curtain_cues[c.page + 1]) c.page++;
}


// Six tracks as on the DSi icon. Comb and raised pin positions are in
// 1/2048 units. At time p.when the pin passes the very tip of its tooth.
static int tooth_x(int i) { return -3953 + 1868 * i; }

static void mechanism(void)
{
    gx_plain(&c.body, BOTH, 0, 0);
    for (int i = 0; i < 6; i++)
    {
        const int x = tooth_x(i), a = c.vibration[i];
        const int tip = 5000 + (a ? sinLerp(a * 12619 & 32767) * a / 320 : 0);
        gx_color(RGB15(13,14,16), RGB15(a, 2*a/3, a/6));
        gx_strip(QUADS);
        nrmi(0, 0, 511);
        vtxi(x-560,-3040,5000); vtxi(x+560,-3040,5000);
        vtxi(x+560, -870,tip);  vtxi(x-560, -870,tip);
        nrmi(-511,0,0);
        vtxi(x-560,-3040,5000); vtxi(x-560,-3040,4740);
        vtxi(x-560,-870,tip-260); vtxi(x-560,-870,tip);
        gx_done();
    }

    // Only the section rolling over the top of the barrel can be seen.
    // The darker side and the facet at the end catch the light in turn.
    gx_color(RGB15(26,21,13), RGB15(6,4,2));
    gx_strip(QUADS);
    for (int i = 0; i < CURTAIN_NOTES; i++)
    {
        const curtain_pin_t *p = &curtain_score[i];
        const int dt = c.time - p->when;
        if (dt > TURN/5) continue;
        if (dt < -3*TURN/5) break;
        const int angle = (16384 + dt*32768/TURN) & 32767;
        const int x = tooth_x(p->lane), y = cosLerp(angle), z = sinLerp(angle);
        const int y0 = 2048 + 625*y/1000, z0 = 5018 + 625*z/1000;
        const int y1 = 2048 + 715*y/1000, z1 = 5018 + 715*z/1000;
        const int dy = z/12, dz = -y/12;
        nrmi(0, z/9, -y/9);
        vtxi(x-340,y0+dy,z0+dz); vtxi(x+340,y0+dy,z0+dz);
        vtxi(x+340,y1+dy,z1+dz); vtxi(x-340,y1+dy,z1+dz);
        nrmi(0, y/9, z/9);
        vtxi(x-340,y1+dy,z1+dz); vtxi(x+340,y1+dy,z1+dz);
        vtxi(x+340,y1-dy,z1-dz); vtxi(x-340,y1-dy,z1-dz);
    }
    gx_done();
}

// A handful of flecks hang in the light behind the lid, above the boards.
static void motes(void)
{
    gx_plain(&mt_one, BOTH, 0, 0);
    for (int i = 0; i < 17; i++)
    {
        int h = (i*317 + c.frame * (1 + i%3)) & 1023;
        int x = (((i*131)%113)-56) * (290+h)/520 + sinLerp((i*3715+c.frame*43)&32767)/668;
        int y = 104 - h/10;
        int k = 2 + (512-abs(512-h))/44;
        gx_color(0, RGB15(k, k*4/5, k/2));
        gx_strip(QUADS);
        nrmi(0,0,511);
        vtxi(x*232-115,y*232,-20480); vtxi(x*232,y*232-160,-20480);
        vtxi(x*232+115,y*232,-20480); vtxi(x*232,y*232+160,-20480);
        gx_done();
    }
}

static void scene(void)
{
    place();
    gx_part(&c.body, &curtain_part[CURTAIN_CASE]);
    gx_part(&c.cover, &curtain_part[CURTAIN_LID]);
    // Swing the hasp out before lifting the lid. At 110 degrees the
    // flap hangs another 17 degrees out, like the 3DS box on stage.
    const mt hasp = pose(&c.cover, 0, CURTAIN_HASP_Y, CURTAIN_HASP_Z,
                         0, -c.hasp*7.4f - c.lid*(17.f/110));
    gx_part(&hasp, &curtain_part[CURTAIN_HASP]);
    const mt drum = pose(&c.body,.35f,1,2.45f,0,(c.time % TURN)*(360.f/TURN));
    gx_part(&drum, &curtain_part[CURTAIN_DRUM]);
    const mt key = pose(&c.body,-6,-.6f,1.45f,0,c.key);
    gx_part(&key, &curtain_part[CURTAIN_KEY]);
    const mt fan = pose(&c.body,3.85f,-1,2.45f,2,(c.time*4)%360);
    gx_part(&fan, &curtain_part[CURTAIN_FAN]);
    mechanism();
    if (!c.still) motes();
    gx_part(&c.body, &curtain_part[CURTAIN_SHADE]);
    gx_end();
    if (c.hidden && !--c.hidden) gx_show(true);
}

static void animate(void)
{
    c.frame = (c.frame + 1) & 32767;
    for (int i = 0; i < 6; i++)
        if (c.vibration[i]) c.vibration[i]--;

    float stop = c.open ? 110 : 0;
    if (c.still)
    {
        c.lid = stop;
        c.hasp = c.open ? 5 : 0;
    }
    else if (c.open && c.hasp < 5)
    {
        c.hasp++;
    }
    else if (!c.open && c.lid == 0 && c.hasp > 0)
    {
        if (!--c.hasp) snd_exact(CURTAIN_SHUT,0,.84f,0);
    }
    else if (c.lid != stop)
    {
        // Soft hinge, hard stop. One catch sound even when it bounces.
        c.velocity = c.velocity*.77f + (stop - c.lid)*.044f;
        c.lid += c.velocity;
        if ((!c.open && c.lid <= 0) || (fabsf(c.velocity) < .05f && fabsf(stop-c.lid) < .2f))
        {
            c.lid = stop;
            c.velocity = 0;
        }
    }
    if (c.press != PEN_FREE || abs((int)c.yaw-c.desired) > 1) c.rest = 0;
    else if (c.rest < 220) c.rest++;
    else if (!c.still) c.desired = 0;
    if (c.still || fabsf(c.yaw - c.desired)<.12f) c.yaw = c.desired;
    else c.yaw += (c.desired-c.yaw)*.175f;

    if (c.wind)
    {
        int k = 5 + c.wind/16;
        if (k > 23) k = 23;
        if (k > c.wind) k = c.wind;
        if (c.key/60 != (c.key + k)/60) snd_exact(CURTAIN_TICK,0,.48f,-.42f);
        c.wind -= k;
        c.key = (c.key + k) % 360;
    }
    else if (curtain_turning() && c.press != PEN_DRUM && !(c.frame%3)) c.key = (c.key+359)%360;
}

void curtain_frame(unsigned gain, bool economy)
{
    // Four musical steps per VBlank. Let the clock advance independently
    // when one frame takes longer than usual or refresh is reduced.
    const uint32_t now_ms = ms(), dt = now_ms - c.clock;
    c.clock = now_ms;
    snd_volume(gain/32768.f);
    c.fraction += (dt > 100 ? 100 : dt) * 239304u;
    for (; c.fraction >= 1000000; c.fraction -= 1000000) step();
    animate();
    if ((c.hidden || !economy || !(c.frame&1)) && gx_ready()) scene();
}
