#include "RP2040.h"
#include <stdbool.h>
#include "uart.h"
#include <stdint.h>

/* ============================================
 * Clock setup (XOSC + system + peripheral)
 * ============================================ */
static void setupClocks(void)
{
    XOSC->CTRL = 0xAA0;
    XOSC->STARTUP_b.DELAY = 0xC4;
    XOSC_SET->CTRL = 0xFAB000;
    while (!(XOSC->STATUS_b.STABLE & 1));

    CLOCKS->CLK_REF_CTRL_b.SRC = 2;
    CLOCKS->CLK_SYS_CTRL_b.SRC = 0;
    CLOCKS->CLK_REF_DIV_b.INT = 1;
    CLOCKS->CLK_PERI_CTRL_b.AUXSRC = 4;
    CLOCKS->CLK_PERI_CTRL_b.ENABLE = 1;
}

/* ============================================
 * Reset subsystems used in this program
 * ============================================ */
static void resetSubsys(void)
{
    RESETS_CLR->RESET_b.io_bank0 = 1;
    while (RESETS->RESET_DONE_b.io_bank0 == 0);

    RESETS_CLR->RESET_b.pads_bank0 = 1;
    while (RESETS->RESET_DONE_b.pads_bank0 == 0);

    RESETS_CLR->RESET_b.i2c0 = 1;
    while (RESETS->RESET_DONE_b.i2c0 == 0);
}

/* ============================================
 * Configure LED (GPIO25)
 * ============================================ */
void ledConfig(void)
{
    IO_BANK0->GPIO25_CTRL_b.FUNCSEL = 5;
    SIO->GPIO_OE_SET_b.GPIO_OE_SET = (1 << 25);
}

/* ============================================
 * Configure I2C0 master (Fast mode)
 * SDA = GPIO20, SCL = GPIO21
 * ============================================ */
static void I2c0Config(void)
{
    I2C0->IC_ENABLE = 0;
    I2C0->IC_CON_b.MASTER_MODE = 1;
    I2C0->IC_CON_b.SPEED = 2; // Fast mode
    I2C0->IC_CON_b.IC_10BITADDR_SLAVE = 0;
    I2C0->IC_CON_b.IC_10BITADDR_MASTER = 0;
    I2C0->IC_CON_b.IC_RESTART_EN = 1;
    I2C0->IC_CON_b.IC_SLAVE_DISABLE = 1;
    I2C0->IC_CON_b.TX_EMPTY_CTRL = 1;

    I2C0->IC_FS_SCL_HCNT = 60;
    I2C0->IC_FS_SCL_LCNT = 52;
    I2C0->IC_FS_SPKLEN = 1;
    I2C0->IC_SDA_HOLD = 2;

    IO_BANK0->GPIO21_CTRL_b.FUNCSEL = 3;
    IO_BANK0->GPIO20_CTRL_b.FUNCSEL = 3;

    // Enable internal pull-ups
    PADS_BANK0->GPIO21_b.PUE = 1;
    PADS_BANK0->GPIO20_b.PUE = 1;

    I2C0->IC_ENABLE = 1;
}

/* ============================================
 * I2C Write
 * ============================================ */
void i2cWrite(uint8_t slvAdd, uint8_t *data, uint8_t len)
{
    I2C0->IC_ENABLE = 0;
    I2C0->IC_TAR = slvAdd;
    I2C0->IC_ENABLE = 1;

    for (uint8_t cnt = 0; cnt < len; cnt++)
    {
        bool last = (cnt == (len - 1));
        uint32_t cmd = data[cnt];
        if (last)
            cmd |= (1 << I2C0_IC_DATA_CMD_STOP_Pos);

        I2C0->IC_DATA_CMD = cmd;
        while (!(I2C0->IC_RAW_INTR_STAT_b.TX_EMPTY));
    }
}

/* ============================================
 * I2C Read (len bytes)
 * ============================================ */
void i2cRead(uint8_t slvAdd, uint8_t regAdd, uint8_t *data, uint32_t len)
{
    I2C0->IC_ENABLE = 0;
    I2C0->IC_TAR = slvAdd;
    I2C0->IC_ENABLE = 1;

    // Send register address (no STOP)
    I2C0->IC_DATA_CMD = regAdd;
    while (!(I2C0->IC_RAW_INTR_STAT_b.TX_EMPTY));

    // Read bytes
    for (uint32_t i = 0; i < len; i++)
    {
        uint32_t cmd = (1 << I2C0_IC_DATA_CMD_CMD_Pos);
        if (i == (len - 1))
            cmd |= (1 << I2C0_IC_DATA_CMD_STOP_Pos);

        I2C0->IC_DATA_CMD = cmd;

        while (I2C0->IC_RXFLR == 0);
        data[i] = I2C0->IC_DATA_CMD_b.DAT;
    }
}

/* ============================================
 * Simple delay (~1 sec)
 * ============================================ */
void delay1Sec(void)
{
    for (volatile unsigned int x = 0; x < 1500000; x++);
}

/* ============================================
 * Main Function
 * ============================================ */
__attribute__((used, section(".boot.entry"))) int main(void)
{
    setupClocks();
    resetSubsys();
    uartConfig();
    ledConfig();
    I2c0Config();

    uartTxStr("\r\n--- RP2040 BMP280 Temperature (°C) ---\r\n");

    uint8_t devSlvAdd = 0x76;
    uint8_t dataBuffer[3];

    // Configure BMP280: ctrl_meas (0xF4) = normal mode, oversampling x1
    uint8_t cfgData[2] = {0xF4, 0x27};
    i2cWrite(devSlvAdd, cfgData, 2);

    // Read calibration data
    uint8_t calib[6];
    uint16_t dig_T1;
    int16_t dig_T2, dig_T3;

    i2cRead(devSlvAdd, 0x88, &calib[0], 2);
    dig_T1 = (uint16_t)((calib[1] << 8) | calib[0]);

    i2cRead(devSlvAdd, 0x8A, &calib[0], 2);
    dig_T2 = (int16_t)((calib[1] << 8) | calib[0]);

    i2cRead(devSlvAdd, 0x8C, &calib[0], 2);
    dig_T3 = (int16_t)((calib[1] << 8) | calib[0]);

    while (1)
    {
        SIO->GPIO_OUT_XOR_b.GPIO_OUT_XOR = (1 << 25); // toggle LED

        // Read raw temperature (3 bytes)
        i2cRead(devSlvAdd, 0xFA, dataBuffer, 3);

        int32_t adc_T = ((int32_t)dataBuffer[0] << 12) |
                        ((int32_t)dataBuffer[1] << 4) |
                        ((int32_t)dataBuffer[2] >> 4);

        // Integer compensation formula (from BMP280 datasheet)
        int32_t var1, var2, t_fine, T;
        var1 = ((((adc_T >> 3) - ((int32_t)dig_T1 << 1))) *
                ((int32_t)dig_T2)) >> 11;
        var2 = (((((adc_T >> 4) - ((int32_t)dig_T1)) *
                  ((adc_T >> 4) - ((int32_t)dig_T1))) >> 12) *
                ((int32_t)dig_T3)) >> 14;
        t_fine = var1 + var2;
        T = (t_fine * 5 + 128) >> 8; // T in 0.01 °C

        uartTxStr("Temperature: ");
        uart_put_uint32(T / 100); // integer °C only
        uartTxStr(" °C\r\n");

        delay1Sec();
    }

    return 0;
}

