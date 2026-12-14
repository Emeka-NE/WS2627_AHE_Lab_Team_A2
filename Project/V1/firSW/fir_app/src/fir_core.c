#include <stdio.h>
#include <stdint.h>
#include "xparameters.h"
#include "xil_io.h"
#include "xil_printf.h"
#include "FreeRTOS.h"
#include "task.h"

#define FIR_BASE_ADDR       XPAR_FIR_AXI_0_BASEADDR

#define REG_CTRL_OFFSET     0x00 // Bit 0: valid_in
#define REG_DATA_IN_OFFSET  0x04 // Bits [15:0]: x_in (signed 16-bit)
#define REG_DATA_OUT_OFFSET 0x08 // Bits [31:0]: sign-extended y_out
#define REG_STATUS_OFFSET   0x0C // Bit 0: valid_out

static inline int16_t fir_process_sample(int16_t sample) {
    // 1. Load 16-bit signed sample (masked to lower 16 bits)
    Xil_Out32(FIR_BASE_ADDR + REG_DATA_IN_OFFSET, (uint32_t)((uint16_t)sample));

    // 2. Pulse valid_in high then low so the filter shifts exactly once
    Xil_Out32(FIR_BASE_ADDR + REG_CTRL_OFFSET, 0x00000001);
    Xil_Out32(FIR_BASE_ADDR + REG_CTRL_OFFSET, 0x00000000);

    // 3. Read sign-extended 32-bit output and cast back to int16_t
    uint32_t raw_out = Xil_In32(FIR_BASE_ADDR + REG_DATA_OUT_OFFSET);
    return (int16_t)(raw_out & 0xFFFF);
}

static void vFirTestTask(void *pvParameters) {
    (void)pvParameters;

    xil_printf("\r\n--- FreeRTOS FIR Filter Hardware Test ---\r\n");
    xil_printf("FIR Base Address: 0x%08X\r\n", FIR_BASE_ADDR);

    // Flush 4-tap delay line with zeros
    for (int i = 0; i < 4; i++) {
        fir_process_sample(0);
    }

    // Test 1: Impulse Response (16000 followed by zeros -> 4000, 4000, 4000, 4000, 0)
    xil_printf("\r\n[Test 1] Impulse Response (In = 16000, then 0s):\r\n");
    int16_t impulse_inputs[6] = {16000, 0, 0, 0, 0, 0};
    for (int i = 0; i < 6; i++) {
        int16_t y = fir_process_sample(impulse_inputs[i]);
        xil_printf("  Sample %d | In: %6d | Out: %6d\r\n", i, impulse_inputs[i], y);
    }

    // Test 2: Step Response (Constant 10000 -> 2500, 5000, 7500, 10000, 10000)
    xil_printf("\r\n[Test 2] Step Response (Constant In = 10000):\r\n");
    for (int i = 0; i < 5; i++) {
        int16_t y = fir_process_sample(10000);
        xil_printf("  Step %d   | In:  10000 | Out: %6d\r\n", i, y);
    }

    // Test 3: Signed Negative Step (Constant -8000 -> settles to -8000)
    xil_printf("\r\n[Test 3] Signed Negative Step (Constant In = -8000):\r\n");
    for (int i = 0; i < 5; i++) {
        int16_t y = fir_process_sample(-8000);
        xil_printf("  Step %d   | In:  -8000 | Out: %6d\r\n", i, y);
    }

    xil_printf("\r\n--- Hardware Verification Complete ---\r\n");

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

int main(void) {
    xTaskCreate(vFirTestTask, "FIR_Test", 1024, NULL, tskIDLE_PRIORITY + 1, NULL);
    vTaskStartScheduler();
    for (;;);
    return 0;
}