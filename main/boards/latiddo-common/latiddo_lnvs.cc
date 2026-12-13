#include "latiddo_lnvs.h"

#include <mutex>

#include <esp_log.h>
#include <esp_partition.h>
#include <nvs_flash.h>

#define TAG "LatiddoLnvs"

namespace latiddo_lnvs {

namespace {
std::once_flag once;
bool ready = false;

void Init() {
    if (esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, kPartition) == nullptr) {
        ESP_LOGW(TAG, "No lnvs partition (old table): the main nvs is used, with smaller limits");
        return;
    }
    esp_err_t err = nvs_flash_init_partition(kPartition);
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "lnvs not usable (%s): erased", esp_err_to_name(err));
        if (nvs_flash_erase_partition(kPartition) == ESP_OK) {
            err = nvs_flash_init_partition(kPartition);
        }
    }
    ready = err == ESP_OK;
    if (ready) {
        nvs_stats_t stats = {};
        if (nvs_get_stats(kPartition, &stats) == ESP_OK) {
            ESP_LOGI(TAG, "lnvs ready: %u entries used, %u free", static_cast<unsigned>(stats.used_entries),
                     static_cast<unsigned>(stats.free_entries));
        }
    } else {
        ESP_LOGE(TAG, "lnvs could not start (%s): the main nvs is used", esp_err_to_name(err));
    }
}
}  // namespace

bool Available() {
    std::call_once(once, Init);
    return ready;
}

esp_err_t Open(const char* name, nvs_open_mode_t mode, nvs_handle_t* out) {
    if (Available()) {
        return nvs_open_from_partition(kPartition, name, mode, out);
    }
    return nvs_open(name, mode, out);
}

}  // namespace latiddo_lnvs
