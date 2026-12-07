#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <ctype.h>
#include <stdlib.h>
#include <iostream> 
#include <string>

#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

#define DEFAULT_DELAY 20
#define MAX_LINE_LEN 25


// TODO 1: Isi period time sesuai spesifikasi soal
static const uint32_t SERIAL_PERIOD_MS = 175;

int tempOnLed = 5;


enum ledStatus{ 
    NORMAL, 
    WARNING, 
    CRITICAL
}; 

struct ledCS{
    int pin;
    ledStatus statusLED; 
    uint32_t intervalLED;
};

ledCS CSLed = {LED_BUILTIN, NORMAL, 1000};


struct Task { 
    const char* taskName; 
    int taskTime; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t *taskHandle;
}; 

Task CsTask[] { 
    {"LedTask", 0, 1, 2048, 0, NULL},
    {"SerialTask", SERIAL_PERIOD_MS, 2, 2048, 0, NULL}//inisialisasi pakai kurung kurawal. 
    
}; 

static void Task_Serial(void *pv) { 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = (uint32_t)CsTask[1].taskTime;
    char tempInput[MAX_LINE_LEN]; 
    bool overflow = false;//menghindari status overflow terreset. saat peralihan period antar task
    int tempIndex = 0;
    while(true) {
        while(Serial.available()) { 
            char temp = (char)Serial.read();
            
            if(temp =='\r') continue; 
            if(temp =='\n') { 
                if(!overflow) {
                tempInput[tempIndex] = '\0'; 
                    if(strncmp(tempInput, "Temperature:", 12) == 0) {
                        char *digitTemp = tempInput + 12; 
                        try { 
                            tempOnLed = std::stoi(std::string(digitTemp));
                                    if(tempOnLed < -20) { 
                                        tempOnLed = -20;
                                        }
                                    else if(tempOnLed > 50) { 
                                        tempOnLed = 50;
                                        }
                        }
                        catch (const std::invalid_argument& e) { 
                        }
                        catch (const std::out_of_range& e) { 
                            //goto itu redundan, catch akan langsung keluar dari alur program if. 
                        }
                    }
                }
                //kalau udah sampai \n
                overflow = false; 
                tempIndex = 0;  
                tempInput[0] = '\0';
            }
            else if(temp != '\r') {
                if(tempIndex < MAX_LINE_LEN - 1) tempInput[tempIndex++] = temp;
                else overflow = true;
            }
        }
    vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
    }
}

static void Task_Led(void *pv) { 
    
    ledCS *led = &CSLed;
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = 0;

    pinMode(led->pin, OUTPUT);
    
    while (true) { 
        
        if(tempOnLed <= 5) { 
            led->statusLED = NORMAL; 
            led->intervalLED = 1000; 
            periodTime = led->intervalLED;
        }
        else if(tempOnLed > 5 && tempOnLed < 15) { 
            led->statusLED = WARNING; 
            led->intervalLED = 500; 
            periodTime = led->intervalLED;
        }
        else if(tempOnLed >= 15) { 
            led->statusLED = CRITICAL; 
            led->intervalLED = 200; 
            periodTime = led->intervalLED;
        }

        if (led->intervalLED < 100) led->intervalLED = 100;
        bool lastState = digitalRead(led->pin);
        //lastState dipanggil di dalam loop, agar terus diperbaharui. 
        if(lastState) {
            digitalWrite(led->pin, LOW); 
        }
        else { 
            digitalWrite(led->pin, HIGH);
            //lebih aman pakai nilai LOW dan HIGH yang pasti untuk menghindari kekeliruan logika. 
        } 
        Serial.printf("[%s] Temperature=%d C | LED interval=%d ms\n",led->statusLED == NORMAL ? "NORMAL" : (led->statusLED == WARNING) ? "WARNING" : "CRITICAL", tempOnLed, led->intervalLED);
            //enum itu cetak integer
    vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
    }
}

//forward Declaration yang relevan. 
static TaskFunction_t nameTask[] {Task_Led, Task_Serial}; 

void setup() { 
    Serial.begin(115200); 
    BaseType_t coreId = xPortGetCoreID(); 
    int jumlahTask = (sizeof(CsTask) / sizeof(CsTask[0]));

    for(int i = 0; i < jumlahTask; i++ ) {

        xTaskCreatePinnedToCore(nameTask[i], CsTask[i].taskName , CsTask[i].taskStack, nullptr , CsTask[i].priorityTask, CsTask[i].taskHandle, CsTask[i].coreId);
        //tidak akan menghasilkan pembacaan liar, karena pembacaan i + 1 ada di operasi fungsi, bukan out of bound dari for. 
    }
}

void loop() { 
    vTaskDelay(pdMS_TO_TICKS(DEFAULT_DELAY)); 
}
