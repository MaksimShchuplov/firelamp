#include "params.h"

// Order is significant only for presets (the JSON key list); brightness is first
// so the preset arrays keep their historical "b,c,co,sp,bl,th" ordering.
// applyJsonParams() is defined inline in params.h; this TU only owns the data.
// nvsKey "bright2": renamed from "bright" after the gamma curve change to force an
// NVS re-read on existing devices; keep every nvsKey as-is to preserve field settings.
const ParamDesc PARAMS[] = {
    {"b",  "bright2",  &uiBright,   BRIGHT_DEFAULT,   BRIGHT_MIN,   BRIGHT_MAX,    nullptr,          false},
    {"c",  "contrast", &uiContrast, CONTRAST_DEFAULT, CONTRAST_MIN, CONTRAST_MAX,  buildHeatPalette, true},
    {"co", "cooling",  &uiCooling,  COOLING_DEFAULT,  COOLING_MIN,  COOLING_MAX,   recalcCooling,    true},
    {"sp", "sparking", &uiSparking, SPARKING_DEFAULT, SPARKING_MIN, SPARKING_MAX,  nullptr,          true},
    {"bl", "blend",    &uiBlend,    BLEND_DEFAULT,    BLEND_MIN,    BLEND_MAX,     nullptr,          true},
    {"th", "theme",    &uiTheme,    THEME_DEFAULT,    0,            THEME_COUNT-1, buildHeatPalette, true},
    {"fx", "fx",       &uiFx,       FX_DEFAULT,       0,            FX_COUNT-1,    nullptr,          true},
};
const size_t PARAM_COUNT = sizeof(PARAMS) / sizeof(PARAMS[0]);
