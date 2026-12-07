#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <ctype.h>
#include <stdlib.h>
#include <iostream> 
#include <string>

TaskHandle_t xLedTaskHandle    = NULL;
TaskHandle_t xSerialTaskHandle = NULL;
TaskHandle_t xTickTaskHandle   = NULL;

#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

#define DEFAULT_DELAY 20 
static const int LED_PIN = LED_BUILTIN;

// TODO 1: Isi period time sesuai spesifikasi soal
static const uint32_t LED_PERIOD_MS    = 1000;
static const uint32_t SERIAL_PERIOD_MS = 500;
static const uint32_t TICK_PERIOD_MS   = 200;

int tempHere = 0;

struct Task { 
    const char* taskName; 
    int taskTime; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t *taskHandle;
}; 

Task CsTask[] { 
    {"LedTask", LED_PERIOD_MS, 1, 2048, 0, &xLedTaskHandle},
    {"SerialTask", SERIAL_PERIOD_MS, 2, 2048, 0, &xSerialTaskHandle},//inisialisasi pakai kurung kurawal. 
    {"TickTask", TICK_PERIOD_MS, 3, 2048, 0, &xTickTaskHandle}
    
}; 

static bool isinteger(const String &s) { 
    
    int sIndex = 0; 
    int sLength = s.length();
    int numTemp = 1;
    String Temp; //If it is initalized without a fixed size, we may put it into unallocated memory. just use append the character.
    if(s.length() == 0) { 
        return false;
    }
    //strcmp membutuhkan string, jadi paling praktis langsung bandingkan aja pake char
    if(s[0] == '-' ) { 
        if(s.length() == 1) { 
            return false;
        }
    numTemp = -1;
    sIndex = 1;
    }
    if(s[0] == '+') { 
        if(s.length() == 1) { 
            return false;
        }
    numTemp = 1;
    sIndex = 1;
    }
    for(int i = sIndex; i < sLength; i++) { 
        if(!isdigit(s[i])) { 
            return false; 
        }  
        else { 
            Temp += s[i]; //there is no need for [0] cause it is a string.
        }    
    }
    numTemp *= Temp.toInt(); //std harus dibarengi dengan std::string juga, ga bisa string doang. 
    tempHere = numTemp; 
    //std::stoi hanya pada batas 32-bit integer saja.
    return true;
}

void vLedTask(void* pv) {

    pinMode(LED_PIN, OUTPUT);
    
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = (uint32_t)CsTask[0].taskTime;

    while (true) {

        bool lastState = digitalRead(LED_PIN);
        //lastState dipanggil di dalam loop, agar terus diperbaharui. 
        if(lastState) {
            digitalWrite(LED_PIN, LOW); 
        }
        else { 
            digitalWrite(LED_PIN, HIGH);
            //lebih aman pakai nilai LOW dan HIGH yang pasti untuk menghindari kekeliruan logika. 
        }   
        Serial.printf(
            "[led] status=%d (t=%lu)\n",
            !lastState ? 1 : 0, //last state awalnya adalah 0 maka jika tidak laststate, baru print 1
            (unsigned long)xTaskGetTickCount()
        );

        // TODO 5:
        // Lakukan delay secara periodik menggunakan
        // vTaskDelayUntil()
    vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
    }
}

static void vSerialTask(void *pv) { 
    String line; 
    Serial.setTimeout(5);

    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = (uint32_t)CsTask[1].taskTime;

    while(true) { 
        while(Serial.available()) { 
            line = Serial.readStringUntil('\n'); // operator || is boolean logical. 
            //use trim to wipe out any white space and \r 
            line.trim();
            //put isinteger while only available 
            //guard error handling 
            if(line.length() > 0) {
                if(isinteger(line)) {
                    Serial.printf("Temperature threshold received : %d C\n", tempHere);
                }

                else { 
                    //in c, printf expect a const char , so we can use .c_str()
                    Serial.printf("Invalid threshold: %s\n", line.c_str());
                }
            }
        }
    vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
    }
}

static void vTickTask(void *pv) { 

    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = (uint32_t)CsTask[2].taskTime;
    uint32_t cycle = 0; 

    while(true) {
        Serial.printf(
            "[tick] cycle=%lu (t=%lu)\n",
            (unsigned long)cycle++,
            (unsigned long)xTaskGetTickCount()
        );
    vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
    }
}

//forward Declaration yang relevan. 
static TaskFunction_t nameTask[] {vLedTask, vSerialTask, vTickTask}; 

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
