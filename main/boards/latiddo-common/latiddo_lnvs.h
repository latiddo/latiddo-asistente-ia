#ifndef LATIDDO_LNVS_H
#define LATIDDO_LNVS_H

#include <nvs.h>

// lnvs: the second NVS of 64 KB at the end of the flash (partitions_16m.csv, since 0.6.7) for what does
// not fit the main nvs (16 KB: Wi-Fi, settings, reminders, habits). First used in 0.6.16 by the
// shopping list and the search keys. A Latiddo still on the old table has no lnvs: Open() then opens
// the namespace in the main nvs (and Available() says so, for the smaller limits).
namespace latiddo_lnvs {

constexpr const char* kPartition = "lnvs";

// Any task. The first call initialises the partition (erased and initialised again when it holds
// something that is not an NVS: the old assets' leftovers on a robot moved to the new table).
bool Available();
// Like nvs_open, in lnvs when there is one
esp_err_t Open(const char* name, nvs_open_mode_t mode, nvs_handle_t* out);

}  // namespace latiddo_lnvs

#endif  // LATIDDO_LNVS_H
