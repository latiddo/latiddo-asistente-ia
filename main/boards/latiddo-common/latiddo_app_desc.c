// 0.6.32: Latiddo's own description in the app image (latiddo_app_desc.h). latiddo_ota.cc reads it
// (its own, at start), so the linker keeps it.
#include "latiddo_app_desc.h"

#include "latiddo_version.h"

_Static_assert(sizeof(latiddo_app_desc_t) == 88, "latiddo_app_desc_t is 88 bytes");
_Static_assert(sizeof(LATIDDO_VERSION) <= 24, "LATIDDO_VERSION fits");
_Static_assert(sizeof(BOARD_NAME) <= 40, "BOARD_NAME fits");

const __attribute__((section(".rodata_custom_desc"))) __attribute__((used)) latiddo_app_desc_t latiddo_app_desc = {
    .magic = LATIDDO_APP_DESC_MAGIC,
    .layout = LATIDDO_APP_DESC_LAYOUT,
    .version = LATIDDO_VERSION,
    .board = BOARD_NAME,
    .reserved = {0, 0, 0, 0},
};
