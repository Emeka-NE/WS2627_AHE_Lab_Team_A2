#include <stdint.h>
#include <string.h>
#include "sleep.h"
#include "xil_io.h"
#include "xil_printf.h"
#include "xparameters.h"

/* Exact base addresses pulled directly from xparameters.h */
#define FIR_BASEADDR          XPAR_FIR_AXI_0_BASEADDR         /* 0x44A00000 */
#define OLED_SPI_BASEADDR     XPAR_AXI_QUAD_SPI_0_BASEADDR    /* 0x44A10000 */
#define LED_GPIO_BASEADDR     XPAR_AXI_GPIO_0_BASEADDR        /* 0x40000000 (dual 16-bit: SW + LED) */
#define SEG_GPIO_BASEADDR     XPAR_AXI_GPIO_1_BASEADDR        /* 0x40010000 (dual 8-bit: 7-seg) */
#define OLED_GPIO_BASEADDR    XPAR_AXI_GPIO_2_BASEADDR        /* 0x40020000 (4-bit: OLED ctrl) */

/* AXI GPIO register offsets */
#define GPIO_CH1_DATA         0x00U
#define GPIO_CH1_TRI          0x04U
#define GPIO_CH2_DATA         0x08U
#define GPIO_CH2_TRI          0x0CU

/* Mode switches on AXI_GPIO_0 Channel 1 (both ON = LED + OLED active together) */
#define SW_LED_MODE           (1U << 0)   /* SW0: LED visualizer ON */
#define SW_OLED_MODE          (1U << 1)   /* SW1: OLED visualizer ON */

/* AXI_GPIO_2 -> Pmod OLEDrgb JB pins */
#define OLED_PIN_DC           (1U << 0)
#define OLED_PIN_RES          (1U << 1)
#define OLED_PIN_VCCEN        (1U << 2)
#define OLED_PIN_PMODEN       (1U << 3)

/* AXI Quad SPI register offsets */
#define XSP_SRR_OFFSET        0x40U
#define XSP_CR_OFFSET         0x60U
#define XSP_SR_OFFSET         0x64U
#define XSP_DTR_OFFSET        0x68U
#define XSP_DRR_OFFSET        0x6CU
#define XSP_SSR_OFFSET        0x70U

/* Custom FIR + Peak Detector register offsets */
#define REG_CTRL_OFFSET       0x00U
#define REG_PEAKS_OFFSET      0x0CU

/* RGB565 colors */
#define COLOR_BLACK           0x0000U
#define COLOR_WHITE           0xFFFFU
#define COLOR_GRAY            0x4208U
#define COLOR_CYAN            0x07FFU
#define COLOR_BLUE            0x03DFU
#define COLOR_GREEN           0x07E0U
#define COLOR_YELLOW          0xFFE0U
#define COLOR_ORANGE          0xFD20U
#define COLOR_RED             0xF800U

/* Calibration & refresh tuning */
#define BASS_FLOOR            210U
#define BASS_MAX              4500U
#define TREBLE_FLOOR          360U
#define TREBLE_MAX            5500U

#define LOOP_DELAY_US         1000U   /* ~4.5-5 ms total frame (~200 Hz with OLED active) */
#define LED_ONLY_PAD_US       3800U   /* Keeps LED timing consistent when SW1 is off */
#define BAR_CLEAR_US          100U    /* Settling delay for 56x5 bar clears */
#define WAVE_CLEAR_US         220U    /* Settling delay for 60x45 waveform clear */
#define WAVE_SHIFT_DIV        1U      /* 1U = shift every frame (set 2U for slower scroll) */
#define PEAK_TICK_HOLD_FRAMES 40      /* ~200 ms peak-tick hold at ~5 ms loop */
#define PEAK_TICK_FALL_DIV    2       /* Drop white peak tick 1 px every 2 frames */

/* LED smoothing (increase slightly for slower/softer motion, decrease for snappier) */
#define LED_RISE_FRAMES       1U      /* Climb 1 LED every ~10 ms after instant 0->1 attack */
#define LED_FALL_FRAMES       2U      /* Drop 1 LED every ~35 ms (~210 ms for 6 LEDs) */

#define UART_PRINT_DIV        40U     /* Print every ~200 ms (non-blocking at 9600 baud) */

static const uint32_t BASS_THRESH_8[8]   = { 230U, 360U, 580U, 920U, 1450U, 2150U, 3050U, 4100U };
static const uint32_t TREBLE_THRESH_8[8] = { 390U, 580U, 880U, 1320U, 1980U, 2850U, 4000U, 5200U };

static uint32_t oled_ctrl_state = 0U;

typedef struct {
    int peak;
    int disp;
    int rise_timer;
    int fall_timer;
} LedBarState;

/* 5x7 font glyphs for "BASS" and "TREB" */
static const uint8_t FONT_B[5] = { 0x7FU, 0x49U, 0x49U, 0x49U, 0x36U };
static const uint8_t FONT_A[5] = { 0x7EU, 0x11U, 0x11U, 0x11U, 0x7EU };
static const uint8_t FONT_S[5] = { 0x46U, 0x49U, 0x49U, 0x49U, 0x31U };
static const uint8_t FONT_T[5] = { 0x01U, 0x01U, 0x7FU, 0x01U, 0x01U };
static const uint8_t FONT_R[5] = { 0x7FU, 0x09U, 0x19U, 0x29U, 0x46U };
static const uint8_t FONT_E[5] = { 0x7FU, 0x49U, 0x49U, 0x49U, 0x41U };

static inline void oled_write_pins(void)
{
    Xil_Out32(OLED_GPIO_BASEADDR + GPIO_CH1_DATA, oled_ctrl_state);
}

static void seven_seg_off(void)
{
    /* Write active-low OFF (0xFF) before setting output direction to avoid flicker */
    Xil_Out32(SEG_GPIO_BASEADDR + GPIO_CH1_DATA, 0xFFU);
    Xil_Out32(SEG_GPIO_BASEADDR + GPIO_CH2_DATA, 0xFFU);
    Xil_Out32(SEG_GPIO_BASEADDR + GPIO_CH1_TRI,  0x00U);
    Xil_Out32(SEG_GPIO_BASEADDR + GPIO_CH2_TRI,  0x00U);
}

static void oled_spi_init(void)
{
    Xil_Out32(OLED_SPI_BASEADDR + XSP_SRR_OFFSET, 0x0000000AU);
    usleep(1000);
    Xil_Out32(OLED_SPI_BASEADDR + XSP_CR_OFFSET, 0x000000FEU);
    Xil_Out32(OLED_SPI_BASEADDR + XSP_CR_OFFSET, 0x0000009EU);
    Xil_Out32(OLED_SPI_BASEADDR + XSP_SSR_OFFSET, 0xFFFFFFFFU);
}

static void oled_spi_send(const uint8_t *data, uint32_t len, int is_data)
{
    if (is_data) {
        oled_ctrl_state |= OLED_PIN_DC;
    } else {
        oled_ctrl_state &= ~OLED_PIN_DC;
    }
    oled_write_pins();

    Xil_Out32(OLED_SPI_BASEADDR + XSP_SSR_OFFSET, 0xFFFFFFFEU);

    for (uint32_t i = 0; i < len; i++) {
        uint32_t sr;
        while ((Xil_In32(OLED_SPI_BASEADDR + XSP_SR_OFFSET) & 0x08U) != 0U) {
        }
        Xil_Out32(OLED_SPI_BASEADDR + XSP_DTR_OFFSET, data[i]);

        do {
            sr = Xil_In32(OLED_SPI_BASEADDR + XSP_SR_OFFSET);
        } while ((sr & 0x04U) == 0U);

        /* Bounded wait for matching RX byte confirms shift register finished */
        for (uint32_t t = 0; t < 1000U; t++) {
            sr = Xil_In32(OLED_SPI_BASEADDR + XSP_SR_OFFSET);
            if ((sr & 0x01U) == 0U) {
                (void)Xil_In32(OLED_SPI_BASEADDR + XSP_DRR_OFFSET);
                break;
            }
        }
    }

    /* Short CS hold margin after RX completes */
    usleep(2);
    Xil_Out32(OLED_SPI_BASEADDR + XSP_SSR_OFFSET, 0xFFFFFFFFU);
}

/* Hardware-accelerated SSD1331 helpers in upright 64x96 portrait coordinates */
static inline void oled_hw_clear_ex(int vx1, int vy1, int vx2, int vy2, uint32_t settle_us)
{
    uint8_t c1 = (uint8_t)vy1;
    uint8_t r1 = (uint8_t)(63 - vx2);
    uint8_t c2 = (uint8_t)vy2;
    uint8_t r2 = (uint8_t)(63 - vx1);
    uint8_t cmd[5] = { 0x25U, c1, r1, c2, r2 };
    oled_spi_send(cmd, sizeof(cmd), 0);
    if (settle_us > 0U) {
        usleep(settle_us);
    }
}

static inline void oled_hw_clear(int vx1, int vy1, int vx2, int vy2)
{
    oled_hw_clear_ex(vx1, vy1, vx2, vy2, 500U);
}

static inline void oled_hw_line(int vx1, int vy1, int vx2, int vy2, uint16_t color)
{
    uint8_t c1 = (uint8_t)vy1;
    uint8_t r1 = (uint8_t)(63 - vx1);
    uint8_t c2 = (uint8_t)vy2;
    uint8_t r2 = (uint8_t)(63 - vx2);
    uint8_t r5 = (uint8_t)((color >> 10) & 0x3EU);
    uint8_t g6 = (uint8_t)((color >> 5)  & 0x3FU);
    uint8_t b5 = (uint8_t)((color << 1)  & 0x3EU);
    uint8_t cmd[8] = { 0x21U, c1, r1, c2, r2, r5, g6, b5 };
    oled_spi_send(cmd, sizeof(cmd), 0);
    usleep(80);
}

static inline void oled_hw_rect_ex(int vx1, int vy1, int vx2, int vy2, uint16_t color, uint32_t settle_us)
{
    uint8_t c1 = (uint8_t)vy1;
    uint8_t r1 = (uint8_t)(63 - vx2);
    uint8_t c2 = (uint8_t)vy2;
    uint8_t r2 = (uint8_t)(63 - vx1);
    uint8_t r5 = (uint8_t)((color >> 10) & 0x3EU);
    uint8_t g6 = (uint8_t)((color >> 5)  & 0x3FU);
    uint8_t b5 = (uint8_t)((color << 1)  & 0x3EU);
    uint8_t cmd[11] = { 0x22U, c1, r1, c2, r2, r5, g6, b5, r5, g6, b5 };
    oled_spi_send(cmd, sizeof(cmd), 0);
    if (settle_us > 0U) {
        usleep(settle_us);
    }
}

static inline void oled_hw_rect(int vx1, int vy1, int vx2, int vy2, uint16_t color)
{
    oled_hw_rect_ex(vx1, vy1, vx2, vy2, color, 80U);
}

static void oled_draw_glyph(int x, int y, const uint8_t glyph[5], uint16_t color)
{
    for (int col = 0; col < 5; col++) {
        uint8_t bits = glyph[col];
        for (int row = 0; row < 7; row++) {
            if ((bits & (1U << row)) != 0U) {
                oled_hw_line(x + col, y + row, x + col, y + row, color);
            }
        }
    }
}

static void oled_clear_dynamic_areas(void)
{
    oled_hw_clear(4, 14, 59, 18);   /* Bass bar */
    oled_hw_clear(4, 35, 59, 39);   /* Treble bar */
    oled_hw_clear(2, 48, 61, 92);   /* Waveform area */
}

static void oled_init(void)
{
    Xil_Out32(OLED_GPIO_BASEADDR + GPIO_CH1_TRI, 0x0000U);

    oled_ctrl_state = OLED_PIN_RES | OLED_PIN_PMODEN;
    oled_write_pins();
    oled_spi_init();
    usleep(20000);

    oled_ctrl_state &= ~OLED_PIN_RES;
    oled_write_pins();
    usleep(10000);                  /* 10 ms reset pulse for reliable warm relaunches */
    oled_ctrl_state |= OLED_PIN_RES;
    oled_write_pins();
    usleep(10000);

    static const uint8_t init_cmds[] = {
        0xFDU, 0x12U,
        0xAEU,
        0xA0U, 0x72U,
        0xA1U, 0x00U,
        0xA2U, 0x00U,
        0xA4U,
        0xA8U, 0x3FU,
        0xADU, 0x8EU,
        0xB0U, 0x0BU,
        0xB1U, 0x31U,
        0xB3U, 0xF0U,
        0x8AU, 0x64U,
        0x8BU, 0x78U,
        0x8CU, 0x64U,
        0xBBU, 0x3AU,
        0xBEU, 0x3EU,
        0x87U, 0x06U,
        0x81U, 0x91U,
        0x82U, 0x50U,
        0x83U, 0x7DU,
        0x2EU,
        0x26U, 0x01U,                    /* Enable rectangle fill mode */
        0x25U, 0x00U, 0x00U, 0x5FU, 0x3FU
    };
    oled_spi_send(init_cmds, sizeof(init_cmds), 0);
    usleep(2000);

    oled_ctrl_state |= OLED_PIN_VCCEN;
    oled_write_pins();
    usleep(25000);

    uint8_t cmd = 0xAFU;
    oled_spi_send(&cmd, 1, 0);
    usleep(100000);

    /* Draw static UI once using conservative delays to avoid startup artifacts */
    oled_hw_clear(0, 0, 63, 95);
    usleep(2000);

    oled_draw_glyph(2,  3, FONT_B, COLOR_CYAN);
    oled_draw_glyph(8,  3, FONT_A, COLOR_CYAN);
    oled_draw_glyph(14, 3, FONT_S, COLOR_CYAN);
    oled_draw_glyph(20, 3, FONT_S, COLOR_CYAN);
    oled_hw_line(2, 12, 61, 12, COLOR_GRAY);
    oled_hw_line(2, 20, 61, 20, COLOR_GRAY);
    oled_hw_line(2, 12, 2,  20, COLOR_GRAY);
    oled_hw_line(61, 12, 61, 20, COLOR_GRAY);

    oled_draw_glyph(2,  24, FONT_T, COLOR_ORANGE);
    oled_draw_glyph(8,  24, FONT_R, COLOR_ORANGE);
    oled_draw_glyph(14, 24, FONT_E, COLOR_ORANGE);
    oled_draw_glyph(20, 24, FONT_B, COLOR_ORANGE);
    oled_hw_line(2, 33, 61, 33, COLOR_GRAY);
    oled_hw_line(2, 41, 61, 41, COLOR_GRAY);
    oled_hw_line(2, 33, 2,  41, COLOR_GRAY);
    oled_hw_line(61, 33, 61, 41, COLOR_GRAY);

    oled_hw_line(2, 45, 61, 45, COLOR_GRAY);
}

/* Fast integer square root (no HW mul/div or libm needed) */
static uint32_t isqrt32(uint32_t n)
{
    uint32_t res = 0U;
    uint32_t bit = 1U << 30;
    while (bit > n) {
        bit >>= 2;
    }
    while (bit != 0U) {
        if (n >= res + bit) {
            n -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

/* Smooth square-root scaling: zero jump right above noise floor */
static int scale_to_px(uint32_t val, uint32_t floor_val, uint32_t max_val, int max_px)
{
    if (val <= floor_val) {
        return 0;
    }
    if (val >= max_val) {
        return max_px;
    }
    uint32_t s_num = isqrt32((val - floor_val) << 8);
    uint32_t s_den = isqrt32((max_val - floor_val) << 8);
    if (s_den == 0U) {
        return 0;
    }
    int px = (int)((s_num * (uint32_t)max_px) / s_den);
    return (px > max_px) ? max_px : px;
}

static int value_to_steps(uint32_t val, const uint32_t *thresholds, int count)
{
    int steps = 0;
    for (int i = 0; i < count; i++) {
        if (val > thresholds[i]) {
            steps = i + 1;
        } else {
            break;
        }
    }
    return steps;
}

/* Smooth LED bar: instant 0->1 attack, sweeps up 1 LED/LED_RISE_FRAMES,
 * cascades down 1 LED/LED_FALL_FRAMES so brief claps read clearly. */
static uint16_t update_led_bar(LedBarState *st, int target)
{
    if (target > st->peak) {
        st->peak = target;
    }

    if (st->disp < st->peak) {
        st->fall_timer = 0;
        if (st->disp == 0) {
            st->disp = 1;
            st->rise_timer = 0;
        } else if (++st->rise_timer >= (int)LED_RISE_FRAMES) {
            st->rise_timer = 0;
            st->disp++;
        }
    } else {
        st->rise_timer = 0;
        st->peak = target;
        if (target >= st->disp) {
            st->fall_timer = 0;
        } else if (st->disp > 0) {
            if (++st->fall_timer >= (int)LED_FALL_FRAMES) {
                st->fall_timer = 0;
                st->disp--;
            }
        }
    }

    return (st->disp <= 0) ? 0U : (uint16_t)((1U << st->disp) - 1U);
}

int main(void)
{
    /* Turn off active-low 7-segment display (AXI_GPIO_1) */
    seven_seg_off();

    /* Configure AXI_GPIO_0: Ch1 = Switches (input), Ch2 = LEDs (output) */
    Xil_Out32(LED_GPIO_BASEADDR + GPIO_CH1_TRI, 0xFFFFU);
    Xil_Out32(LED_GPIO_BASEADDR + GPIO_CH2_TRI, 0x0000U);

    /* Quick 150 ms startup flash to confirm LEDs are wired on AXI_GPIO_0 */
    Xil_Out32(LED_GPIO_BASEADDR + GPIO_CH2_DATA, 0xFFFFU);
    usleep(150000);
    Xil_Out32(LED_GPIO_BASEADDR + GPIO_CH2_DATA, 0x0000U);

    xil_printf("\r\n=== Nexys A7-100T Audio Visualizer ===\r\n");
    xil_printf("SW0=LED | SW1=OLED (both ON = LED+OLED)\r\n");
    oled_init();

    Xil_Out32(FIR_BASEADDR + REG_CTRL_OFFSET, 0x06U);
    Xil_Out32(FIR_BASEADDR + REG_CTRL_OFFSET, 0x02U);

    LedBarState bass_bar   = {0};
    LedBarState treble_bar = {0};

    uint8_t  wave_amp[30] = {0};
    uint16_t wave_col[30] = {0};
    int bass_px_hold   = 0, bass_peak_tick   = 0, bass_tick_timer   = 0, bass_tick_div   = 0;
    int treble_px_hold = 0, treble_peak_tick = 0, treble_tick_timer = 0, treble_tick_div = 0;

    int prev_bass_px = -1, prev_bass_tick = -1;
    int prev_treble_px = -1, prev_treble_tick = -1;
    int prev_wave_all_zero = 0;
    uint32_t wave_div = WAVE_SHIFT_DIV - 1U;
    uint32_t uart_div = 0U;
    int prev_oled_on  = 1;

    while (1) {
        usleep(LOOP_DELAY_US);

        /* Read mode switches from AXI_GPIO_0 Ch1 */
        uint32_t sw = Xil_In32(LED_GPIO_BASEADDR + GPIO_CH1_DATA) & 0xFFFFU;
        int led_on  = (sw & SW_LED_MODE)  != 0U;
        int oled_on = (sw & SW_OLED_MODE) != 0U;

        uint32_t peaks       = Xil_In32(FIR_BASEADDR + REG_PEAKS_OFFSET);
        uint32_t bass_peak   = peaks & 0xFFFFU;
        uint32_t treble_peak = peaks >> 16;

        Xil_Out32(FIR_BASEADDR + REG_CTRL_OFFSET, 0x06U);
        Xil_Out32(FIR_BASEADDR + REG_CTRL_OFFSET, 0x02U);

        /* 1. Drive on-board LEDs if SW0=1 (LD0..7 = Bass, LD8..15 = Treble) */
        if (led_on) {
            int bass_target   = value_to_steps(bass_peak,   BASS_THRESH_8,   8);
            int treble_target = value_to_steps(treble_peak, TREBLE_THRESH_8, 8);
            uint16_t b_mask   = update_led_bar(&bass_bar,   bass_target);
            uint16_t t_mask   = update_led_bar(&treble_bar, treble_target);
            Xil_Out32(LED_GPIO_BASEADDR + GPIO_CH2_DATA, (uint32_t)((t_mask << 8) | b_mask));
        } else {
            memset(&bass_bar,   0, sizeof(bass_bar));
            memset(&treble_bar, 0, sizeof(treble_bar));
            Xil_Out32(LED_GPIO_BASEADDR + GPIO_CH2_DATA, 0x0000U);
        }

        /* 2. Drive OLED visualizer if SW1=1 */
        if (oled_on) {
            int b_target = scale_to_px(bass_peak,   BASS_FLOOR,   BASS_MAX,   56);
            int t_target = scale_to_px(treble_peak, TREBLE_FLOOR, TREBLE_MAX, 56);

            /* 1 px/frame fall matches previous speed at ~2x higher refresh rate */
            bass_px_hold   = (b_target > bass_px_hold)   ? b_target : ((bass_px_hold > 0)   ? bass_px_hold - 1   : 0);
            treble_px_hold = (t_target > treble_px_hold) ? t_target : ((treble_px_hold > 0) ? treble_px_hold - 1 : 0);

            if (b_target >= bass_peak_tick) {
                bass_peak_tick  = b_target;
                bass_tick_timer = PEAK_TICK_HOLD_FRAMES;
                bass_tick_div   = 0;
            } else if (bass_tick_timer > 0) {
                bass_tick_timer--;
            } else if (bass_peak_tick > 0 && ++bass_tick_div >= PEAK_TICK_FALL_DIV) {
                bass_tick_div = 0;
                bass_peak_tick--;
            }

            if (t_target >= treble_peak_tick) {
                treble_peak_tick  = t_target;
                treble_tick_timer = PEAK_TICK_HOLD_FRAMES;
                treble_tick_div   = 0;
            } else if (treble_tick_timer > 0) {
                treble_tick_timer--;
            } else if (treble_peak_tick > 0 && ++treble_tick_div >= PEAK_TICK_FALL_DIV) {
                treble_tick_div = 0;
                treble_peak_tick--;
            }

            /* Update Bass bar only when height or peak tick changed */
            if (bass_px_hold != prev_bass_px || bass_peak_tick != prev_bass_tick) {
                oled_hw_clear_ex(4, 14, 59, 18, BAR_CLEAR_US);
                if (bass_px_hold > 0) {
                    oled_hw_rect_ex(4, 14, 3 + bass_px_hold, 18,
                                    (bass_px_hold > 42) ? COLOR_YELLOW : COLOR_CYAN, 50U);
                }
                if (bass_peak_tick > 1) {
                    oled_hw_line(3 + bass_peak_tick, 14, 3 + bass_peak_tick, 18, COLOR_WHITE);
                }
                prev_bass_px   = bass_px_hold;
                prev_bass_tick = bass_peak_tick;
            }

            /* Update Treble bar only when height or peak tick changed */
            if (treble_px_hold != prev_treble_px || treble_peak_tick != prev_treble_tick) {
                oled_hw_clear_ex(4, 35, 59, 39, BAR_CLEAR_US);
                if (treble_px_hold > 0) {
                    oled_hw_rect_ex(4, 35, 3 + treble_px_hold, 39,
                                    (treble_px_hold > 42) ? COLOR_RED : COLOR_ORANGE, 50U);
                }
                if (treble_peak_tick > 1) {
                    oled_hw_line(3 + treble_peak_tick, 35, 3 + treble_peak_tick, 39, COLOR_WHITE);
                }
                prev_treble_px   = treble_px_hold;
                prev_treble_tick = treble_peak_tick;
            }

            /* Shift & draw dual-band waveform (vx = 2..61, vy = 48..92, center = 70) */
            if (++wave_div >= WAVE_SHIFT_DIV) {
                wave_div = 0U;

                memmove(&wave_amp[0], &wave_amp[1], 29);
                memmove(&wave_col[0], &wave_col[1], 29 * sizeof(uint16_t));

                int b_amp = scale_to_px(bass_peak,   BASS_FLOOR,   BASS_MAX,   22);
                int t_amp = scale_to_px(treble_peak, TREBLE_FLOOR, TREBLE_MAX, 22);
                if (b_amp >= t_amp) {
                    wave_amp[29] = (uint8_t)b_amp;
                    wave_col[29] = (b_amp == 0) ? COLOR_BLUE : ((b_amp > 16) ? COLOR_YELLOW : COLOR_CYAN);
                } else {
                    wave_amp[29] = (uint8_t)t_amp;
                    wave_col[29] = (t_amp > 16) ? COLOR_RED : COLOR_ORANGE;
                }

                int wave_all_zero = 1;
                for (int i = 0; i < 30; i++) {
                    if (wave_amp[i] > 0) {
                        wave_all_zero = 0;
                        break;
                    }
                }

                if (!wave_all_zero) {
                    oled_hw_clear_ex(2, 48, 61, 92, WAVE_CLEAR_US);
                    /* One baseline draw replaces up to 30 individual zero-height rects */
                    oled_hw_line(2, 70, 61, 70, COLOR_BLUE);
                    for (int i = 0; i < 30; i++) {
                        int amp = wave_amp[i];
                        if (amp > 0) {
                            int x0 = 2 + i * 2;
                            oled_hw_rect_ex(x0, 70 - amp, x0 + 1, 70 + amp,
                                            wave_col[i], 20U + (uint32_t)(amp * 2));
                        }
                    }
                    prev_wave_all_zero = 0;
                } else if (!prev_wave_all_zero) {
                    oled_hw_clear_ex(2, 48, 61, 92, WAVE_CLEAR_US);
                    oled_hw_line(2, 70, 61, 70, COLOR_BLUE);
                    prev_wave_all_zero = 1;
                }
            }
        } else {
            if (prev_oled_on) {
                /* Clear OLED dynamic regions once when SW1 is turned off */
                oled_clear_dynamic_areas();
                memset(wave_amp, 0, sizeof(wave_amp));
                memset(wave_col, 0, sizeof(wave_col));
                bass_px_hold = bass_peak_tick = bass_tick_timer = bass_tick_div = 0;
                treble_px_hold = treble_peak_tick = treble_tick_timer = treble_tick_div = 0;
                prev_bass_px = prev_bass_tick = -1;
                prev_treble_px = prev_treble_tick = -1;
                prev_wave_all_zero = 0;
                wave_div = WAVE_SHIFT_DIV - 1U;
            }
            /* Keep LED animation pace consistent when OLED SPI drawing is skipped */
            usleep(LED_ONLY_PAD_US);
        }
        prev_oled_on = oled_on;

        /* 15 bytes max: fits completely in AXI UARTLite's 16-byte TX FIFO */
        if (++uart_div >= UART_PRINT_DIV) {
            uart_div = 0U;
            xil_printf("S:%lx|%4lu|%4lu\r\n",
                       (unsigned long)(sw & 0x3U),
                       (unsigned long)bass_peak,
                       (unsigned long)treble_peak);
        }
    }
}