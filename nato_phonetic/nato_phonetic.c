/* PHONETIC for Open-UV5R-Mini. No RF transmissions. */
/* Vibe coded by Rostislav Persion 2026, seeplusplus@gmail.com */

#include "app/userapp.h"

#define APP_VERSION "1.0"
#define MAX_INPUT 48
#define PAGE_ROWS 6

static TextEntry_t s_editor;
static char s_text[MAX_INPUT + 1];
static bool s_result;
static bool s_redraw;
static unsigned s_offset;

static const char *const s_letters[26] = {
    "ALFA", "BRAVO", "CHARLIE", "DELTA", "ECHO", "FOXTROT",
    "GOLF", "HOTEL", "INDIA", "JULIETT", "KILO", "LIMA",
    "MIKE", "NOVEMBER", "OSCAR", "PAPA", "QUEBEC", "ROMEO",
    "SIERRA", "TANGO", "UNIFORM", "VICTOR", "WHISKEY",
    "X-RAY", "YANKEE", "ZULU"
};
static const char *const s_digits[10] = {
    "ZERO", "ONE", "TWO", "THREE", "FOUR",
    "FIVE", "SIX", "SEVEN", "EIGHT", "NINE"
};

static const char *phonetic(char ch)
{
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    if (ch >= 'A' && ch <= 'Z') return s_letters[ch - 'A'];
    if (ch >= '0' && ch <= '9') return s_digits[ch - '0'];
    switch (ch) {
    case ' ': return "SPACE";
    case '.': return "DECIMAL";
    case '-': return "DASH";
    case '/': return "SLASH";
    case ',': return "COMMA";
    case '?': return "QUESTION";
    case '!': return "EXCLAMATION";
    case '+': return "PLUS";
    case '#': return "HASH";
    case '*': return "STAR";
    case '\'': return "APOSTROPHE";
    case '(': return "OPEN PAREN";
    case ')': return "CLOSE PAREN";
    default: return "SYMBOL";
    }
}

static unsigned text_len(void)
{
    unsigned n = 0;
    while (n < MAX_INPUT && s_text[n]) ++n;
    return n;
}

static void edit_begin(void)
{
    s_result = false;
    s_offset = 0;
    TEXT_Start(&s_editor, s_text, MAX_INPUT, TEXT_FREE);
    s_redraw = true;
}

static void enter(void)
{
    s_text[0] = '\0';
    edit_begin();
}

static void leave(void) { }

static AppsResult_t key(KEY_Code_t k)
{
    if (!s_result) {
        int r = TEXT_Key(&s_editor, k, gAppsUptimeMs);
        if (r == TEXT_DONE) {
            s_result = true;
            s_offset = 0;
        } else if (r == TEXT_CANCEL) {
            return APPS_EXIT;
        }
        s_redraw = true;
        return APPS_STAY;
    }

    if (k == KEY_ACT_EXIT || k == KEY_ACT_MENU) {
        edit_begin();
    } else if (k == KEY_ACT_DOWN) {
        unsigned n = text_len();
        if (s_offset + PAGE_ROWS < n) {
            s_offset += PAGE_ROWS;
            s_redraw = true;
        }
    } else if (k == KEY_ACT_UP) {
        if (s_offset) {
            s_offset = s_offset >= PAGE_ROWS ? s_offset - PAGE_ROWS : 0;
            s_redraw = true;
        }
    }
    return APPS_STAY;
}

static void draw_result(void)
{
    unsigned n = text_len();
    Clear("PHONETIC", "ABC");
    if (!n) {
        Print(3, "NO TEXT ENTERED", COLOR_WARN);
        Print(6, "MENU/EXIT TO EDIT", COLOR_DIM);
        return;
    }
    Print(0, "NATO PHONETIC", COLOR_ACCENT);
    Print(1, "CHAR  CODE WORD", COLOR_DIM);
    for (unsigned row = 0; row < PAGE_ROWS; ++row) {
        unsigned index = s_offset + row;
        if (index >= n) break;
        char line[22];
        const char *word = phonetic(s_text[index]);
        unsigned pos = 0;
        line[pos++] = (s_text[index] == ' ') ? '_' : s_text[index];
        line[pos++] = ' ';
        line[pos++] = ' ';
        while (*word && pos < sizeof(line) - 1) line[pos++] = *word++;
        line[pos] = '\0';
        Print((int)(2 + row), line, COLOR_TEXT);
    }
    Print(8, "UP/DN PAGE", COLOR_INFO);
    Print(9, "MENU/EXIT EDIT", COLOR_DIM);
}

static AppsResult_t tick(bool full)
{
    if (!full && !s_redraw) return APPS_STAY;
    s_redraw = false;
    if (s_result) {
        draw_result();
    } else {
        char visible[22];
        TEXT_Line(&s_editor, visible, 21);
        Clear("PHONETIC", "T9");
        Print(1, "ENTER YOUR TEXT", COLOR_ACCENT);
        Print(3, visible, COLOR_TEXT);
        Print(5, "2-9 LETTERS, 0 SPACE", COLOR_DIM);
        Print(6, "1 PUNCT, # MODE", COLOR_DIM);
        Print(7, "* DELETE", COLOR_DIM);
        Print(8, "MENU: CONVERT", COLOR_INFO);
        Print(9, "EXIT: LEAVE", COLOR_DIM);
    }
    return APPS_STAY;
}

USER_APP("PHONETIC", enter, key, tick, leave,
         "2-9   TYPE TEXT\n"
         "0     SPACE\n"
         "#     ABC/123\n"
         "*     DELETE\n"
         "MENU  CONVERT/EDIT\n"
         "UP/DN RESULTS\n"
         "EXIT  BACK/LEAVE");
