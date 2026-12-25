// Just enough FreeRTOS and I2S to run voice.cpp on a PC. The audio task is a thread kept in
// step with the simulated clock; what reaches the DAC is saved as SIM_WAV.
#pragma once
#include <stdint.h>
#include <stddef.h>
#define ESP_OK 0
#define pdTRUE 1
#define pdPASS 1
#define portMAX_DELAY 0xFFFFFFFFu
#define pdMS_TO_TICKS(x) (x)
struct SimQueue;
typedef SimQueue *QueueHandle_t;
QueueHandle_t xQueueCreate(int n, size_t size);
int xQueueSend(QueueHandle_t, const void *, uint32_t);
int xQueueReceive(QueueHandle_t, void *, uint32_t);
void xQueueReset(QueueHandle_t);
int xTaskCreatePinnedToCore(void (*f)(void *), const char *, int, void *, int, void *, int);
typedef int i2s_port_t;
enum i2s_mode_t { I2S_MODE_MASTER = 1, I2S_MODE_TX = 4, I2S_MODE_DAC_BUILT_IN = 16 };
enum { I2S_NUM_0, I2S_BITS_PER_SAMPLE_16BIT = 16, I2S_CHANNEL_FMT_RIGHT_LEFT = 0, I2S_COMM_FORMAT_STAND_MSB = 2,
       ESP_INTR_FLAG_LEVEL1 = 2, I2S_DAC_CHANNEL_LEFT_EN = 2, DAC_CHANNEL_1 = 1, GPIO_NUM_25 = 25, GPIO_NUM_26 = 26 };
struct i2s_config_t {
  i2s_mode_t mode; uint32_t sample_rate; int bits_per_sample, channel_format, communication_format, intr_alloc_flags,
  dma_buf_count, dma_buf_len; bool tx_desc_auto_clear;
};
int i2s_driver_install(int, const i2s_config_t *, int, void *);
void i2s_driver_uninstall(int);
void i2s_write(int, const void *, size_t bytes, size_t *done, uint32_t);
inline void i2s_set_dac_mode(int) {}
inline void i2s_set_sample_rates(int, uint32_t) {}
inline void dac_output_disable(int) {}
inline void rtc_gpio_deinit(int) {}
inline void esp_register_freertos_idle_hook_for_cpu(bool (*)(), int) {}
inline void esp_deregister_freertos_idle_hook_for_cpu(bool (*)(), int) {}
