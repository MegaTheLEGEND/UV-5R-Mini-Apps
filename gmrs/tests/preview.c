/* Illustrative GMRS screens rendered with the actual app UI and firmware font.
 * render.py builds this stand-in LCD and rejects off-screen drawing. */
#include <stdio.h>
#include <assert.h>
#include <string.h>
#undef memcpy
#undef memset
#include "driver/extflash.h"
#include "driver/st7735s.h"
#include "ui/screen_apps.h"
#include "ui/theme.h"
#include "ui/status.h"
#include "ui/helper.h"
#include "app/apps.h"
#include "app/app.h"
#include "app/keys.h"
#include "driver/system.h"

/* no font installed: the previews draw channel names with the built-in font */
void EXTFLASH_Read(uint32_t addr, uint8_t *b, uint32_t n) { (void)addr; memset(b, 0xFF, n); }
unsigned THEME_FontGet(void) { return 0; }
unsigned THEME_SysFontGet(void) { return 0; }

static uint16_t fb[LCD_HEIGHT][LCD_WIDTH];
static uint8_t wx, wy, ww, wh;
static unsigned wpos, bad, drawn;        /* drawn: pixels written since it was last set to 0 */

void ST7735S_SetWindow(uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
	if (!w || !h || x + w > LCD_WIDTH || y + h > LCD_HEIGHT) {
		bad++;
		printf("off screen: window %u,%u %ux%u\n", x, y, w, h);
	}
	wx = x; wy = y; ww = w; wh = h; wpos = 0;
}

void ST7735S_PushPixel(uint16_t c)
{
	unsigned x = wx + wpos % ww, y = wy + wpos / ww;
	if (wpos >= (unsigned)ww * wh || x >= LCD_WIDTH || y >= LCD_HEIGHT)
		bad++;
	else
		fb[y][x] = c;
	drawn++;
	wpos++;
}

void ST7735S_End(void)
{
	if (wpos != (unsigned)ww * wh) {
		bad++;
		printf("window %u,%u %ux%u ended after %u pixels\n", wx, wy, ww, wh, wpos);
	}
}

void ST7735S_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t c)
{
	ST7735S_SetWindow(x, y, w, h);
	for (unsigned n = (unsigned)w * h; n; n--)
		ST7735S_PushPixel(c);
}

uint32_t gAppsUptimeMs = 400000u;
char *APPS_PutInt(char *b, int v) { return b + snprintf(b, 12, "%d", v); }

static void dump(const char *path)
{
	FILE *f = fopen(path, "wb");
	fprintf(f, "P6\n%d %d\n255\n", LCD_WIDTH, LCD_HEIGHT);
	for (int y = 0; y < LCD_HEIGHT; y++)
		for (int x = 0; x < LCD_WIDTH; x++) {
			uint16_t c = fb[y][x];
			unsigned char px[3] = { (unsigned char)((c >> 11) << 3), (unsigned char)(((c >> 5) & 63) << 2),
			                        (unsigned char)((c & 31) << 3) };
			fwrite(px, 1, 3, f);
		}
	fclose(f);
}

#include "../nearby.h"
static NearbyInfo_t ni={.limit=40,.names=16,.minimum=0,.max_names=16,.connected=true,.ready=true,.count=40,.units=1,.message="Nearby list ready"};
const NearbyInfo_t *NEARBY_Info(void){return &ni;}
bool NEARBY_Read(unsigned i,NearbyRecord_t *r){
 memset(r,0,sizeof *r);r->rx=46255000u+(i%8)*2500u;r->tx=r->rx+500000u;
 r->tx_tone=885;r->distance=(i+1)*37;
 const char *names[]={"PORTLAND WEST","MT HOOD NORTH","VANCOUVER WA","SALEM VALLEY"};
 strncpy(r->name,names[i%4],16);return i<40;
}
bool NEARBY_Action(unsigned op,unsigned v){(void)op;(void)v;return true;}
bool NEARBY_Badge(unsigned i,char out[9]){strcpy(out,i%4==2?"WA GMRS":"OR GMRS");return true;}
const void *SYS_Feature(uint16_t id,uint16_t rev){(void)id;(void)rev;return 0;}
void NEARBY_Start(void){} void NEARBY_Leave(void){} void NEARBY_Tick(void){}
void NEARBY_RadioTick(void){} void NEARBY_RadioDraw(bool full){(void)full;}
void NEARBY_RadioKey(KEY_Code_t k){(void)k;}
RadioState_t RADIO_State(void){return RADIO_RX;}
#undef memcpy
#undef memset
#include "../gmrs.c"
static void shot(const char *out,const char *title){char path[512];tick(true);snprintf(path,sizeof path,"%s/%s.ppm",out,title);dump(path);}
int main(int argc,char **argv){
 assert(argc==2);gUiStatus.battery=3;ni.ready=false;enter();shot(argv[1],"home");
 ni.ready=true;page=1;shot(argv[1],"gmrs");page=2;shot(argv[1],"details");
 page=3;row=2;shot(argv[1],"settings");return bad?1:0;
}
