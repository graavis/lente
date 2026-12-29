// Lente: the controls, their ranges and the factory presets. Shared by every version.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lente {

// The order is part of saved songs: add new controls at the end, never move one.
enum ParamIndex { P_DRIVE, P_BIAS, P_SPEED, P_WOW, P_WOWRATE, P_FLUTTER, P_DRIFT, P_SPREAD, P_WEAR, P_DROPOUTS, P_HISS, P_MIX, P_OUTPUT, P_STOP,
    P_BREATH, P_TONE, P_WOWSYNC, P_STOPLEN, kNumParams };
enum Unit { U_PERCENT, U_DB, U_HZ, U_CHOICE, U_TILT };

struct ParamDef { const char *key, *name; Unit unit; float min, max, def; };
static const ParamDef kParams[kNumParams] = {
    {"drive", "Drive", U_DB, 0, 24, 6},           {"bias", "Bias", U_PERCENT, 0, 100, 25},
    {"speed", "Tape Speed", U_CHOICE, 0, 3, 2},   {"wow", "Wow", U_PERCENT, 0, 100, 25},
    {"wowrate", "Wow Rate", U_HZ, .1f, 4, .6f},   {"flutter", "Flutter", U_PERCENT, 0, 100, 18},
    {"drift", "Drift", U_PERCENT, 0, 100, 20},    {"spread", "Spread", U_PERCENT, 0, 100, 15},
    {"wear", "Wear", U_PERCENT, 0, 100, 12},      {"dropouts", "Dropouts", U_PERCENT, 0, 100, 0},
    {"hiss", "Hiss", U_PERCENT, 0, 100, 0},       {"mix", "Mix", U_PERCENT, 0, 100, 100},
    {"output", "Output", U_DB, -24, 12, 0},       {"stop", "Tape Stop", U_CHOICE, 0, 1, 0},
    {"breath", "Breath", U_PERCENT, 0, 100, 0},   {"tone", "Tone", U_TILT, -100, 100, 0},
    {"wowsync", "Wow Sync", U_CHOICE, 0, 1, 0},   {"stoplen", "Tape Stop Length", U_CHOICE, 0, 4, 0}};
static const char* const kSpeedNames[] = {"3\u00be", "7\u00bd", "15", "30"};
static const char* const kSpeedTexts[] = {"3.75 ips", "7.5 ips", "15 ips", "30 ips"};
static const char* const kStopTexts[] = {"Off", "On"};
static const char* const kStopLengths[] = {"Free", "1/4", "1/2", "1 bar", "2 bars"};
inline const char* const* choices(int id) { return id == P_SPEED ? kSpeedTexts : id == P_STOP || id == P_WOWSYNC ? kStopTexts : id == P_STOPLEN ? kStopLengths : nullptr; }

// With Wow Sync on, the Wow Rate knob picks one of these instead of a rate in Hz.
static const char* const kWowNotes[] = {"4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8"};
static const int kNumWowNotes = 6;
inline double wowBeats(int note, double bar) { static const double q[] = {2, 1, .5}; return note < 3 ? bar * (4 >> note) : q[note - 3]; } // in quarter notes
inline double stopBeats(int length, double bar) { return length == 1 ? 1 : length == 2 ? 2 : length == 3 ? bar : 2 * bar; }
inline bool keptByPresets(int id) { return id == P_STOPLEN; } // this belongs to the song, so choosing a preset leaves it alone

struct Preset { const char* name; float v[kNumParams]; };
static const Preset kPresets[] = {
    //                    drive bias speed wow  rate  flut drift sprd wear drop hiss mix  out stop breath tone sync
    {"Default",          {6,   25,  2,   25,  .6f,  18,  20,  15,  12,  0,   0,   100, 0,  0}},
    {"Clean Glue",       {5,   15,  3,   0,   .6f,  4,   0,   0,   0,   0,   0,   100, 0,  0}},
    {"Drum Smash",       {17,  45,  2,   0,   .6f,  6,   0,   0,   10,  0,   0,   80,  -1, 0}},
    {"Warped Keys",      {8,   30,  1,   58,  .7f,  22,  35,  25,  28,  4,   12,  100, 0,  0}},
    {"Seasick",          {7,   25,  1,   92,  1.1f, 30,  70,  30,  22,  0,   0,   100, 0,  0}},
    {"Nervous Tape",     {9,   35,  1,   12,  .5f,  80,  25,  20,  24,  8,   10,  100, 0,  0}},
    {"Wide Chorus",      {4,   10,  3,   38,  .8f,  10,  30,  100, 0,   0,   0,   50,  0,  0}},
    {"Left in the Car",  {12,  50,  0,   50,  .5f,  40,  60,  20,  62,  45,  35,  100, 1,  0}},
    {"Answerphone",      {19,  65,  0,   28,  .9f,  48,  30,  0,   88,  20,  42,  100, 0,  0}},
    {"Tired Guitar",     {10,  40,  1,   36,  .4f,  16,  45,  35,  34,  10,  8,   100, 0,  0}},
    // New ones go at the end: songs remember a preset by its place here. With sync on, rate .1 is 4 bars, .209 2 bars, .437 1 bar, .915 1/2, 4 1/8.
    {"Silk and Dust",    {8,   30,  1,   30,  .6f,  15,  30,  30,  45,  6,   10,  100, 0,  0,   65,  0,   0}},
    {"Airy Vocal",       {4,   15,  2,   6,   .6f,  6,   10,  10,  5,   0,   0,   100, 0,  0,   45,  15,  0}},
    {"Worn but Bright",  {10,  35,  1,   20,  .5f,  22,  30,  20,  60,  12,  6,   100, 0,  0,   85,  30,  0}},
    {"Midnight Tape",    {9,   40,  1,   25,  .4f,  12,  30,  25,  20,  0,   8,   100, 0,  0,   20,  -60, 0}},
    {"Sway in Time",     {7,   25,  1,   55,  .437f, 14, 15,  25,  25,  0,   5,   100, 0,  0,   35,  -10, 1}},
    {"Lazy Half Notes",  {6,   25,  2,   45,  .915f, 10, 20,  70,  18,  0,   0,   100, 0,  0,   30,  0,   1}},
    {"Eighth Shiver",    {8,   30,  2,   70,  4,    10,  10,  50,  20,  0,   0,   75,  0,  0,   40,  10,  1}},
    {"Two Bar Bend",     {9,   35,  0,   100, .209f, 18, 35,  40,  40,  8,   12,  100, 0,  0,   50,  -20, 1}}};
static const int kNumPresets = int(sizeof kPresets / sizeof *kPresets);

inline float clampParam(int id, float v) {
    auto& d = kParams[id];
    if (!std::isfinite(v)) return d.def;
    v = std::min(d.max, std::max(d.min, v));
    return d.unit == U_CHOICE ? std::round(v) : v;
}
// 0..1 along the knob. Wow Rate is spaced by octaves, everything else evenly.
inline double toNorm(int id, double v) {
    auto& d = kParams[id];
    double n = d.unit == U_HZ ? std::log(v / d.min) / std::log(double(d.max) / d.min) : (v - d.min) / (double(d.max) - d.min);
    return std::min(1., std::max(0., n));
}
inline float fromNorm(int id, double n) {
    auto& d = kParams[id]; n = std::min(1., std::max(0., n));
    return clampParam(id, float(d.unit == U_HZ ? d.min * std::pow(double(d.max) / d.min, n) : d.min + n * (double(d.max) - d.min)));
}
inline int wowNote(double rate) { return int(std::lround(toNorm(P_WOWRATE, rate) * (kNumWowNotes - 1))); }
// Written digit by digit, so a host with a decimal-comma language still shows and reads a point.
inline void formatParam(int id, float v, char* out, size_t size) {
    auto& d = kParams[id]; v = clampParam(id, v);
    if (auto* c = choices(id)) { std::snprintf(out, size, "%s", c[int(v)]); return; }
    if (d.unit == U_TILT) { const long t = std::lround(std::fabs(double(v))); if (t) std::snprintf(out, size, "%s %ld%%", v < 0 ? "Dark" : "Bright", t); else std::snprintf(out, size, "Neutral"); return; }
    const int scale = d.unit == U_HZ ? 100 : d.unit == U_DB ? 10 : 1;
    const long n = std::lround(std::fabs(double(v)) * scale);
    const char* sign = v < 0 && n ? "-" : id == P_OUTPUT && n ? "+" : "";
    if (d.unit == U_HZ) std::snprintf(out, size, "%ld.%02ld Hz", n / 100, n % 100);
    else if (d.unit == U_DB) std::snprintf(out, size, "%s%ld.%ld dB", sign, n / 10, n % 10);
    else std::snprintf(out, size, "%ld%%", n);
}

} // namespace lente
