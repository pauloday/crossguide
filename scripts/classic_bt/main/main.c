#include "cf_bt.h"
// Only so that ESP-IDF configures and compiles the project; the archive is made from the objects (build.sh).
void app_main(void) { cf_bt_start("", 0); }
