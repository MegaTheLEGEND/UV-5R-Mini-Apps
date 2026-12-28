/*
 * Morse Koch Trainer 1.1 | Offline CW copy trainer for the Baofeng UV-5R Mini.
 * Open UV-5R Mini: https://github.com/MegaTheLEGEND/Open-UV5R-Mini
 * Catalog metadata and minimum system version are in manifest.json.
 * Lesson orders and drill reference: https://morsecodemaster.com/en/lessons/koch/
 * Local tones only. Borrow the receiver quietly, without tuning or transmitting.
 */
#include "app/userapp.h"
#include "ui/font.h"
#include "platform/jl_sdk/fmrx.h"

#define RECORD 0x4B4F4302u
#define HISTORY 10
#define INK    RGB565(232,242,250)
#define TEAL   RGB565(78,232,193)
#define SKY    RGB565(117,192,255)
#define MUTED  RGB565(159,180,202)
#define PANEL  RGB565(19,34,49)
#define ROSE   RGB565(255,136,117)
#define GOLD   RGB565(255,211,103)

/* ---- Sign identity and course order ---- */

/* Stable font and code indices: A-Z, 0-9, period, comma, ?, /, =.
   Only course-relative positions are saved. ARRL stops at 40 and keeps
   the final slot for LCWO's equals sign when the user changes course. */
enum { SIGN_COUNT=41, FIRST_DIGIT=26, LAST_DIGIT=35, EXAM_COUNT=50 };
static const char orders[2][SIGN_COUNT+1] = {
    "KMRSUAPTLOWI.NJEF0Y,VG/Q9ZH38B?427C1D6X5=",
    "KMURESNAPTLWI.JZ=FOY,VG5/Q92H38B?47C1D60X"
};
static const uint8_t course_index[2][SIGN_COUNT] = {
    {5,29,34,36,15,16,21,26,11,14,0,8,1,13,9,6,23,2,3,7,4,20,10,38,18,25,17,35,32,27,31,39,37,33,28,24,12,19,30,22,40},
    {7,31,35,37,4,17,22,28,12,14,0,10,1,6,18,8,25,3,5,9,2,21,11,40,19,15,39,36,27,29,33,23,38,34,30,26,13,20,32,24,16}
};

static int glyph_id(char c)
{
    if (c>='A' && c<='Z') return c-'A';
    if (c>='0' && c<='9') return FIRST_DIGIT+c-'0';
    switch (c) {
    case '.': return 36;
    case ',': return 37;
    case '?': return 38;
    case '/': return 39;
    case '=': return 40;
    default:  return -1;
    }
}

/* Same positions as the printed phone keypad. Inactive slots stay empty. */
static const char groups[10][7] = {
    "0", "1.,?/=", "ABC2", "DEF3", "GHI4", "JKL5", "MNO6", "PQRS7", "TUV8", "WXYZ9"
};

/* Plain text, with one optional word gap. Each exercise has 2..5
   copy positions. Words are sent as individual characters, not prosigns. */
static const char calls[][7] = {
    "VVV DE","QSO","QSL","CQ CQ","CQ DE","CQ DX","DE","QRZ","QTH","QRM",
    "QRN","QRP","QRO","QRS","QRQ","QRT","QSB","QSY","QRL","QSP",
    "QTC","QSK","RST","599","5NN","PSE","AGN","RPT","TNX","TU",
    "73","88","OM","DX","HW","BK","GM","GE","TU 73","TNX 73"
};
#define N_CALLS (sizeof calls / sizeof calls[0])
#define FORMAT_12 12u
/* The low bit is the next element (0 dot, 1 dash). The leading 1 is
   an end marker. Both the speaker and the symbol card use these bytes. */
enum { CODE_END=1 };
static uint8_t code_for(char c)
{
    static const uint8_t codes[SIGN_COUNT] = {
          6 /* A .- */,  17 /* B -... */,  21 /* C -.-. */,   9 /* D -.. */,
          2 /* E . */,  20 /* F ..-. */,  11 /* G --. */,  16 /* H .... */,
          4 /* I .. */,  30 /* J .--- */,  13 /* K -.- */,  18 /* L .-.. */,
          7 /* M -- */,   5 /* N -. */,  15 /* O --- */,  22 /* P .--. */,
         27 /* Q --.- */,  10 /* R .-. */,   8 /* S ... */,   3 /* T - */,
         12 /* U ..- */,  24 /* V ...- */,  14 /* W .-- */,  25 /* X -..- */,
         29 /* Y -.-- */,  19 /* Z --.. */,  63 /* 0 ----- */,  62 /* 1 .---- */,
         60 /* 2 ..--- */,  56 /* 3 ...-- */,  48 /* 4 ....- */,  32 /* 5 ..... */,
         33 /* 6 -.... */,  35 /* 7 --... */,  39 /* 8 ---.. */,  47 /* 9 ----. */,
        106 /* . .-.-.- */, 115 /* , --..-- */,  76 /* ? ..--.. */,  41 /* / -..-. */,
         49 /* = -...- */
    };
    int id=glyph_id(c);
    return id<0 ? CODE_END : codes[id];
}

/* ---- Persistent data and session state ---- */

/* Stage scores are local. Attempts and misses follow each character across
   stages and courses. The recent-answer log contains only current-stage input. */
enum Feedback { MISTAKES, ALWAYS, HIDDEN };
enum Training { REFLEX=1, TEST_RUN, PAIRS };
enum Mode { CHECKED, CW_TEXT, FOCUS=3 }; /* Keep the legacy score index. */
typedef struct {
    uint8_t course, stage, wpm, autoplay;
    uint16_t hz, pause;
    uint8_t lang, feedback, format; /* Earlier test builds used this byte for hold time. */
    uint8_t recall, space; /* last two in tenths of a second */
} Config;
typedef struct {
    uint16_t total, good, misses[SIGN_COUNT], heard[SIGN_COUNT];
    uint16_t extra[3], right[3];
    uint8_t count, sent[HISTORY];
    char guess[HISTORY];
} Stats;
/* Read the 216-byte 1.0 prefix in place. Append only 1.1 settings and results. */
typedef struct {
    /* group indexes Reflex lengths. The old Test group byte now identifies
       the last timed result. Only 1 means a verified guided result. Old
       group values 2..5 and 0 are never used as evidence in Progress. */
    uint8_t speed, effective, group, pace, blind, auto_ms10, origin, test_pace;
} Options;
typedef struct {
    uint8_t kind, done, good, instant, slow, replay, missed, fresh, fresh_ok;
    uint8_t size, speed, effective, stage, timed, weak, weak_count;
    uint16_t average;
} Report;
enum Step { WARM, STUDY, QUICK, LISTENING, REPAIR, EXAM, ADVANCE, COMPLETE };
enum CopyFlags { VARIABLE=1, CUSTOM=2 };
/* Last 14 bytes on rev 1. The timer measures active work, not calendar days. */
typedef struct {
    uint16_t seconds;
    uint8_t phase, done, good, groups, width, flags, step, prev, focus, resume, rounds, ref;
} Lesson;
typedef struct {
    Config cfg;
    Stats score;
    Options opt;
    Report last;
    Lesson lesson;
    /* Rev 2 storage can keep upper words for long careers. Rev 1 keeps the
       entire original prefix, renormalising a sign only after 65535 attempts. */
    uint16_t hi_miss[SIGN_COUNT], hi_seen[SIGN_COUNT];
    struct Resume {
        Report partial;
        uint8_t goal, pace, blind, trouble[SIGN_COUNT];
        uint32_t total_ms;
    } checkpoint;
} Record;
#define COMPACT offsetof(Record,hi_miss)
#define OLD_SMALL offsetof(Record,lesson)
#define OLD_LARGE (offsetof(Record,checkpoint)-sizeof(Lesson))
_Static_assert(COMPACT==256 && OLD_SMALL==242 && OLD_LARGE==406, "legacy layouts");
#define lesson_now (ui.data.lesson)
_Static_assert(offsetof(Record,opt)==216, "v1.0 save prefix");
#define opts ui.data.opt
#define last_report ui.data.last
_Static_assert(sizeof(Record)==488, "extended save layout");

enum Page { HOME, LEVEL, SETUP, BOOK, ASK=5, RESULT, RESET, UNSAVED,
            LANG, RANK, SELF, CHECK, PREVIOUS, WAITING, PACE, HEARING, INPUTTING, REVIEW, SUMMARY, MORE, PAPER, AIR, SHEET, TOTAL, PROGRESS, CARD, SESSION };
static struct {
    Record data;
    Config draft;
    const StorageFeature_t *store;
    const InputFeature_t *keys;
    enum Page page;
    enum Mode mode;
    uint8_t field, pos, target, group, ranked[SIGN_COUNT], weak, rows, focus[5];
    uint16_t record_size;
    char batch[5];
    uint8_t count, word_at, marks, pending, last_id, last_call;
    char last_answer;
    bool have_last;
    bool repaint, changed, auto_next, redraw_grid, next_only;
    uint32_t next_ms, session_ms, last_tick, save_ms;
    uint16_t fraction, idle;
    bool guided;
    uint8_t cursor, previous_row;
    bool editing;
} ui;
#define cfg_now (ui.data.cfg)
#define stats   (ui.data.score)

static bool due(uint32_t t) { return (int32_t)(gAppsUptimeMs - t) >= 0; }
static int limit(void) { return 40 + cfg_now.course; }
static const char *course(int i) { return i ? "LCWO" : "ARRL"; }
static char symbol(int i) { return orders[cfg_now.course][i]; }
static int stage_index(int id)
{
    if (id<0) return -1;
    int pos=course_index[cfg_now.course][id];
    return pos<cfg_now.stage ? pos : -1;
}
static int lookup(char c) { return stage_index(glyph_id(c)); }
static uint32_t seen(int i) { return ((uint32_t)ui.data.hi_seen[i]<<16) | stats.heard[i]; }
static uint32_t errors(int i) { return ((uint32_t)ui.data.hi_miss[i]<<16) | stats.misses[i]; }
static void counts(int i,uint32_t n,uint32_t bad)
{
    stats.heard[i]=n; stats.misses[i]=bad;
    ui.data.hi_seen[i]=n>>16; ui.data.hi_miss[i]=bad>>16;
}
/* Keep the same character identity in the two different course orders.
   ARRL's unused final cell holds LCWO's equals sign. */
static void reorder(void)
{
    uint8_t from[SIGN_COUNT];
    for (int id=0;id<SIGN_COUNT;id++)
        from[course_index[!cfg_now.course][id]]=course_index[cfg_now.course][id];
    for (int i=0;i<SIGN_COUNT;i++) {
        if (from[i]==i) continue;
        uint32_t n=seen(i),bad=errors(i);
        int k=i;
        while (from[k]!=i) {
            int j=from[k];
            counts(k,seen(j),errors(j));
            from[k]=k; k=j;
        }
        counts(k,n,bad);
        from[k]=k;
    }
}
static int percent(void) { return stats.total ? 100u * stats.good / stats.total : 0; }
static bool qualified(const Report *r)
{
    return r->kind==TEST_RUN && r->done==EXAM_COUNT && r->good>=45 && r->fresh>=5 &&
           5u*r->fresh_ok>=4u*r->fresh;
}

static int clamp(int x, int lo, int hi) { return x < lo ? lo : x > hi ? hi : x; }
static int cycle(int x, int n) { return x < 0 ? n-1 : x >= n ? 0 : x; }

static bool valid(void)
{
    if (cfg_now.course > 1 || cfg_now.stage < 2 || cfg_now.stage > limit() ||
        cfg_now.wpm < 12 || cfg_now.wpm > 35 || cfg_now.hz < 400 || cfg_now.hz > 900 ||
        cfg_now.autoplay > 1 || cfg_now.pause < 200 || cfg_now.pause > 4000 ||
        (cfg_now.format > 10 && cfg_now.format!=FORMAT_12) || cfg_now.lang >= 8 ||
        cfg_now.feedback > HIDDEN || cfg_now.recall < 3 || cfg_now.recall > 40 ||
        cfg_now.space > 20 || stats.good > stats.total || stats.count > HISTORY) return false;
    for (int i=0;i<SIGN_COUNT;++i) if (errors(i) > seen(i)) return false;
    for (int i=0;i<3;++i) if (stats.right[i] > stats.extra[i]) return false;
    for (int i = 0; i < stats.count; ++i)
        if (stats.sent[i] >= cfg_now.stage || (stats.guess[i] && lookup(stats.guess[i])<0)) return false;
    return true;
}

static void changed(void)
{
    /* Do not erase a sector for every answer. A checkpoint after two minutes,
       or a final save on exit, is enough for normal sessions. */
    if (!ui.changed) ui.save_ms = gAppsUptimeMs + 120000u;
    ui.changed = true;
}

static bool save(void)
{
    if (!ui.changed || !ui.store) return true;
    if (ui.store->save(RECORD, &ui.data, ui.record_size) != ui.record_size) return false;
    ui.changed = false;
    return true;
}

static void set_step(int phase)
{
    lesson_now.phase=phase;
    lesson_now.done=lesson_now.good=0;
    changed();
}
static void restart_path(void)
{
    ui.data.checkpoint.goal=0;
    lesson_now.ref=255; lesson_now.focus=0; lesson_now.prev=255;
    lesson_now.resume=STUDY;
    set_step(cfg_now.stage>2 ? WARM : STUDY);
}
static void clear_stage(void)
{
    restart_path();
    stats.total=stats.good=stats.count=0;
    for (int i=0;i<3;i++) stats.extra[i]=stats.right[i]=0;
    ui.have_last=false;
    memset(&last_report,0,sizeof last_report);
    opts.origin=0;
    ui.session_ms = 0;
    changed();
}

static void clear_score(void)
{
    lesson_now.seconds=ui.fraction=lesson_now.rounds=lesson_now.step=0;
    lesson_now.prev=255;
    memset(&stats,0,sizeof stats);
    memset(&ui.data.checkpoint,0,sizeof ui.data.checkpoint);
    memset(ui.data.hi_seen,0,sizeof ui.data.hi_seen);
    memset(ui.data.hi_miss,0,sizeof ui.data.hi_miss);
    clear_stage();
}

/* Non-blocking 8 kHz generator. Counting samples, not ticks, keeps element
   lengths stable at 35 WPM. A 4 ms ramp on both ends softens the clicks.
   The firmware drains a 512-sample queue. Never generate more than its room. */
enum AudioState { IDLE, LEAD, STREAM, TAIL, BEEP };
static struct {
    enum AudioState state;
    uint8_t code, cursor, count;
    uint16_t space_unit;
    uint32_t at, timeout;
    uint16_t hz, unit, pos, length, phase;
    bool mark;
} snd;

static bool audio_error;
static void stop_sound(void)
{
    if (snd.state == STREAM || snd.state == TAIL) FMRX_PcmStop();
    snd.state = IDLE;
}
static void play(char c, const Config *v)
{
    stop_sound();
    audio_error=false;
    snd.code = code_for(c);
    snd.cursor = snd.count = 1;
    snd.space_unit = 0;
    snd.state = LEAD;
    snd.at = gAppsUptimeMs + 80u;      /* let any firmware key chirp finish */
    snd.hz = v->hz;
    snd.unit = (9600u + v->wpm / 2u) / v->wpm;
    snd.pos = snd.length = 0;
    snd.mark = false;
}

/* PARIS contains 31 fixed units and 19 stretched spacing units. Keep
   mark lengths and internal gaps intact. Units here are 8 kHz samples. */
static void spacing(unsigned cw,unsigned eff)
{
    snd.unit=(9600u+cw/2u)/cw;
    snd.space_unit=cw==eff ? snd.unit : ((480000u+eff/2u)/eff-31u*snd.unit+9u)/19u;
}
static void play_batch(void)
{
    play(ui.batch[0], &cfg_now);
    snd.count=ui.count;
    if (ui.page==HEARING || ui.page==REVIEW) spacing(opts.speed,opts.effective);
}

static bool next_in_copy(int i);

/* One cursor drives PCM and the beep fallback. At the end of a sign
   select its successor first, then emit the whole intervening gap. */
static bool segment(void)
{
    if (snd.code==CODE_END && snd.cursor>=snd.count) return false;
    snd.pos=snd.phase=0;
    snd.length=snd.unit;
    if (snd.code==CODE_END) {
        int i=snd.cursor++;
        bool word;
        if (ui.page==AIR) word=next_in_copy(i);
        else {
            snd.code=code_for(ui.batch[i]);
            word=i==ui.word_at;
        }
        unsigned width=word ? 7u : 3u;
        snd.mark=false;
        snd.length=snd.space_unit ? width*snd.space_unit : width*snd.unit+800u*cfg_now.space;
    } else {
        snd.mark=!snd.mark;
        if (snd.mark) {
            if (snd.code&1) snd.length*=3;
            snd.code>>=1;
        }
    }
    return true;
}

static int16_t sample(void)
{
    /* One cycle in 8000 phase steps, integer Hz. */
    static const int16_t wave[64] = {
        0,784,1561,2322,3061,3771,4445,5075,5657,6184,6652,7055,7391,7656,7846,7961,
        8000,7961,7846,7656,7391,7055,6652,6184,5657,5075,4445,3771,3061,2322,1561,784,
        0,-784,-1561,-2322,-3061,-3771,-4445,-5075,-5657,-6184,-6652,-7055,-7391,-7656,-7846,-7961,
        -8000,-7961,-7846,-7656,-7391,-7055,-6652,-6184,-5657,-5075,-4445,-3771,-3061,-2322,-1561,-784
    };
    int x = snd.pos++;
    int ramp = snd.length - 1 - x;
    if (ramp > x) ramp = x;
    int s = wave[snd.phase / 125u];
    snd.phase += snd.hz;
    if (snd.phase >= 8000) snd.phase -= 8000;
    return (int16_t)(ramp < 32 ? s * ramp / 32 : s);
}

static void pump(void)
{
    if (snd.state == IDLE) return;
    if (snd.state == LEAD) {
        if (!due(snd.at)) return;
        snd.state = FMRX_PcmStart() ? STREAM : BEEP;
        snd.timeout = gAppsUptimeMs + (ui.page==AIR ? 480000u : 22000u);
    }
    if (due(snd.timeout)) { audio_error=true; stop_sound(); return; }
    if (snd.state == BEEP) {           /* systems without the PCM output */
        if (!due(snd.at)) return;
        if (!segment()) { stop_sound(); return; }
        uint16_t ms = (snd.length + 4u) / 8u;
        if (snd.mark) RADIO_Beep(snd.hz, ms);
        snd.at += ms;
        return;
    }
    if (snd.state == TAIL) {
        if (due(snd.at)) stop_sound();
        return;
    }
    int room = 512 - (int)FMRX_PcmQueued();
    while (room > 0) {
        int16_t b[64];
        unsigned n=0, cap=room<64 ? (unsigned)room : 64u;
        while (n<cap) {
            if (snd.pos==snd.length && !segment()) break;
            unsigned take=snd.length-snd.pos;
            if (take>cap-n) take=cap-n;
            if (snd.mark) {
                for (unsigned j=0;j<take;++j) b[n+j]=sample();
            } else {
                memset(b+n,0,take*sizeof b[0]);
                snd.pos+=take;
            }
            n+=take;
        }
        if (!n) {
            if (!FMRX_PcmQueued()) {
                snd.state = TAIL;
                snd.at = gAppsUptimeMs + 30u;  /* let the DAC itself drain */
            }
            break;
        }
        if (FMRX_PcmPut(b, n) != n) { audio_error=true; stop_sound(); break; }
        room -= (int)n;
    }
}

/* Keep menu and display code compact on the radio's Clang toolchain.
   Do not change the SDK headers or the PCM generation loop. */
#if defined(__clang__)
#pragma clang attribute push(__attribute__((minsize)), apply_to=function)
#endif

static void go(enum Page p)
{
    stop_sound();
    ui.auto_next = ui.next_only = ui.redraw_grid = false;
    ui.pending = 0;
    ui.page = p;
    ui.editing=false;
    ui.cursor=ui.previous_row=0;
    if (p==HOME && ui.guided) { ui.guided=false; ui.session_ms=0; }
    ui.repaint = true;
}

/* ---- Error history and practice selection ---- */

/* Rank the whole history by misses/(tries+5). The five virtual successes
   damp sparse results. Display real counts and rates, never the estimate. */
static unsigned rate(int i,unsigned factor,unsigned smooth)
{
    uint32_t n=seen(i),bad=errors(i);
    while (n>400000u) { n>>=1; bad>>=1; }
    return n ? factor*bad/(n+smooth) : 0;
}
static void rank_list(void)
{
    ui.rows=ui.weak=ui.pos=0;
    for (int i=0;i<SIGN_COUNT;++i) {
        if (!seen(i)) continue;
        int j=ui.rows++;
        unsigned weight=rate(i,10000,5);
        while (j) {
            int k=ui.ranked[j-1];
            unsigned prev=rate(k,10000,5);
            if (prev>weight || (prev==weight && errors(k)>=errors(i))) break;
            ui.ranked[j--]=k;
        }
        ui.ranked[j]=i;
    }
    for (int j=0;j<ui.rows && ui.weak<5;j++) {
        int i=ui.ranked[j];
        if (i<cfg_now.stage && errors(i)) ui.focus[ui.weak++]=i;
    }
    go(RANK);
}
static void exposure(int i,bool ok)
{
    uint32_t n=seen(i),bad=errors(i);
    if (n==(ui.record_size==COMPACT ? 65535u : 0xffffffffu)) { n/=2; bad/=2; }
    counts(i,n+1,bad+!ok);
    changed();
}
static void practice_mark(int i, bool ok)
{
    int m = ui.mode-1;
    if (stats.extra[m] == 65535u) {
        stats.extra[m] /= 2;
        stats.right[m] /= 2;
    }
    ++stats.extra[m];
    if (ok) ++stats.right[m];
    if (i>=0) exposure(i,ok); /* CW text may include a sign outside this stage. */
    else changed();
}
static void self_play(void)
{
    go(SELF);
    play_batch();
}
static bool group_enabled(int g)
{
    for (const char *p=groups[g]; *p; ++p)
        if (lookup(*p)>=0) return true;
    return false;
}

/* Identify, Reflex and Test share the log. Identify alone cannot unlock a sign. */
static void remember(int id, char answer)
{
    if (stats.count<HISTORY) ++stats.count;
    for (int j=stats.count-1;j>0;--j) {
        stats.sent[j]=stats.sent[j-1]; stats.guess[j]=stats.guess[j-1];
    }
    stats.sent[0]=id; stats.guess[0]=answer;
}
static int practice_pick(void)
{
    int n=cfg_now.stage, newest=n-1;
    if (n>2) {
        int p=Random(10);
        if (p<(seen(newest)<12 ? 3 : 1)) return newest;
        if (p>=7) {
            /* Sample misses (including skips) from the last ten answers. */
            int chosen=-1, k=0;
            for (int i=0;i<stats.count;i++)
                if (symbol(stats.sent[i])!=stats.guess[i] && !Random(++k)) chosen=stats.sent[i];
            if (chosen>=0) return chosen;
        }
    }
    return Random(n);
}

enum Outcome { HIT_MISSED, HIT_FAST, HIT_SLOW, HIT_WRONG, HIT_REPLAY };

/* Pairs uses the most confused pair in recent answers.
   No live trial survives closing the app. Only the last completed report does. */
static struct {
    Options draft;
    Report r;
    uint8_t plan[100], field, pair[2], last_bar, outcome;
    char typed;
    uint8_t trouble[SIGN_COUNT];
    uint32_t opened, first, deadline, window, total_ms;
    uint16_t soft;
    bool repeated, selected, warning;
} run;
static bool confusion(void)
{
    unsigned best=0;
    for (int i=0;i<stats.count;i++) {
        char a=symbol(stats.sent[i]), b=stats.guess[i];
        if (!b || a==b) continue;
        unsigned n=0;
        for (int j=0;j<stats.count;j++) {
            char x=symbol(stats.sent[j]), y=stats.guess[j];
            if ((a==x && b==y)||(a==y && b==x)) ++n;
        }
        if (n>best) { best=n; run.pair[0]=stats.sent[i]; run.pair[1]=lookup(b); }
    }
    return best!=0;
}
static char decode_key(KEY_Code_t k,int d)
{
    if (k==KEY_EQUALS || d<0) return 0;
    if (cfg_now.stage<=10) {
        int j=d ? d-1 : 9;
        return j<cfg_now.stage ? symbol(j) : 0;
    }
    if (!d) return lookup('0')<0 ? 0 : '0';
    if (!ui.group) {
        if (group_enabled(d)) { ui.group=d; ui.redraw_grid=true; }
        return 0;
    }
    char c=d<=6 ? groups[ui.group][d-1] : 0;
    return c && lookup(c)>=0 ? c : 0;
}
static uint16_t window_ms(int pace, int adaptive)
{
    static const uint16_t times[4]={3000,2000,1200,800};
    return pace==4 ? 10u*adaptive : times[pace];
}
static void open_pace(int kind)
{
    go(PACE);
    ui.group=0;
    run.draft=opts;
    run.field=0;
    run.r.kind=kind;
}
static const uint8_t lengths[5]={10,20,30,50,100};
static int reflex_count(void) { return lengths[opts.group-1]; }
/* ---- Timed drills and guided checkpoints ---- */

static int newest_draws(void)
{
    return clamp((EXAM_COUNT-1+cfg_now.stage)/cfg_now.stage,5,EXAM_COUNT/2);
}
static void make_plan(void)
{
    /* A shuffled balanced deck. At high stages reserve exactly five draws
       for the newest symbol, even at stage 41. No untested old symbols. */
    int old=cfg_now.stage-1;
    int fresh=newest_draws();
    int offset=Random(old);   /* rotate the remainder across all old signs */
    for (int i=0;i<EXAM_COUNT;i++) run.plan[i]=i<fresh ? old : (i-fresh+offset)%old;
    for (int i=EXAM_COUNT-1;i;i--) {
        int j=Random(i+1);
        uint8_t v=run.plan[i]; run.plan[i]=run.plan[j]; run.plan[j]=v;
    }
}
static int target_count(void)
{
    if (ui.page==SUMMARY) return run.r.done;
    return run.r.kind==TEST_RUN ? EXAM_COUNT : reflex_count();
}
static bool fluent(const Report *r)
{
    return r->done && 10u*(r->good-r->replay)>=9u*r->done && 5u*r->instant>=4u*r->done;
}
static void record_percent(int good,int n)
{
    lesson_now.prev=100u*good/n;
    changed();
}
static bool resumable(void)
{
    const struct Resume *q=&ui.data.checkpoint;
    const Report *r=&q->partial;
    return ui.record_size==sizeof ui.data && q->goal==reflex_count() &&
        q->pace==opts.pace && q->blind==opts.blind && r->kind==REFLEX &&
        r->stage==cfg_now.stage && r->speed==opts.speed && r->done<=q->goal &&
        r->done && r->good+r->missed<=r->done && r->instant+r->slow+r->replay==r->good &&
        r->weak<cfg_now.stage && r->timed==r->instant+r->slow;
}
/* Save completed answers only. A paused COPY sheet is never committed, and
   an interrupted exam starts again with a fresh, balanced random order. */
static void remember_reflex(void)
{
    if (!ui.guided || run.r.kind!=REFLEX || ui.record_size!=sizeof ui.data) return;
    struct Resume *q=&ui.data.checkpoint;
    q->goal=reflex_count(); q->pace=opts.pace; q->blind=opts.blind;
    q->partial=run.r; q->total_ms=run.total_ms;
    memcpy(q->trouble,run.trouble,sizeof q->trouble);
}
static void timed_end(void)
{
    Report *r=&run.r;
    if (!ui.guided) return;
    ui.data.checkpoint.goal=0;
    record_percent(r->good-r->replay,r->done);
    lesson_now.focus=r->weak_count ? r->weak+1 : 0;
    if (r->kind==REFLEX) {
        lesson_now.ref=100u*r->instant/r->done;
        lesson_now.resume=QUICK;
        set_step(fluent(r)?LISTENING:REPAIR);
    } else if (qualified(r) && lesson_now.ref>=80 && lesson_now.ref<=100) {
        set_step(cfg_now.stage<limit()?ADVANCE:COMPLETE);
    } else {
        lesson_now.resume=QUICK;
        set_step(REPAIR);
    }
}
static void next_group(void)
{
    if (run.r.done>=target_count()) {
        go(SUMMARY);
        if (run.r.timed) run.r.average=run.total_ms/run.r.timed;
        last_report=run.r;
        opts.origin=ui.guided ? 1 : 0;
        timed_end();
        changed();
        return;
    }
    run.repeated=false;
    ui.group=0; ui.word_at=0;
    ui.count=1;
    int idx=run.r.kind==TEST_RUN ? run.plan[run.r.done] :
            run.r.kind==PAIRS ? run.pair[Random(2)] : ui.guided ? practice_pick() : Random(cfg_now.stage);
    ui.target=idx;
    ui.batch[0]=symbol(idx); run.typed='_';
    go(HEARING);
    play_batch();
}
static void apply_pace(void)
{
    if (opts.speed!=run.draft.speed) cfg_now.wpm=run.draft.speed;
    opts=run.draft;
    if (!resumable()) ui.data.checkpoint.goal=0;
    changed();
}
static void begin_train(void)
{
    int kind=run.r.kind;
    apply_pace();
    memset(&run,0,sizeof run);
    run.r.kind=kind; run.r.stage=cfg_now.stage;
    run.r.size=1;
    run.r.speed=opts.speed; run.r.effective=opts.effective;
    audio_error=false;
    if (kind==REFLEX && ui.guided && resumable()) {
        const struct Resume *q=&ui.data.checkpoint;
        run.r=q->partial; run.total_ms=q->total_ms;
        memcpy(run.trouble,q->trouble,sizeof run.trouble);
    }
    if (kind==TEST_RUN) make_plan();
    if (kind==PAIRS && !confusion()) { open_pace(REFLEX); return; }
    changed();
    next_group();
}
static void input_start(void)
{
    go(INPUTTING);
    ui.group=0;
    run.selected=false;
    run.opened=gAppsUptimeMs;
    run.soft=window_ms(run.r.kind==TEST_RUN ? opts.test_pace : opts.pace,opts.auto_ms10);
    run.window=run.soft+1000u;
    run.deadline=run.opened+run.window;
    run.last_bar=255;
}
static void submit_sign(char c)
{
    Report *r=&run.r;
    int id=ui.target;
    bool ok=c==ui.batch[0];
    if (!run.selected) run.first=gAppsUptimeMs;
    uint32_t ms=run.first-run.opened;
    run.typed=c?c:'_';
    r->done++; r->good+=ok;
    run.outcome=!c ? HIT_MISSED : !ok ? HIT_WRONG : run.repeated ? HIT_REPLAY :
                ms<=run.soft ? HIT_FAST : HIT_SLOW;
    if (run.outcome!=HIT_FAST) {
        run.trouble[id]+=ok?1:2;
        if (run.trouble[id]>r->weak_count) { r->weak=id; r->weak_count=run.trouble[id]; }
    }
    if (id==cfg_now.stage-1) { r->fresh++; r->fresh_ok+=ok; }
    if (!c) r->missed++;
    if (ok) {
        if (run.repeated) r->replay++;
        else {
            if (ms<=run.soft) r->instant++; else r->slow++;
            r->timed++; run.total_ms+=ms;
        }
    }
    if (opts.pace==4 && r->kind!=TEST_RUN && !run.repeated) {
        opts.auto_ms10=clamp(opts.auto_ms10+(!ok?15:ms>run.soft?6:ms*4<run.soft*3u?-4:0),80,250);
    }
    remember(id,c);
    exposure(id,ok);
    remember_reflex();
    ui.group=0;
    if (r->kind==TEST_RUN) { next_group(); return; }
    go(REVIEW);
    ui.auto_next=ui.guided || cfg_now.autoplay;
    /* Short confirmation only for a quick, unassisted answer. */
    bool clean=run.outcome==HIT_FAST;
    ui.next_ms=gAppsUptimeMs+(clean ? clamp(cfg_now.pause,200,350) : cfg_now.pause);
}
/* COPY queues each sign and the following gap into the same PCM stream.
   Row offsets are the sole source of truth for playback and marking. */
static struct {
    uint8_t marks[20], offset[21], row, checked, field, speed, eff, good, fresh, hit;
    uint8_t groups, width, flags, next_row, total;
} copy;
static void paper_setup(void)
{
    go(PAPER);
    memset(&copy,0,sizeof copy);
    copy.speed=opts.speed; copy.eff=opts.effective;
    copy.groups=lesson_now.groups;
    copy.width=lesson_now.width;
    copy.flags=lesson_now.flags;
}
static void copy_shape(uint8_t *groups_out,uint8_t *width_out,uint8_t *flags_out)
{
    static const uint8_t rows[]={1,1,1,1,3,5,10};
    static const uint8_t width[]={2,3,4,5,5,5,5};
    int i=clamp(lesson_now.step,0,6);
    bool custom=(lesson_now.flags&CUSTOM)!=0;
    *groups_out=custom?lesson_now.groups:rows[i];
    *width_out=custom?lesson_now.width:width[i];
    *flags_out=custom?lesson_now.flags:i>=5?VARIABLE:0;
}
static void guided_copy(void)
{
    paper_setup();
    copy_shape(&copy.groups,&copy.width,&copy.flags);
    if (!(lesson_now.flags&CUSTOM) && lesson_now.step>6)
        copy.eff=clamp(opts.effective+2*(lesson_now.step-6),5,opts.speed);
}
/* The next boundary is monotonic. offset[groups] is the end sentinel. */
static bool next_in_copy(int i)
{
    snd.code=code_for(symbol(run.plan[i]));
    if (i!=copy.offset[copy.next_row]) return false;
    ++copy.next_row;
    return true;
}
static void apply_copy(void)
{
    if (opts.speed!=copy.speed) cfg_now.wpm=copy.speed;
    opts.speed=copy.speed; opts.effective=copy.eff;
    lesson_now.groups=copy.groups; lesson_now.width=copy.width;
    lesson_now.flags=copy.flags;
    if (!resumable()) ui.data.checkpoint.goal=0;
    changed();
}
static void play_lesson(void)
{
    if (!ui.guided) apply_copy();
    copy.offset[0]=0;
    for (int i=0;i<copy.groups;i++) {
        int n=(copy.flags&VARIABLE) ? 2+Random(copy.width-1) : copy.width;
        copy.offset[i+1]=copy.offset[i]+n;
    }
    copy.total=copy.offset[copy.groups];
    for (int i=0;i<copy.total;i++) run.plan[i]=Random(cfg_now.stage);
    if (ui.guided) run.plan[Random(copy.total)]=cfg_now.stage-1;
    go(AIR);
    play(symbol(run.plan[0]),&cfg_now);
    snd.at=gAppsUptimeMs+900u;
    spacing(copy.speed,copy.eff);
    snd.count=copy.total;
    copy.next_row=1;
}
static bool copy_target_met(void)
{
    return copy.total && 10u*copy.good>=9u*copy.total;
}
static void grade_sheet(void)
{
    int missed=0;
    for (int j=0;j<copy.groups;j++) {
        for (int i=copy.offset[j];i<copy.offset[j+1];i++) {
            int id=run.plan[i];
            bool ok=!(copy.marks[j] & (1u<<(i-copy.offset[j])));
            if (!ok) missed=id+1;
            copy.good+=ok;
            if (id==cfg_now.stage-1) { ++copy.fresh; copy.hit+=ok; }
            exposure(id,ok);
        }
    }
    if (ui.guided) {
        record_percent(copy.good,copy.total);
        if (!(copy.flags&CUSTOM)) {
            if (copy_target_met() && lesson_now.step<21 &&
                    (lesson_now.step<6 || copy.eff<copy.speed)) lesson_now.step++;
            else if (lesson_now.step && 5u*copy.good<4u*copy.total) lesson_now.step--;
        }
        if (missed) lesson_now.focus=missed;
        lesson_now.resume=EXAM;
        set_step(lesson_now.focus ? REPAIR : EXAM);
    }
    go(TOTAL);
}
static void adjust_pace(int d)
{
    Options *o=&run.draft;
    switch(run.field) {
    case 1:
        o->speed=clamp(o->speed+d,12,35);
        if (o->effective>o->speed) o->effective=o->speed;
        break;
    case 2: o->group=clamp(o->group+d,1,5); break;
    case 3: o->pace=cycle(o->pace+d,5); break;
    case 4: o->blind^=1; break;
    }
}
static void coach_card(void);
static void launch_step(void);
static void continue_lesson(void)
{
    /* A passed guided exam is pending until explicitly accepted. */
    if (lesson_now.phase==ADVANCE && cfg_now.stage<limit()) launch_step();
    else coach_card();
}
/* Time the first valid key after the audio drains (or the next prompt).
   Allow another 3 s for the second tap. Backtracking never resets the clock. */
static void train_key(KEY_Code_t k,int d)
{
    bool menu=k==KEY_ACT_MENU, star=k==KEY_STAR;
    if (ui.page==INPUTTING) {
        if (due(run.deadline)) { submit_sign(0); return; }
        if (star && run.r.kind!=TEST_RUN && !run.repeated) {
            run.repeated=true; ui.group=0;
            go(HEARING); play_batch(); return;
        }
        if (k==KEY_EQUALS) { if (run.r.kind==TEST_RUN) submit_sign(0); return; }
        bool had=ui.group!=0;
        char c=decode_key(k,d);
        if (c) {
            if (c=='0' && had) {
                /* A group tap is never a shortcut for the direct zero key. */
                run.selected=false;
                if (due(run.opened+run.soft+1000u)) c=0;
            }
            submit_sign(c);
        } else if (!had && ui.group) {
            run.first=gAppsUptimeMs; run.selected=true;
            run.window=3000u; run.deadline=run.first+run.window;
            ui.repaint=true;
        }
    } else if (ui.page==REVIEW) {
        if (menu) next_group();
        else if (star) { ui.auto_next=false; play_batch(); ui.repaint=true; }
    }
}

static int study_count(void) { return lesson_now.phase==STUDY ? 10 : 6; }
static void ask(void)
{
    if (ui.mode == CW_TEXT) {
        ui.marks = ui.word_at = 0;
        {
            /* The full bank is available even at stage 2. Skip the last
               item when drawing again. Replays don't change the draw. */
            unsigned n=Random(N_CALLS-(ui.last_call!=0));
            if (ui.last_call && n+1>=ui.last_call) ++n;
            ui.last_call=n+1;
            ui.count=0;
            for (const char *p=calls[n]; *p; ++p) {
                if (*p==' ') ui.word_at=ui.count;
                else if (ui.count<5) ui.batch[ui.count++]=*p;
            }
        }
        self_play();
        return;
    }
    if (ui.guided && lesson_now.done>=study_count()) {
        record_percent(lesson_now.good,lesson_now.done);
        int next=lesson_now.resume;
        if (lesson_now.phase==WARM && next==STUDY) lesson_now.prev=255;
        if (lesson_now.phase==STUDY)
            next=lesson_now.good>=8 ? QUICK : STUDY;
        if (lesson_now.phase==REPAIR) lesson_now.focus=0;
        set_step(next);
        coach_card();
        return;
    }
    bool fast = ui.page == ASK;
    bool grouped = ui.group != 0;
    go(ASK);
    ui.idle=0;
    ui.group = 0;
    ui.target = ui.mode == FOCUS && ui.weak && Random(2)
                ? ui.focus[Random(ui.weak)] : ui.mode==CHECKED ? practice_pick() : Random(cfg_now.stage);
    if (ui.guided) {
        if (lesson_now.phase==WARM) {
            int n=cfg_now.stage>2 ? cfg_now.stage-1 : 2;
            ui.target=Random(n);
            if (ui.weak && (lesson_now.done&1)) {
                int i=ui.focus[Random(ui.weak)];
                if (i<n) ui.target=i;
            }
        }
        if (lesson_now.phase==STUDY && !(lesson_now.done%3))
            ui.target=cfg_now.stage==2 ? (lesson_now.done/3)%2 : cfg_now.stage-1;
        if (lesson_now.phase==REPAIR && lesson_now.focus && !(lesson_now.done%2))
            ui.target=lesson_now.focus-1;
    }
    ui.next_only = fast;
    /* Only the next question on the same screen can reuse the footer. */
    ui.redraw_grid = fast && grouped;
    play(symbol(ui.target), &cfg_now);
}
static void start_mode(enum Mode m)
{
    ui.mode = m;
    ui.have_last = false;
    ask();
}
static void level(void)
{
    go(LEVEL);
    ui.pos = cfg_now.stage;
}
static void answer(char c)
{
    bool ok = c == symbol(ui.target);
    ui.last_id = ui.target;
    ui.last_answer = c;
    ui.have_last = true;
    if (ui.mode == CHECKED) {
        if (stats.total == 65535u) { stats.total /= 2; stats.good /= 2; }
        ++stats.total;
        if (ok) ++stats.good;
        remember(ui.target,c);
        exposure(ui.target,ok);
    } else practice_mark(ui.target,ok);
    if (ui.guided) {
        lesson_now.done++;
        lesson_now.good+=ok;
        if (!ok) lesson_now.focus=ui.target+1;
    }
    bool show = ui.guided ? !ok : cfg_now.feedback == ALWAYS || (!ok && cfg_now.feedback == MISTAKES);
    if (!show) {
        if (ui.guided || cfg_now.autoplay) ask();
        else go(WAITING);
        return;
    }
    go(RESULT);
    ui.auto_next = ui.guided || cfg_now.autoplay;
    ui.next_ms = gAppsUptimeMs + cfg_now.pause;
    /* Reinforce the right sound while its letter is visible. This replay
       never earns an attempt. A deliberate MENU can still move on. */
    if (!ok) play(symbol(ui.target),&cfg_now);
}

/* Only score a valid sign. Queue early answers while the tone drains. */
static void select_answer(KEY_Code_t k, int d)
{
    if (ui.pending) return;
    char c=decode_key(k,d);
    if (!c) return;
    if (snd.state==IDLE) answer(c);
    else if (snd.state!=LEAD) ui.pending=(uint8_t)c;
}
static void adjust(int dir)
{
    Config *v = &ui.draft;
    switch (ui.field) {
    case 1: v->wpm = clamp(v->wpm+dir,12,35); break;
    case 2: v->hz = clamp(v->hz+dir*10,400,900); break;
    case 3: v->feedback = cycle(v->feedback+dir,3); break;
    case 4: v->pause = clamp(v->pause+dir*100,200,4000); break;
    case 5: v->course ^= 1; break;
    case 6: v->autoplay ^= 1; break;
    case 7: v->recall = clamp(v->recall+dir,3,40); break;
    case 8: v->space = clamp(v->space+dir,0,20); break;
    }
}
static void resume_ask(void)
{
    go(ASK);
    ui.idle=0;
    ui.group = 0;
    play(symbol(ui.target), &cfg_now);
}
static void preview_sign(void)
{
    ui.word_at=0;
    ui.count=cfg_now.stage==2 ? 2 : 3;
    for (int j=0;j<ui.count;j++) ui.batch[j]=symbol(cfg_now.stage==2 ? j : cfg_now.stage-1);
    play_batch();
}
static void coach_card(void)
{
    ui.guided=true;
    ui.session_ms=lesson_now.seconds*1000u;
    ui.group=0;
    if (lesson_now.seconds>=900) { go(SESSION); return; }
    if (lesson_now.phase==LISTENING) guided_copy();
    go(CARD);
    if (lesson_now.phase==STUDY && !lesson_now.done) preview_sign();
}
static void launch_step(void)
{
    switch (lesson_now.phase) {
    case WARM: case STUDY: case REPAIR:
        if (lesson_now.phase!=STUDY) rank_list();
        start_mode(lesson_now.phase==REPAIR ? FOCUS : CHECKED);
        break;
    case QUICK: case EXAM:
        open_pace(lesson_now.phase==QUICK ? REFLEX : TEST_RUN);
        begin_train();
        break;
    case LISTENING: play_lesson(); break;
    case ADVANCE:
        if (cfg_now.stage<limit()) ++cfg_now.stage;
        clear_stage(); set_step(STUDY); coach_card();
        break;
    case COMPLETE:
        restart_path(); coach_card();
        break;
    }
}
static void new_session(void)
{
    lesson_now.seconds=ui.fraction=0;
    if (lesson_now.rounds<255) ++lesson_now.rounds;
    if (lesson_now.phase==QUICK || lesson_now.phase==LISTENING || lesson_now.phase==EXAM) {
        lesson_now.resume=lesson_now.phase;
        set_step(WARM);
    }
    changed();
    coach_card();
}
/* ---- Menus and key dispatch ---- */

static void settings(void) { ui.draft=cfg_now; ui.field=1; go(SETUP); }
enum { PRACTICE_COUNT=5 };
static void practice(int d)
{
    if (d==1) start_mode(CHECKED);
    else if (d==2) open_pace(REFLEX);
    else if (d==3) paper_setup();
    else if (d==4) start_mode(CW_TEXT);
    else if (d==5) open_pace(TEST_RUN);
}
static void commit_setting(void)
{
    if (ui.page==PAPER) apply_copy();
    else if (ui.page==PACE) apply_pace();
    else {
        if (ui.draft.course!=cfg_now.course) { ui.draft.stage=2; reorder(); clear_stage(); }
        if (cfg_now.wpm!=ui.draft.wpm) {
            opts.speed=ui.draft.wpm;
            if (opts.effective>opts.speed) opts.effective=opts.speed;
        }
        cfg_now=ui.draft;
        if (!resumable()) ui.data.checkpoint.goal=0;
        changed();
    }
    ui.editing=false;
}
static void adjust_copy(int dir)
{
    switch (copy.field) {
    case 1: copy.groups=clamp(copy.groups+dir,1,20); break;
    case 2: copy.width=clamp(copy.width+dir,2,5); break;
    case 3: copy.flags^=VARIABLE; break;
    case 4: copy.speed=clamp(copy.speed+dir,12,35); break;
    case 5: copy.eff=clamp(copy.eff+dir,5,copy.speed); break;
    case 6: copy.flags^=CUSTOM; break;
    }
    if (copy.eff>copy.speed) copy.eff=copy.speed;
}
/* The highlighted row is a navigation target. Only a highlighted value
   changes with the arrows. Start is row 0 on the practice screens. */
static void settings_key(KEY_Code_t k,int d,int dir)
{
    bool setup=ui.page==SETUP, paper=ui.page==PAPER;
    uint8_t *field=setup ? &ui.field : paper ? &copy.field : &run.field;
    int rows=setup ? 9 : paper ? 6 : run.r.kind==TEST_RUN ? 0 : 4;
    bool last=!setup && !paper && last_report.done;
    ui.repaint=true;
    if (setup) stop_sound();
    if (k==KEY_ACT_EXIT) {
        if (setup) ui.draft=cfg_now;
        else if (paper) { int row=copy.field; paper_setup(); copy.field=row; }
        else run.draft=opts;
        ui.editing=false;
        return;
    }
    if (dir) {
        if (!ui.editing) {
            int first=setup ? 1 : 0;
            *field=first+cycle(*field-first-dir,rows+1+last-first);
        } else if (setup) adjust(dir);
        else if (paper) adjust_copy(dir);
        else adjust_pace(dir);
        return;
    }
    if (k==KEY_STAR) {
        if (setup) play('K',&ui.draft);
        else if (rows) { commit_setting(); go(HOME); }
        return;
    }
    if (k==KEY_ACT_MENU) {
        if (ui.editing) { commit_setting(); return; }
        d=*field>rows ? 6 : *field;
    }
    if (!setup && d==0) {
        if (paper) play_lesson();
        else begin_train();
    } else if (last && d==6) {
        if (ui.editing) commit_setting();
        run.r=last_report; go(SUMMARY);
    } else if (d>=1 && d<=rows) {
        /* Digits switch directly between fields. A course change restarts
           the stage, so always require an explicit MENU for that change. */
        if (ui.editing) {
            if (*field==d || (setup && ui.draft.course!=cfg_now.course)) return;
            commit_setting();
        }
        *field=d;
        if (setup && d==9) { ui.pos=ui.draft.lang; go(LANG); }
        else ui.editing=true;
    }
}
/* Shared navigation. No page-range comparisons: adding a page cannot
   silently redirect its keys to a different exercise. */
static void scroll_menu(int dir,int n)
{
    if (!ui.repaint && (ui.page==HOME || ui.page==MORE))
        ui.previous_row=ui.cursor+1;
    ui.cursor=cycle(ui.cursor-dir,n);
    ui.repaint=true;
}
static void progress_key(int d, int dir, bool menu)
{
    if (dir) {
        do scroll_menu(dir,5); while (ui.cursor==3 && !last_report.done);
        return;
    }
    if (menu) d=ui.cursor==4 ? 0 : ui.cursor+1;
    if (d==0) go(RESET);
    else if (d==1) continue_lesson();
    else if (d==2) rank_list();
    else if (d==3) level();
    else if (d==4 && last_report.done) { run.r=last_report; go(SUMMARY); }
}
static void results_key(KEY_Code_t k,int d,int dir)
{
    bool timed=ui.page==SUMMARY;
    bool offer_copy=timed && !ui.guided && run.r.kind==REFLEX;
    if (dir) { scroll_menu(dir,offer_copy?3:2); return; }
    bool menu=k==KEY_ACT_MENU;
    if (menu && ui.cursor) {
        d=ui.cursor==1 ? 2 : 6;
        menu=false;
    }
    if (d==2) { ui.guided=false; rank_list(); }
    else if (menu && ui.guided) {
        if (timed) continue_lesson();
        else coach_card();
    } else if (!ui.guided && ((d==6 && offer_copy) || (!timed && (menu || d==6)))) {
        paper_setup();
    } else if (timed && k==KEY_STAR && run.r.weak_count) {
        play(symbol(run.r.weak),&cfg_now);
        snd.unit=(9600u+run.r.speed/2u)/run.r.speed;
    } else if (timed && !ui.guided && (menu || d==1)) {
        open_pace(run.r.kind==PAIRS && !confusion() ? REFLEX : run.r.kind);
    }
}
static AppsResult_t back_key(void)
{
    switch (ui.page) {
    case HOME:
        if (save()) return APPS_EXIT;
        go(UNSAVED);
        break;
    case UNSAVED: return APPS_EXIT;
    case LANG: go(SETUP); break;
    case RESET: case LEVEL: go(PROGRESS); break;
    case PREVIOUS: resume_ask(); break;
    case ASK: case RESULT: case WAITING:
        if (ui.page==ASK && ui.group) {
            ui.group=ui.pending=0;
            ui.redraw_grid=true;
        } else if (!ui.guided && ui.mode==FOCUS) rank_list();
        else go(HOME);
        break;
    case INPUTTING:
        if (!ui.group) { go(HOME); break; }
        /* Backtracking never resets the original response clock. */
        ui.group=0;
        run.selected=false;
        run.window=run.soft+1000u;
        run.deadline=run.opened+run.window;
        ui.redraw_grid=ui.repaint=true;
        break;
    default: go(HOME); break;
    }
    return APPS_STAY;
}
static AppsResult_t key(KEY_Code_t k)
{
    int d=KEY_Digit(k);
    int dir=k==KEY_ACT_UP ? 1 : k==KEY_ACT_DOWN ? -1 : 0;
    bool menu=k==KEY_ACT_MENU, star=k==KEY_STAR;
    if (ui.page==HOME) {
        if (audio_error) ui.repaint=true;
        audio_error=false;
        ui.group=0;
    }
    if (ui.guided && ui.page==ASK) ui.idle=0;
    if (k==KEY_ACT_EXIT && !ui.editing) return back_key();
    switch (ui.page) {
    case SETUP: case PAPER: case PACE:
        settings_key(k,d,dir);
        break;
    case MORE:
        if (dir) scroll_menu(dir,PRACTICE_COUNT);
        else practice(menu?ui.cursor+1:d);
        break;
    case PROGRESS: progress_key(d,dir,menu); break;
    case SESSION: if (menu) new_session(); break;
    case CARD:
        if (menu) launch_step();
        else if (star && lesson_now.phase==STUDY) preview_sign();
        break;
    case AIR:
        if (snd.state==IDLE && menu) go(SHEET);
        break;
    case SHEET:
        if (d>=1 && d<=copy.offset[copy.row+1]-copy.offset[copy.row])
            copy.marks[copy.row]^=1u<<(d-1);
        else if (dir) copy.row=clamp(copy.row-dir,0,copy.checked);
        else if (menu) {
            if (copy.row+1==copy.groups) { grade_sheet(); break; }
            if (++copy.row>copy.checked) copy.checked=copy.row;
        }
        ui.repaint=true;
        break;
    case TOTAL: case SUMMARY: results_key(k,d,dir); break;
    case HEARING: break;
    case INPUTTING: case REVIEW: train_key(k,d); break;
    case HOME:
        if (dir) { scroll_menu(dir,6); break; }
        if (menu) d=ui.cursor+1;
        if (d==1) continue_lesson();
        else if (d==2) go(PROGRESS);
        else if (d==3) rank_list();
        else if (d==4) go(MORE);
        else if (d==5) { ui.pos=cfg_now.stage-1; go(BOOK); }
        else if (d==6) settings();
        else if (d==7) paper_setup();
        else if (d==8 || d==9) open_pace(d==9 ? TEST_RUN : REFLEX);
        else if (k==KEY_EQUALS) start_mode(CHECKED);
        else if (star) preview_sign();
        break;
    case LANG:
        if (d>=1 && d<=8) ui.pos=d-1;
        if (dir) ui.pos=cycle(ui.pos-dir,8);
        if (menu || (d>=1 && d<=8)) {
            ui.draft.lang=ui.pos;
            ui.field=9;
            commit_setting();
            go(SETUP);
        }
        ui.repaint=true;
        break;
    case LEVEL:
        if (dir) {
            stop_sound();
            ui.pos=clamp(ui.pos+dir,2,limit());
            ui.repaint=true;
        } else if (star) {
            ui.word_at=0; ui.count=3;
            for (int j=0;j<3;j++) ui.batch[j]=symbol(ui.pos==2 ? j%2 : ui.pos-1);
            play_batch();
        }
        else if (menu) {
            if (ui.pos!=cfg_now.stage) { cfg_now.stage=ui.pos; clear_stage(); }
            go(HOME);
        }
        break;
    case RANK:
    case BOOK: {
        int n = ui.page==RANK ? ui.rows : limit();
        if (!n) break;
        if (dir) {
            stop_sound();
            if (ui.page==BOOK) ui.pos=cycle(ui.pos+dir,n);
            else if (ui.cursor) { ui.cursor=0; ui.pos=dir>0 ? n-1 : 0; }
            else if ((ui.pos-dir<0 || ui.pos-dir>=n) && confusion()) ui.cursor=1;
            else ui.pos=cycle(ui.pos-dir,n);
            ui.repaint=true;
        } else if (ui.page==RANK && (d==1 || (menu && ui.cursor)) && confusion()) {
            open_pace(PAIRS);
        } else if (ui.page==RANK && menu) {
            if (ui.weak) start_mode(FOCUS);
        } else if ((star || menu) && !ui.cursor)
            play(symbol(ui.page==RANK ? ui.ranked[ui.pos] : ui.pos),&cfg_now);
        break;
    }
    case ASK:
        if (menu && ui.have_last) go(PREVIOUS);
        else if (star || menu) {
            if (snd.state==IDLE) play(symbol(ui.target),&cfg_now);
        } else select_answer(k,d);
        break;
    case PREVIOUS:
        if (menu) resume_ask();
        else if (star) play(symbol(ui.last_id),&cfg_now);
        break;
    case WAITING:
        if (menu) ask();
        else if (star) { go(RESULT); play(symbol(ui.last_id),&cfg_now); }
        break;
    case RESULT:
        if (star) {
            ui.auto_next=false;
            play(symbol(ui.last_id), &cfg_now);
            ui.repaint=true;
        } else if (menu) ask();
        break;
    case SELF:
        if (snd.state==IDLE) {
            if (star) self_play();
            else if (menu) go(CHECK);
        }
        break;
    case CHECK:
        if (star) self_play();
        else if (d>=1 && d<=ui.count) {
            ui.marks ^= 1u<<(d-1);
            ui.repaint=true;
        } else if (menu) {
            for (int i=0;i<ui.count;++i) practice_mark(lookup(ui.batch[i]),!(ui.marks & (1u<<i)));
            ask();
        }
        break;
    case RESET:
        if (menu) {
            cfg_now.stage=2;
            opts.auto_ms10=200;
            clear_score();
            go(HOME);
        }
        break;
    case UNSAVED:
        if (menu && save()) return APPS_EXIT;
        if (d==1) go(HOME);
        break;
    }
    return APPS_STAY;
}

/* ---- Localized strings and shared display helpers ---- */

static const char lang_id[8][3] = { "EN","ES","DE","PL","CS","RU","IT","FR" };
/* Eight NUL-separated translations per label, in firmware language order.
   Store offsets instead of pointers so the loader needs no relocations here. */
#define LABELS(X) \
    X(T_START, "START\0INICIO\0START\0START\0START\0СТАРТ\0VIA\0DÉBUT") \
    X(T_STAGE, "STAGE\0NIVEL\0STUFE\0ETAP\0STUPEŇ\0ЭТАП\0FASE\0NIVEAU") \
    X(T_SET, "SETUP\0AJUSTES\0OPTIONEN\0OPCJE\0VOLBY\0НАСТР.\0OPZIONI\0RÉGLAGES") \
    X(T_MANUAL, "SET STAGE\0IR A NIV.\0STUFE >\0ETAP >\0STUPEŇ >\0К ЭТАПУ\0FASE >\0NIVEAU >") \
    X(T_EDIT, "EDIT\0EDITAR\0ÄNDERN\0ZMIEŃ\0ZMĚNIT\0ИЗМ.\0CAMBIA\0MODIF.") \
    X(T_CHANGE, "CHANGE STAGE TO\0CAMBIAR A NIVEL\0STUFE ÄNDERN AUF\0ZMIEŃ ETAP NA\0ZMĚNIT ETAPU NA\0СМЕНИТЬ ЭТАП НА\0PASSA ALLA FASE\0PASSER AU NIVEAU") \
    X(T_ERRORS, "ERRORS\0ERRORES\0FEHLER\0BŁĘDY\0CHYBY\0ОШИБКИ\0ERRORI\0ERREURS") \
    X(T_COPY, "COPY\0COPIA\0KOPIE\0ODBIÓR\0PŘÍJEM\0ПРИЕМ\0COPIA\0COPIE") \
    X(T_ZERO, "RESET\0BORRAR\0LÖSCHEN\0WYZERUJ\0SMAZAT\0СБРОС\0AZZERA\0EFFACER") \
    X(T_TONE, "TONE\0TONO\0TON\0TON\0TÓN\0ТОН\0TONO\0TON") \
    X(T_SHOW, "SHOW\0MOSTRAR\0ANZEIGE\0POKAŻ\0UKÁZAT\0ПОКАЗ\0MOSTRA\0AFFICHER") \
    X(T_PAUSE, "PAUSE\0PAUSA\0PAUSE\0PAUZA\0PAUZA\0ПАУЗА\0PAUSA\0PAUSE") \
    X(T_ORDER, "ORDER\0ORDEN\0FOLGE\0KOLEJNOŚĆ\0POŘADÍ\0КУРС\0ORDINE\0ORDRE") \
    X(T_REVEAL, "REVEAL\0RESPUESTA\0AUFLÖSUNG\0ODPOWIEDŹ\0ODPOVĚĎ\0ОТКРЫТЬ\0RISPOSTA\0RÉPONSE") \
    X(T_GAP, "EXTRA GAP\0PAUSA +\0ABSTAND +\0ODSTĘP +\0MEZERA +\0ИНТЕРВАЛ+\0SPAZIO +\0ESPACE +") \
    X(T_ALL, "ALL\0TODO\0ALLE\0WSZYSTKO\0VŠE\0ВСЕ\0TUTTO\0TOUT") \
    X(T_OFF, "OFF\0NO\0AUS\0WYŁ.\0VYP.\0ВЫКЛ\0NO\0NON") \
    X(T_HEAR, "LISTEN\0ESCUCHA\0HÖREN\0SŁUCHAJ\0POSLOUCHEJ\0СЛУШАЙТЕ\0ASCOLTA\0ÉCOUTEZ") \
    X(T_ANSWER, "ANSWER\0RESPUESTA\0ANTWORT\0ODPOWIEDŹ\0ODPOVĚĎ\0ОТВЕТ\0RISPOSTA\0RÉPONSE") \
    X(T_AGAIN, "PLAY\0OÍR\0TON\0GRAJ\0HRÁT\0ЗВУК\0SUONA\0SON") \
    X(T_SKIP, "SKIP\0SALTAR\0WEITER\0POMIŃ\0PŘESKOČ\0ПРОПУСК\0SALTA\0PASSER") \
    X(T_NEXT, "NEXT\0SIGUIENTE\0WEITER\0DALEJ\0DALŠÍ\0ДАЛЬШЕ\0AVANTI\0SUITE") \
    X(T_LAST, "LAST\0ANTERIOR\0ZULETZT\0OSTATNI\0MINULÝ\0ПРОШЛЫЙ\0ULTIMO\0AVANT") \
    X(T_PASS, "PASSED\0SUPERADO\0BESTANDEN\0ZALICZONE\0SPLNĚNO\0ПРОЙДЕНО\0SUPERATO\0RÉUSSI") \
    X(T_PRACTICE, "PRACTICE\0PRACTICAR\0ÜBEN\0ĆWICZ\0CVIČIT\0ПРАКТИКА\0ESERCIZI\0EXERCICE") \
    X(T_EMPTY, "NO DATA\0SIN DATOS\0KEINE DATEN\0BRAK DANYCH\0BEZ DAT\0НЕТ ДАННЫХ\0NESSUN DATO\0AUCUNE DONNÉE") \
    X(T_NOSAVE, "NOT SAVED\0SIN GUARDAR\0NICHT GESPEICHERT\0NIE ZAPISANO\0NEULOŽENO\0НЕ СОХРАНЕНО\0NON SALVATO\0NON ENREGISTRÉ") \
    X(T_MARK, "MARK YOUR MISTAKES\0MARCA TUS ERRORES\0MARKIERE DEINE FEHLER\0ZAZNACZ SWOJE BŁĘDY\0OZNAČ SVÉ CHYBY\0ОТМЕТЬТЕ СВОИ ОШИБКИ\0SEGNA I TUOI ERRORI\0NOTEZ VOS ERREURS") \
    X(T_SEEN, "TRIES\0INTENTOS\0VERSUCHE\0PRÓBY\0POKUSY\0ПОПЫТКИ\0PROVE\0ESSAIS") \
    X(T_GOAL, "GOAL\0META\0ZIEL\0CEL\0CÍL\0ЦЕЛЬ\0META\0BUT") \
    X(T_WRITE, "WRITE ON PAPER\0ESCRIBE EN PAPEL\0AUFSCHREIBEN\0ZAPISZ NA KARTCE\0ZAPIŠ NA PAPÍR\0ЗАПИШИТЕ НА БУМАГЕ\0SCRIVI SU CARTA\0NOTEZ SUR PAPIER") \
    X(T_SPEED, "CHAR WPM\0SIGNO WPM\0ZEICHEN WPM\0ZNAK WPM\0ZNAK WPM\0ЗНАК WPM\0SEGNO WPM\0SIGNE WPM") \
    X(T_EFF, "EFF WPM\0RITMO WPM\0EFF WPM\0TEMPO WPM\0TEMPO WPM\0ТЕМП WPM\0RITMO WPM\0EFF WPM") \
    X(T_BLIND, "BLIND\0A CIEGAS\0BLIND\0BEZ MAPY\0NASLEPO\0ВСЛЕПУЮ\0AL BUIO\0AVEUGLE") \
    X(T_MISSED, "MISSED\0OMITIDO\0VERPASST\0POMINIĘTE\0VYNECHÁNO\0ПРОПУСК\0SALTATO\0OMIS") \
    X(T_FAST, "FAST\0RÁPIDO\0SCHNELL\0SZYBKO\0RYCHLE\0БЫСТРО\0RAPIDO\0RAPIDE") \
    X(T_SLOW, "SLOW\0LENTO\0LANGSAM\0WOLNO\0POMALU\0МЕДЛЕННО\0LENTO\0LENT") \
    X(T_WRONG, "WRONG\0ERROR\0FALSCH\0BŁĄD\0CHYBA\0ОШИБКА\0ERRORE\0FAUX") \
    X(T_REPLAY, "REPLAY\0REPETIR\0WIEDER\0POWTÓRKA\0ZNOVU\0ПОВТОР\0RIPETI\0REJOUER") \
    X(T_RETRY, "RETRY\0REPETIR\0NOCHMAL\0POWTÓRZ\0ZNOVU\0ЕЩЕ РАЗ\0RIPROVA\0REFAIRE") \
    X(T_IDENTIFY, "IDENTIFY\0IDENTIFICAR\0ERKENNEN\0ROZPOZNAJ\0ROZPOZNAT\0УЗНАЙ ЗНАК\0RICONOSCI\0IDENTIFIER") \
    X(T_OWN_PACE, "ANSWER AT YOUR PACE\0RESPONDE A TU RITMO\0OHNE ZEITDRUCK\0BEZ PRESJI CZASU\0BEZ ČASOVÉHO LIMITU\0ОТВЕЧАЙ БЕЗ СПЕШКИ\0RISPONDI CON CALMA\0À VOTRE RYTHME") \
    X(T_REFLEX, "REFLEX\0REFLEJOS\0REFLEX\0REFLEKS\0REFLEX\0РЕАКЦИЯ\0RIFLESSI\0RÉFLEXE") \
    X(T_EXAM, "TEST\0PRUEBA\0TEST\0TEST\0TEST\0ТЕСТ\0TEST\0TEST") \
    X(T_PAIR, "PAIRS\0PARES\0PAARE\0PARY\0PÁRY\0ПАРЫ\0COPPIE\0PAIRES") \
    X(T_NEW, "NEW\0NUEVO\0NEU\0NOWY\0NOVÝ\0НОВЫЙ\0NUOVO\0NOUVEAU") \
    X(T_ALLTIME, "ALL STAGES\0TODOS LOS NIVELES\0ALLE STUFEN\0WSZYSTKIE ETAPY\0VŠECHNY STUPNĚ\0ВСЕ ЭТАПЫ\0TUTTE LE FASI\0TOUS NIVEAUX") \
    X(T_ON, "ON\0SÍ\0AN\0WŁ.\0ANO\0ВКЛ\0SI\0OUI") \
    X(T_SAVE, "SAVE\0GUARDAR\0SPEICHERN\0ZAPISZ\0ULOŽIT\0СОХРАНИТЬ\0SALVA\0SAUVER") \
    X(T_RESETALL, "ERASE ALL PROGRESS?\0BORRAR TODO PROGRESO?\0FORTSCHRITT LÖSCHEN?\0USUNĄĆ CAŁY POSTĘP?\0SMAZAT CELÝ POSTUP?\0СТЕРЕТЬ ВЕСЬ ПРОГРЕСС\0AZZERARE I PROGRESSI?\0TOUT EFFACER ?") \
    X(T_LOSS, "SCORES AND ERRORS\0RESULTADOS Y ERRORES\0ERGEBNISSE UND FEHLER\0WYNIKI I BŁĘDY\0VÝSLEDKY A CHYBY\0РЕЗУЛЬТАТЫ И ОШИБКИ\0RISULTATI ED ERRORI\0PROGRÈS ET ERREURS") \
    X(T_DELETED, "WILL BE DELETED\0SE BORRARÁN\0WERDEN GELÖSCHT\0ZOSTANĄ USUNIĘTE\0BUDOU SMAZÁNY\0БУДУТ УДАЛЕНЫ\0SARANNO CANCELLATI\0SERONT EFFACÉS") \
    X(T_KEEP, "SETTINGS KEPT\0AJUSTES INTACTOS\0OPTIONEN BLEIBEN\0USTAWIENIA ZOSTAJĄ\0VOLBY ZŮSTANOU\0НАСТРОЙКИ ОСТАНУТСЯ\0OPZIONI INVARIATE\0RÉGLAGES CONSERVÉS") \
    X(T_CANCEL, "CANCEL\0CANCELAR\0ABBRECHEN\0ANULUJ\0ZRUŠIT\0ОТМЕНА\0ANNULLA\0ANNULER") \
    X(T_ERASE, "ERASE\0BORRAR\0LÖSCHEN\0USUŃ\0SMAZAT\0СТЕРЕТЬ\0CANCELLA\0EFFACER") \
    X(T_MEAN, "MEAN\0MEDIA\0MITTEL\0ŚREDNIA\0PRŮMĚR\0СРЕДНЕЕ\0MEDIA\0MOYENNE") \
    X(T_ONCE, "ONCE ONLY\0UNA VEZ\0NUR EINMAL\0TYLKO RAZ\0JEN JEDNOU\0ОДИН РАЗ\0UNA VOLTA\0UNE FOIS") \
    X(T_AUDIO, "AUDIO ERROR\0ERROR DE AUDIO\0TONFEHLER\0BŁĄD AUDIO\0CHYBA ZVUKU\0ОШИБКА ЗВУКА\0ERRORE AUDIO\0ERREUR AUDIO") \
    X(T_CHECK, "CHECK\0REVISAR\0PRÜFEN\0SPRAWDŹ\0OVĚŘIT\0СВЕРИТЬ\0VERIFICA\0VÉRIFIER") \
    X(T_AUTO, "AUTO NEXT\0AUTO\0AUTOMATIK\0AUTO\0AUTO\0АВТОДАЛЕЕ\0AUTO\0AUTO") \
    X(T_FINAL, "END\0FIN\0ENDE\0KONIEC\0KONEC\0КОНЕЦ\0FINE\0FIN") \
    X(T_LANG, "LANGUAGE\0IDIOMA\0SPRACHE\0JĘZYK\0JAZYK\0ЯЗЫК\0LINGUA\0LANGUE") \
    X(T_CONT, "CONTINUE\0CONTINUAR\0WEITER\0KONTYNUUJ\0POKRAČOVAT\0ПРОДОЛЖИТЬ\0CONTINUA\0CONTINUER") \
    X(T_PROG, "PROGRESS\0PROGRESO\0VERLAUF\0POSTĘP\0POKROK\0ПРОГРЕСС\0PROGRESSI\0PROGRÈS") \
    X(T_LETTERS, "ALPHABET\0ALFABETO\0ALPHABET\0ALFABET\0ABECEDA\0АЛФАВИТ\0ALFABETO\0ALPHABET") \
    X(T_ROWS, "GROUPS\0GRUPOS\0GRUPPEN\0GRUPY\0SKUPINY\0ГРУППЫ\0GRUPPI\0GROUPES") \
    X(T_SIGNS, "SIGNS\0SIGNOS\0ZEICHEN\0ZNAKI\0ZNAKY\0ЗНАКИ\0SEGNI\0SIGNES") \
    X(T_LENGTH, "LENGTH\0LONGITUD\0LÄNGE\0DŁUGOŚĆ\0DÉLKA\0ДЛИНА\0DURATA\0TAILLE") \
    X(T_FIX, "FIXED\0FIJA\0FEST\0STAŁA\0PEVNÁ\0ФИКС.\0FISSA\0FIXE") \
    X(T_RAND, "RANDOM\0AL AZAR\0ZUFALL\0LOSOWA\0NÁHODNÁ\0СЛУЧ.\0CASUALE\0HASARD") \
    X(T_GUIDE, "LESSON\0LECCIÓN\0LEKTION\0LEKCJA\0LEKCE\0УРОК\0LEZIONE\0LEÇON") \
    X(T_MINE, "MINE\0MÍO\0EIGEN\0MOJE\0MOJE\0МОИ\0MIE\0PERSO") \
    X(T_WARM, "WARM UP\0REPASO\0AUFWÄRMEN\0ROZGRZEWKA\0OPAKOVÁNÍ\0РАЗМИНКА\0RIPASSO\0RÉVISION") \
    X(T_WORK, "REVIEW\0REPASO\0WIEDERHOLEN\0POWTÓRKA\0OPAKOVÁNÍ\0ПОВТОРЕНИЕ\0RIPASSO\0RÉVISION") \
    X(T_BREAK, "SESSION DONE\0SESIÓN LISTA\0EINHEIT BEENDET\0KONIEC SESJI\0LEKCE HOTOVA\0УРОК ЗАВЕРШЕН\0FINE LEZIONE\0SÉANCE FINIE") \
    X(T_FIRST, "FIRST TRY\0SIN REPETIR\0ERSTVERSUCH\0ZA PIERWSZYM\0NAPOPRVÉ\0С ПЕРВОГО РАЗА\0PRIMO TENTATIVO\0PREMIER ESSAI") \
    X(T_FREE, "FREE PRACTICE\000PRÁCTICA LIBRE\000FREIES ÜBEN\000TRENING WŁASNY\000VOLNÝ TRÉNINK\000СВОБ. ПРАКТИКА\000PRATICA LIBERA\000EXERCICE LIBRE") \
    X(T_LEFT, "LEFT\000FALTAN\000OFFEN\000ZOSTAŁO\000ZBÝVÁ\000ОСТАЛОСЬ\000RESTANO\000RESTE") \
    X(T_ADD, "ADD\000AÑADIR\000NEU\000DODAJ\000PŘIDAT\000ДОБАВИТЬ\000AGGIUNGI\000AJOUTER") \
    X(T_STEP, "STEP\000PASO\000TEIL\000KROK\000KROK\000ШАГ\000PASSO\000ÉTAPE") \
    X(T_FIRSTSHORT, "1ST TRY\0001ER INT.\0001. MAL\0001. RAZ\0001. POKUS\000СРАЗУ\0001A VOLTA\0001ER ESSAI") \
    X(T_HITS, "CORRECT\000ACIERTOS\000RICHTIG\000DOBRZE\000SPRÁVNĚ\000ВЕРНО\000CORRETTI\000JUSTES") \
    X(T_BEGIN_LESSON, "START LESSON\0INICIAR LECCIÓN\0LEKTION STARTEN\0ZACZNIJ LEKCJĘ\0ZAČÍT LEKCI\0НАЧАТЬ УРОК\0INIZIA LEZIONE\0DÉBUTER LEÇON") \
    X(T_RESUME_LESSON, "RESUME LESSON\0SEGUIR LECCIÓN\0FORTSETZEN\0KONTYNUUJ\0POKRAČOVAT\0ПРОДОЛЖИТЬ УРОК\0RIPRENDI\0REPRENDRE") \
    X(T_CORRECT, "CORRECT TEXT\0TEXTO CORRECTO\0RICHTIGER TEXT\0POPRAWNY TEKST\0SPRÁVNÝ TEXT\0ВЕРНЫЙ ТЕКСТ\0TESTO CORRETTO\0TEXTE CORRECT")

#define AS_KEY(id, text) id,
enum Word { LABELS(AS_KEY) };

#undef AS_KEY
#define AS_FIELD(id, text) char id[sizeof(text)];
struct LabelText { LABELS(AS_FIELD) };
#undef AS_FIELD

static const char *tr(enum Word w)
{
#define AS_TEXT(id, text) text,
    static const struct LabelText labels={ LABELS(AS_TEXT) };
#undef AS_TEXT
#define AS_OFFSET(id, text) offsetof(struct LabelText,id),
    static const uint16_t offset[]={ LABELS(AS_OFFSET) };
#undef AS_OFFSET
    const char *p=(const char *)&labels+offset[w];
    int lang=cfg_now.lang;
    for (int i=0; i<lang; ++i) while (*p++) {}
    return p;
}
#undef LABELS

/* Self-contained 5x7 Russian capitals (five bits per row), including on
   systems predating Cyrillic support. 
   The standard UI renders ASCII and the title bar on all versions. */
static const uint8_t ru[32][7] = {
    {14,17,17,31,17,17,17}, {31,16,16,30,17,17,30}, /* А Б */
    {30,17,17,30,17,17,30}, {31,16,16,16,16,16,16}, /* В Г */
    {6,10,10,10,10,31,17},  {31,16,16,30,16,16,31}, /* Д Е */
    {21,21,21,14,21,21,21}, {14,17,1,6,1,17,14},    /* Ж З */
    {17,17,19,21,25,17,17}, {10,4,17,19,21,25,17},  /* И Й */
    {17,18,20,24,20,18,17}, {15,9,9,9,9,9,17},      /* К Л */
    {17,27,21,21,17,17,17}, {17,17,17,31,17,17,17}, /* М Н */
    {14,17,17,17,17,17,14}, {31,17,17,17,17,17,17}, /* О П */
    {30,17,17,30,16,16,16}, {14,17,16,16,16,17,14}, /* Р С */
    {31,4,4,4,4,4,4},       {17,17,17,15,1,17,14},  /* Т У */
    {4,14,21,21,21,14,4},   {17,17,10,4,10,17,17},  /* Ф Х */
    {18,18,18,18,18,31,1},  {17,17,17,15,1,1,1},    /* Ц Ч */
    {21,21,21,21,21,21,31}, {21,21,21,21,21,31,1},  /* Ш Щ */
    {24,8,8,14,9,9,14},     {17,17,17,25,21,21,25}, /* Ъ Ы */
    {16,16,16,30,17,17,30}, {14,17,1,15,1,17,14},   /* Ь Э */
    {18,21,21,29,21,21,18}, {15,17,17,15,5,9,17}    /* Ю Я */
};
static int columns(const char *s)
{
    int n = 0;
    while (*s) if (((unsigned char)*s++ & 0xC0u) != 0x80u) ++n;
    return n;
}
static void text_at(int x, int y, const char *s, uint16_t color, uint16_t bg, int scale)
{
    const char *end=s;
    while (*end && (unsigned char)*end<128) ++end;
    if (!*end && x>=0 && x+(end-s)*6*scale<=128) {
        if (end!=s) UI_PrintString(s,x,y,color,bg,scale);
        return;
    }
    while (*s && x + 6*scale <= 128) {
        unsigned char c = (unsigned char)*s++;
        if (c == 0xD0 && (unsigned char)*s >= 0x90 && (unsigned char)*s <= 0xAF) {
            const uint8_t *g = ru[(unsigned char)*s++ - 0x90];
            ST7735S_SetWindow(x,y,6*scale,8*scale);
            for (int j=0; j<8*scale; ++j) {
                unsigned bits = j < 7*scale ? g[j/scale] : 0;
                for (int i=0; i<6*scale; ++i)
                    ST7735S_PushPixel((bits & (16u >> (i/scale))) ? color : bg);
            }
            ST7735S_End();
        } else {
            char a[3] = {(char)c,0,0};
            if (c>=0xC2 && *s) {
                a[1] = *s++;
#ifndef FONT_CYR_FIRST
                /* Older systems: display accented labels in plain Latin. */
                const char *t = "ÁÉÍÓÚÝÖÜÑĄĆĘŁŃŚŹŻČĚŘŠŤŮŽŇĎÇ";
                const char *fold = "AEIOUYOUNACELNSZZCERSTUZNDC";
                int i = 0;
                while (t[0] && (t[0]!=a[0] || t[1]!=a[1])) { t+=2; ++i; }
                a[0] = t[0] ? fold[i] : '?';
                a[1] = 0;
#endif
            }
            UI_PrintString(a,x,y,color,bg,scale);
        }
        x += 6*scale;
    }
}
static void centered(int y, const char *s, uint16_t color, int scale)
{
    int x = 64 - columns(s) * 3 * scale;
    text_at(x < 0 ? 0 : x, y, s, color, COLOR_BG, scale);
}
static void line(int y, const char *s, uint16_t color) { centered(y, s, color, 1); }
/* Keep the SDK string copy loop out of the many individual draw sites. */
static __attribute__((noinline)) char *append(char *p,const char *s)
{
    return Put(p,s);
}
static char *caption(char *b,const char *prefix,enum Word word)
{
    return append(append(b,prefix),tr(word));
}
static char *letter(char *p, char c) { *p++ = c; *p = 0; return p; }
static char *ratio(char *b, int a, int n) { return PutInt(letter(PutInt(b,a),'/'),n); }
static void bar(int y, int value, uint16_t color)
{
    ST7735S_FillRect(4, y, 120, 3, PANEL);
    if (value) ST7735S_FillRect(4, y, (uint8_t)(120*value/100), 3, color);
}
static void score_line(int y)
{
    char b[48];
    char *p = ratio(b, stats.good, stats.total);
    append(PutInt(append(p,"   "),percent()),"%");
    line(y,b, INK);
}
static void pattern(int y, char c)
{
    unsigned code=code_for(c);
    int width=-4;
    for (unsigned v=code;v>CODE_END;v>>=1) width+=(v&1) ? 19 : 9;
    int x=(128-width)/2;
    for (;code>CODE_END;code>>=1) {
        int w=(code&1) ? 15 : 5;
        ST7735S_FillRect(x,y,w,5,TEAL);
        x+=w+4;
    }
}
static void card(char c)
{
    char b[2] = {c,0};
    centered(29,b,INK,4);
    pattern(66,c);
}
static uint32_t elapsed_seconds(void)
{
    return ui.guided ? lesson_now.seconds : ui.session_ms/1000u;
}
static void elapsed(char *b)
{
    unsigned sec=elapsed_seconds();
    char *p = letter(PutInt(b,(int)(sec/60u)),':');
    if ((sec%60u) < 10) p = letter(p,'0');
    PutInt(p,(int)(sec%60u));
}

static void label(int x,int y,const char *prefix,const char *s,uint16_t ink)
{
    char b[48];
    append(append(b,prefix),s);
    text_at(x,y,b,ink,COLOR_BG,1);
}
/* Render translated headings through the same glyph path as labels. */
static const char *mode_name(int kind)
{
    return tr(kind==TEST_RUN ? T_EXAM : kind==PAIRS ? T_PAIR : T_REFLEX);
}
static void heading(const char *s,const char *r)
{
    Clear("",r);
    text_at(5,2,s,INK,COLOR_BAR,1);
}
static void speeds(char *b,int cw,int eff)
{
    append(ratio(b,cw,eff)," WPM");
}

static void action(int x,int y,int width,const char *label,bool active,uint16_t color)
{
    uint16_t bg=active ? color : PANEL;
    ST7735S_FillRect(x,y-1,width,10,bg);
    text_at(x+(width-6*columns(label))/2,y,label,active ? COLOR_BG : color,bg,1);
}
static void setting_row(int i,const char *s,const char *value,bool selected);
static const char *phase_name(void)
{
    static const uint8_t words[]={T_WARM,T_IDENTIFY,T_REFLEX,T_COPY,T_WORK,T_EXAM,T_NEW,T_FINAL};
    return tr(words[lesson_now.phase]);
}
static void duration(char *b)
{
    unsigned t=lesson_now.seconds;
    char *p=letter(PutInt(b,t/60),':');
    if (t%60<10) p=letter(p,'0');
    append(PutInt(p,t%60),ui.page==HOME?"/15:00":" / 15:00");
}
static int blocks_done(void)
{
    int p=lesson_now.phase;
    if (p==WARM || p==REPAIR) p=lesson_now.resume;
    switch (p) {
    case QUICK: return 1;
    case LISTENING: return 2;
    case EXAM: return 3;
    case ADVANCE: case COMPLETE: return 4;
    default: return 0;
    }
}
static bool ready_to_add(void)
{
    return lesson_now.phase==ADVANCE && cfg_now.stage<limit();
}
static void lesson_action(char *b)
{
    if (ready_to_add()) letter(append(append(b,tr(T_ADD))," "),symbol(cfg_now.stage));
    else append(b,tr(T_CONT));
}
static bool lesson_at_start(void)
{
    const Lesson *l=&lesson_now;
    return !l->seconds && !l->done && l->prev==255 &&
        (l->phase==STUDY || (l->phase==WARM && l->resume==STUDY));
}
static void list_row(int row)
{
    static const uint8_t home[]={T_PROG,T_ERRORS,T_FREE,T_LETTERS,T_SET};
    static const uint8_t practice_names[]={T_IDENTIFY,T_REFLEX,T_COPY,T_COPY,T_EXAM};
    char b[48];
    const char *name=b;
    if (ui.page==MORE) {
        name=tr(practice_names[row-1]);
        if (row==4 || row==5) {
            append(append(b,name),row==4?" CW":" 50");
            name=b;
        }
    } else if (row>1) name=tr(home[row-2]);
    else if (ready_to_add()) lesson_action(b);
    else name=tr(lesson_at_start()?T_BEGIN_LESSON:T_RESUME_LESSON);
    setting_row(row,name,"",row==ui.cursor+1);
}
static void home_screen(void)
{
    char b[64];
    Clear("MORSE KOCH",course(cfg_now.course));
    ratio(b,cfg_now.stage,limit());
    text_at(4,14,b,TEAL,COLOR_BG,2);
    letter(cfg_now.stage==2 ? letter(b,'K') : b,symbol(cfg_now.stage-1));
    text_at(124-12*columns(b),14,b,INK,COLOR_BG,2);
    duration(b); text_at(4,31,b,MUTED,COLOR_BG,1);
    if (ready_to_add()) letter(append(b,"+ "),symbol(cfg_now.stage));
    else if (lesson_now.phase==COMPLETE) append(b,"OK");
    else ratio(append(append(b,tr(T_STEP))," "),blocks_done()+1,4);
    text_at(124-6*columns(b),31,b,SKY,COLOR_BG,1);
    bar(41,lesson_now.seconds/9,TEAL);
    for (int i=1;i<=6;++i) list_row(i);
    if (!ui.store || !ui.keys || audio_error)
        line(116,!ui.store ? tr(T_NOSAVE) : !ui.keys ? "PTT ON" : tr(T_AUDIO),ROSE);
    else line(116,"UP/DN   MENU   EXIT",MUTED);
}
static void more_screen(void)
{
    heading(tr(T_FREE),"");
    for (int i=1;i<=PRACTICE_COUNT;++i) list_row(i);
    line(114,"UP/DN   MENU   EXIT",MUTED);
}
static void copy_title(char *b)
{
    char *p=append(PutInt(b,copy.groups)," X ");
    if ((copy.flags&VARIABLE) && copy.width>2) p=append(p,"2-");
    PutInt(p,copy.width);
}
static int need_new(int n) { return (4*n+4)/5; }
static void score_needed(char *b,const char *name,int score,int goal)
{
    char *p=append(append(b,name)," ");
    PutInt(append(PutInt(p,score)," < "),goal);
}
static void failure_hint(char *b,const Report *r)
{
    if (r->kind==TEST_RUN) {
        if (r->good<45) score_needed(b,tr(T_EXAM),r->good,45);
        else {
            char a[2]={symbol(r->stage-1),0};
            score_needed(b,a,r->fresh_ok,need_new(r->fresh));
        }
    } else if (10u*(r->good-r->replay)<9u*r->done) {
        score_needed(b,tr(T_FIRSTSHORT),r->good-r->replay,(9*r->done+9)/10);
    } else score_needed(b,tr(T_FAST),r->instant,need_new(r->done));
}
static void progress_screen(void)
{
    static const uint8_t names[]={T_IDENTIFY,T_REFLEX,T_COPY,T_EXAM};
    const Lesson *l=&lesson_now;
    int k=blocks_done(), stage=cfg_now.stage;
    bool detour=l->phase==REPAIR || l->phase==WARM;
    char b[64];
    ratio(b,stage,limit()); heading(tr(T_PROG),b);
    char *p=stage==2 ? append(b,"KM") : letter(b,symbol(stage-1));
    if (stage<limit()) letter(append(p," > "),symbol(stage));
    text_at(3,14,b,TEAL,COLOR_BG,1);
    if (k==4) append(b,tr(T_PASS));
    else ratio(append(append(b,tr(T_LEFT))," "),4-k,4);
    text_at(125-6*columns(b),14,b,k==4?TEAL:INK,COLOR_BG,1);
    for (int i=0;i<4;i++) {
        uint16_t color=i<k ? TEAL : i==k ? GOLD : MUTED;
        ST7735S_FillRect(3+i*31,25,29,3,i<=k?color:PANEL);
        int y=31+i*10;
        if (i==k) ST7735S_FillRect(1,y-1,126,10,PANEL);
        uint16_t bg=i==k?PANEL:COLOR_BG;
        text_at(4,y,i<k?"+":i==k?">":"-",color,bg,1);
        text_at(15,y,tr(names[i]),color,bg,1);
        if (i<k) append(b,"OK");
        else if (i==0) ratio(b,detour?0:l->done,10);
        else if (i==1) ratio(b,resumable()?ui.data.checkpoint.partial.done:0,reflex_count());
        else if (i==2) {
            uint8_t n,width,flags;
            copy_shape(&n,&width,&flags);
            PutInt(append(PutInt(b,n),(flags&VARIABLE) && width>2?"X2-":"X"),width);
        } else ratio(b,0,50);
        text_at(124-6*columns(b),y,b,color,bg,1);
    }
    char info[64]={0};
    uint16_t ink=SKY;
    if (detour) {
        p=append(append(b,phase_name())," ");
        if (l->phase==REPAIR && l->focus) p=append(letter(p,symbol(l->focus-1))," ");
        ratio(p,l->done,6);
        if (l->phase==REPAIR && opts.origin==1 && last_report.done && l->resume==QUICK) {
            failure_hint(info,&last_report); ink=ROSE;
        } else append(append(append(info,tr(T_NEXT))," "),tr(names[k]));
    } else if (k==0) {
        ratio(append(append(b,tr(T_GOAL))," "),8,10);
        if (l->done) ratio(append(append(info,tr(T_HITS))," "),l->good,l->done);
        else if (l->prev<80) {
            score_needed(info,tr(T_LAST),l->prev/10,8);
            ink=ROSE;
        } else append(info,tr(T_HEAR));
    } else if (k==1) {
        int n=reflex_count();
        ratio(append(append(b,tr(T_FIRSTSHORT))," "),9*n/10,n);
        ratio(append(append(info,tr(T_FAST))," "),8*n/10,n);
    } else if (k==2) {
        append(b,tr(T_ONCE));
        append(info,tr(T_MARK));
    } else if (k==3) {
        ratio(append(append(b,tr(T_GOAL))," "),45,50);
        int n=newest_draws();
        ratio(append(letter(info,symbol(stage-1)),"  "),need_new(n),n);
    } else {
        append(b,tr(T_PASS));
        if (ready_to_add()) letter(append(append(info,tr(T_NEW))," "),symbol(stage));
        else append(info,tr(T_FINAL));
    }
    line(72,b,INK); line(82,info,ink);
    lesson_action(append(b,"1 "));
    action(1,94,126,b,ui.cursor==0,TEAL);
    caption(b,"2 ",T_ERRORS);
    action(1,106,55,b,ui.cursor==1,TEAL);
    caption(b,"3 ",T_MANUAL);
    action(58,106,69,b,ui.cursor==2,TEAL);
    if (last_report.done) {
        caption(b,"4 ",T_LAST);
        action(1,118,69,b,ui.cursor==3,TEAL);
    }
    caption(b,"0 ",T_ZERO);
    action(72,118,55,b,ui.cursor==4,ROSE);
}
static void coach_draw(void)
{
    char b[64];
    Lesson *l=&lesson_now;
    ratio(b,cfg_now.stage,limit());
    heading(tr(T_GUIDE),b);
    duration(b); line(16,b,MUTED);
    bar(28,l->seconds/9,TEAL);
    if (ui.page==SESSION) {
        line(42,tr(T_BREAK),TEAL);
        append(append(append(b,tr(T_NEXT))," "),phase_name());
        line(62,b,INK);
        caption(b,"MENU ",T_START); line(95,b,TEAL);
    } else {
        if (l->phase==REPAIR || l->phase==WARM || blocks_done()==4) append(b,phase_name());
        else append(append(ratio(b,blocks_done()+1,4),"  "),phase_name());
        line(36,b,TEAL);
        if (l->phase==STUDY || l->phase==ADVANCE) {
            int idx=cfg_now.stage-1+(l->phase==ADVANCE && cfg_now.stage<limit());
            letter(b,symbol(idx));
            centered(50,idx==1?"K M":b,INK,3);
            if (l->phase==STUDY) {
                ratio(append(append(b,tr(T_GOAL))," "),8,10);
                if (!l->done && l->prev<80) {
                    score_needed(b,tr(T_LAST),l->prev/10,8);
                }
            } else append(b,tr(T_PASS));
        } else if (l->phase==LISTENING) {
            copy_title(b); centered(51,b,INK,2);
            speeds(b,copy.speed,copy.eff);
        } else if (l->phase==QUICK) {
            if (resumable()) ratio(b,ui.data.checkpoint.partial.done,reflex_count());
            else PutInt(b,reflex_count());
            centered(51,b,INK,2);
            append(caption(b,"90%   ",T_FAST)," 80%");
        } else if (l->phase==EXAM) {
            centered(51,"45 / 50",INK,2);
            int n=newest_draws();
            ratio(append(letter(b,symbol(cfg_now.stage-1)),"  "),need_new(n),n);
        } else if (l->phase==COMPLETE) {
            centered(52,"100%",TEAL,2);
            append(b,tr(T_PASS));
        } else {
            ratio(b,l->done,6); centered(51,b,INK,2);
            if (l->phase==REPAIR && l->focus) letter(append(append(b,tr(T_WORK))," "),symbol(l->focus-1));
            else append(b,tr(T_HEAR));
        }
        line(79,audio_error ? tr(T_AUDIO) : b,GOLD);
        caption(b,"MENU  ",l->phase==ADVANCE ? T_NEXT : T_START);
        if (l->phase==STUDY) {
            line(90,tr(T_OWN_PACE),SKY);
            line(103,b,TEAL);
            append(caption(b,"* ",T_REPLAY),"   EXIT");
            line(117,b,MUTED);
            return;
        }
        line(99,b,TEAL);
    }
    line(117,"EXIT",MUTED);
}
static void setting_row(int i,const char *s,const char *value,bool selected)
{
    char b[5];
    int pitch=ui.page==MORE ? 18 : (ui.page==HOME || ui.page==SETUP) ? 11 : 12;
    int y=(ui.page==HOME ? 49 : ui.page==MORE ? 21 : 16)+(i-1)*pitch;
    bool edit=selected && ui.editing;
    uint16_t bg=selected ? (edit ? PANEL : TEAL) : COLOR_BG;
    uint16_t col=selected && !edit ? COLOR_BG : INK;
    int x=124-6*columns(value);
    if (selected || ui.previous_row==i)
        ST7735S_FillRect(2,y-(ui.page==MORE ? 4 : 2),124,ui.page==MORE ? 15 : pitch,bg);
    PutInt(b,i);
    text_at(4,y,b,selected?col:SKY,bg,1);
    text_at(16,y,s,col,bg,1);
    if (edit) ST7735S_FillRect(x-2,y-2,128-x,pitch,GOLD);
    text_at(x,y,value,edit?COLOR_BG:col,edit?GOLD:bg,1);
}
static void edit_hint(int y)
{
    char b[48];
    if (ui.editing) line(y,"UP/DN  MENU OK  EXIT",GOLD);
    else { caption(b,"UP/DN  MENU ",T_EDIT); line(y,b,MUTED); }
}
static void practice_start(int y,int field)
{
    char b[48];
    caption(b,"0  ",T_START);
    action(2,y,124,b,field==0,TEAL);
}
static void setup_screen(void)
{
    Config *v=&ui.draft;
    char b[48];
    heading(tr(T_SET),"1-9");
    for (int i=1;i<=9;++i) {
        const char *s="", *r=b;
        switch (i) {
        case 1: s="WPM"; PutInt(b,v->wpm); break;
        case 2: s=tr(T_TONE); append(PutInt(b,v->hz)," HZ"); break;
        case 3: s=tr(T_SHOW); r=tr(v->feedback==MISTAKES?T_ERRORS:v->feedback==ALWAYS?T_ALL:T_OFF); break;
        case 4: s=tr(T_PAUSE); append(PutInt(b,v->pause)," MS"); break;
        case 5: s=tr(T_ORDER); r=course(v->course); break;
        case 6: s=tr(T_AUTO); r=tr(v->autoplay ? T_ON : T_OFF); break;
        case 7: s=tr(T_REVEAL); append(PutInt(b,v->recall*100)," MS"); break;
        case 8: s=tr(T_GAP); append(PutInt(b,v->space*100)," MS"); break;
        case 9: s=tr(T_LANG); r=lang_id[v->lang]; break;
        }
        setting_row(i,s,r,i==ui.field);
    }
    if (v->course!=cfg_now.course) {
        append(caption(b,"MENU > ",T_STAGE)," 2"); line(116,b,GOLD);
    } else if (ui.field==9) line(116,"UP/DN  MENU OK  EXIT",MUTED);
    else edit_hint(116);
}
static char *amount(char *b,uint32_t n)
{
    if (n>=10) b=amount(b,n/10);
    return letter(b,'0'+n%10);
}
static char *short_count(char *b,uint32_t n)
{
    if (n<100000u) return amount(b,n);
    if (n<1000000u) return letter(amount(b,n/1000),'K');
    return letter(amount(b,n/1000000u),'M');
}
static void study_screen(void)
{
    char b[48];
    if (ui.page==LEVEL) {
        int n=ui.pos;
        heading(tr(T_CHANGE),"");
        ratio(b,n,limit());
        centered(21,b,SKY,2);
        letter(b,symbol(n-1));
        centered(48,n==2 ? "K M" : b,INK,4);
        bar(87,100*n/limit(),TEAL);
        line(103,"UP/DN   * X3",INK);
        line(116,"MENU OK    EXIT",MUTED);
        return;
    }
    int id=ui.pos;
    ratio(b,id+1,limit());
    Clear("ABC",b);
    line(15,course(cfg_now.course),SKY);
    card(symbol(id));
    label(3,77,"",tr(T_ERRORS),MUTED);
    amount(b,errors(id)); text_at(125-6*columns(b),77,b,ROSE,COLOR_BG,1);
    label(3,89,"",tr(T_SEEN),MUTED);
    amount(b,seen(id)); text_at(125-6*columns(b),89,b,INK,COLOR_BG,1);
    line(103,"UP/DN   *",INK);
    line(116,"EXIT",MUTED);
}
static void errors_screen(void)
{
    char b[48];
    int n=ui.rows;
    ratio(b,n?ui.pos+1:0,n);
    heading(tr(T_ERRORS),b);
    if (!n) { line(53,tr(T_EMPTY),MUTED); line(115,"EXIT",INK); return; }
    line(15,tr(T_ALLTIME),MUTED);
    int rows=5;
    append(append(append(b,tr(T_ERRORS)),"/"),tr(T_SEEN));
    line(27,b,SKY);
    int first=ui.pos/rows*rows;
    for (int j=0; j<rows && j+first<n; ++j) {
        int i=first+j, y=40+j*12;
        bool sel=!ui.cursor && i==ui.pos;
        uint16_t bg=sel?PANEL:COLOR_BG;
        if (sel) ST7735S_FillRect(1,y-2,126,11,bg);
        int k=ui.ranked[i];
        letter(letter(b,sel?'>':' '),symbol(k));
        uint32_t bad=errors(k);
        text_at(2,y,b,sel?GOLD:INK,bg,1);
        short_count(letter(short_count(b,bad),'/'),seen(k));
        text_at(22,y,b,bad?ROSE:MUTED,bg,1);
        append(PutInt(b,rate(k,100,0)),"%");
        text_at(125-6*columns(b),y,b,SKY,bg,1);
    }
    if (confusion()) {
        char *p=caption(b,"1 ",T_PAIR);
        p=letter(append(p," "),symbol(run.pair[0]));
        append(letter(letter(p,'/'),symbol(run.pair[1])),ui.cursor ? "" : "  *");
        action(2,103,124,b,ui.cursor,TEAL);
    } else line(103,"UP/DN   *   EXIT",MUTED);
    if (ui.cursor) line(116,"UP/DN   MENU   EXIT",MUTED);
    else if (ui.weak) { caption(b,"MENU ",T_PRACTICE); line(116,b,TEAL); }
    else line(116,"EXIT",MUTED);
}

/* ---- Keypad fonts ----
   A sign keeps the exact position and bitmap of the completed course.
   Blank slots have no ink and no key badge. Shared stroke indices keep
   each bitmap small. Zero is shown separately below the nine groups. */
typedef struct {
    uint8_t x, width, height, rows[13];
} BankGlyph;
static const uint16_t bank_stroke[] = {
    24,60,102,195,255,252,254,126,231,192,248,206,199,207,
    127,59,63,12,3,99,119,62,28,198,204,216,240,220,
    771,903,975,891,819,227,243,219,51,48,107,54,31,30,
    56,7,6,15,11,14,22,38,27,0,4,
};
static const BankGlyph bank_face[SIGN_COUNT] = {
    { 2, 8,13,{0,1,1,2,2,2,3,3,4,4,3,3,3}}, /* A */
    {12, 8,13,{5,6,3,3,3,6,6,3,3,3,3,6,5}}, /* B */
    {22, 8,13,{1,7,8,3,9,9,9,9,9,3,8,7,1}}, /* C */
    { 2, 8,13,{10,5,11,12,3,3,3,3,3,12,11,5,10}}, /* D */
    {12, 8,13,{4,4,9,9,9,5,5,9,9,9,9,4,4}}, /* E */
    {22, 8,13,{4,4,9,9,9,6,6,9,9,9,9,9,9}}, /* F */
    { 1, 8,13,{1,7,8,3,9,9,13,13,3,3,8,14,15}}, /* G */
    {12, 8,13,{3,3,3,3,3,4,4,3,3,3,3,3,3}}, /* H */
    {23, 6,13,{16,16,17,17,17,17,17,17,17,17,17,16,16}}, /* I */
    { 1, 7,13,{16,16,18,18,18,18,18,18,18,19,20,21,22}}, /* J */
    {11, 8,13,{3,3,23,24,25,10,26,10,27,24,23,3,3}}, /* K */
    {22, 8,13,{9,9,9,9,9,9,9,9,9,9,9,4,4}}, /* L */
    { 1,10,13,{28,29,29,30,31,31,32,32,28,28,28,28,28}}, /* M */
    {13, 8,13,{3,33,33,34,34,35,35,35,13,13,12,12,3}}, /* N */
    {23, 8,13,{1,7,8,3,3,3,3,3,3,3,8,7,1}}, /* O */
    { 1, 6,12,{1,21,36,36,36,21,1,37,37,37,37,37}}, /* P */
    { 9, 7,12,{22,21,19,19,19,19,19,19,38,39,40,18}}, /* Q */
    {18, 6,12,{1,21,36,36,36,21,1,39,39,36,36,36}}, /* R */
    {26, 6,12,{41,16,36,37,42,41,43,18,18,36,16,41}}, /* S */
    { 2, 8,13,{4,4,0,0,0,0,0,0,0,0,0,0,0}}, /* T */
    {12, 8,13,{3,3,3,3,3,3,3,3,3,3,8,7,1}}, /* U */
    {22, 8,13,{3,3,3,3,3,2,2,2,2,1,1,0,0}}, /* V */
    { 1, 8,12,{3,3,3,3,3,3,35,35,7,7,2,2}}, /* W */
    {11, 6,12,{36,36,36,41,41,17,17,41,41,36,36,36}}, /* X */
    {19, 6,12,{36,36,36,36,41,41,17,17,17,17,17,17}}, /* Y */
    {27, 5,12,{40,40,18,18,44,44,17,17,0,0,40,40}}, /* Z */
    {0}, /* 0 is a direct key. */
    { 1, 4,12,{18,43,45,46,18,18,18,18,18,18,18,18}}, /* 1 */
    {32, 6,12,{41,16,36,18,43,47,22,42,37,37,16,16}}, /* 2 */
    {32, 6,12,{16,16,44,17,41,45,18,18,18,36,16,41}}, /* 3 */
    {32, 6,12,{44,47,47,41,48,39,49,16,16,44,44,44}}, /* 4 */
    {33, 6,12,{16,16,37,37,21,16,18,18,18,36,16,41}}, /* 5 */
    {33, 6,12,{45,41,42,37,21,16,36,36,36,36,16,41}}, /* 6 */
    {34, 5,12,{40,40,18,18,44,44,44,17,17,17,17,17}}, /* 7 */
    {32, 6,12,{41,16,36,36,41,41,36,36,36,36,16,41}}, /* 8 */
    {34, 5,12,{47,40,50,50,50,40,45,18,18,43,47,22}}, /* 9 */
    { 7, 3,12,{51,51,51,51,51,51,51,51,51,43,43,43}}, /* . */
    {12, 3,12,{51,51,51,51,51,51,43,43,43,18,44,52}}, /* , */
    {17, 7,12,{21,14,19,18,44,47,22,0,51,51,0,0}}, /* ? */
    {26, 5,12,{18,18,18,44,44,44,17,17,17,0,0,0}}, /* / */
    {33, 6,12,{51,51,51,16,16,51,51,16,16,51,51,51}}, /* = */
};
/* Larger faces share a dictionary of horizontal strokes. Each byte
   selects a complete, exact row with no runtime resampling. */
static const uint32_t stroke[] = {
    0xfc0,0x1fe0,0x3cf0,0x7878,0xf87c,0xfffc,0x1fffe,0x1e01e,0x3e01f,0x3c00f,
    0x3ffe0,0x3fff8,0x3fffc,0x3fffe,0x3c03e,0x3c01f,0xfe0,0x3ff8,0xfffe,0x1f03e,
    0x1e01f,0x3e00f,0x3c006,0x3c000,0x3ffc0,0x3fff0,0x3c07e,0x3c01e,0x3ffff,0x3c1ff,
    0x1f03f,0xffff,0x3fff,0xfef,0x780,0x1ffe,0x1e,0x1801e,0x3e03e,0x1f07c,
    0x1fffc,0xfff8,0x7ff0,0x1fc0,0x3c07c,0x3c0f8,0x3c1f0,0x3c3f0,0x3c7e0,0x3c7c0,
    0x3cf80,0x3df00,0x3ff00,0x3ff80,0x3f3c0,0x3e3e0,0x3c1e0,0x3c0f0,0x3c078,0x3c03c,
    0x3f03f,0x3f87f,0x3fcff,0x3dcef,0x3dfef,0x3cfcf,0x3c78f,0x3c30f,0x3f00f,0x3f80f,
    0x3fc0f,0x3fe0f,0x3de0f,0x3df0f,0x3cf0f,0x3c3cf,0x3c3ef,0x3c1ef,0x3c0ff,0x3c07f,
    0x3c03f,0x7ff8,0x3fe00,0x3c18f,0x3e0ff,0x1f07e,0x7fff,0x1fe7,0x3c3e0,0x1e004,
    0x1f000,0xfc00,0xff80,0x3fe0,0x1ff8,0x7fc,0xfe,0x3e,0x1801f,0x3ff0,
    0xf03c,0x38007,0x1c00e,0x1c30e,0x1e79e,0x1efde,0xfcfc,0x6018,0x7cf8,0x7c,
    0xf8,0x1f0,0x3e0,0x3c0,0x7c0,0xf80,0xf00,0x1f00,0x3e00,0x7c00,
    0xf800,0x1e000,0x3c38f,0x3c70f,0x300,0x1f80,0x3f80,0x7f80,0xf780,0xe780,
    0x1800f,0x1f,0x7e,0x7e0,0xff0,0xffc,0xf,0x1f8,0x3f8,0x7f8,
    0xff8,0xf78,0x1f78,0x1e78,0x3e78,0x3c78,0x7c78,0xf878,0xf078,0x1f078,
    0x78,0x3e01e,0x7f00,0xf000,0x1ffe0,0x1fff8,0x3f03e,0x3c,0xf0,0x1e0,
    0x1e00,0x1ffff,0x7ffe,0x7fe0,0x0,0x3c00,0x1fc,0x7800,0xf00f,0xf01f,
    0xf03e,0xf07c,0xf0f8,0xf1f8,0xf3f0,0xf7e0,0xf7c0,0xffc0,0xffe0,0xfde0,
    0xf9f0,0xf0f0,0xf01e,0xf81f,0xfc3f,0xfe7f,0xf7ef,0xf3cf,0xfff0,0xf1e0,
    0xf1f0,0x3ffc,0x7e00,0x3fc0,0x1ff0,0x3fe,0x601f,0x3c3c,0x781e,0xf80f,
    0xfc0f,0xfe0f,0xff0f,0xff8f,0xf78f,0xf1ef,0xf1ff,0xf0ff,0xf07f,0xf03f,
    0x3e003f,0x3e007f,0x3e007e,0x3e00fc,0x3e01f8,0x3e03f8,0x3e07f0,0x3e0fe0,0x3e1fc0,0x3e3f80,
    0x3e7f00,0x3efe00,0x3ffc00,0x3ffe00,0x3fff00,0x3fdf80,0x3f8fc0,0x3f0fc0,0x3e07e0,0x3e03f0,
    0x3e01f0,0x3e00f8,0x3e001f,0x3f003f,0x3f807f,0x3fc0ff,0x3fe1ff,0x3ff3ff,0x3effdf,0x3e7f9f,
    0x3e3f1f,0x3e1e1f,0x3e0c1f,
};
static const uint8_t choice[][28] = {
    {0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,5,5,5,6,7,7,7,8,9,9,9}, /* A */
    {10,11,12,13,14,15,9,9,9,15,14,13,12,12,13,14,15,9,9,9,9,9,15,14,13,12,11,10}, /* B */
    {16,17,5,18,19,20,21,9,9,22,23,23,23,23,23,23,23,23,22,9,9,21,20,19,18,5,17,16}, /* C */
    {24,25,11,12,26,14,27,9,9,9,9,9,9,9,9,9,9,9,9,9,9,27,14,26,12,11,25,24}, /* D */
    {28,28,28,28,23,23,23,23,23,23,23,11,11,11,11,23,23,23,23,23,23,23,23,23,28,28,28,28}, /* E */
    {28,28,28,28,23,23,23,23,23,23,23,11,11,11,11,23,23,23,23,23,23,23,23,23,23,23,23,23}, /* F */
    {16,17,5,18,19,20,21,9,9,22,23,23,23,29,29,29,29,9,9,9,9,21,20,30,31,31,32,33}, /* G */
    {9,9,9,9,9,9,9,9,9,9,9,9,28,28,28,28,9,9,9,9,9,9,9,9,9,9,9,9}, /* H */
    {5,5,5,5,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,5,5,5,5}, /* I */
    {35,35,35,35,36,36,36,36,36,36,36,36,36,36,36,36,36,36,37,27,27,27,38,39,40,41,42,43}, /* J */
    {15,15,14,44,45,46,47,48,49,50,51,52,53,53,24,54,55,56,46,57,45,58,44,59,14,27,15,9}, /* K */
    {23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,23,28,28,28,28}, /* L */
    {9,9,9,8,8,60,60,61,61,62,62,63,64,64,65,65,66,66,67,9,9,9,9,9,9,9,9,9}, /* M */
    {9,9,9,21,68,68,69,69,70,71,72,73,74,66,66,75,76,77,29,78,79,79,80,80,15,9,9,9}, /* N */
    {1,81,5,6,19,8,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,8,19,6,5,81,1}, /* O */
    {10,11,12,13,14,15,9,9,9,9,27,14,13,12,11,25,82,23,23,23,23,23,23,23,23,23,23,23}, /* P */
    {1,81,5,6,19,8,9,9,9,9,9,9,9,9,9,9,9,9,83,75,76,29,84,85,6,31,86,87}, /* Q */
    {10,11,12,13,14,15,9,9,9,9,27,14,13,12,11,25,24,88,56,46,57,45,44,59,14,27,15,9}, /* R */
    {1,81,5,6,19,7,9,9,9,89,90,91,92,93,94,95,96,97,98,9,9,9,8,19,6,5,81,1}, /* S */
    {28,28,28,28,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34}, /* T */
    {9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,9,8,7,19,5,5,99,0}, /* U */
    {9,9,9,7,7,7,7,100,100,100,100,3,3,3,3,2,2,2,2,1,1,1,1,0,0,0,0,34}, /* V */
    {101,9,9,9,9,9,9,9,102,102,102,103,104,104,105,105,105,6,5,106,106,106,4,4,100,100,100,107}, /* W */
    {9,9,8,19,100,4,3,108,2,99,1,1,0,0,0,0,1,1,99,2,108,3,4,100,19,8,9,9}, /* X */
    {9,8,7,19,100,4,3,108,2,99,1,1,0,0,34,34,34,34,34,34,34,34,34,34,34,34,34,34}, /* Y */
    {28,28,28,28,36,97,109,109,110,111,111,112,113,114,115,116,117,118,118,119,120,120,90,121,28,28,28,28}, /* Z */
    {1,81,5,6,19,8,9,15,80,79,78,77,75,122,123,74,72,70,69,68,21,9,8,19,6,5,81,1}, /* 0 */
    {124,34,125,126,127,92,92,128,129,34,34,34,34,34,34,34,34,34,34,34,34,34,34,34,5,5,5,5}, /* 1 */
    {1,81,5,6,19,8,9,9,9,130,131,36,97,109,110,111,112,114,115,117,118,119,120,90,28,28,28,28}, /* 2 */
    {28,28,28,28,132,109,110,111,112,133,114,134,135,95,132,36,136,136,130,9,9,9,8,19,6,5,81,1}, /* 3 */
    {110,137,137,138,138,139,140,141,142,143,144,145,146,147,148,149,6,28,28,6,150,150,150,150,150,150,150,150}, /* 4 */
    {28,28,28,28,121,23,23,23,23,10,11,12,13,38,98,136,136,136,130,9,9,15,151,19,40,5,42,43}, /* 5 */
    {111,139,94,99,152,119,120,153,90,121,154,155,12,13,156,8,9,9,9,9,9,9,8,19,6,5,81,1}, /* 6 */
    {28,28,28,28,131,36,36,97,157,157,150,150,110,158,158,111,159,159,112,113,113,34,34,115,116,116,117,160}, /* 7 */
    {1,81,5,6,19,9,9,9,9,9,19,6,5,5,6,19,8,9,9,9,9,9,8,19,6,5,81,1}, /* 8 */
    {1,81,5,6,19,8,9,9,9,9,9,9,8,30,161,31,162,35,36,97,157,109,110,138,99,163,127,118}, /* 9 */
    {164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,0,0,0,0,0,0}, /* . */
    {164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,164,0,0,0,0,0,0,116,160,165,165}, /* , */
    {1,81,5,6,19,8,9,9,9,130,131,97,109,166,138,112,114,34,34,124,164,164,164,0,0,0,0,0}, /* ? */
    {136,136,36,36,157,157,150,110,158,159,159,113,113,34,34,116,116,160,160,165,119,167,153,153,121,121,23,23}, /* / */
    {164,164,164,164,164,164,164,164,28,28,28,28,164,164,164,164,28,28,28,28,164,164,164,164,164,164,164,164}, /* = */
};
static const uint8_t direct[][24] = {
    {168,169,170,171,172,173,174,175,176,92,177,177,178,179,180,181,172,148,171,170,182,169,168,168}, /* K */
    {168,168,183,183,183,184,184,185,185,31,31,186,186,187,187,187,168,168,168,168,168,168,168,168}, /* M */
    {188,5,18,18,169,168,168,168,168,169,18,18,5,188,189,190,172,172,171,100,170,169,169,168}, /* R */
    {134,191,162,162,183,168,168,168,120,192,193,194,135,195,132,196,168,168,168,183,18,162,191,134}, /* S */
    {168,168,168,168,168,168,168,168,168,168,168,168,168,168,168,168,168,168,168,183,162,191,191,134}, /* U */
    {133,133,133,133,134,134,134,134,143,143,143,143,197,197,197,191,162,162,198,198,168,168,168,168}, /* A */
    {188,5,18,18,169,168,168,168,168,169,18,18,5,188,153,153,153,153,153,153,153,153,153,153}, /* P */
    {31,31,31,113,113,113,113,113,113,113,113,113,113,113,113,113,113,113,113,113,113,113,113,113}, /* T */
    {153,153,153,153,153,153,153,153,153,153,153,153,153,153,153,153,153,153,153,153,153,31,31,31}, /* L */
    {134,191,162,162,183,168,168,168,168,168,168,168,168,168,168,168,168,168,168,183,162,162,191,134}, /* O */
    {31,31,31,153,153,153,153,153,153,41,41,41,41,153,153,153,153,153,153,153,153,31,31,31}, /* E */
    {168,168,168,199,200,200,201,201,202,203,204,187,187,205,206,207,208,208,209,209,169,168,168,168}, /* N */
};
/* First ten keys of each course share glyphs. */
static const uint8_t direct_index[2][10] = {
    {0,1,2,3,4,5,6,7,8,9},
    {0,1,4,2,10,3,11,5,6,7}
};
static const uint8_t first_two[][32] = {
    {210,211,212,213,214,215,216,217,218,219,220,221,222,223,223,224,224,225,226,227,228,228,229,230,214,231,213,212,212,210,210,232}, /* K */
    {232,232,232,233,233,234,234,235,235,236,236,237,237,238,238,239,239,240,240,241,241,242,232,232,232,232,232,232,232,232,232,232}, /* M */
};
static void key_badge(int x,int y,int digit)
{
    char num[2]={(char)('0'+digit),0};
    ST7735S_FillRect(x-6,y,12,10,SKY);
    text_at(x-3,y+1,num,COLOR_BG,SKY,1);
}
static void bank_tile(int digit)
{
    /* LCWO includes '=' on key 1. ARRL uses the five-sign spacing. */
    static const uint8_t arrl_x[]={1,9,16,23,34};
    if (!group_enabled(digit)) return;
    int x=2+42*((digit-1)%3), y=17+33*((digit-1)/3);
    ST7735S_FillRect(x,y,40,31,PANEL);
    key_badge(x+20,y+1,digit);
    for (int i=0;groups[digit][i];i++) {
        int id=glyph_id(groups[digit][i]);
        if (stage_index(id)<0) continue;
        const BankGlyph *g=&bank_face[id];
        int dx=digit==1 && !cfg_now.course ? arrl_x[i] : g->x;
        uint16_t ink=id>=FIRST_DIGIT && id<=LAST_DIGIT ? GOLD : INK;
        ST7735S_SetWindow(x+dx,y+14,g->width,g->height);
        for (int j=0;j<g->height;j++) {
            unsigned bits=bank_stroke[g->rows[j]];
            for (int mask=1<<(g->width-1);mask;mask>>=1)
                ST7735S_PushPixel(bits&mask ? ink : PANEL);
        }
        ST7735S_End();
    }
}
static void sign_tile(int i,int count)
{
    char c=ui.group ? groups[ui.group][i] : symbol(i);
    int id=glyph_id(c);
    if (stage_index(id)<0) return;
    int x=2+42*(i%3),w=40;
    int cols=count==2?2:3;
    int rows=(count+2)/3;
    if (count==10) rows=3;
    int y=17+(i/cols)*(99/rows),h=99/rows-2;
    if (count==2) { w=61; x=2+63*i; }
    if (count==10 && i>=6) { x=1+(i-6)*32; y=83; w=30; }
    if (ui.group && ui.page==INPUTTING) { y=30+(i/3)*42; h=40; }
    ST7735S_FillRect(x,y,w,h,PANEL);
    /* The three aspect ratios have individual pixel grids. No resampling:
       one pixel per dot for short rows or two for a one-row selection. */
    int scale=rows==1 ? 2 : 1;
    int gw=count==2 ? 22 : rows==3 ? 16 : 18;
    int gh=count==2 ? 32 : rows==3 ? 24 : 28;
    if (rows==1) {
        key_badge(x+w/2,y+4,i+1);
        y+=15; h-=15;
    } else {
        key_badge(x+6,y+1,(i+1)%10);
        x+=12; w-=12;
    }
    ST7735S_SetWindow(x+(w-gw*scale)/2,y+(h-gh*scale)/2,gw*scale,gh*scale);
    uint16_t ink=c>='0' && c<='9' ? GOLD : INK;
    const uint8_t *face=count==2 ? first_two[i] :
        rows==3 ? direct[direct_index[cfg_now.course][i]] : choice[id];
    for (int j=0;j<gh;j++) {
        unsigned bits=stroke[face[j]];
        for (int r=0;r<scale;r++)
            for (int mask=1<<(gw-1);mask;mask>>=1) {
                uint16_t pixel=bits&mask ? ink : PANEL;
                ST7735S_PushPixel(pixel);
                if (scale==2) ST7735S_PushPixel(pixel);
            }
    }
    ST7735S_End();
}

static void grid(void)
{
    if (cfg_now.stage>10 && !ui.group) {
        for (int i=1;i<=9;i++) bank_tile(i);
    } else {
        /* Reserve both keypad rows from the first unlocked group member.
           sign_tile leaves unavailable keys blank at their final positions. */
        int count=ui.group ? 6 : cfg_now.stage;
        for (int i=0;i<count;i++) sign_tile(i,count);
    }
}
static void answer_footer(void)
{
    bool timed=ui.page==INPUTTING;
    bool zero=cfg_now.stage>10 && lookup('0')>=0 && (!timed || !opts.blind);
    if (zero) key_badge(69,116,0);
    if (!timed || (run.r.kind!=TEST_RUN && !run.repeated)) {
        char b[32];
        caption(b,"* ",T_REPLAY);
        text_at(zero?1:64-columns(b)*3,118,b,MUTED,COLOR_BG,1);
    }
}
static void question_summary(void)
{
    char b[24];
    if (ui.guided) {
        ratio(b,lesson_now.done,study_count());
        UI_TitleRight(b,SKY);
    }
}
static void question_screen(void)
{
    char b[24];
    elapsed(b);
    Clear(ui.mode==FOCUS?"CW !":"KOCH",ui.guided?"":b);
    question_summary();
    grid();
    answer_footer();
}

static void result_screen(void)
{
    char b[48];
    char right=symbol(ui.last_id), a=ui.last_answer;
    bool ok=right==a, prev=ui.page==PREVIOUS;
    elapsed(b);
    Clear(ui.mode==FOCUS?"CW !":"KOCH",b);
    line(15,ok?"OK":a?tr(T_WRONG):tr(T_SKIP),ok?TEAL:ROSE);
    letter(b,right); centered(33,b,INK,4);
    letter(append(append(b,tr(T_ANSWER)),"  "),a?a:'_');
    line(78,b,ok?TEAL:ROSE);
    if (ui.mode==FOCUS) {
        ratio(b,stats.right[2],stats.extra[2]);
        line(91,b,MUTED);
    } else score_line(91);
    append(append(b,"MENU "),prev?tr(T_AGAIN):tr(T_NEXT));
    line(104,b,INK);
    line(117,ui.auto_next?"AUTO    *    EXIT":"*    EXIT",SKY);
}
static void marked_sign(int x,int i,char c,bool bad)
{
    bool sheet=ui.page==SHEET;
    int y=sheet ? 35 : 42;
    char a[2]={c,0};
    text_at(x+3,y,a,INK,COLOR_BG,2);
    a[0]=(char)('1'+i);
    text_at(x+6,sheet?56:62,a,bad?ROSE:SKY,COLOR_BG,1);
    ST7735S_FillRect(x,sheet?68:73,sheet?18:17,3,bad?ROSE:PANEL);
}
static void self_screen(void)
{
    char b[48];
    int m=ui.mode-1;
    elapsed(b);
    Clear("CW",b);
    ratio(b,stats.right[m],stats.extra[m]);
    line(16,b,MUTED);
    if (ui.page==SELF) {
        if (snd.state!=IDLE) line(36,tr(T_HEAR),SKY);
        line(51,tr(T_WRITE),TEAL);
        caption(b,"MENU ",T_SHOW);
        line(99,b,SKY);
    } else {
        /* Marks belong to the learner's notes. Keep the answer itself neutral. */
        line(28,tr(T_CORRECT),TEAL);
        int x=(128-23*ui.count-(ui.word_at ? 10 : 0))/2;
        for (int i=0;i<ui.count;++i) {
            if (ui.word_at && i==ui.word_at) x+=10;
            marked_sign(x+3,i,ui.batch[i],ui.marks & (1u<<i));
            x+=23;
        }
        line(83,tr(T_MARK),INK);
        line(99,"MENU OK",TEAL);
    }
    line(116,"*    EXIT",MUTED);
}
static void meter(bool force)
{
    uint32_t left=run.deadline-gAppsUptimeMs;
    int n=due(run.deadline) ? 0 : (int)(120*left/run.window);
    int prev=run.last_bar;
    if (!force && n==prev) return;
    bool warning=!run.selected && left<=1000;
    /* A new prompt, second tap or colour change needs a full bar.
       Otherwise just clear the newly elapsed strip, typically 1 column. */
    if (!force && n<prev && warning==run.warning) {
        ST7735S_FillRect(4+n,12,prev-n,3,PANEL);
    } else {
        uint16_t color=run.selected ? SKY : warning ? GOLD : TEAL;
        if (n) ST7735S_FillRect(4,12,n,3,color);
        if (n<120) ST7735S_FillRect(4+n,12,120-n,3,PANEL);
    }
    run.warning=warning;
    run.last_bar=n;
}
static void measure_line(int y,const char *label,int value,uint16_t color)
{
    char b[16];
    PutInt(b,value);
    text_at(6,y,label,MUTED,COLOR_BG,1);
    text_at(122-6*columns(b),y,b,color,COLOR_BG,1);
}
static void timed_choices(void)
{
    char b[24];
    meter(true);
    if (run.selected) {
        uint32_t ms=run.first-run.opened;
        append(PutInt(b,ms)," MS");
        line(19,b,run.repeated ? MUTED : ms<=run.soft ? TEAL : GOLD);
    }
    if (!opts.blind) grid();
    else {
        if (ui.group) PutInt(b,ui.group);
        else append(b,"?");
        centered(48,b,INK,4);
    }
}
static void train_draw(void)
{
    char b[64];
    Report *r=&run.r;
    int kind=r->kind;
    if (ui.page==PACE) {
        Options *v=&run.draft;
        ratio(b,cfg_now.stage,limit());
        heading(mode_name(kind),b);
        if (kind==TEST_RUN) {
            centered(22,"45 / 50",INK,2);
            append(append(append(b,tr(T_NEW)),"  "),"80%"); line(47,b,SKY);
            append(PutInt(b,v->speed)," WPM"); line(60,b,MUTED);
            append(b,tr(T_ONCE));
        } else {
            PutInt(b,v->speed); setting_row(1,tr(T_SPEED),b,run.field==1);
            PutInt(b,lengths[v->group-1]); setting_row(2,tr(T_SIGNS),b,run.field==2);
            if (v->pace==4) PutInt(append(b,"AUTO "),10*v->auto_ms10);
            else append(PutInt(b,window_ms(v->pace,v->auto_ms10))," MS");
            setting_row(3,tr(T_FAST),b,run.field==3);
            setting_row(4,tr(T_BLIND),tr(v->blind ? T_ON : T_OFF),run.field==4);
            if (run.field>=1 && run.field<=4) edit_hint(66);
            else line(66,"UP/DN   MENU   EXIT",MUTED);
            if (kind==PAIRS) letter(append(letter(b,symbol(run.pair[0]))," / "),symbol(run.pair[1]));
            else caption(b,"* ",T_SAVE);
        }
        line(81,audio_error?tr(T_AUDIO):b,GOLD);
        if (last_report.done) {
            caption(b,"6 ",T_LAST);
            action(2,95,124,b,run.field==(kind==TEST_RUN ? 1 : 5),TEAL);
        }
        practice_start(112,run.field);
        return;
    }
    ratio(b,r->done,target_count());
    heading(mode_name(kind),b);
    if (ui.page==HEARING) {
        append(PutInt(b,r->speed)," WPM");
        line(20,b,MUTED);
        line(44,tr(T_HEAR),TEAL);
        centered(66,"_",INK,2);
        line(99,kind==TEST_RUN?tr(T_ONCE):"",GOLD);
    } else if (ui.page==INPUTTING) {
        timed_choices();
        answer_footer();
    } else if (ui.page==REVIEW) {
        line(17,"CW",MUTED);
        letter(b,ui.batch[0]); text_at(58,30,b,INK,COLOR_BG,2);
        letter(b,run.typed);
        text_at(58,57,b,run.typed==ui.batch[0]?TEAL:ROSE,COLOR_BG,2);
        line(81,tr(T_ANSWER),MUTED);
        static const uint8_t outcome_label[]={
            [HIT_MISSED]=T_MISSED, [HIT_FAST]=T_FAST, [HIT_SLOW]=T_SLOW,
            [HIT_WRONG]=T_WRONG, [HIT_REPLAY]=T_REPLAY
        };
        char *p=append(b,tr(outcome_label[run.outcome]));
        if (run.outcome!=HIT_MISSED && !run.repeated) append(PutInt(append(p,"  "),run.first-run.opened)," MS");
        line(94,b,run.outcome==HIT_FAST?TEAL:run.outcome==HIT_WRONG?ROSE:GOLD);
        caption(b,"*    MENU ",T_NEXT); line(107,b,INK);
        if (ui.auto_next) line(119,"AUTO",MUTED);
    } else {
        bool ok=qualified(r);
        append(PutInt(append(ratio(b,r->good,r->done),"  "),100*r->good/r->done),"%");
        line(15,b,ok?TEAL:INK);
        bar(26,100*r->good/r->done,TEAL);
        measure_line(32,tr(T_FAST),r->instant,TEAL);
        measure_line(42,tr(T_SLOW),r->slow,GOLD);
        measure_line(52,tr(T_WRONG),r->done-r->good-r->missed,ROSE);
        measure_line(62,tr(T_MISSED),r->missed,ROSE);
        measure_line(72,tr(T_REPLAY),r->replay,SKY);
        if (r->timed) append(PutInt(append(append(b,tr(T_MEAN))," "),r->average)," MS");
        else append(b,"-");
        line(83,b,MUTED);
        if (ui.guided && (kind==TEST_RUN ? !ok : !fluent(r))) {
            failure_hint(b,r);
        } else if (kind==TEST_RUN) {
            char *p=ratio(append(letter(b,symbol(r->stage-1))," "),r->fresh_ok,r->fresh);
            append(append(p,"  "),ok?tr(T_PASS):tr(T_RETRY));
        } else if (ui.guided) {
            char *p=append(append(b,tr(T_FIRST))," ");
            append(PutInt(p,100u*(r->good-r->replay)/r->done),"%");
        } else append(PutInt(b,r->speed)," WPM");
        line(94,b,(kind==TEST_RUN ? ok : fluent(r))?TEAL:GOLD);
        if (ui.guided) lesson_action(b);
        else append(b,tr(T_RETRY));
        bool extra=kind==REFLEX && !ui.guided;
        int w=r->weak_count ? 95 : 124;
        action(2,106,w,b,!ui.cursor,TEAL);
        if (r->weak_count) {
            letter(append(b,"* "),symbol(r->weak));
            text_at(103,106,b,SKY,COLOR_BG,1);
        }
        caption(b,"2 ",T_ERRORS);
        action(2,118,extra?62:124,b,ui.cursor==1,TEAL);
        if (extra) {
            caption(b,"6 ",T_COPY);
            action(66,118,60,b,ui.cursor==2,TEAL);
        }
    }
}

static void paper_draw(void)
{
    char b[64];
    ratio(b,cfg_now.stage,limit());
    heading(tr(T_COPY),b);
    if (ui.page==PAPER) {
        PutInt(b,copy.groups); setting_row(1,tr(T_ROWS),b,copy.field==1);
        PutInt(b,copy.width); setting_row(2,(copy.flags&VARIABLE)?"MAX":tr(T_SIGNS),b,copy.field==2);
        setting_row(3,tr(T_LENGTH),tr(copy.flags&VARIABLE ? T_RAND:T_FIX),copy.field==3);
        PutInt(b,copy.speed); setting_row(4,tr(T_SPEED),b,copy.field==4);
        PutInt(b,copy.eff); setting_row(5,tr(T_EFF),b,copy.field==5);
        setting_row(6,tr(T_GUIDE),copy.flags&CUSTOM?tr(T_MINE):"AUTO",copy.field==6);
        copy_title(b); line(90,audio_error?tr(T_AUDIO):b,GOLD);
        if (copy.field) edit_hint(101);
        else { caption(b,"UP/DN   * ",T_SAVE); line(101,b,MUTED); }
        practice_start(115,copy.field);
    } else if (ui.page==AIR) {
        bool live=snd.state!=IDLE;
        speeds(b,copy.speed,copy.eff); line(20,b,MUTED);
        copy_title(b); centered(43,b,INK,2);
        line(70,live?tr(T_HEAR):tr(T_FINAL),SKY);
        if (!live) { caption(b,"MENU ",T_CHECK); line(92,b,TEAL); }
        else line(92,tr(T_ONCE),TEAL);
        line(115,"EXIT",MUTED);
    } else if (ui.page==SHEET) {
        int begin=copy.offset[copy.row], n=copy.offset[copy.row+1]-begin;
        ratio(b,copy.row+1,copy.groups); line(17,b,SKY);
        for (int i=0;i<n;i++) {
            marked_sign(67-n*12+i*24,i,symbol(run.plan[begin+i]),
                        copy.marks[copy.row] & (1u<<i));
        }
        line(78,tr(T_MARK),INK);
        caption(b,"MENU ",copy.row+1==copy.groups?T_SAVE:T_NEXT); line(95,b,TEAL);
        line(114,copy.groups>1?"UP/DN   EXIT":"EXIT",MUTED);
    } else {
        int pct=100u*copy.good/copy.total;
        ratio(b,copy.good,copy.total); centered(18,b,INK,2);
        append(PutInt(b,pct),"%"); line(39,b,SKY);
        bar(51,pct,copy_target_met()?TEAL:GOLD);
        if (copy.fresh) {
            ratio(append(letter(b,symbol(cfg_now.stage-1)),"  "),copy.hit,copy.fresh);
            line(62,b,INK);
        }
        speeds(b,copy.speed,copy.eff); line(76,b,MUTED);
        append(b,tr(ui.guided?T_CONT:T_RETRY));
        action(2,92,124,b,ui.cursor==0,TEAL);
        caption(b,"2 ",T_ERRORS);
        action(2,104,124,b,ui.cursor==1,TEAL);
        line(117,"UP/DN   MENU   EXIT",MUTED);
    }
}
static void draw(void)
{
    char b[48];
    switch (ui.page) {
    case PACE: case HEARING: case INPUTTING: case REVIEW: case SUMMARY:
        train_draw(); break;
    case PROGRESS: progress_screen(); break;
    case CARD: case SESSION: coach_draw(); break;
    case MORE: more_screen(); break;
    case PAPER: case AIR: case SHEET: case TOTAL: paper_draw(); break;
    case HOME: home_screen(); break;
    case SETUP: setup_screen(); break;
    case LANG: {
        static const char *const names[8]={"ENGLISH","ESPAÑOL","DEUTSCH","POLSKI","ČEŠTINA","РУССКИЙ","ITALIANO","FRANÇAIS"};
        Clear("LANGUAGE",lang_id[ui.pos]);
        for (int i=0;i<8;++i) setting_row(i+1,names[i],lang_id[i],ui.pos==i);
        line(114,"UP/DN   MENU   EXIT",MUTED);
        break;
    }
    case BOOK:
    case LEVEL: study_screen(); break;
    case RANK: errors_screen(); break;
    case ASK: question_screen(); break;
    case PREVIOUS:
    case RESULT: result_screen(); break;
    case CHECK:
    case SELF: self_screen(); break;
    case WAITING:
        Clear("KOCH","");
        caption(b,"MENU ",T_NEXT);
        line(47,b,TEAL);
        caption(b,"* ",T_SHOW);
        line(73,b,MUTED);
        line(116,"EXIT",MUTED);
        break;
    case RESET:
        heading(tr(T_ZERO),"");
        line(18,tr(T_RESETALL),ROSE);
        line(35,tr(T_LOSS),INK);
        line(46,tr(T_DELETED),INK);
        append(PutInt(append(append(b,tr(T_STAGE))," "),cfg_now.stage)," > 2 (KM)");
        line(61,b,GOLD);
        line(75,tr(T_KEEP),MUTED);
        caption(b,"EXIT  ",T_CANCEL); line(96,b,TEAL);
        caption(b,"MENU  ",T_ERASE); line(113,b,ROSE);
        break;
    case UNSAVED:
        Clear("MORSE KOCH","");
        line(25,tr(T_NOSAVE),ROSE);
        line(52,"6 S > MENU",TEAL);
        line(77,"1 < MENU",SKY);
        line(105,"EXIT",GOLD);
        break;
    }
}

/* ---- Firmware lifecycle and scheduler ---- */

static void enter(void)
{
    memset(&ui,0,sizeof ui);
    memset(&snd,0,sizeof snd);
    memset(&copy,0,sizeof copy);
    /* USER_APP_RX prevents screen takeover. Probe mode also closes the
       receiver audio path while the independent PCM output plays Morse. */
    RADIO_ProbeBegin();
    const InputFeature_t *in = (const InputFeature_t *)SYS_Feature(SYS_FEATURE_INPUT,1);
    /* Keep a stray press of either PTT from interrupting an exercise where
       supported. No transmit API is used, even without the input feature. */
    if (in && in->size >= offsetof(InputFeature_t,release)+sizeof(in->release)
        && in->claim(INPUT_PTT)) ui.keys = in;
    const StorageFeature_t *s = (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE,1);
    ui.record_size=COMPACT;
    if (s && s->size >= offsetof(StorageFeature_t,save)+sizeof(s->save)) {
        ui.store = s;
#if APPDATA_FEATURE_REV >= 2
        if (s->rev>=2 && s->size>=offsetof(StorageFeature_t,capacity)+sizeof(s->capacity)) {
            unsigned cap=s->capacity();
            if (cap<COMPACT) ui.store=0;
            else if (cap>=sizeof ui.data) ui.record_size=sizeof ui.data;
        }
#endif
    }
    unsigned bytes=ui.store ? ui.store->load(RECORD,&ui.data,ui.record_size) : 0;
    bool prior=bytes==OLD_SMALL || bytes==OLD_LARGE || bytes==offsetof(Record,opt);
    if (bytes==OLD_LARGE) {
        uint8_t *p=(uint8_t *)&ui.data;
        for (int i=OLD_LARGE-1;i>=(int)OLD_SMALL;i--) p[i+sizeof(Lesson)]=p[i];
    }
    if ((!prior && bytes!=sizeof ui.data && bytes!=COMPACT) || !valid()) {
        bytes=0;
        memset(&ui.data,0,sizeof ui.data);
        cfg_now = (Config){0,2,25,1,600,1200,0,MISTAKES,FORMAT_12,20,2};
    } else if (cfg_now.format!=FORMAT_12) {
        /* Migrate early prototypes before adding the 1.1 training settings.
           Repurpose only the obsolete COPY 1 score and HOLD byte. */
        cfg_now.format=FORMAT_12;
        stats.extra[0]=stats.right[0]=0;
        if (cfg_now.pause==800) cfg_now.pause=1200;
        if (cfg_now.recall==12) cfg_now.recall=20;
        changed();
    }
    if (bytes<OLD_SMALL || opts.speed<12 || opts.speed>35 || opts.effective<5 ||
        opts.effective>opts.speed || !opts.group || opts.group>5 || opts.pace>4 ||
        opts.test_pace>3 || opts.origin>5 || opts.blind>1 || opts.auto_ms10<80 || opts.auto_ms10>250) {
        opts=(Options){25,12,2,4,0,200,2,1};
        memset(&last_report,0,sizeof last_report);
    }
    Lesson *l=&lesson_now;
    if (!bytes || prior || l->phase>COMPLETE || l->groups<1 || l->groups>20 ||
        l->width<2 || l->width>5 || l->flags>3 || l->step>21 || l->seconds>900 ||
        l->focus>cfg_now.stage || l->resume>EXAM || l->good>l->done || l->done>10) {
        *l=(Lesson){.groups=10,.width=5,.prev=255,.ref=255,.resume=STUDY,
            .phase=(stats.total || cfg_now.stage>2) ? WARM : STUDY};
        opts.group=2; opts.pace=4; opts.test_pace=1;
    }
    /* Older builds stored a warm-up score in prev. Do not treat it
       as a failed Identify block when restoring the old record. */
    if (opts.origin>=2) {
        if (l->phase==STUDY) l->prev=255;
        opts.origin=0;
    }
    if (!last_report.kind || last_report.speed<12 || last_report.speed>35 || last_report.kind>3 || last_report.effective<5 ||
        last_report.effective>last_report.speed || last_report.weak>=cfg_now.stage || last_report.stage!=cfg_now.stage || last_report.done>100 ||
        last_report.fresh_ok>last_report.fresh || last_report.good>last_report.done ||
        last_report.missed>last_report.done-last_report.good) memset(&last_report,0,sizeof last_report);
    memset(&run,0,sizeof run);
    audio_error=false;
    ui.last_tick = gAppsUptimeMs;
    go(HOME);
}
static void leave(void)
{
    stop_sound();
    if (ui.page != UNSAVED) (void)save();
    RADIO_ProbeEnd();
    if (ui.keys) ui.keys->release(INPUT_PTT);
}
/* A long gap indicates a suspended app or interrupted audio. Do not
   count that gap as practice or evaluate an incomplete test prompt. */
static void recover_playback(void)
{
    if (ui.page==AIR && snd.state!=IDLE) {
        audio_error=true;
        if (ui.guided) coach_card(); else paper_setup();
    } else if (ui.page==HEARING) {
        if (run.r.kind==TEST_RUN) {
            audio_error=true;
            if (ui.guided) coach_card(); else open_pace(TEST_RUN);
        } else {
            run.repeated=true;
            play_batch();
        }
    } else if (snd.state!=IDLE) {
        stop_sound();
        if (ui.page==ASK) resume_ask();
        else if (ui.page==SELF) self_play();
    }
}

static void count_practice(uint32_t dt,bool timed)
{
    if (!ui.guided) {
        if (timed && ui.session_ms<359999000u) ui.session_ms+=dt;
        return;
    }
    if (lesson_now.seconds>=900) return;
    bool active=ui.page==HEARING || ui.page==INPUTTING ||
        ((ui.page==REVIEW || ui.page==RESULT) && ui.auto_next) ||
        (ui.page==AIR && snd.state!=IDLE);
    if (ui.page==ASK && ui.idle<12000) {
        active=true;
        ui.idle+=dt;
    }
    if (!active) return;
    ui.fraction+=dt;
    if (ui.fraction>=1000) {
        ui.fraction-=1000;
        ++lesson_now.seconds;
        changed();
    }
}

/* Score a queued answer or open its response window only after the
   speaker has finished the last element. */
static void sound_finished(void)
{
    switch (ui.page) {
    case AIR:
        if (!audio_error) ui.repaint=true;
        else if (ui.guided) coach_card();
        else paper_setup();
        break;
    case HEARING:
        if (!audio_error) input_start();
        else if (ui.guided) coach_card();
        else open_pace(run.r.kind);
        break;
    case ASK:
        if (audio_error) go(HOME);
        else if (ui.pending) answer((char)ui.pending);
        break;
    case SELF:
        if (audio_error) go(HOME);
        else {
            ui.next_ms=gAppsUptimeMs+100u*cfg_now.recall;
            ui.repaint=true;
        }
        break;
    default: break;
    }
}

static void refresh_screen(bool full,bool timed,uint32_t sec)
{
    if (full) draw();
    else if (ui.previous_row) {
        list_row(ui.previous_row);
        list_row(ui.cursor+1);
    } else if (ui.redraw_grid && (ui.page==ASK || ui.page==INPUTTING)) {
        ST7735S_FillRect(0,16,128,99,COLOR_BG);
        if (ui.page==INPUTTING) timed_choices();
        else grid();
    } else if (ui.repaint && !ui.next_only) draw();
    if (!full && ui.page==ASK && ui.next_only) question_summary();
    bool clock_visible=(ui.page==ASK && !ui.guided) || ui.page==RESULT ||
                       ui.page==SELF || ui.page==CHECK;
    if (timed && clock_visible &&
        (sec!=elapsed_seconds() || ((full || ui.repaint) && sec>=900))) {
        char b[12];
        elapsed(b);
        bool finished=ui.guided ? lesson_now.seconds>=900 : ui.session_ms>=900000u;
        UI_TitleRight(b,finished ? GOLD : MUTED);
    }
    ui.previous_row=0;
    ui.repaint=ui.next_only=ui.redraw_grid=false;
}

static AppsResult_t tick(bool full)
{
    uint32_t dt=gAppsUptimeMs-ui.last_tick, sec=elapsed_seconds();
    ui.last_tick=gAppsUptimeMs;
    bool timed=ui.page==ASK || ui.page==RESULT || ui.page==SELF || ui.page==CHECK;
    if (dt>250) recover_playback();
    else count_practice(dt,timed);

    bool busy=snd.state!=IDLE;
    pump();
    if (busy && snd.state==IDLE) sound_finished();

    if (ui.page==INPUTTING) {
        if (due(run.deadline)) submit_sign(0);
        else if (!full && !ui.repaint) meter(false);
    }
    if (ui.page==REVIEW && ui.auto_next && due(ui.next_ms)) next_group();
    if (ui.page==SELF && snd.state==IDLE && cfg_now.autoplay && due(ui.next_ms)) go(CHECK);
    if (ui.page==RESULT && ui.auto_next && snd.state==IDLE && due(ui.next_ms)) ask();

    /* Keep flash writes out of playback and timed input. */
    if (ui.changed && ui.store && snd.state==IDLE && ui.page!=INPUTTING &&
        ui.page!=UNSAVED && due(ui.save_ms)) {
        if (!save()) ui.save_ms=gAppsUptimeMs+30000u;
    }
    refresh_screen(full,timed,sec);
    return APPS_STAY;
}

#if defined(__clang__)
#pragma clang attribute pop
#endif

USER_APP_RX("MORSE KOCH", enter, key, tick, leave,
            "MORSE KOCH TRAINER\n"
            "UP/DN  SCROLL\n"
            "MENU  SELECT / OK\n"
            "1  START/RESUME\n"
            "2  PROGRESS\n"
            "3  ERRORS\n"
            "4  FREE PRACTICE\n"
            "5  ALPHABET\n"
            "6  SETTINGS\n"
            "7  COPY\n"
            "8  REFLEX\n"
            "9  TEST 50\n"
            "2 > 3  SET STAGE\n"
            "6 > 9  LANGUAGE\n"
            "2 > 0  RESET\n"
            "IN DRILL\n"
            "0-9  ANSWER\n"
            "1-9  GROUP IF >10\n"
            "1-6  SIGN IN GROUP\n"
            "MENU  LAST SIGN\n"
            "*  REPLAY\n"
            "=  SKIP IN TEST\n"
            "EXIT  BACK / QUIT\n"
            "VFO MUTED IN APP");
