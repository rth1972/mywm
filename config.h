#pragma once
#include <X11/Xlib.h>
#include <X11/keysym.h>

// Appearance (Xft Fallback Fonts & Hex Colors)
static const char* fonts[] = {
    "monospace:size=10",
    "NotoColorEmoji:pixelsize=10:antialias=true:autohint=true",
    "Hack Nerd Font Mono:size=10:antialias=true:autohint=true"
};

static const int num_fonts = sizeof(fonts) / sizeof(fonts[0]);

static const int bar_height    = 26;
static const int bar_pad_x     = 0; // Horizontal padding on left/right of status bar (0 = edge-to-edge)
static const int bar_pad_y     = 0;  // Top padding above status bar (0 = flush with top)

static const int border_width  = 1;
static const int gappx_inner   = 8;  // Gap between tiled windows
static const int gappx_outer   = 8;  // Gap between windows and screen edges
static const bool smart_gaps   = false; // Set true to hide outer gaps when only 1 window is open

static const float master_fact = 0.55f; // Initial master width ratio for each tag

// Menu mode
static const bool use_rofi = false; // Use rofi-like mode (requires rofi installed)

// Scratchpad terminal: Mod+grave toggles this window on any tag.
static const char* scratchpad_cmd = "st -c mywm-scratchpad";
static const char* scratchpad_class = "mywm-scratchpad";

static const char* col_bg      = "#1e1e2e";
static const char* col_fg      = "#cdd6f4";
static const char* col_accent  = "#89b4fa"; // Active tag, focused border & launcher highlight
static const char* col_inact   = "#45475a"; // Unfocused border

static const char* tags[]      = { "1", "2", "3", "4", "5", "6", "7", "8", "9" };
// Replace the labels with custom names or Nerd Font icons (up to 9 total).
static const int num_tags      = sizeof(tags) / sizeof(tags[0]) > 9
                                     ? 9
                                     : sizeof(tags) / sizeof(tags[0]);

struct Rule {
    const char* class_name; // Matches res_class or res_name (nullptr = ignore)
    const char* title;      // Matches window title substring (nullptr = ignore)
    int tag;                // 0-based tag index (-1 = current tag)
    bool is_floating;       // Force floating mode
    bool switch_to_tag;     // Automatically jump to that tag when opened
};

static const Rule rules[] = {
    /* class_name   title    tag  is_floating  switch_to_tag */
    { "firefox",    nullptr, 2,   false,       true  }, // Tag 2 (Browser)
    { "nvim",       nullptr, 3,   false,       true  }, // Tag 4 (launch with: st -c nvim -e nvim)
    { nullptr,      "nvim",  3,   false,       true  }, // Or match any terminal with "nvim" in title
    { "pavucontrol",nullptr, -1,  true,        false }, // Always float volume mixer
};
static const int num_rules = sizeof(rules) / sizeof(rules[0]);

// Status Blocks (dwmblocks-compatible: icon, command, interval in seconds, RT signal)
struct Block {
    const char* icon;
    const char* cmd;
    unsigned int interval;
    unsigned int signal;
};

static const char* block_delim = "  |  ";
static const Block blocks[] = {
    /* icon    command                                                                 interval  signal */
    { "",      "~/.config/bin/mail1.sh",                                                 60,       12 },
    { "",      "~/.config/bin/update1.sh",                                                3600,     9 },
   /* { "MEM ",  "free -h | awk '/^Mem/ { print $3 \"/\" $2 }'",                         5,        0 },
    { "VOL ",  "wpctl get-volume @DEFAULT_AUDIO_SINK@ 2>/dev/null | awk '{print int($2*100)\"%\"}'", 2, 10 }, */
    { "",      "date '+%a %b %d  %I:%M:%S %p'",                                        1,        0 },
    { "",      "~/.config/bin/system1.sh", 0, 0 },
};
static const int num_blocks = sizeof(blocks) / sizeof(blocks[0]);


#define MODKEY Mod4Mask // Super/Windows key

struct Arg {
    const char* cmd;
    int i;
    float f;
};

struct Key {
    unsigned int mod;
    KeySym keysym;
    void (*func)(const Arg*);
    const Arg arg;
};

// Actions
void spawn(const Arg* arg);
void openLauncher(const Arg* arg);
void refreshBlocks(const Arg* arg);
void viewTag(const Arg* arg);
void tagClient(const Arg* arg);
void focusStack(const Arg* arg);
void setMasterFact(const Arg* arg);
void zoom(const Arg* arg);
void killClient(const Arg* arg);
void toggleBar(const Arg* arg);
void toggleFloating(const Arg* arg);
void toggleScratchpad(const Arg* arg);
void quitWM(const Arg* arg);
void changeGaps(const Arg* arg);
void toggleGaps(const Arg* arg);

static const Key keys[] = {
    /* modifier            key        function        argument */
    { MODKEY,              XK_Return, spawn,          {.cmd = "st"} },
    { MODKEY,              XK_n,      spawn,          {"st -c nvim -e nvim ."} },
    { MODKEY,              XK_p,      openLauncher,   {0} },
    { MODKEY,              XK_r,      refreshBlocks,  {0} },
    { MODKEY,              XK_b,      toggleBar,      {0} },
    { MODKEY,              XK_space,  toggleFloating, {0} },
    { MODKEY,              XK_grave,  toggleScratchpad,{0} },
    { MODKEY,              XK_j,      focusStack,     {.i = +1} },
    { MODKEY,              XK_k,      focusStack,     {.i = -1} },
    { MODKEY,              XK_h,      setMasterFact,  {.f = -0.05f} },
    { MODKEY,              XK_l,      setMasterFact,  {.f = +0.05f} },
    { MODKEY | ShiftMask,  XK_Return, zoom,           {0} },
    { MODKEY | ShiftMask,  XK_c,      killClient,     {0} },
    { MODKEY | ShiftMask,  XK_q,      quitWM,         {0} },
    { MODKEY,              XK_equal,  changeGaps,     {.i = +2} },
    { MODKEY,              XK_minus,  changeGaps,     {.i = -2} },
    { MODKEY,              XK_0,      toggleGaps,     {0} },

    // Switch tags (Super + 1..9) & Move window to tag (Super + Shift + 1..9)
    { MODKEY,              XK_1,      viewTag,        {.i = 0} },
    { MODKEY,              XK_2,      viewTag,        {.i = 1} },
    { MODKEY,              XK_3,      viewTag,        {.i = 2} },
    { MODKEY,              XK_4,      viewTag,        {.i = 3} },
    { MODKEY,              XK_5,      viewTag,        {.i = 4} },
    { MODKEY,              XK_6,      viewTag,        {.i = 5} },
    { MODKEY,              XK_7,      viewTag,        {.i = 6} },
    { MODKEY,              XK_8,      viewTag,        {.i = 7} },
    { MODKEY,              XK_9,      viewTag,        {.i = 8} },
    { MODKEY | ShiftMask,  XK_1,      tagClient,      {.i = 0} },
    { MODKEY | ShiftMask,  XK_2,      tagClient,      {.i = 1} },
    { MODKEY | ShiftMask,  XK_3,      tagClient,      {.i = 2} },
    { MODKEY | ShiftMask,  XK_4,      tagClient,      {.i = 3} },
    { MODKEY | ShiftMask,  XK_5,      tagClient,      {.i = 4} },
    { MODKEY | ShiftMask,  XK_6,      tagClient,      {.i = 5} },
    { MODKEY | ShiftMask,  XK_7,      tagClient,      {.i = 6} },
    { MODKEY | ShiftMask,  XK_8,      tagClient,      {.i = 7} },
    { MODKEY | ShiftMask,  XK_9,      tagClient,      {.i = 8} },
};

