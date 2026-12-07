#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>

#define MAX_LINE_LEN 25 
#define LED_PIN LED_BUILTIN 

struct Task { 
    const char* taskName; 
    uint32_t taskTime;
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

struct SlotCounter { 
    uint8_t carIgnored; 
    uint8_t carProcessed; 
};

Task MyTask[] = {
    {"SensorTask", 0, 3, 2048, 0, NULL},
    {"GateTask", 0, 2, 2048, 0, NULL}, 
    {"MonitorTask", 2000, 1, 2048, 0, NULL}
}; 

SemaphoreHandle_t slotFree = NULL; 
SemaphoreHandle_t carReady = NULL; 
SemaphoreHandle_t checkMailbox = NULL; 

SlotCounter GlobalCounter {0, 0}; 

static int numberCar = 0;

static char monBuffer[MAX_LINE_LEN]; 
static int monIdx = 0; 

static void Task_Sensor(void *pv){ 

    for(;;){ 
        while(Serial.available()) { 
            char monTemp = (char)Serial.read(); 

            if(monTemp == '\r') continue; 
            if(monTemp == '\n') { 
                monBuffer[monIdx] = '\0'; 
                if(strncmp(monBuffer, "CAR", 3) == 0) { 
                    if(xSemaphoreTake(slotFree, pdMS_TO_TICKS(50))){ 
                        numberCar += 1;
                        if(xSemaphoreGive(carReady)) { 
                            Serial.printf("Sensor : Kendaraan #%d terdeteksi.\n", numberCar); 
                        }
                        else { 
                            Serial.printf("Sensor : Kendaraan #%d terdeteksi. Menunggu giliran!\n", numberCar); 
                        }
                    }
                    else { 
                        if(xSemaphoreTake(checkMailbox, pdMS_TO_TICKS(50))) { 
                            GlobalCounter.carIgnored++; 
                            xSemaphoreGive(checkMailbox); 
                            Serial.printf("Sensor : Kendaraan diabaikan, Mailbox masih terisi.\nIgnore : %d", GlobalCounter.carIgnored);
                        }
                    }
                }
            monIdx = 0; 
            }   
            else { 
                if(monIdx < MAX_LINE_LEN - 1) {
                    monBuffer[monIdx++] = monTemp; 
                } 
                else { 
                    monIdx = 0;
                }                 
            }
        }
    }
}


static void Task_Gate(void *pv){ 
    int cartoProcess = 0; 
    for(;;){ 
        if(xSemaphoreTake(carReady, portMAX_DELAY)){ 
            cartoProcess = numberCar; 
            xSemaphoreGive(slotFree); 

            Serial.printf("Gate : Membuka untuk kendaraan #%d\n", cartoProcess); 
            digitalWrite(LED_PIN, HIGH); 
            vTaskDelay(pdMS_TO_TICKS(3000)); 

            Serial.println("Gate: menutup"); 
            digitalWrite(LED_PIN, LOW); 
            if(xSemaphoreTake(checkMailbox, pdMS_TO_TICKS(50))){ 
                GlobalCounter.carProcessed++;
                xSemaphoreGive(checkMailbox);
            }
        }
    }
}

static void Task_Monitor(void *pv){
    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[2].taskTime; 
    int localProcessed = 0, localIgnored = 0; 
    for(;;){ 
        if(xSemaphoreTake(checkMailbox, pdMS_TO_TICKS(50))){ 
            localIgnored = GlobalCounter.carIgnored; 
            localProcessed = GlobalCounter.carProcessed; 
            xSemaphoreGive(checkMailbox); 
            Serial.printf("Monitor, Processed : %d, ignored : %d\n", localProcessed, localIgnored);
        }
    vTaskDelayUntil(&xLastWakeTIme, pdMS_TO_TICKS(periodTime)); 
    }
}

TaskFunction_t nameTask[] = {Task_Sensor, Task_Gate, Task_Monitor};

void setup(){
    Serial.begin(115200); 
    pinMode(LED_PIN, OUTPUT);
    
    bool initFailed = false;

    slotFree = xSemaphoreCreateBinary();
    xSemaphoreGive(slotFree); //isi dulu 1 token biar bisa di take. 
    carReady = xSemaphoreCreateBinary(); 
    checkMailbox = xSemaphoreCreateMutex(); 

    if(slotFree == NULL || carReady == NULL || checkMailbox == NULL) { 
        initFailed = true;
    } 
    else {
        for(int i = 0; i < 3; i++) { 
            if(xTaskCreatePinnedToCore(
                nameTask[i], 
                MyTask[i].taskName, 
                MyTask[i].taskStack, 
                nullptr,
                MyTask[i].priorityTask, 
                &MyTask[i].taskHandle, 
                MyTask[i].coreId
                ) != pdPASS) {
                initFailed = true;
                break;
            }
        }
    }
    
    // Mekanisme rollback pembersihan resource saat inisialisasi gagal parsial
    if(initFailed) {
        Serial.println("ERR: Startup gagal sebagian, melakukan rollback resource...");
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) {
            if(MyTask[i].taskHandle != NULL) { 
                    vTaskDelete(MyTask[i].taskHandle);
                    MyTask[i].taskHandle = NULL;           
            }
        }

        if(slotFree != NULL) {
            vSemaphoreDelete(slotFree);
            slotFree = NULL;
        }
        if(carReady != NULL) {
            vSemaphoreDelete(carReady);
            carReady = NULL;
        }
        if(checkMailbox != NULL) {
            vSemaphoreDelete(checkMailbox);
            checkMailbox = NULL;
        }
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
