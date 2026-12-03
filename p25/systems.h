// The radio system to follow. Empty here: the control channel is typed on the radio. For a system of your own, download the app's
// files, put its sites (control channels in 10 Hz, the rest 0) and talkgroups here, and make the app on the page.
#ifndef SYSTEMS_H
#define SYSTEMS_H
#include <stdint.h>
// { "NORTH HILL", { 85101250, 85103750, 0, 0 } },
static const struct { char name[16]; uint32_t cc[4]; } SITE[] = {
	{ "", { 0, 0, 0, 0 } },
};
// { 1234, "DISPATCH" },
static const struct { uint16_t tg; char name[11]; } GROUP[] = {
	{ 0, "" },
};
#endif
