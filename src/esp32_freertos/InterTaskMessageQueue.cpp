#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <ctype.h>
#include <limits.h> 

#define MAX_LINE_LEN 128
QueueHandle_t inNotice = NULL; 

static constexpr int digitNPM = 5; 

struct messageInput{ 
    char pesan[MAX_LINE_LEN]; //kalo pake const , fungsi messageInput constructor akan ilang karena tidak ada nilai default. 
    bool ada_angka; 
}; 

//guard untuk copyable Queue. 
//sebenarnya di soal pakai String, tetapi ini pake const char agar meminimalisir alokasi memori dinamis. 
static_assert(std::is_trivially_copyable<messageInput>::value, "Gak Copyable.");

messageInput GlobalInput{' ', false}; 

struct Task { 
    const char* taskName; 
    uint32_t taskTime; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"InputTask", 150, 2, 2048, 0, NULL}, //flat loop
    {"ReceiverTask", 0, 1, 2048, 0, NULL},
};

static void cekInput(String *s, messageInput *localStruct, bool *isReally){ 
    
    localStruct->ada_angka = false; //reset; 
    int inputLength = s->length();
    
    if(inputLength == 0){ 
        *isReally = false; 
        Serial.printf("Tidak ada input yang berarti.\n"); 
        return; 
    }

    if(inputLength >= MAX_LINE_LEN){ 
        //string butuh nullterminator.
        *isReally = false; 
        Serial.printf("Input melebihi ukuran Buffer.\n"); 
        return; 
    }

    const char *Pesan = s->c_str(); 

    for(int i = 0; i < inputLength; i++){ 

        if(isdigit((unsigned char)Pesan[i])){ 
            //unsigned biar selalu positif. 

            //kalo ngurangin pake - '0', maka bisa saja, tapi gausa pake isdigit, tapi pengecekan lewat nilai ASCII (konvensional).
            localStruct->ada_angka = true; 
            break;
        }
    }
    *isReally = true; 
    strcpy(localStruct->pesan, Pesan);  //baca data dari pesan input untuk ke struct.
}

static void Task_Input(void *pv){ 
    TickType_t xLastWaketime = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[0].taskTime; 
    messageInput localInput{' ', false}; 

    bool isReallyaMessage = false; 
    int msgSpammer = 0; 
    for(;;){ 
        if(msgSpammer < 1){ 
            Serial.printf("Masukkan pesan: "); 
            msgSpammer++;
        }
        while(Serial.available()){ 
            String line = Serial.readStringUntil('\n'); 
            if(line == "\n" || line == "") {
                msgSpammer = 0;
                continue;
            } 

            line.trim(); 
            cekInput(&line, &localInput, &isReallyaMessage); 
            
            msgSpammer = 0;

        }

        if(isReallyaMessage){
            if(!xQueueSendToBack(inNotice, &localInput, pdMS_TO_TICKS(100))){ 
                //ini bukan drop newest, data yang akan di print di serial adalah yang baru. 
                messageInput dumpedMessage; 
                if(xQueueReceive(inNotice, &dumpedMessage, 0)){//nonblocking.   
                    if(!xQueueSendToBack(inNotice, &localInput, pdMS_TO_TICKS(100))){ 
                        //coba lagi. 
                        Serial.println("Antrian penuh.\n"); 
                    }
                }
            }
        }
    isReallyaMessage = false;  //reset 
    vTaskDelayUntil(&xLastWaketime, pdMS_TO_TICKS(periodTime)); 
    }
}

static void Task_Receiver(void *pv){
    messageInput localInput{' ', false}; 
    for(;;){ 
        if(xQueueReceive(inNotice, &localInput, portMAX_DELAY)){ 
            TickType_t xNow = xTaskGetTickCount(); 
            String adaAngka = localInput.ada_angka ? "True" : "False"; 

            Serial.printf("[%lu]ReceiverTask menerima data:\n-> Pesan : %s\n-> Ada Angka = %s\n Alamat Pointer Global Struct : %p\nAlamat Pointer Local Struct : %p\n", xNow, localInput.pesan, adaAngka, (void *)&GlobalInput, (void *)&localInput);  
            //%s akan menunjuk ke pointer memori defaultnya, dan 
            //kalo %c butuh nilai langsung, bukan alamat. 
            //char[] sudah merupakan array, yang akan meluruh menjadi pointer ke karakter pertama. 
        }
    }   
}

TaskFunction_t nameTask[] = {Task_Input, Task_Receiver};

void setup(){

    Serial.begin(115200);  
    bool initFailed = false;

    inNotice = xQueueCreate(digitNPM, sizeof(messageInput)); 

    if(inNotice == NULL) { 
        initFailed = true;
    } 

    else {
     Serial.printf("Init: Queue dibuat dengan kapasitas : %d item\n", digitNPM); 

        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) { 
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
    //tambahan hehe
    if(initFailed) {
        Serial.println("ERR: Startup gagal sebagian, melakukan rollback resource...");
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) {
            if(MyTask[i].taskHandle != NULL) { 
                    vTaskDelete(MyTask[i].taskHandle);
                    MyTask[i].taskHandle = NULL;           
            }
        }

        if(inNotice != NULL) {
            vQueueDelete(inNotice);
            inNotice = NULL;
        }
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
