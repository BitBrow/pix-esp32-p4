#include <inttypes.h>
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

void app_main(void)
{
    uint32_t sequence = 0;
    TickType_t last_wake = xTaskGetTickCount();

    puts("P4_UART_SMOKE ready");
    for (;;) {
        printf("P4_UART_SMOKE heartbeat=%" PRIu32 "\n", sequence++);
        fflush(stdout);
        xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1000));
    }
}
