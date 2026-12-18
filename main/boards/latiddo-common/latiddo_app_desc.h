#ifndef LATIDDO_APP_DESC_H
#define LATIDDO_APP_DESC_H

// 0.6.32: Latiddo's own description inside the app image, right after ESP-IDF's esp_app_desc_t
// (section .rodata_custom_desc: «Should be the second», sections.ld.in). It says which Latiddo an
// app is (LATIDDO_VERSION, BOARD_NAME) without starting it: the version in esp_app_desc is
// upstream's on purpose («2.6.0»). latiddo_ota reads it in the other OTA slot for «Volver a la X».
// In the image: 24 bytes of header, 8 of the first segment's header, 256 of esp_app_desc_t, then
// this (offset 288). C and C++; the reading rules are in latiddo_ota_rules.h (tests/ota_test.cc).

#include <stdint.h>

#define LATIDDO_APP_DESC_MAGIC 0x4444544Cu  // "LTDD" in the image (little endian)
#define LATIDDO_APP_DESC_LAYOUT 1u
#define LATIDDO_APP_DESC_OFFSET 288u

typedef struct {
    uint32_t magic;      // LATIDDO_APP_DESC_MAGIC
    uint32_t layout;     // LATIDDO_APP_DESC_LAYOUT
    char version[24];    // LATIDDO_VERSION, NUL-terminated
    char board[40];      // BOARD_NAME ("latiddo-proto", "latiddo-waveshare-154"), NUL-terminated
    uint32_t reserved[4];
} latiddo_app_desc_t;    // 88 bytes

#ifdef __cplusplus
extern "C" {
#endif
extern const latiddo_app_desc_t latiddo_app_desc;
#ifdef __cplusplus
}
#endif

#endif  // LATIDDO_APP_DESC_H
