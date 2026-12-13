#pragma once
#include <X11/Xlib.h>
#include <X11/Xft/Xft.h>
#include <fontconfig/fontconfig.h>
#include <cstring>
#include <string>
#include <vector>
#include "config.h"

extern Display* dpy;
extern int screen;
extern XftDraw* xft_draw;

inline std::vector<XftFont*> xft_fonts;

inline void initFonts() {
    for (int i = 0; i < num_fonts; ++i) {
        XftFont* f = XftFontOpenName(dpy, screen, fonts[i]);
        if (f) xft_fonts.push_back(f);
    }
}

inline int getFontAscent() {
    return xft_fonts.empty() ? 10 : xft_fonts[0]->ascent;
}

inline int getFontDescent() {
    return xft_fonts.empty() ? 2 : xft_fonts[0]->descent;
}

// Decode one UTF-8 codepoint and advance byte index
inline FcChar32 nextUtf8Char(const std::string& str, size_t& idx) {
    unsigned char c = static_cast<unsigned char>(str[idx]);
    FcChar32 cp = 0;
    size_t len = 1;

    if (c < 0x80) {
        cp = c;
    } else if ((c & 0xE0) == 0xC0 && idx + 1 < str.size()) {
        cp = ((c & 0x1F) << 6) | (str[idx + 1] & 0x3F);
        len = 2;
    } else if ((c & 0xF0) == 0xE0 && idx + 2 < str.size()) {
        cp = ((c & 0x0F) << 12) | ((str[idx + 1] & 0x3F) << 6) | (str[idx + 2] & 0x3F);
        len = 3;
    } else if ((c & 0xF8) == 0xF0 && idx + 3 < str.size()) {
        cp = ((c & 0x07) << 18) | ((str[idx + 1] & 0x3F) << 12) |
             ((str[idx + 2] & 0x3F) << 6) | (str[idx + 3] & 0x3F);
        len = 4;
    } else {
        cp = c;
    }

    idx += len;
    return cp;
}

// Pick primary font (monospace) first, or fallback (NotoColorEmoji) if missing
inline XftFont* pickFontForGlyph(FcChar32 codepoint) {
    for (XftFont* f : xft_fonts) {
        if (XftCharExists(dpy, f, codepoint)) return f;
    }

    // Fallback via Fontconfig if none in fonts[] explicitly matched
    if (!xft_fonts.empty()) {
        FcCharSet* cs = FcCharSetCreate();
        FcCharSetAddChar(cs, codepoint);
        FcPattern* pat = FcPatternDuplicate(xft_fonts[0]->pattern);
        FcPatternAddCharSet(pat, FC_CHARSET, cs);
        FcConfigSubstitute(nullptr, pat, FcMatchPattern);
        FcDefaultSubstitute(pat);

        FcResult res;
        FcPattern* match = FcFontMatch(nullptr, pat, &res);
        FcCharSetDestroy(cs);
        FcPatternDestroy(pat);

        if (match) {
            XftFont* fallback = XftFontOpenPattern(dpy, match);
            if (fallback) {
                xft_fonts.push_back(fallback);
                return fallback;
            }
            FcPatternDestroy(match);
        }
    }
    return xft_fonts.empty() ? nullptr : xft_fonts[0];
}

inline int getTextWidth(const std::string& str) {
    if (str.empty() || xft_fonts.empty()) return 0;

    int total_w = 0;
    size_t i = 0;
    while (i < str.size()) {
        size_t start = i;
        FcChar32 cp = nextUtf8Char(str, i);
        XftFont* f = pickFontForGlyph(cp);

        XGlyphInfo ext;
        XftTextExtentsUtf8(dpy, f, (const FcChar8*)(str.data() + start), i - start, &ext);
        total_w += ext.xOff;
    }
    return total_w;
}

inline void drawText(XftColor* color, int x, int y, const std::string& str) {
    if (str.empty() || xft_fonts.empty()) return;

    int cur_x = x;
    size_t i = 0;
    while (i < str.size()) {
        size_t start = i;
        FcChar32 cp = nextUtf8Char(str, i);
        XftFont* f = pickFontForGlyph(cp);

        XftDrawStringUtf8(xft_draw, color, f, cur_x, y,
                          (const FcChar8*)(str.data() + start), i - start);

        XGlyphInfo ext;
        XftTextExtentsUtf8(dpy, f, (const FcChar8*)(str.data() + start), i - start, &ext);
        cur_x += ext.xOff;
    }
}

