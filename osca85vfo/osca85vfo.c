/* osca85 VFO PRO: dual VFO display, signal meter, Matrix standby and setup. */
#include "app/userapp.h"
#include "app/app.h"
#include "radio/radio.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define SCREEN_W          128
#define SCREEN_H          128
#define COLS_COUNT        16
#define ROWS_COUNT        13
#define TRAIL_ROWS        6
#define PEAK_HOLD_MS      1500u

#ifndef BUILD_NUM
#define BUILD_NUM         1u
#endif

#define COL_BG            0x0000
#define COL_GREEN         0x07E0
#define COL_GREEN_DIM     0x0320
#define COL_RED           0xF800
#define COL_RED_DIM       0x6000
#define COL_CYAN          0x07FF
#define COL_YELLOW        0xFFE0
#define COL_AMBER         0xFD20
#define COL_WHITE         0xFFFF
#define COL_GRAY          0x7BEF

static uint32_t s_freq_vfo[2] = { 14490000u, 14567500u };
static uint8_t s_active_vfo;
static bool s_in_matrix;
static bool s_in_menu;
static bool s_in_about;
static bool s_matrix_cleared;
static uint8_t s_idle_idx;
static uint8_t s_speed_idx = 1;
static uint8_t s_nv_color;
static uint8_t s_step_idx = 3;
static uint8_t s_menu_cursor;

static const uint32_t IDLE_MS_LIST[] = { 3000u, 5000u, 10000u, 15000u, 0u };
static const char *const IDLE_NAME_LIST[] = { "3 SEC", "5 SEC", "10 SEC", "15 SEC", "OFF" };
static const char *const IDLE_SHORT_LIST[] = { "3S", "5S", "10S", "15S", "OFF" };
static const uint16_t SPEED_MS_LIST[] = { 130u, 85u, 50u };
static const char *const SPEED_NAME_LIST[] = { "SLOW", "MEDIUM", "FAST" };
static const uint32_t STEP_HZ_LIST[] = { 250u, 500u, 1250u, 2500u };
static const char *const STEP_NAME_LIST[] = { "2.5K", "5.0K", "12.5K", "25.0K" };
static const char *const STEP_SHORT_LIST[] = { "2.5K", "5K", "12K", "25K" };

static int s_peak_w;
static uint32_t s_peak_deadline;
static int16_t s_last_rssi = -999;
static int s_last_peak_w = -1;
static bool s_last_tx;
static uint32_t s_last_activity;
static uint32_t s_last_matrix_frame;
static int8_t s_rain_row[COLS_COUNT];
static char s_rain_grid[COLS_COUNT][ROWS_COUNT];
static uint32_t s_lfsr_seed = 0xACE1u;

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

static void draw_freq_box(uint8_t idx, int y)
{
	uint16_t main = ui_color();
	uint16_t dim = ui_dim();
	bool active = s_active_vfo == idx;
	uint32_t mhz = s_freq_vfo[idx] / 100000u;
	uint32_t khz = (s_freq_vfo[idx] % 100000u) / 100u;
	char freq[16];

	box(2, y, 124, 29, active ? main : dim);
	UI_PrintString(active ? (idx ? "B*" : "A*") : (idx ? "B " : "A "),
		       6, y + 3, active ? COL_BG : dim, active ? main : COL_BG, 1);
	snprintf(freq, sizeof freq, "%03lu.%03lu", (unsigned long)mhz, (unsigned long)khz);
	UI_PrintString(freq, 24, y + 7, active ? main : COL_WHITE, COL_BG, 2);
	UI_PrintString("MHz", 108, y + 17, active ? COL_WHITE : dim, COL_BG, 1);
}

static void draw_main(void)
{
	uint16_t dim = ui_dim();
	char top[30];

	s_last_rssi = -999;
	s_last_peak_w = -1;
	s_last_tx = false;
	ST7735S_FillRect(0, 0, SCREEN_W, SCREEN_H, COL_BG);
	ST7735S_FillRect(0, 0, SCREEN_W, 13, dim);
	snprintf(top, sizeof top, "NV:%c ID:%s STP:%s",
		 s_nv_color ? 'R' : 'G', IDLE_SHORT_LIST[s_idle_idx], STEP_SHORT_LIST[s_step_idx]);
	UI_PrintString(top, 3, 3, COL_WHITE, dim, 1);
	draw_freq_box(0, 15);
	box(2, 60, 124, 18, COL_WHITE);
	draw_freq_box(1, 82);
	UI_PrintString("1:NV 2:A/B MENU:SETUP", 3, 116, dim, COL_BG, 1);
}

static int rssi_dbm(void)
{
	uint16_t raw = RADIO_Rssi();
	return raw ? (int)(raw / 2u) - 160 : -160;
}

static void update_meter(bool tx)
{
	uint16_t main = ui_color();
	int rssi = tx ? s_last_rssi : rssi_dbm();
	int fill_w;

	if (tx != s_last_tx || (!tx && rssi != s_last_rssi)) {
		ST7735S_FillRect(2, 47, 124, 10, COL_BG);
		if (tx) {
			ST7735S_FillRect(2, 47, 124, 10, COL_RED);
			UI_PrintString("TX TRANSMIT [HIGH]", 12, 48, COL_WHITE, COL_RED, 1);
		} else {
			char status[26];
			snprintf(status, sizeof status, "RX[%c]: %d dBm",
				 s_active_vfo ? 'B' : 'A', rssi);
			UI_PrintString(status, 4, 48, COL_CYAN, COL_BG, 1);
		}
	}

	if (tx) {
		fill_w = 120;
		s_peak_w = 120;
	} else {
		fill_w = (rssi + 130) * 120 / 80;
		if (fill_w < 0)
			fill_w = 0;
		if (fill_w > 120)
			fill_w = 120;
		if (fill_w >= s_peak_w) {
			s_peak_w = fill_w;
			s_peak_deadline = gAppsUptimeMs + PEAK_HOLD_MS;
		} else if ((int32_t)(gAppsUptimeMs - s_peak_deadline) < 0) {
			/* Keep the peak visible until its hold interval expires. */
		} else if (s_peak_w > 0) {
			s_peak_w -= 2;
			if (s_peak_w < 0)
				s_peak_w = 0;
		}
	}

	if (tx != s_last_tx || rssi != s_last_rssi || s_peak_w != s_last_peak_w) {
		ST7735S_FillRect(4, 62, 120, 14, COL_BG);
		for (int x = 0; x < fill_w; x += 4) {
			int width = x + 3 <= fill_w ? 3 : fill_w - x;
			uint16_t color;

			if (tx)
				color = x > 90 ? COL_YELLOW : COL_RED;
			else if (x < 60)
				color = main;
			else if (x < 96)
				color = s_nv_color ? COL_AMBER : COL_YELLOW;
			else
				color = COL_RED;
			ST7735S_FillRect(4 + x, 62, width, 14, color);
		}
		if (s_peak_w > 2)
			ST7735S_FillRect(3 + s_peak_w, 61, 2, 16, COL_WHITE);
		s_last_rssi = (int16_t)rssi;
		s_last_peak_w = s_peak_w;
		s_last_tx = tx;
	}
}

static void draw_menu(void)
{
	uint16_t main = ui_color();
	uint16_t dim = ui_dim();
	const char *const labels[] = {
		"1.IDLE MTX:", "2.MTX SPD:", "3.NV COLOR:", "4.VFO STEP:",
		"5.TEST MTX >>", "6.SYSTEM ABOUT >>"
	};
	const char *values[] = {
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
	UI_PrintString("1/MENU:CHG EXIT:BACK", 4, 115, COL_GRAY, COL_BG, 1);
}

static void draw_about(void)
{
	char fw[24];
	char date[24];
	char time[24];
	uint16_t main = ui_color();
	uint16_t dim = ui_dim();

	ST7735S_FillRect(0, 0, SCREEN_W, SCREEN_H, COL_BG);
	ST7735S_FillRect(0, 0, SCREEN_W, 18, main);
	UI_PrintString("SYSTEM ABOUT", 28, 5, COL_BG, main, 1);
	box(2, 21, 124, 90, dim);
	UI_PrintString("DEV : osca85", 5, 26, COL_WHITE, COL_BG, 1);
	UI_PrintString("HW : UV-5R MINI", 5, 41, COL_CYAN, COL_BG, 1);
	snprintf(fw, sizeof fw, "FW : v1.0.26 (#%u)", (unsigned)BUILD_NUM);
	snprintf(date, sizeof date, "DATE: %s", __DATE__);
	snprintf(time, sizeof time, "TIME: %s", __TIME__);
	UI_PrintString(fw, 5, 56, main, COL_BG, 1);
	UI_PrintString(date, 5, 71, COL_AMBER, COL_BG, 1);
	UI_PrintString(time, 5, 86, COL_YELLOW, COL_BG, 1);
	UI_PrintString("EXIT TO RETURN", 18, 115, COL_GRAY, COL_BG, 1);
}

static void reset_rain(void)
{
	s_matrix_cleared = false;
	for (int col = 0; col < COLS_COUNT; col++) {
		s_rain_row[col] = -(int8_t)(fast_rand() % 12u);
		for (int row = 0; row < ROWS_COUNT; row++)
			s_rain_grid[col][row] = rand_matrix_char();
	}
}

static void draw_rain(void)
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
			char text[2] = { s_rain_grid[col][row - 1], 0 };
			UI_PrintString(text, x, (row - 1) * 10, COL_GREEN, COL_BG, 1);
		}
		if (row - 3 >= 0 && row - 3 < ROWS_COUNT) {
			char text[2] = { s_rain_grid[col][row - 3], 0 };
			UI_PrintString(text, x, (row - 3) * 10, COL_GREEN_DIM, COL_BG, 1);
		}
		if (row >= 0 && row < ROWS_COUNT) {
			char text[2] = { rand_matrix_char(), 0 };
			s_rain_grid[col][row] = text[0];
			UI_PrintString(text, x, row * 10, COL_WHITE, COL_BG, 1);
		}
		s_rain_row[col]++;
		if (s_rain_row[col] - TRAIL_ROWS >= ROWS_COUNT)
			s_rain_row[col] = -(int8_t)(fast_rand() % 6u);
	}
}

static bool tune_frequency(uint32_t freq)
{
	if (!APP_TuneFreq(freq))
		return false;
	s_freq_vfo[s_active_vfo] = freq;
	s_peak_w = 0;
	return true;
}

static void enter(void)
{
	s_in_matrix = false;
	s_in_menu = false;
	s_in_about = false;
	s_menu_cursor = 0;
	s_peak_w = 0;
	s_last_activity = gAppsUptimeMs;
	s_last_matrix_frame = 0;
	reset_rain();
	(void)APP_TuneFreq(s_freq_vfo[s_active_vfo]);
	draw_main();
	update_meter(false);
}

static void leave(void) {}

static AppsResult_t key(KEY_Code_t k)
{
	s_last_activity = gAppsUptimeMs;

	if (s_in_about) {
		if (k == KEY_ACT_EXIT || k == KEY_ACT_MENU) {
			s_in_about = false;
			s_in_menu = true;
			draw_menu();
		}
		return APPS_STAY;
	}
	if (s_in_matrix) {
		s_in_matrix = false;
		s_matrix_cleared = false;
		draw_main();
		update_meter(RADIO_State() == RADIO_TX);
		return APPS_STAY;
	}
	if (s_in_menu) {
		if (k == KEY_ACT_UP) {
			s_menu_cursor = s_menu_cursor ? s_menu_cursor - 1u : 5u;
			draw_menu();
		} else if (k == KEY_ACT_DOWN) {
			s_menu_cursor = (uint8_t)((s_menu_cursor + 1u) % 6u);
			draw_menu();
		} else if (k == KEY_1 || k == KEY_ACT_MENU) {
			switch (s_menu_cursor) {
			case 0: s_idle_idx = (uint8_t)((s_idle_idx + 1u) % 5u); break;
			case 1: s_speed_idx = (uint8_t)((s_speed_idx + 1u) % 3u); break;
			case 2: s_nv_color = (uint8_t)((s_nv_color + 1u) % 2u); break;
			case 3: s_step_idx = (uint8_t)((s_step_idx + 1u) % 4u); break;
			case 4:
				s_in_menu = false;
				s_in_matrix = true;
				reset_rain();
				return APPS_STAY;
			case 5:
				s_in_menu = false;
				s_in_about = true;
				draw_about();
				return APPS_STAY;
			}
			draw_menu();
		} else if (k == KEY_ACT_EXIT) {
			s_in_menu = false;
			draw_main();
			update_meter(RADIO_State() == RADIO_TX);
		}
		return APPS_STAY;
	}

	if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
		uint32_t next;
		if (k == KEY_ACT_UP) {
			next = s_freq_vfo[s_active_vfo] + STEP_HZ_LIST[s_step_idx];
			if (next > 48000000u)
				next = 13600000u;
		} else if (s_freq_vfo[s_active_vfo] <= 13600000u) {
			next = 48000000u;
		} else {
			next = s_freq_vfo[s_active_vfo] - STEP_HZ_LIST[s_step_idx];
		}
		(void)tune_frequency(next);
		draw_main();
	} else if (k == KEY_1) {
		s_nv_color = (uint8_t)((s_nv_color + 1u) % 2u);
		draw_main();
	} else if (k == KEY_2) {
		s_active_vfo = (uint8_t)((s_active_vfo + 1u) % 2u);
		s_peak_w = 0;
		(void)APP_TuneFreq(s_freq_vfo[s_active_vfo]);
		draw_main();
	} else if (k == KEY_ACT_MENU) {
		s_in_menu = true;
		s_menu_cursor = 0;
		draw_menu();
	}
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	bool tx = RADIO_State() == RADIO_TX;

	if (full) {
		if (s_in_about)
			draw_about();
		else if (s_in_menu)
			draw_menu();
		else if (s_in_matrix)
			s_matrix_cleared = false;
		else
			draw_main();
	}

	if (s_in_about || s_in_menu)
		return APPS_STAY;
	if (s_in_matrix && tx) {
		s_in_matrix = false;
		s_matrix_cleared = false;
		s_last_activity = gAppsUptimeMs;
		draw_main();
		update_meter(true);
		return APPS_STAY;
	}
	if (s_in_matrix) {
		if (!s_last_matrix_frame || gAppsUptimeMs - s_last_matrix_frame >= SPEED_MS_LIST[s_speed_idx]) {
			s_last_matrix_frame = gAppsUptimeMs;
			draw_rain();
		}
		return APPS_STAY;
	}

	if (tx)
		s_last_activity = gAppsUptimeMs;
	if (!tx && IDLE_MS_LIST[s_idle_idx] &&
	    gAppsUptimeMs - s_last_activity >= IDLE_MS_LIST[s_idle_idx]) {
		s_in_matrix = true;
		s_last_matrix_frame = 0;
		reset_rain();
		return APPS_STAY;
	}
	update_meter(tx);
	return APPS_STAY;
}

USER_APP("osca85 VFO PRO", enter, key, tick, leave,
	"UP/DN  TUNE\n1  NV COLOR\n2  SWITCH VFO\nMENU  SETUP\nEXIT  LEAVE");
