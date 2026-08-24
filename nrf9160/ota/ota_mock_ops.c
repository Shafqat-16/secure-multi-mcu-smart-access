#include "ota_mock_ops.h"
#include <string.h>

void ota_mock_state_init(ota_mock_state_t *state)
{
    memset(state, 0, sizeof(*state));
    /* Sensible "happy path" defaults; tests override individual fields. */
    state->update_available = true;
    state->download_result = true;
    state->verify_result = true;
    state->install_result = true;
    state->health_check_result = true;
    state->available_image.major = 1;
    state->available_image.minor = 1;
    state->available_image.patch = 0;
    state->available_image.build_id = 1001;
    state->available_image.size_bytes = 65536;
}

static bool mock_check_for_update(void *ctx, ota_image_metadata_t *out_metadata)
{
    ota_mock_state_t *s = (ota_mock_state_t *)ctx;
    if (!s->update_available) {
        return false;
    }
    *out_metadata = s->available_image;
    return true;
}

static bool mock_download(void *ctx, const ota_image_metadata_t *metadata)
{
    (void)metadata;
    ota_mock_state_t *s = (ota_mock_state_t *)ctx;
    s->download_calls++;
    return s->download_result;
}

static bool mock_verify(void *ctx, const ota_image_metadata_t *metadata)
{
    (void)metadata;
    ota_mock_state_t *s = (ota_mock_state_t *)ctx;
    s->verify_calls++;
    return s->verify_result;
}

static bool mock_install(void *ctx)
{
    ota_mock_state_t *s = (ota_mock_state_t *)ctx;
    s->install_calls++;
    return s->install_result;
}

static void mock_reboot(void *ctx)
{
    ota_mock_state_t *s = (ota_mock_state_t *)ctx;
    s->reboot_calls++;
}

static bool mock_health_check(void *ctx)
{
    ota_mock_state_t *s = (ota_mock_state_t *)ctx;
    s->health_check_calls++;
    return s->health_check_result;
}

const ota_manager_ops_t OTA_MOCK_OPS = {
    .check_for_update = mock_check_for_update,
    .download = mock_download,
    .verify = mock_verify,
    .install = mock_install,
    .reboot = mock_reboot,
    .health_check = mock_health_check,
};
