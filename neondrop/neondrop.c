// NEON DROP: falling blocks with bombs and rainbow pieces.
#include "app/userapp.h"

#define W 10
#define H 16
#define S 8                       /* bunka v pixelech */
#define BOMB 7
#define RAINBOW 8
#define RAINV 11                  /* duhovka na displeji */
#define GHOST 16
#define FLASH 10
#define JUNK  9                    /* sede kameny v rezimu KOPANI */
#define BG    RGB565(0, 0, 0)
#define PANEL RGB565(10, 8, 34)
#define GOLD  RGB565(255, 215, 60)
#define WHITE RGB565(255, 255, 255)
#define CYAN  RGB565(0, 230, 255)
#define PINK  RGB565(255, 40, 160)
#define GREY  RGB565(120, 125, 160)

static const uint16_t COL[9] = {
	RGB565(0, 230, 255), RGB565(255, 220, 0), RGB565(190, 70, 255), RGB565(40, 255, 110),
	RGB565(255, 50, 80), RGB565(50, 120, 255), RGB565(255, 140, 0), RGB565(255, 40, 160),
	RGB565(110, 116, 140) };
/* tvary v mrizce N x N, bit = y * N + x */
static const uint16_t SHAPE[9] = { 0x00F0, 0x000F, 0x003A, 0x001E, 0x0033, 0x0039, 0x003C, 0x0001, 0x0001 };
static const uint8_t  SIZE[9]  = { 4, 2, 3, 3, 3, 3, 3, 1, 1 };

static uint8_t  board[H][W], shown[H][W];
static int8_t   px, py;
static uint8_t  type, rot, next, next2, level, chain, falling;
static bool     swapped;
static uint16_t anim;
static uint16_t lines, ms, flash;
static uint32_t score;
static bool     over, paused, menu, won;
static uint8_t  mode, quads, maxchain;    /* 0 maraton, 1 sprint 40, 2 kopani */
static uint16_t pieces;
static struct { int16_t y; uint8_t t; } drop[4];   /* padajici kostky v menu */
static uint8_t  glow;
/* difficulty: fall time at level 1 and per level (ms), lines per level, bonus pieces by play time (ms) */
typedef struct { char name[7]; uint16_t fall, faster; uint8_t per; uint32_t first, gap; } Diff_t;
static const Diff_t DIFF[3] = {
	{ " EASY ", 800, 45, 12, 20000, 25000 },
	{ "NORMAL", 700, 55,  8, 30000, 35000 },
	{ " HARD ", 600, 55,  4, 60000, 70000 },
};
#define BONUS_RAND 20000
static uint8_t  diff = 1;
static uint16_t held;                     /* ms a move key has been held */
static const InputFeature_t *input;
static bool     mute, helping;

static void sound(uint16_t hz, uint16_t len)
{
	if (!mute)
		RADIO_Beep(hz, len);
}
static uint32_t bonus_at;
static bool     bonus_rainbow;
static uint32_t clock_ms, top[3][3];      /* best per difficulty and mode; SPRINT and DIG: time in s */
/* records are kept in the radio's flash */
#define SAVE_KEY 0x4E445032u              /* "NDP2": DIG records are times */
#define OLD_KEY  0x4E445031u              /* "NDP1": DIG records were scores */
static const StorageFeature_t *store;
static bool     dirty;

/* the system allows one save in 5 s: a refused one is tried again later */
static void flush(void)
{
	if (dirty && store && store->save(SAVE_KEY, top, sizeof top))
		dirty = false;
}
static const char MODE[3][10] = { " MARATHON", "SPRINT 40", "   DIG   " };

static bool part(uint8_t t, uint8_t r, int x, int y)
{
	int n = SIZE[t];
	for (uint8_t i = 0; i < r; i++) {
		int k = x;
		x = y;
		y = n - 1 - k;
	}
	return (SHAPE[t] >> (y * n + x)) & 1;
}

static bool fits(int nx, int ny, uint8_t r)
{
	for (int y = 0; y < SIZE[type]; y++)
		for (int x = 0; x < SIZE[type]; x++)
			if (part(type, r, x, y) && (nx + x < 0 || nx + x >= W || ny + y >= H ||
			                            (ny + y >= 0 && board[ny + y][nx + x])))
				return false;
	return true;
}

/* barvy pozadi a ramecku podle levelu */
static const uint16_t BGA[4] = { RGB565(12, 10, 36), RGB565(30, 6, 30), RGB565(4, 26, 30), RGB565(32, 14, 4) };
static const uint16_t BGB[4] = { RGB565(18, 16, 52), RGB565(44, 10, 44), RGB565(6, 38, 42), RGB565(46, 22, 6) };
static const uint16_t EDGE[4] = { RGB565(0, 230, 255), RGB565(255, 40, 160), RGB565(40, 255, 110), RGB565(255, 140, 0) };

static void rect(int x, int y, int w, int h, uint16_t c)
{
	ST7735S_FillRect((uint8_t)x, (uint8_t)y, (uint8_t)w, (uint8_t)h, c);
}

static void block3d(int a, int b, int n, uint16_t c)
{
	uint16_t dark = (uint16_t)((c >> 1) & 0x7BEF);

	rect(a, b, n, n, dark);
	rect(a, b, n - 1, n - 1, (uint16_t)(dark + 0x7BEF));    /* svetla hrana */
	rect(a + 1, b + 1, n - 2, n - 2, c);
	rect(a + 2, b + 2, 2, 1, WHITE);
	rect(a + 2, b + 3, 1, 1, WHITE);
}

/* kulata bomba s knotem */
static void bomb(int a, int b, uint16_t spark)
{
	rect(a + 2, b + 2, 4, 6, COL[8]);
	rect(a + 1, b + 3, 6, 4, COL[8]);
	rect(a + 2, b + 3, 4, 4, RGB565(30, 30, 40));
	rect(a + 2, b + 3, 1, 1, WHITE);
	rect(a + 4, b + 1, 1, 1, GREY);
	rect(a + 5, b, 2, 2, spark);
}

static void rainbow(int a, int b, int shift)
{
	for (int i = 0; i < 4; i++)
		rect(a + 1, b + i * 2, 6, 2, COL[(i + shift) % 7]);
	rect(a, b + 1, 8, 6, COL[(shift + 5) % 7]);
	rect(a + 2, b + 2, 4, 4, COL[(shift + 2) % 7]);
	rect(a + 3, b + 3, 2, 2, WHITE);
}

/* sloupky kolem plochy: dilky a svetlo, ktere po nich bezi dolu */
static void pillars(uint16_t c, int glow)
{
	uint16_t dark = (uint16_t)((c >> 1) & 0x7BEF);

	for (int i = 0; i < 16; i++) {
		uint16_t k = i == glow ? WHITE : i & 1 ? c : dark;
		rect(0, i * 8, 1, 8, k);
		rect(81, i * 8, 2, 8, k);
	}
}

/* ramecek se zkosenymi rohy */
static void box(int y, int h, uint16_t c)
{
	rect(85, y, 41, 1, c);
	rect(85, y + h - 1, 41, 1, c);
	rect(84, y + 1, 1, h - 2, c);
	rect(126, y + 1, 1, h - 2, c);
}

static void cell(int x, int y, uint8_t v)
{
	int a = 1 + x * S, b = y * S;
	uint16_t bg = (x + y) & 1 ? BGB[level & 3] : BGA[level & 3];

	if (v == BOMB + 1) {
		rect(a, b, S, S, bg);
		bomb(a, b, GOLD);
		return;
	}
	if (v == RAINV) {
		rainbow(a, b, glow);
		return;
	}
	if (v && v < FLASH) {
		block3d(a, b, S, COL[v - 1]);
		return;
	}
	rect(a, b, S, S, bg);
	if (v >= GHOST) {                             /* stin: jen rohy */
		uint16_t c = COL[v - GHOST - 1];
		for (int i = 0; i < 4; i++) {
			int cx = a + (i & 1) * 5, cy = b + (i >> 1) * 5;
			rect(cx, cy + (i >> 1) * 2, 3, 1, c);
			rect(cx + (i & 1) * 2, cy, 1, 3, c);
		}
	} else if (v == FLASH) {
		rect(a, b, S, S, WHITE);
	}
}

/* prekresli jen bunky, ktere se zmenily */
static void render(void)
{
	int gy = py;

	if (flash)
		return;
	while (!falling && !over && fits(px, gy + 1, rot))
		gy++;
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			uint8_t v = board[y][x];
			int lx = x - px;
			if (!v && !falling && !over && lx >= 0 && lx < SIZE[type]) {
				if (y >= py && y - py < SIZE[type] && part(type, rot, lx, y - py))
					v = type == RAINBOW ? RAINV : (uint8_t)(type + 1);
				else if (y >= gy && y - gy < SIZE[type] && part(type, rot, lx, y - gy))
					v = (uint8_t)(GHOST + type + 1);
			}
			if (v != shown[y][x]) {
				shown[y][x] = v;
				cell(x, y, v);
			}
		}
}

static void render(void);

static void number(int y, const char *name, uint32_t v, uint16_t c)
{
	char b[12];
	UI_PrintString(name, 90, (uint8_t)y, EDGE[level & 3], PANEL, 1);
	PutInt(b, (int)v);
	UI_PrintPadded(b, 90, (uint8_t)(y + 8), c, PANEL, 6);
	box(y - 2, 19, EDGE[level & 3]);
}

static void preview(uint8_t t, int cy, int n)
{
	int w = SIZE[t], x0 = 105 - w * n / 2;
	int y0 = cy - (t == 0 ? n / 2 : n);           /* I ma 1 radu, ostatni 2 */

	if (t == BOMB) {
		bomb(101, cy - 4, GOLD);
		return;
	}
	if (t == RAINBOW) {
		rainbow(101, cy - 4, 0);
		return;
	}
	for (int y = 0; y < w; y++)
		for (int x = 0; x < w; x++)
			if (part(t, 0, x, y))
				block3d(x0 + x * n, y0 + (t ? y : y - 1) * n, n, COL[t]);
}

static uint32_t junk_rows(void)
{
	uint32_t n = 0;

	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			if (board[y][x] == JUNK) {
				n++;
				break;
			}
	return n;
}

static void panel(void)
{
	rect(84, 10, 43, 22, EDGE[level & 3]);
	rect(85, 11, 41, 20, BG);                     /* dalsi kostka */
	preview(next, 21, 8);
	rect(85, 34, 41, 11, PANEL);                  /* a ta po ni */
	box(33, 13, EDGE[level & 3]);
	preview(next2, 39, 5);
	number(49, mode ? "TIME" : "SCORE", mode ? clock_ms / 1000u : score, WHITE);
	if (mode == 2)
		number(69, "JUNK", junk_rows(), WHITE);       /* rows still to dig out */
	else
		number(69, mode ? "LEFT" : "LINES", mode ? (lines < 40 ? 40u - lines : 0) : lines, WHITE);
	number(89, "LEVEL", level + 1u, GOLD);
	rect(86, 107, 40, 3, BG);                     /* postup do dalsiho levelu */
	rect(86, 107, (int)(lines % DIFF[diff].per) * 40 / DIFF[diff].per, 3, EDGE[level & 3]);
}

static void banner(const char *t, uint16_t c)
{
	UI_PrintPadded(t, 88, 114, c, PANEL, 6);
	box(111, 12, *t ? c : (uint16_t)((EDGE[level & 3] >> 1) & 0x7BEF));
}

static void stat(uint8_t y, const char *name, uint32_t v)
{
	char b[12];
	UI_PrintString(name, 11, y, GREY, BG, 1);
	PutInt(b, (int)v);
	UI_PrintPadded(b, 45, y, WHITE, BG, 5);
}

/* okno pres hraci plochu */
static void popup(void)
{
	rect(4, 18, 74, 92, EDGE[level & 3]);
	rect(6, 20, 70, 88, BG);
	UI_PrintString(!over ? "  PAUSE  " : won ? "YOU WIN!!" : "GAME OVER", 14, 25, won && over ? COL[3] : GOLD, BG, 1);
	stat(40, "BEST", top[diff][mode]);
	stat(50, "PIECE", pieces);
	stat(60, "QUADS", quads);
	stat(70, "CHAIN", maxchain);
	UI_PrintString(over ? "MENU AGAIN" : "MENU PLAY", 12, 86, CYAN, BG, 1);
	UI_PrintString("EXIT BACK", 14, 96, PINK, BG, 1);
}

/* jen volby rezimu: pri prepinani se zbytek obrazovky neprekresluje */
static void menu_items(void)
{
	for (uint8_t i = 0; i < 3; i++) {
		uint8_t y = (uint8_t)(58 + i * 15);
		rect(24, y - 3, 80, 14, i == mode ? EDGE[i] : PANEL);
		rect(25, y - 2, 78, 12, i == mode ? BG : PANEL);
		UI_PrintString(MODE[i], 37, y, i == mode ? WHITE : GREY, i == mode ? BG : PANEL, 1);
	}
	UI_PrintString("<", 30, 103, GOLD, PANEL, 1);
	UI_PrintString(DIFF[diff].name, 46, 103, diff == 2 ? PINK : diff ? CYAN : COL[3], PANEL, 1);
	UI_PrintString(">", 92, 103, GOLD, PANEL, 1);
}

/* d = 0: nakresli; d > 0: kostka klesne o d, smaze se jen uvolneny prouzek nahore
 * (mazani cele kostky bylo na displeji videt jako sikma cerna cara) */
static void drop_draw(int i, int d)
{
	int x0 = i & 1 ? 107 : 3;
	int top = i & 1 ? 18 : 8;                     /* vpravo zacinaji az pod napovedou */

	for (int pass = 0; pass < 2; pass++)
		for (int y = 0; y < 3; y++)
			for (int x = 0; x < SIZE[drop[i].t]; x++) {
				if (!part(drop[i].t, 0, x, y))
					continue;
				int old = drop[i].y + y * 6, now = old + d;
				if (!pass) {
					if (d && old >= top && old <= 114)
						rect(x0 + x * 6, old, 5, now > 114 ? 5 : d, PANEL);
				} else if (now >= top && now <= 114)
					rect(x0 + x * 6, now, 5, 5, COL[drop[i].t]);
			}
	drop[i].y = (int16_t)(drop[i].y + d);
}

static void animate(void)
{
	for (int i = 0; i < 4; i++) {
		drop_draw(i, 2 + (i & 1));
		if (drop[i].y > 114) {
			drop[i].y = -12;
			drop[i].t = (uint8_t)(1 + Random(6));
		}
	}
}

/* "0 HELP" in a tiny 3 x 5 font, dim grey */
static void help_hint(void)
{
	static const uint16_t GLYPH[5] = { 0x7B6F, 0x5BED, 0x79E7, 0x4927, 0x7BE4 };   /* 0 H E L P */
	static const uint8_t  AT[5] = { 103, 111, 115, 119, 123 };

	for (int g = 0; g < 5; g++)
		for (int p = 0; p < 15; p++)
			if (GLYPH[g] & (0x4000 >> p))
				rect(AT[g] + p % 3, 10 + p / 3, 1, 1, RGB565(80, 80, 104));
}

/* uvodni obrazovka pres cely displej */
static void title(void)
{
	rect(0, 0, 128, 128, PANEL);
	for (int i = 0; i < 40; i++)
		rect(Random(128), Random(128), 1, 1, COL[Random(9)]);
	for (int i = 0; i < 16; i++) {
		block3d(i * 8, 0, 8, COL[i % 8]);
		block3d(i * 8, 120, 8, COL[7 - i % 8]);
	}
	UI_PrintString("NEON", 40, 14, CYAN, PANEL, 2);
	UI_PrintString("DROP", 40, 34, PINK, PANEL, 2);
	for (int i = 0; i < 4; i++) {
		drop[i].y = (int16_t)(i * 31);
		drop[i].t = (uint8_t)(1 + Random(6));
		drop_draw(i, 0);
	}
	menu_items();
	help_hint();
	UI_PrintString("MENU START", 34, 111, GOLD, PANEL, 1);
}

static void help(void)
{
	static const char *const ROW[] = {
		"4 6     MOVE",     "5 UP    ROTATE",   "1       ROTATE BACK",
		"8 DOWN  SOFT DROP", "2       HARD DROP", "*       SWAP NEXT",
		"MENU    PAUSE",    "EXIT    PAUSE/MENU", "0       SOUND ON/OFF",
		"HOLD 4 6 8 = REPEAT" };

	rect(0, 0, 128, 128, PANEL);
	UI_PrintString("CONTROLS", 40, 3, CYAN, PANEL, 1);
	rect(4, 13, 120, 1, PINK);
	for (int i = 0; i < 10; i++)
		UI_PrintString(ROW[i], 4, (uint8_t)(18 + i * 10), i == 9 ? GOLD : WHITE, PANEL, 1);
	UI_PrintString("EXIT: BACK", 34, 119, GREY, PANEL, 1);
}

static void screen(void)
{
	rect(0, 0, 128, 128, PANEL);
	pillars(EDGE[level & 3], -1);
	UI_PrintString("NEXT", 94, 1, EDGE[level & 3], PANEL, 1);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			shown[y][x] = 255;
	panel();
	banner(type < BOMB || over ? "" : type == BOMB ? "BOMB!" : "COLOR!", PINK);
	for (int y = 0; y < H; y++)                   /* plocha i behem zablesku */
		for (int x = 0; x < W; x++)
			cell(x, y, shown[y][x] = board[y][x]);
	render();
	if (over || paused)
		popup();
}

static void finish(bool win)
{
	over = true;
	won = win;
	dirty = true;
	sound(win ? 1800 : 300, 300);
	if (mode) {                                   /* SPRINT, DIG: fastest win */
		uint32_t t = clock_ms / 1000u;
		if (win && (!top[diff][mode] || t < top[diff][mode]))
			top[diff][mode] = t;
	} else if (score > top[diff][mode])
		top[diff][mode] = score;
}

static uint8_t take_bonus(void)
{
	bonus_rainbow = !bonus_rainbow;
	return bonus_rainbow ? BOMB : RAINBOW;
}

/* a MARATHON left before its end still counts; the timed modes need a win */
static void keep_score(void)
{
	if (!menu && !over && mode == 0 && score > top[diff][mode]) {
		top[diff][mode] = score;
		dirty = true;
	}
}

static void spawn(void)
{
	type = next;
	next = next2;
	if (clock_ms >= bonus_at) {
		next2 = take_bonus();
		bonus_at = clock_ms + DIFF[diff].gap + (uint32_t)Random(BONUS_RAND);
	} else
		next2 = (uint8_t)Random(7);
	chain = 0;
	swapped = false;
	rot = 0;
	px = (int8_t)((W - SIZE[type]) / 2);
	py = 0;
	ms = 0;
	pieces++;
	if (type >= BOMB && !menu)
		banner(type == BOMB ? "BOMB!" : "COLOR!", PINK);
	if (!fits(px, py, 0))
		finish(false);
}

static void restart(void)
{
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			board[y][x] = 0;
	score = 0;
	lines = 0;
	level = 0;
	over = paused = false;
	flash = 0;
	falling = 0;
	menu = won = false;
	quads = maxchain = 0;
	pieces = 0;
	clock_ms = 0;
	bonus_at = DIFF[diff].first;
	bonus_rainbow = Random(2) != 0;               /* kdo zacne, je nahoda */
	if (mode == 2)
		for (int y = H - 7; y < H; y++) {
			int hole = Random(W);
			for (int x = 0; x < W; x++)
				board[y][x] = x == hole ? 0 : JUNK;
		}
	next = (uint8_t)Random(7);
	next2 = (uint8_t)Random(7);
	spawn();
	screen();
}

static bool full_row(int y)
{
	for (int x = 0; x < W; x++)
		if (!board[y][x])
			return false;
	return true;
}

static int full_rows(bool draw)
{
	int n = 0;

	for (int y = 0; y < H; y++)
		if (full_row(y)) {
			n++;
			if (draw)
				for (int x = 0; x < W; x++)
					cell(x, y, shown[y][x] = FLASH);
		}
	return n;
}

static bool clear_rows(void)
{
	static const uint16_t PTS[5] = { 0, 100, 300, 500, 800 };
	static const char NAME[5][7] = { "", "NICE!", "DOUBLE", "TRIPLE", "QUAD!!" };
	char b[8];
	int n = full_rows(true);

	if (!n)
		return false;
	if (n > 4)
		n = 4;
	chain++;
	sound((uint16_t)(900 + 200 * n + 150 * chain), n == 4 ? 200 : 90);
	if (n == 4)
		quads++;
	if (chain > maxchain)
		maxchain = chain;
	flash = 260;
	if (n >= 3 || chain == 2) {                   /* odmena: bomba nebo duha */
		if (next < BOMB)
			next = take_bonus();
		else if (next2 < BOMB)
			next2 = take_bonus();
	}
	score += (uint32_t)PTS[n] * (level + 1u) * chain;
	if (chain > 1) {
		PutInt(Put(b, "CHAIN"), chain);
		banner(b, GOLD);
	} else
		banner(NAME[n], n == 4 ? PINK : CYAN);
	return true;
}

static void land(void)
{
	if (type == BOMB) {                           /* vybuch 5 x 5 */
		sound(200, 180);
		for (int y = py - 2; y <= py + 2; y++)
			for (int x = px - 2; x <= px + 2; x++)
				if (x >= 0 && x < W && y >= 0 && y < H) {
					if (board[y][x])
						score += 10;
					board[y][x] = 0;
					cell(x, y, shown[y][x] = FLASH);
				}
		flash = 180;
		return;
	}
	if (type == RAINBOW) {
		uint8_t c = py + 1 < H ? board[py + 1][px] : 0;
		if (!c || c == JUNK) {                    /* na zemi nebo na kameni nic */
			banner("", WHITE);
			return;
		}
		sound(2200, 150);
		cell(px, py, shown[py][px] = FLASH);
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++)
				if (board[y][x] == c) {
					board[y][x] = 0;
					score += 10;
					cell(x, y, shown[y][x] = FLASH);
				}
		flash = 260;
		return;
	}
	for (int y = 0; y < SIZE[type]; y++)
		for (int x = 0; x < SIZE[type]; x++)
			if (part(type, rot, x, y) && py + y >= 0)
				board[py + y][px + x] = (uint8_t)(type + 1);
	render();
	banner("", WHITE);
	(void)clear_rows();
}

static void next_piece(void)
{
	uint8_t was = level;

	level = (uint8_t)(lines / DIFF[diff].per > 10 ? 10 : lines / DIFF[diff].per);
	bool junk = false;
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			junk |= board[y][x] == JUNK;
	if ((mode == 1 && lines >= 40) || (mode == 2 && !junk))
		finish(true);
	else
		spawn();
	if (was != level || over)
		screen();
	else {
		panel();
		render();
	}
}

/* po zablesku: vymaz plne rady, pak vsechno spadne dolu */
static void settle(void)
{
	for (int y = 0; y < H; y++)
		if (full_row(y)) {                        /* klasika: vse nad radou o jednu dolu */
			for (int k = y; k >= 0; k--)
				for (int x = 0; x < W; x++)
					board[k][x] = k ? board[k - 1][x] : 0;
			lines++;
		}
	if (type >= BOMB) {                           /* po bombe a duze se volne dilky sesypou */
		falling = 1;
		render();
	} else
		next_piece();
}

/* jeden krok padani: kazdy volny dilek o bunku niz; pak muze prijit dalsi retez */
static void fall(void)
{
	bool moved = false;

	for (int y = H - 1; y > 0; y--)
		for (int x = 0; x < W; x++)
			if (!board[y][x] && board[y - 1][x] && board[y - 1][x] != JUNK) {
				board[y][x] = board[y - 1][x];
				board[y - 1][x] = 0;
				moved = true;
			}
	render();
	if (moved)
		return;
	falling = 0;
	if (!clear_rows())
		next_piece();
}

/* I, S, Z maji jen dve polohy, aby pri otaceni neputovaly */
static uint8_t turned(uint8_t d)
{
	if (type == 0 || type == 3 || type == 4)
		return (uint8_t)(rot ^ 1u);
	return (uint8_t)((rot + d) & 3u);
}

static void step(void)
{
	if (fits(px, py + 1, rot)) {
		py++;
		return;
	}
	land();
	if (!flash)
		next_piece();
}

/* * : prohod padajici kostku s dalsi, jednou na kazdou */
static void swap(void)
{
	uint8_t t = type, r = rot;
	int8_t x = px, y = py;

	if (swapped)
		return;
	type = next;
	rot = 0;
	px = (int8_t)((W - SIZE[type]) / 2);
	py = 0;
	if (!fits(px, py, 0)) {
		type = t, rot = r, px = x, py = y;
		return;
	}
	next = t;
	swapped = true;
	panel();
}

static void enter(void)
{
	input = SYS_Feature(SYS_FEATURE_INPUT, INPUT_FEATURE_REV);
	if (input && input->size < sizeof *input)
		input = 0;
	menu = true;
	helping = over = paused = false;
	held = 0;
	store = SYS_Feature(SYS_FEATURE_STORE, 1);
	if (store && store->size < offsetof(StorageFeature_t, save) + sizeof store->save)
		store = 0;
	dirty = false;
	if (store && store->load(SAVE_KEY, top, sizeof top) != sizeof top) {
		bool old = store->load(OLD_KEY, top, sizeof top) == sizeof top;
		for (int i = 0; i < 9; i++)
			if (!old || i % 3 == 2)               /* keep MARATHON and SPRINT */
				top[i / 3][i % 3] = 0;
		dirty = old;
	}
}

static void leave(void)
{
	keep_score();
	flush();
}

static uint32_t keys_down(void)
{
	return input ? input->down() : 0;
}

/* held 4 / 6 / 8: repeat after a short delay. The first step comes from key(). */
static void hold_tick(void)
{
	uint32_t d = keys_down();
	int dx = d & INPUT_BIT(KEY_4) ? -1 : d & INPUT_BIT(KEY_6) ? 1 : 0;
	bool soft = (d & INPUT_BIT(KEY_8)) != 0;

	if (!dx && !soft) {
		held = 0;
		return;
	}
	held = (uint16_t)(held + APP_TICK_MS);
	if (held < 180u)
		return;
	held = (uint16_t)(held - 60u);                /* then every 60 ms */
	if (dx && fits(px + dx, py, rot))
		px = (int8_t)(px + dx);
	if (soft && fits(px, py + 1, rot)) {
		py++;
		ms = 0;
	}
	render();
}

static AppsResult_t key(KEY_Code_t k)
{
	if (menu) {
		if (helping) {
			if (k == KEY_ACT_EXIT || k == KEY_ACT_MENU || k == KEY_5) {
				helping = false;
				title();
			}
			return APPS_STAY;
		}
		if (k == KEY_0) {
			helping = true;
			help();
			return APPS_STAY;
		}
		if (k == KEY_ACT_EXIT)
			return APPS_EXIT;
		if (k == KEY_ACT_UP || k == KEY_2)
			mode = (uint8_t)((mode + 2u) % 3u);
		else if (k == KEY_ACT_DOWN || k == KEY_8)
			mode = (uint8_t)((mode + 1u) % 3u);
		else if (k == KEY_4)
			diff = (uint8_t)((diff + 2u) % 3u);
		else if (k == KEY_6)
			diff = (uint8_t)((diff + 1u) % 3u);
		else if (k == KEY_ACT_MENU || k == KEY_5) {
			restart();
			return APPS_STAY;
		}
		menu_items();
		return APPS_STAY;
	}
	if (k == KEY_ACT_EXIT) {                      /* pauza, podruhe zpet do menu */
		if (over || paused) {
			keep_score();
			flush();
			menu = true;
			title();
		} else {
			paused = true;
			popup();
		}
		return APPS_STAY;
	}
	if (k == KEY_ACT_MENU) {
		if (over)
			restart();
		else {
			paused = !paused;
			if (paused)
				popup();
			else
				screen();
		}
		return APPS_STAY;
	}
	/* a long press is delivered a second time: hold_tick already handles it */
	if (held >= 120u && (k == KEY_4 || k == KEY_6 || k == KEY_8))
		return APPS_STAY;
	if (k == KEY_0) {                             /* sound on / off */
		mute = !mute;
		banner(mute ? "MUTE" : "SOUND", GOLD);
		return APPS_STAY;
	}
	if (over || paused || flash || falling)
		return APPS_STAY;
	if (k == KEY_4 && fits(px - 1, py, rot))
		px--;
	else if (k == KEY_6 && fits(px + 1, py, rot))
		px++;
	else if (k == KEY_5 || k == KEY_ACT_UP) {
		uint8_t r = turned(1);
		static const int8_t KICK[5] = { 0, -1, 1, -2, 2 };
		for (int i = 0; i < 5; i++)
			if (fits(px + KICK[i], py, r)) {
				px = (int8_t)(px + KICK[i]);
				rot = r;
				sound(1200, 12);
				break;
			}
	} else if (k == KEY_STAR) {
		swap();
	} else if (k == KEY_1) {
		uint8_t r = turned(3);
		if (fits(px, py, r))
			rot = r;
	} else if (k == KEY_8 || k == KEY_ACT_DOWN) {
		ms = 0;
		step();
	} else if (k == KEY_2) {
		while (fits(px, py + 1, rot)) {
			py++;
			score += 2;
		}
		sound(500, 25);
		step();
		panel();
	}
	render();
	return APPS_STAY;
}

/* HARD speeds up with every line, the others with every level; same average rate */
static uint16_t fall_ms(void)
{
	int cut = diff == 2 ? lines * DIFF[diff].faster / DIFF[diff].per : level * DIFF[diff].faster;
	int t = DIFF[diff].fall - cut;

	return (uint16_t)(t > 90 ? t : 90);
}

static AppsResult_t tick(bool full)
{
	if (full) {
		if (helping)
			help();
		else if (menu)
			title();
		else
			screen();
		return APPS_STAY;
	}
	if (menu || over || paused)               /* writing flash takes a moment: never mid-game */
		flush();
	if (helping)
		return APPS_STAY;
	if (menu) {
		if ((anim = (uint16_t)(anim + APP_TICK_MS)) >= 80u) {
			anim = 0;
			animate();
		}
		return APPS_STAY;
	}
	if (over || paused)
		return APPS_STAY;
	uint32_t s0 = clock_ms / 1000u;
	clock_ms += APP_TICK_MS;                      /* cas hry, pauza se nepocita */
	if (mode && clock_ms / 1000u != s0)
		number(49, "TIME", clock_ms / 1000u, WHITE);
	anim = (uint16_t)(anim + APP_TICK_MS);
	if (anim >= 120u) {                           /* blikajici hvezdy pod panelem */
		anim = 0;
		int high = 0;                             /* cervene sloupky, kdyz je to nahoru */
		for (int x = 0; x < W; x++)
			high |= board[4][x];
		glow = (uint8_t)((glow + 1u) & 15u);
		pillars(high && (glow & 2) ? COL[4] : EDGE[level & 3], glow);
		if (type == BOMB && !flash && !falling)   /* knot prska */
			bomb(1 + px * S, py * S, glow & 1 ? COL[4] : GOLD);
		if (type == RAINBOW && !flash && !falling)
			rainbow(1 + px * S, py * S, glow);
		rect(86 + Random(40), 124 + Random(3), 1, 1, Random(3) ? COL[Random(8)] : PANEL);
		rect(86 + Random(40), 124 + Random(3), 1, 1, PANEL);
	}
	if (flash) {
		if (flash > APP_TICK_MS) {
			flash = (uint16_t)(flash - APP_TICK_MS);
			for (int i = 0; i < 3; i++) {         /* jiskry */
				int x = Random(W), y = Random(H);
				if (shown[y][x] == FLASH) {
					block3d(1 + x * S + Random(3), y * S + Random(3), 5, COL[Random(8)]);
				}
			}
		}
		else {
			flash = 0;
			if (type >= BOMB)
				banner("", WHITE);
			for (int y = 0; y < H; y++)           /* smaz jiskry */
				for (int x = 0; x < W; x++)
					if (shown[y][x] == FLASH)
						shown[y][x] = 255;
			settle();
		}
		return APPS_STAY;
	}
	if (!falling)
		hold_tick();
	ms = (uint16_t)(ms + APP_TICK_MS);
	if (falling) {
		if (ms >= 50u) {
			ms = 0;
			fall();
		}
	} else if (ms >= fall_ms()) {
		ms = 0;
		step();
		render();
	}
	return APPS_STAY;
}

USER_APP_FULL("NEONDROP", enter, key, tick, leave, false, false,
	"4 6  MOVE\n1 5  ROTATE\n8  DOWN\n2  DROP\n*  SWAP NEXT\nMENU  PAUSE\nEXIT  PAUSE, MENU\nHOLD 4 6 8 REPEAT\n0  SOUND", 0);
