/* CUSTOM SETUP: Matrix standby animation, display settings and about screen. */
#include "app/userapp.h"
#include "app/app.h"

#include <stdbool.h>
#include <stdint.h>

#define SCREEN_W       128
#define SCREEN_H       128
#define COLS_COUNT     16
#define ROWS_COUNT     13
#define TRAIL_ROWS     6

#ifndef BUILD_NUM
#define BUILD_NUM      1
#endif

#define COL_BG         0x0000
#define COL_GREEN      0x07E0
#define COL_GREEN_DIM  0x0320
#define COL_RED        0xF800
#define COL_RED_DIM    0x6000
#define COL_CYAN       0x07FF
#define COL_YELLOW     0xFFE0
#define COL_AMBER      0xFD20
#define COL_WHITE      0xFFFF
#define COL_GRAY       0x7BEF

static bool s_in_matrix;
static bool s_in_about;
static bool s_matrix_cleared;
static uint8_t s_idle_idx;
static uint8_t s_speed_idx = 1;
static uint8_t s_nv_color;
static uint8_t s_step_idx = 3;
static uint8_t s_menu_cursor;
static uint32_t s_last_activity;
static uint32_t s_last_matrix_frame;
static int8_t s_rain_row[COLS_COUNT];
static char s_rain_grid[COLS_COUNT][ROWS_COUNT];
static uint32_t s_lfsr_seed = 0xACE1u;

static const uint32_t IDLE_MS_LIST[] = { 3000u, 5000u, 10000u, 15000u, 0u };
static const char *const IDLE_NAME_LIST[] = { "3 SEC", "5 SEC", "10 SEC", "15 SEC", "OFF" };
static const uint16_t SPEED_MS_LIST[] = { 130u, 85u, 50u };
static const char *const SPEED_NAME_LIST[] = { "SLOW", "MEDIUM", "FAST" };
static const char *const STEP_NAME_LIST[] = { "2.5K", "5.0K", "12.5K", "25.0K" };

static uint16_t fast_rand(void)
{
	uint32_t bit = ((s_lfsr_seed >> 0) ^ (s_lfsr_seed >> 2) ^
			(s_lfsr_seed >> 3) ^ (s_lfsr_seed >> 5)) & 1u;
	s_lfsr_seed = (s_lfsr_seed >> 1) | (bit << 15);
	return (uint16_t)s_lfsr_seed;
}

static char rand_matrix_char(void)
{
	return (char)(33u + fast_rand() % 90u);
}

static uint16_t ui_color(void)
{
	return s_nv_color ? COL_RED : COL_GREEN;
}

static uint16_t ui_dim(void)
{
	return s_nv_color ? COL_RED_DIM : COL_GREEN_DIM;
}

static void box(int x, int y, int w, int h, uint16_t color)
{
	ST7735S_FillRect(x, y, w, 1, color);
	ST7735S_FillRect(x, y + h - 1, w, 1, color);
	ST7735S_FillRect(x, y, 1, h, color);
	ST7735S_FillRect(x + w - 1, y, 1, h, color);
}

static void make_fw_text(char *out, unsigned num)
{
	static const char prefix[] = "FW : v1.0.26 (#";
	unsigned i = 0;
	while (prefix[i]) {
		out[i] = prefix[i];
		i++;
	}
	if (num >= 100u)
		out[i++] = (char)('0' + num / 100u % 10u);
	if (num >= 10u)
		out[i++] = (char)('0' + num / 10u % 10u);
	out[i++] = (char)('0' + num % 10u);
	out[i++] = ')';
	out[i] = '\0';
}

static void make_label_text(char *out, const char *label, const char *value)
{
	unsigned i = 0;
	while (*label)
		out[i++] = *label++;
	while (*value && i < 22u)
		out[i++] = *value++;
	out[i] = '\0';
}

static void draw_setup_menu(void)
{
	uint16_t main = ui_color();
	uint16_t dim = ui_dim();
	const char *const labels[] = {
		"1.IDLE MTX:", "2.MTX SPD :", "3.NV COLOR:",
		"4.VFO STEP:", "5.TEST MTX >>", "6.SYSTEM ABOUT >>"
	};
	const char *const values[] = {
		IDLE_NAME_LIST[s_idle_idx], SPEED_NAME_LIST[s_speed_idx],
		s_nv_color ? "RED" : "GREEN", STEP_NAME_LIST[s_step_idx]
	};

	ST7735S_FillRect(0, 0, SCREEN_W, SCREEN_H, COL_BG);
	ST7735S_FillRect(0, 0, SCREEN_W, 16, main);
	UI_PrintString("CUSTOM APP SETUP", 14, 4, COL_BG, main, 1);
	for (int i = 0; i < 6; i++) {
		int y = 20 + i * 15;
		bool selected = s_menu_cursor == i;
		if (selected)
			ST7735S_FillRect(2, y - 1, 124, 13, dim);
		UI_PrintString(labels[i], 4, y, selected ? COL_WHITE : main,
			       selected ? dim : COL_BG, 1);
		if (i < 4)
			UI_PrintString(values[i], 78, y, COL_AMBER, selected ? dim : COL_BG, 1);
	}
	UI_PrintString("MENU:CHG EXIT:QUIT", 4, 115, COL_GRAY, COL_BG, 1);
}

static void draw_about_page(void)
{
	char line[24];
	uint16_t main = ui_color();
	uint16_t dim = ui_dim();

	ST7735S_FillRect(0, 0, SCREEN_W, SCREEN_H, COL_BG);
	ST7735S_FillRect(0, 0, SCREEN_W, 18, main);
	UI_PrintString("SYSTEM ABOUT", 28, 5, COL_BG, main, 1);
	box(2, 21, 124, 90, dim);
	UI_PrintString("DEV : osca85", 5, 26, COL_WHITE, COL_BG, 1);
	UI_PrintString("HW : UV-5R MINI NRFB", 5, 41, COL_CYAN, COL_BG, 1);
	make_fw_text(line, BUILD_NUM);
	UI_PrintString(line, 5, 56, main, COL_BG, 1);
	make_label_text(line, "DATE: ", __DATE__);
	UI_PrintString(line, 5, 71, COL_AMBER, COL_BG, 1);
	make_label_text(line, "TIME: ", __TIME__);
	UI_PrintString(line, 5, 86, COL_YELLOW, COL_BG, 1);
	UI_PrintString("PRESS EXIT TO BACK", 18, 115, COL_GRAY, COL_BG, 1);
}

static void init_rain(void)
{
	s_matrix_cleared = false;
	for (int col = 0; col < COLS_COUNT; col++) {
		s_rain_row[col] = -(int8_t)(fast_rand() % 12u);
		for (int row = 0; row < ROWS_COUNT; row++)
			s_rain_grid[col][row] = rand_matrix_char();
	}
}

static void draw_matrix_true_rain(void)
{
	if (!s_matrix_cleared) {
		ST7735S_FillRect(0, 0, SCREEN_W, SCREEN_H, COL_BG);
		s_matrix_cleared = true;
	}

	for (int col = 0; col < COLS_COUNT; col++) {
		int x = col * 8 + 1;
		int row = s_rain_row[col];
		int erase_row = row - TRAIL_ROWS;
		if (erase_row >= 0 && erase_row < ROWS_COUNT)
			ST7735S_FillRect(x, erase_row * 10, 7, 10, COL_BG);
		if (row - 1 >= 0 && row - 1 < ROWS_COUNT) {
			char text[2] = { s_rain_grid[col][row - 1], '\0' };
			UI_PrintString(text, x, (row - 1) * 10, COL_GREEN, COL_BG, 1);
		}
		if (row - 3 >= 0 && row - 3 < ROWS_COUNT) {
			char text[2] = { s_rain_grid[col][row - 3], '\0' };
			UI_PrintString(text, x, (row - 3) * 10, COL_GREEN_DIM, COL_BG, 1);
		}
		if (row >= 0 && row < ROWS_COUNT) {
			char text[2] = { rand_matrix_char(), '\0' };
			s_rain_grid[col][row] = text[0];
			UI_PrintString(text, x, row * 10, COL_WHITE, COL_BG, 1);
		}
		s_rain_row[col]++;
		if (s_rain_row[col] - TRAIL_ROWS >= ROWS_COUNT)
			s_rain_row[col] = -(int8_t)(fast_rand() % 6u);
	}
}

static void enter(void)
{
	s_in_matrix = false;
	s_in_about = false;
	s_menu_cursor = 0;
	s_last_activity = gAppsUptimeMs;
	s_last_matrix_frame = 0;
	init_rain();
	draw_setup_menu();
}

static void leave(void) {}

static AppsResult_t key(KEY_Code_t k)
{
	s_last_activity = gAppsUptimeMs;
	if (s_in_about) {
		if (k == KEY_ACT_EXIT || k == KEY_ACT_MENU) {
			s_in_about = false;
			draw_setup_menu();
		}
		return APPS_STAY;
	}
	if (s_in_matrix) {
		s_in_matrix = false;
		s_matrix_cleared = false;
		draw_setup_menu();
		return APPS_STAY;
	}

	if (k == KEY_ACT_UP) {
		s_menu_cursor = s_menu_cursor ? s_menu_cursor - 1u : 5u;
		draw_setup_menu();
	} else if (k == KEY_ACT_DOWN) {
		s_menu_cursor = (uint8_t)((s_menu_cursor + 1u) % 6u);
		draw_setup_menu();
	} else if (k == KEY_ACT_MENU) {
		switch (s_menu_cursor) {
		case 0: s_idle_idx = (uint8_t)((s_idle_idx + 1u) % 5u); break;
		case 1: s_speed_idx = (uint8_t)((s_speed_idx + 1u) % 3u); break;
		case 2: s_nv_color = (uint8_t)((s_nv_color + 1u) % 2u); break;
		case 3: s_step_idx = (uint8_t)((s_step_idx + 1u) % 4u); break;
		case 4:
			s_in_matrix = true;
			s_last_matrix_frame = 0;
			init_rain();
			return APPS_STAY;
		case 5:
			s_in_about = true;
			draw_about_page();
			return APPS_STAY;
		}
		draw_setup_menu();
	} else if (k == KEY_ACT_EXIT) {
		return APPS_EXIT;
	}
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	if (full) {
		if (s_in_about)
			draw_about_page();
		else if (s_in_matrix)
			s_matrix_cleared = false;
		else
			draw_setup_menu();
	}

	if (s_in_about)
		return APPS_STAY;
	if (s_in_matrix) {
		if (!s_last_matrix_frame ||
		    gAppsUptimeMs - s_last_matrix_frame >= SPEED_MS_LIST[s_speed_idx]) {
			s_last_matrix_frame = gAppsUptimeMs;
			draw_matrix_true_rain();
		}
		return APPS_STAY;
	}

	if (IDLE_MS_LIST[s_idle_idx] &&
	    gAppsUptimeMs - s_last_activity >= IDLE_MS_LIST[s_idle_idx]) {
		s_in_matrix = true;
		s_last_matrix_frame = 0;
		init_rain();
	}
	return APPS_STAY;
}

USER_APP("CUSTOM SETUP", enter, key, tick, leave,
	"UP/DOWN  SELECT\nMENU  CHANGE/OPEN\nEXIT  QUIT");
