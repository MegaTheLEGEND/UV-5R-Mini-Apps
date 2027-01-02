// SCAN BANKS: toggles channel scan inclusion for @ bank groups created in CHIRP.
//
// UP/DN picks a bank. MENU toggles the selected bank ON or OFF.
// 0 turns all @ banks OFF. EXIT leaves.
#include <stddef.h>
#include "app/userapp.h"

#define APP_VERSION  "1.3"
#define APP_AUTHOR   "@mcage"
#define MAX_BANKS    48u
#define VISIBLE_ROWS 6u
#define WRITE_GAP_MS 15u
#define APP_WARN     "Keep banks small. Do not switch the radio off while it saves. Back up your channels first."

typedef struct {
	uint16_t header_slot;   // 0-based memory slot of the '@' header
	uint16_t end_slot;      // inclusive last member slot in this bank
	uint16_t member_count;  // number of populated member slots
	uint16_t active_count;  // number of members with scan == true
	char     label[12];     // text after '@', up to 11 chars + NUL
} BankEntry_t;

static const MemoryFeature_t *s_mem;
static BankEntry_t s_banks[MAX_BANKS];
static uint16_t s_bank_count;
static uint16_t s_cursor;
static uint16_t s_scroll;
static bool     s_redraw;
static bool     s_status_dirty;

// State machine for paced flash writes
static bool     s_writing;
static bool     s_target_scan;
static uint16_t s_write_slot;
static uint16_t s_write_end;
static uint16_t s_written_count;
static uint32_t s_next_write_ms;
static const char *s_status;

static void scan_memory_banks(void)
{
	Channel_t c;
	int cur_bank = -1;

	s_bank_count = 0;

	for (uint16_t slot = 0; slot < CHANNEL_COUNT; slot++) {
		if (!CHANNEL_Load(slot, &c))
			continue;

		if (c.name[0] == '@') {
			if (s_bank_count >= MAX_BANKS) {
				cur_bank = -1;
				continue;
			}
			cur_bank = (int)s_bank_count++;
			s_banks[cur_bank].header_slot = slot;
			s_banks[cur_bank].end_slot = slot;
			s_banks[cur_bank].member_count = 0;
			s_banks[cur_bank].active_count = 0;

			uint8_t j = 0;
			for (uint8_t i = 1; i < 12u && c.name[i] != '\0'; i++) {
				s_banks[cur_bank].label[j++] = c.name[i];
			}
			if (j == 0) {
				Put(s_banks[cur_bank].label, "BANK");
			} else {
				s_banks[cur_bank].label[j] = '\0';
			}
		} else if (cur_bank >= 0) {
			s_banks[cur_bank].end_slot = slot;
			s_banks[cur_bank].member_count++;
			if (c.scan)
				s_banks[cur_bank].active_count++;
		}
	}

	if (s_cursor >= s_bank_count)
		s_cursor = (s_bank_count > 0) ? (uint16_t)(s_bank_count - 1u) : 0u;
	if (s_scroll > s_cursor)
		s_scroll = s_cursor;
}

static void enter(void)
{
	const MemoryFeature_t *f = (const MemoryFeature_t *)SYS_Feature(SYS_FEATURE_MEMORY, MEMORY_FEATURE_REV);

	s_mem = (f && f->size >= offsetof(MemoryFeature_t, save) + sizeof(f->save)) ? f : 0;
	s_cursor = 0;
	s_scroll = 0;
	s_writing = false;
	s_next_write_ms = 0;
	s_status = s_mem ? "MENU:TOGGLE 0:ALL OFF" : "READ ONLY (NO SAVE)";

	scan_memory_banks();
	s_redraw = true;
	s_status_dirty = false;
}

static void leave(void)
{
	s_writing = false;
}

static void start_bank_write(uint16_t bank_idx, bool enable_scan)
{
	if (!s_mem || bank_idx >= s_bank_count)
		return;

	s_writing = true;
	s_target_scan = enable_scan;
	s_write_slot = s_banks[bank_idx].header_slot;
	s_write_end = s_banks[bank_idx].end_slot;
	s_written_count = 0;
	s_next_write_ms = 0;
	s_status = enable_scan ? "ENABLING BANK..." : "DISABLING BANK...";
	s_status_dirty = true;
}

static void start_all_off_write(void)
{
	if (!s_mem || s_bank_count == 0)
		return;

	s_writing = true;
	s_target_scan = false;
	s_write_slot = s_banks[0].header_slot;
	s_write_end = s_banks[s_bank_count - 1u].end_slot;
	s_written_count = 0;
	s_next_write_ms = 0;
	s_status = "TURNING ALL OFF...";
	s_status_dirty = true;
}

static AppsResult_t key(KEY_Code_t k)
{
	if (k == KEY_ACT_EXIT) {
		if (s_writing) {
			s_writing = false;
			scan_memory_banks();
			s_status = "CANCELLED";
			s_redraw = true;
			return APPS_STAY;
		}
		return APPS_EXIT;
	}

	if (s_writing || s_bank_count == 0)
		return APPS_STAY;

	if (k == KEY_ACT_UP) {
		if (s_cursor > 0)
			s_cursor--;
		else
			s_cursor = (uint16_t)(s_bank_count - 1u);

		if (s_cursor < s_scroll)
			s_scroll = s_cursor;
		else if (s_cursor >= s_scroll + VISIBLE_ROWS)
			s_scroll = (uint16_t)(s_cursor - VISIBLE_ROWS + 1u);

		s_redraw = true;
	} else if (k == KEY_ACT_DOWN) {
		if (s_cursor + 1u < s_bank_count)
			s_cursor++;
		else
			s_cursor = 0;

		if (s_cursor < s_scroll)
			s_scroll = s_cursor;
		else if (s_cursor >= s_scroll + VISIBLE_ROWS)
			s_scroll = (uint16_t)(s_cursor - VISIBLE_ROWS + 1u);

		s_redraw = true;
	} else if (k == KEY_ACT_MENU) {
		if (!s_mem) {
			s_status = "NO SAVE FEATURE";
			s_status_dirty = true;
		} else {
			bool turn_on = (s_banks[s_cursor].active_count == 0);
			start_bank_write(s_cursor, turn_on);
		}
	} else if (k == KEY_0) {
		if (!s_mem) {
			s_status = "NO SAVE FEATURE";
			s_status_dirty = true;
		} else {
			start_all_off_write();
		}
	}

	return APPS_STAY;
}

static void step_flash_write(void)
{
	Channel_t c;

	if (gAppsUptimeMs < s_next_write_ms)
		return;

	while (s_write_slot <= s_write_end && !CHANNEL_Load(s_write_slot, &c)) {
		s_write_slot++;
	}

	if (s_write_slot <= s_write_end) {
		bool desired_scan = (c.name[0] == '@') ? false : s_target_scan;

		if (c.scan != desired_scan) {
			c.scan = desired_scan;
			if (!s_mem->save(s_write_slot, &c)) {
				s_writing = false;
				scan_memory_banks();
				s_status = "WRITE REFUSED";
				s_redraw = true;
				return;
			}
			s_written_count++;
			s_next_write_ms = gAppsUptimeMs + WRITE_GAP_MS;
		}
		s_write_slot++;
	}

	if (s_write_slot > s_write_end) {
		s_writing = false;
		scan_memory_banks();
		s_status = (s_written_count > 0) ? "UPDATED" : "NO CHANGE";
		RADIO_Beep(1200, 50);
		s_redraw = true;
	}
}

static AppsResult_t tick(bool full)
{
	if (s_writing)
		step_flash_write();

	if (s_status_dirty && !full && !s_redraw) {
		s_status_dirty = false;
		Print(8, s_status, COLOR_WARN);
		return APPS_STAY;
	}

	if (!full && !s_redraw)
		return APPS_STAY;

	s_redraw = false;
	s_status_dirty = false;

	char right[10];
	if (s_bank_count > 0) {
		char *p = PutInt(right, (int)(s_cursor + 1u));
		p = Put(p, "/");
		PutInt(p, (int)s_bank_count);
	} else {
		Put(right, "0");
	}

	Clear("SCAN BANKS", right);

	if (s_bank_count == 0) {
		Print(2, "NO @ BANKS FOUND", COLOR_WARN);
		Print(4, "ADD @NAME CHANNEL", COLOR_DIM);
		Print(5, "IN CHIRP FIRST", COLOR_DIM);
		Print(8, "EXIT   LEAVE", COLOR_DIM);
		return APPS_STAY;
	}

	for (uint16_t row = 0; row < VISIBLE_ROWS; row++) {
		uint16_t idx = (uint16_t)(s_scroll + row);
		if (idx >= s_bank_count)
			break;

		const BankEntry_t *b = &s_banks[idx];
		bool selected = (idx == s_cursor);
		bool is_on = (b->active_count > 0);

		char line[22];
		char *o = Put(line, selected ? ">" : " ");
		o = Put(o, b->label);

		while (o < line + 13) {
			*o++ = ' ';
		}
		*o = '\0';

		if (b->member_count == 0) {
			Put(o, "EMPTY");
		} else if (is_on) {
			Put(o, "ON");
		} else {
			Put(o, "OFF");
		}

		uint16_t color = selected ? COLOR_ACCENT : (is_on ? COLOR_RX : COLOR_TEXT);
		Print((uint8_t)(row + 1u), line, color);
	}

	{
		const BankEntry_t *sel = &s_banks[s_cursor];
		char info[22];
		char *p = Put(info, "CH ");
		p = PutInt(p, (int)(sel->header_slot + 1u));
		p = Put(p, "-");
		p = PutInt(p, (int)(sel->end_slot + 1u));
		p = Put(p, " (");
		p = PutInt(p, (int)sel->active_count);
		p = Put(p, "/");
		p = PutInt(p, (int)sel->member_count);
		Put(p, ")");
		Print(7, info, COLOR_INFO);
	}

	Print(8, s_status, s_writing ? COLOR_WARN : COLOR_DIM);
	return APPS_STAY;
}

USER_APP("SCAN BANKS", enter, key, tick, leave,
         "UP/DN  PICK BANK\n"
         "MENU   TOGGLE ON/OFF\n"
         "0      ALL BANKS OFF\n"
         "EXIT   LEAVE\n"
         "KEEP BANKS SMALL.\n"
         "BACKUP FIRST. DO NOT\n"
         "POWER OFF SAVING.");
