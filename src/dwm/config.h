/* See LICENSE file for copyright and license details. */

/* appearance */
static const unsigned int borderpx  = 0;
static const unsigned int snap      = 32;
static const unsigned int systraypinning = 0;
static const unsigned int systrayonleft  = 0;
static const unsigned int systrayspacing = 2;
static const int systraypinningfailfirst = 1;
static const int showsystray             = 1;
static const int shownet             = 1;   /* iconos Wi-Fi/Bluetooth en la barra (dwm-netpanel) */
static const char col_neton[]         = "#ffffff";  /* icono encendido */
static const char net_bticon[]        = "\xf3\xb0\x82\xaf";  /* U+F00AF bluetooth (Nerd Font, Material) */
static const int  net_gap             = 8;   /* px entre el icono de Bluetooth y el de Wi-Fi */
static const char net_wifiicon[]      = "\xef\x87\xab";  /* U+F1EB wifi (Nerd Font) */
static const char col_netoff[]        = "#4a5a4c";  /* icono apagado   */
static const int showbar            = 1;
static const int topbar             = 1;
static const char *fonts[]          = { "monospace:size=9", "JetBrainsMono Nerd Font:size=10" };
static const char dmenufont[]       = "monospace:size=9";
static const char col_bg[]          = "#080808";
static const char col_border[]      = "#080808";
static const char col_fg[]          = "#c8e6c9";
static const char col_selfg[]       = "#a3d977";
static const char col_lime[]        = "#142B19";
static const char col_stborder[]    = "#a3d977";
static const char *colors[][3]      = {
	[SchemeNorm] = { col_fg,     col_bg,     col_border },
	[SchemeSel]  = { col_selfg,  col_lime,   col_lime   },
};

/* tagging */
static const char *tags[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9" };

static const Rule rules[] = {
	/* class      instance    title       tags mask     isfloating   monitor */
	{ NULL,       NULL,       NULL,       0,            0,           -1,          0 },
{ "st-center",     NULL,       NULL,       0,            1,           -1,          1 },
{ "mc-server-tool", NULL,       NULL,       0,            1,           -1,          1 },
};

/* layout(s) - solo monocle (pantalla completa, sin tiling) */
static const float mfact     = 0.55;
static const int nmaster     = 1;
static const int resizehints = 0;
static const int lockfullscreen = 1;
static const int refreshrate = 120;

static const Layout layouts[] = {
	{ "[M]",      monocle },
	{ "[T]",      tile },
};

/* key definitions */
#define MODKEY Mod4Mask
#define TAGKEYS(KEY,TAG) \
	{ MODKEY, KEY, view, {.ui = 1 << TAG} }, \
	{ MODKEY|ShiftMask, KEY, tag, {.ui = 1 << TAG} },
#define SHCMD(cmd) { .v = (const char*[]){ "/bin/sh", "-c", cmd, NULL } }

/* commands */
static char dmenumon[2] = "0";
static const char *dmenucmd[]      = { "dmenu_run", "-m", dmenumon, "-fn", dmenufont, "-nb", col_bg, "-nf", col_fg, "-sb", col_lime, "-sf", col_selfg, NULL };
static const char *roficmd[]       = { "rofi", "-show", "drun", "-show-icons", NULL };
static const char *rofiwindowcmd[] = { "rofi", "-show", "window", NULL };
static const char *termcmd[]       = { "st", NULL };
static const char *stcentercmd[] = { "st-center", NULL };
static const char *filecmd[]       = { "nemo", NULL };
static const char *screenshotcmd[] = { "/bin/sh", "-c", "~/.local/bin/screenshot.sh", NULL };

static const Key keys[] = {
	{ MODKEY,                       XK_space,  spawn,          {.v = roficmd} },
	{ MODKEY,                       XK_w,      spawn,          {.v = rofiwindowcmd} },
	{ MODKEY,                       XK_Return, spawn,          {.v = termcmd} },
	{ MODKEY,                       XK_y,      spawn,          {.v = filecmd} },
	{ MODKEY,                       XK_t,      spawn,          {.v = stcentercmd} },
	{ MODKEY,                       XK_Escape, killclient,     {0} },
	{ 0,                            XK_Print,  spawn,          {.v = screenshotcmd} },
	{ MODKEY,                       XK_j,      focusstack,     {.i = +1} },
	{ MODKEY,                       XK_k,      focusstack,     {.i = -1} },
	{ MODKEY,                       XK_h,      setmfact,       {.f = -0.05} },
	{ MODKEY,                       XK_l,      setmfact,       {.f = +0.05} },
	{ MODKEY,                       XK_i,      incnmaster,     {.i = +1} },
	{ MODKEY,                       XK_d,      incnmaster,     {.i = -1} },
	{ MODKEY,                       XK_Tab,    zoom,           {0} },
	{ MODKEY,                       XK_f,      togglefloating, {0} },
	{ MODKEY,                       XK_m,      setlayout,      {.v = &layouts[0]} },
	{ MODKEY,                       XK_r,      setlayout,      {.v = &layouts[1]} },
	TAGKEYS(                        XK_1,                      0)
	TAGKEYS(                        XK_2,                      1)
	TAGKEYS(                        XK_3,                      2)
	TAGKEYS(                        XK_4,                      3)
	TAGKEYS(                        XK_5,                      4)
	TAGKEYS(                        XK_6,                      5)
	TAGKEYS(                        XK_7,                      6)
	TAGKEYS(                        XK_8,                      7)
	TAGKEYS(                        XK_9,                      8)
	{ MODKEY|ShiftMask,             XK_e,      quit,           {0} },
};

/* button definitions */
static const Button buttons[] = {
	{ ClkTagBar,            0,              Button1,        view,           {0} },
	{ ClkClientWin,         MODKEY,         Button1,        movemouse,      {0} },
	{ ClkClientWin,         MODKEY,         Button3,        resizemouse,    {0} },
};
