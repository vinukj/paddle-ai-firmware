/* Host-test mock QSPI flash. DRAFT/TEST-ONLY - simple NOR-like RAM model. */
#include "mock_qspi_flash.h"

#include <string.h>

#ifndef MOCK_QSPI_FLASH_MAX
#define MOCK_QSPI_FLASH_MAX (128U * 1024U)
#endif

static uint8_t s_flash[MOCK_QSPI_FLASH_MAX];
static uint32_t s_capacity = 64U * 1024U;
static uint32_t s_erase_sector = 4096U;
static bool s_inited = false;
static int s_fail_after_writes = -1;
static int s_write_count = 0;

void mock_qspi_flash_reset(uint32_t capacity_bytes, uint32_t erase_sector_bytes) {
    if (capacity_bytes == 0 || capacity_bytes > (uint32_t)MOCK_QSPI_FLASH_MAX) {
        capacity_bytes = (uint32_t)MOCK_QSPI_FLASH_MAX;
    }
    if (erase_sector_bytes == 0) erase_sector_bytes = 4096U;
    s_capacity = capacity_bytes;
    s_erase_sector = erase_sector_bytes;
    memset(s_flash, 0xFF, sizeof(s_flash));
    s_inited = false;
    s_fail_after_writes = -1;
    s_write_count = 0;
}

uint8_t *mock_qspi_flash_buffer(void) { return s_flash; }
uint32_t mock_qspi_flash_capacity(void) { return s_capacity; }
void mock_qspi_flash_set_fail_after_writes(int count) { s_fail_after_writes = count; s_write_count = 0; }

paddle_qspi_status_t paddle_qspi_init(void) {
    s_inited = true;
    return PADDLE_QSPI_OK;
}

paddle_qspi_status_t paddle_qspi_get_info(paddle_qspi_info_t *out) {
    if (out == NULL) return PADDLE_QSPI_ERR_BAD_ARG;
    memset(out, 0, sizeof(*out));
    if (!s_inited) return PADDLE_QSPI_ERR_NOT_INITIALIZED;
    out->jedec_id[0] = 0xC2; /* mock */
    out->jedec_id[1] = 0x20;
    out->jedec_id[2] = 0x17;
    out->jedec_id_valid = 1;
    out->raw_capacity_bytes = s_capacity;
    out->page_size_bytes = 256;
    out->erase_sector_bytes = s_erase_sector;
    out->erase_block_bytes = s_erase_sector;
    out->max_write_bytes = 256;
    out->read_align = 1;
    out->write_align = 1;
    out->erase_align = s_erase_sector;
    return PADDLE_QSPI_OK;
}

paddle_qspi_status_t paddle_qspi_read(uint32_t addr, uint8_t *out, size_t len) {
    if (!s_inited) return PADDLE_QSPI_ERR_NOT_INITIALIZED;
    if (out == NULL) return PADDLE_QSPI_ERR_BAD_ARG;
    if (addr > s_capacity || len > (size_t)(s_capacity - addr)) return PADDLE_QSPI_ERR_BAD_ARG;
    memcpy(out, &s_flash[addr], len);
    return PADDLE_QSPI_OK;
}

paddle_qspi_status_t paddle_qspi_write(uint32_t addr, const uint8_t *data, size_t len) {
    if (!s_inited) return PADDLE_QSPI_ERR_NOT_INITIALIZED;
    if (data == NULL) return PADDLE_QSPI_ERR_BAD_ARG;
    if (addr > s_capacity || len > (size_t)(s_capacity - addr)) return PADDLE_QSPI_ERR_BAD_ARG;
    if (s_fail_after_writes >= 0 && s_write_count >= s_fail_after_writes) return PADDLE_QSPI_ERR_IO;
    /* NOR-like: can only clear bits (1->0). */
    for (size_t i = 0; i < len; ++i) {
        uint8_t oldb = s_flash[addr + (uint32_t)i];
        uint8_t newb = data[i];
        if ((oldb & newb) != newb) return PADDLE_QSPI_ERR_IO;
        s_flash[addr + (uint32_t)i] = (uint8_t)(oldb & newb);
    }
    s_write_count++;
    return PADDLE_QSPI_OK;
}

paddle_qspi_status_t paddle_qspi_erase(uint32_t addr, uint32_t len) {
    if (!s_inited) return PADDLE_QSPI_ERR_NOT_INITIALIZED;
    if (len == 0) return PADDLE_QSPI_ERR_BAD_ARG;
    if (addr > s_capacity || len > s_capacity - addr) return PADDLE_QSPI_ERR_BAD_ARG;
    if (s_erase_sector != 0) {
        if ((addr % s_erase_sector) != 0 || (len % s_erase_sector) != 0) return PADDLE_QSPI_ERR_BAD_ARG;
    }
    memset(&s_flash[addr], 0xFF, len);
    return PADDLE_QSPI_OK;
}

paddle_qspi_status_t paddle_qspi_sync(void) {
    if (!s_inited) return PADDLE_QSPI_ERR_NOT_INITIALIZED;
    return PADDLE_QSPI_OK;
}

paddle_qspi_status_t paddle_qspi_deinit(void) {
    s_inited = false;
    return PADDLE_QSPI_OK;
}
