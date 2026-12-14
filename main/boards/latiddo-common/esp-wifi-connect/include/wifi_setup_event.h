#ifndef _WIFI_SETUP_EVENT_H_
#define _WIFI_SETUP_EVENT_H_

// Latiddo (0.6.30): the test connection of the setup page, on the default event loop, so the
// screen knows when the chosen network worked (the test drops it again without asking for an
// IP, so IP_EVENT_STA_GOT_IP only comes after the setup ends).
#include <esp_event.h>

ESP_EVENT_DECLARE_BASE(WIFI_SETUP_EVENT);

enum : int32_t {
    WIFI_SETUP_TEST_STARTED = 0,  // a test began (the result of an earlier one no longer holds)
    WIFI_SETUP_TEST_OK = 1,       // the chosen network works and is saved; the setup ends soon
    WIFI_SETUP_TEST_FAIL = 2,
};

#endif  // _WIFI_SETUP_EVENT_H_
