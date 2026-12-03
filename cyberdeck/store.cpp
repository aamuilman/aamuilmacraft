#include "store.h"
#include <Preferences.h>

static Preferences g_prefs;
static bool        g_open = false;

void storeBegin() {
    if (g_open) return;

    g_open = g_prefs.begin(NVS_NAMESPACE, false);
}

String storeGetStr(const char* key, const char* fallback) {
    if (!g_open) return String(fallback);
    return g_prefs.getString(key, fallback);
}

void storePutStr(const char* key, const char* value) {
    if (!g_open) g_open = g_prefs.begin(NVS_NAMESPACE, false);
    if (!g_open) return;
    g_prefs.putString(key, value);
}

int32_t storeGetInt(const char* key, int32_t fallback) {
    if (!g_open) return fallback;
    return g_prefs.getInt(key, fallback);
}

void storePutInt(const char* key, int32_t value) {
    if (!g_open) g_open = g_prefs.begin(NVS_NAMESPACE, false);
    if (!g_open) return;
    g_prefs.putInt(key, value);
}


