#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/flash.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "hardware/watchdog.h"

#include "board_detect.h"
#include "boot_detect.h"
#include "misc.h"
#include "fuses.h"
#include "pio_upload.h"
#include "pins.h"

#include "pf_common.h"
#include "pf_engine.h"

#define PIX_GREEN 0x1F0000

extern uint8_t data_buf[514];
extern void start_mmc();
extern void stop_mmc();
extern void reinit_mmc();
extern bool cmd_mmc_read(int block);
extern bool cmd_mmc_write(int block);

volatile const char pf_flasher_tag[] = PF_FLASHER_TAG;

static void init_system(void)
{
    vreg_set_voltage(VREG_VOLTAGE_1_30);
    set_sys_clock_khz(200000, true);
}

static bool safe_test_voltage(int pin, float target, float range)
{
    gpio_enable_input_output(pin);
    adc_gpio_init(pin);
    adc_select_input(pin - 26);
    uint16_t result = adc_read();
    gpio_disable_input_output(pin);
    float voltage = result * 3.3f / (1 << 12);
    return voltage >= (target - range) && voltage <= (target + range);
}

static void self_test(void)
{
    absolute_time_t tio_time = make_timeout_time_ms(2500);
    adc_init();
    bool rst_ok = false, cmd_ok = false, d0_ok = false;
    while (!time_reached(tio_time)) {
        if (!rst_ok)
            rst_ok |= safe_test_voltage(PIN_RST, 1.8f, 0.2f);
        if (!cmd_ok)
            cmd_ok |= safe_test_voltage(PIN_CMD, 1.8f, 0.2f);
        if (!d0_ok)
            d0_ok |= safe_test_voltage(PIN_DAT, 1.8f, 0.2f);
        if (rst_ok && cmd_ok && d0_ok)
            break;
    }
    if (!rst_ok)
        halt_with_error(0, 2);
    if (!cmd_ok)
        halt_with_error(1, 2);
    if (!d0_ok)
        halt_with_error(2, 2);
}

static int io_read_sector(void *ctx, uint32_t lba, uint8_t *dst)
{
    (void)ctx;
    for (int i = 0; i < 6; i++) {
        if (i == 3)
            reinit_mmc();
        if (cmd_mmc_read((int)lba)) {
            memcpy(dst, data_buf, 512);
            return 0;
        }
    }
    return 1;
}

static const uint8_t *io_flash_ptr(void *ctx, uint32_t off)
{
    (void)ctx;
    return (const uint8_t *)(XIP_BASE + off);
}

static int io_erase(void *ctx, uint32_t off)
{
    (void)ctx;
    flash_range_erase(off, PF_FLASH_SECTOR_SZ);
    return 0;
}

static int io_program(void *ctx, uint32_t off, const uint8_t *src, uint32_t len)
{
    (void)ctx;
    flash_range_program(off, src, len);
    return 0;
}

static void __attribute__((noreturn)) fail(int code)
{
    halt_with_error((uint32_t)code, 4);
    while (1);
}

static uint8_t work[PF_WORK_SIZE] __attribute__((aligned(4)));

int main()
{
    *(uint32_t *)(0x40058000 + 0x3000) = (1 << 30);

    detect_board();
    init_system();
    init_fuses();
    upload_pio();
    if (is_tiny()) {
        gpio_put(led_pin(), 0);
        sleep_us(100);
        put_pixel(0);
        sleep_us(100);
    }
    put_pixel(PIX_blu);
    (void)pf_flasher_tag[0];

    self_test();
    wait_for_boot(2500);
    start_mmc();
    reinit_mmc();

    uint8_t sec[512];
    if (io_read_sector(NULL, PF_STAGE_JOB_SECTOR, sec))
        fail(PF_E_READ);
    pf_job job;
    memcpy(&job, sec, sizeof(job));

    pf_io io = {
        .ctx = NULL,
        .read_sector = io_read_sector,
        .flash_ptr = io_flash_ptr,
        .erase = io_erase,
        .program = io_program,
        .phase = NULL,
    };

    int e = pf_run(&job, &io, work);
    if (e)
        fail(e);

    memset(data_buf, 0, 512);
    for (int i = 0; i < 3; i++)
        if (cmd_mmc_write(PF_STAGE_JOB_SECTOR))
            break;

    stop_mmc();
    put_pixel(PIX_GREEN);
    sleep_ms(2000);
    finish_pins_except_leds();
    watchdog_enable(0, false);
    while (1);
}
