#pragma once
#include "FreeRTOS.h"
void xTaskNotifyGive(TaskHandle_t);
uint32_t ulTaskNotifyTake(int clear, TickType_t ticks);
int xTaskCreatePinnedToCore(void (*)(void *), const char *, uint32_t, void *, int, TaskHandle_t *task, int);
inline void taskYIELD() {}
