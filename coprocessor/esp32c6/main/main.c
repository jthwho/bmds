/**
 * @file      main.c
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The C6's firmware: esp-hosted's coprocessor starts itself (its features' auto-init); the
 * application gives it NVS (Wi-Fi's calibration and settings) and the default event loop.
 */

#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"

void app_main(void) {
        esp_err_t err = nvs_flash_init();
        if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
                ESP_ERROR_CHECK(nvs_flash_erase());
                err = nvs_flash_init();
        }
        ESP_ERROR_CHECK(err);
        ESP_ERROR_CHECK(esp_event_loop_create_default());
        return;
}
