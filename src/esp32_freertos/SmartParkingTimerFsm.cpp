#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>

#define LED_INPUT 18
#define LED_OUTPUT_SUCCESS 19 
#define LED_OUTPUT_FAIL 20
#define LED_WARNING 21


TimerHandle_t xParkingTimer = NULL; 
TimerHandle_t xWarningTimer = NULL; 
QueueHandle_t gNotice = NULL; 

struct TimerConf { 
    const char* tName; 
    UBaseType_t tType; 
    uint8_t tId; 
    TimerCallbackFunction_t tFunc; 
}; 

struct GlobalCountPark { 
    uint32_t totExtend; 
    uint32_t totWarning; 
    uint32_t totExpire; 
};

GlobalCountPark countPark {0, 0, 0}; 

struct Task { 
    const char* taskName; 
    uint32_t taskTime; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"ParkingControllerTask", 50, 2, 2048, 0, NULL},
    {"LedTask", 200, 1, 2048, 0, NULL},
}; 

enum NoticeType { NOTICE_WARNING, NOTICE_EXPIRED, NOT_NOTICED_YET};

struct TimerNotice {
    NoticeType type;
    TickType_t callbackTick;
};

enum ParkState { IDLE, PARKING, WARNING }; 

ParkState parkState = IDLE;

static bool successParking = false;
static bool giveupParking = false; 

static void ParkingCallback(TimerHandle_t xTimer) { 
    uint8_t tId = (uintptr_t)pvTimerGetTimerID(xTimer);
    TimerNotice localNotice; 
    localNotice = {NOTICE_EXPIRED, xTaskGetTickCount()};

    xQueueOverwrite(gNotice, &localNotice); 
}

static void WarningCallback(TimerHandle_t xTimer) { 
    uint8_t tId = (uintptr_t)pvTimerGetTimerID(xTimer);
    TimerNotice localNotice; 
    localNotice = {NOTICE_WARNING, xTaskGetTickCount()};

    xQueueOverwrite(gNotice, &localNotice); 
}

//inget prinsip forward declaration 
TimerConf MyTimer[]{ 
    {"ParkingTimer", pdFALSE, 1, ParkingCallback}, 
    {"WarningTimer", pdFALSE, 2, WarningCallback} //one shote timer semua. 
};

static void finishAll(bool *successParking, bool *giveupParking, bool *theresParking){ 
    xTimerStop(xParkingTimer, pdMS_TO_TICKS(30));
    xTimerStop(xWarningTimer, pdMS_TO_TICKS(30));  
    digitalWrite(LED_BUILTIN, LOW); 
    *successParking = false; 
    *giveupParking = false; 
    *theresParking = false;
    parkState = IDLE; 
}

static void ParkInput(String *s, uint32_t *parkDur, bool *isitPark, ParkState *myState, bool *successPark, bool *abandonPark, bool *changePer) { 
    
    const char *parkInput = s->c_str(); //daripada baca memori (char *)
    //String* bukan array char* dan disini kita definisikan parkInput dngan tidak ada ukuran pastinya. 

    if(strncmp(parkInput, "PARK:", 5) == 0){ 
        const char *inputArg = parkInput + 5; 
       

        try {
            *parkDur = constrain((std::stoi(std::string(inputArg))),1000, 300000);
             if(*myState == IDLE && *isitPark == false) {
                *isitPark = true; 
             }
             else if(*isitPark == true){
                *changePer = true; 
             }
        }
        catch(std::invalid_argument &e){
            Serial.printf("Input Durasi tidak sesuai.\n");
        }
        catch(std::out_of_range &e){
            Serial.printf("Input Durasi di luar batas.\n");
        }
    }
    
    else if(strncmp(parkInput, "STATUS", 6) == 0) { 
        String stat = (*myState == IDLE && *successPark == true) ? "Parked" : (*myState == IDLE && *successPark != true && *abandonPark != true) ? "Idle" : (*myState == IDLE && *abandonPark == true) ? "Miss parked" : "Parking";   
        TickType_t curTime = xTaskGetTickCount(); 
        TickType_t expTime = xTimerGetExpiryTime(xParkingTimer); 
        float remainingSec = (expTime > curTime) ? (((expTime - curTime) * portTICK_PERIOD_MS) / 1000.0f) : 0; //agar float dapat dikembalikan , tolong dibagi juga dengan float.
        Serial.printf("Status : %s | Remaining : %.2fs | Extensions = %d| Warning = %d | Expire : %d\n", stat.c_str(), remainingSec, countPark.totExtend, countPark.totWarning, countPark.totExpire); 
        //mengapa harus pakai str, karena disini, kita mempass string bukan dengan pointer, melainkan menginisialisasi sendiri di dalam fungsinya. 

    }
    else if(strncmp(parkInput, "CANCEL", 6) == 0) { 
        xTimerStop(xParkingTimer, pdMS_TO_TICKS(50));
        xTimerStop(xWarningTimer, pdMS_TO_TICKS(50));  

        if(*myState != IDLE) { *myState = IDLE; }
        finishAll(successPark, abandonPark, isitPark); 
        Serial.printf("Timer di stop. Sesi parkir berakhir. \n"); 
    }
}

static ParkState periodChange(bool *changePer, uint32_t *parkTime, ParkState *parkState){
    if(*changePer){
        xTimerChangePeriod(xParkingTimer, pdMS_TO_TICKS(*parkTime), pdMS_TO_TICKS(30));
        xTimerReset(xParkingTimer, pdMS_TO_TICKS(30));

        if(*parkTime > 5000){
            xTimerChangePeriod(xWarningTimer, pdMS_TO_TICKS(*parkTime - 5000), pdMS_TO_TICKS(30)); 
            xTimerReset(xParkingTimer, pdMS_TO_TICKS(30));
            xTimerReset(xWarningTimer, pdMS_TO_TICKS(30)); 
            if(*parkState == WARNING){ 
                *parkState = PARKING;  
            }
        }
        else { 
            //apabila pembaruan periode kurang  dari 5 detik maka 
            xTimerStop(xWarningTimer, pdMS_TO_TICKS(30)); 
            *parkState = WARNING; 
        }
        countPark.totExtend++; 
        *changePer = false; 
    }
    return *parkState;
}

static void Task_Parking(void *pv){ 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[0].taskTime; 

    uint32_t parkingTime = 0;  

    bool theresParking = false; 
    bool changePeriod = false; 

    TimerNotice localNotice; 
    localNotice = {NOT_NOTICED_YET, 0};
    //placeholder state daripada .type awlanya dikira adalah sampah memori. 
    for(;;) { 
        
        String line;
        while(Serial.available()) { 
            line = Serial.readStringUntil('\n'); 
            line.trim(); 

            ParkInput(&line, &parkingTime, &theresParking, &parkState, &successParking, &giveupParking, &changePeriod);
            }
        //jangan mask, ini akan mendistrupsi LED Task, karena ini bersifat flat loop, maka 
        //LED hanya perlu melihat ke variabel global saja. 
        //nested  loop redundan karena sebenarnya task mempunyai  waktu period yang bisa  di set. 
        // Baca sensor HANYA saat sesi parkir aktif:
        if(parkState == PARKING || parkState == WARNING){
            if(digitalRead(LED_INPUT) == HIGH){
                xTimerStop(xParkingTimer, pdMS_TO_TICKS(30));
                xTimerStop(xWarningTimer, pdMS_TO_TICKS(30));  
                digitalWrite(LED_BUILTIN, LOW); 

                successParking = true; 
                giveupParking = false; 
                theresParking = false;
                parkState = IDLE; 
                Serial.println("Mobil terdeteksi! Parkir Berhasil.");
            }
        }
        //pastikan tidak mengeksekusi kode  di bawahnya
        switch(parkState){
                case IDLE: 
                if(theresParking){//pemutus sesi pindahkan ke  sini saja daripada  continue  melompati vtaskdelayuntil
                    successParking = false; 
                     giveupParking = false;

                     //untuk clearing flag lama. 
                    xTimerChangePeriod(xParkingTimer, pdMS_TO_TICKS(parkingTime), pdMS_TO_TICKS(30));
                    xTimerStart(xParkingTimer, pdMS_TO_TICKS(30)); 
                    //lebih baik inisialisasi dan mulai timer  dipisah dari fungsi parkInput yang bertugas sebagai parser.
                    if(parkingTime > 5000){
                        //mau itu diatas 5000, mau ngga, tetap ubah dua duanya ya 
                        xTimerChangePeriod(xWarningTimer, pdMS_TO_TICKS(parkingTime - 5000), pdMS_TO_TICKS(30)); 
                        xTimerStart(xWarningTimer, pdMS_TO_TICKS(30)); 
                    }
                    else {
                        xTimerStart(xParkingTimer, pdMS_TO_TICKS(30));
                        
                    }
                    digitalWrite(LED_BUILTIN, HIGH); //penanda sesi parkir  dimulai.  
                    parkState = PARKING;
                }
                break; //jangan lupa break di switch

                case PARKING: 
                parkState = periodChange(&changePeriod, &parkingTime, &parkState); 

                //hati hati dengan loop tautologi
                //Task sudah berjalan periodik, maka jangan pernah membuat while tunggu di dalam case.  
                if(xQueueReceive(gNotice, &localNotice, pdMS_TO_TICKS(0))){
                    //karena timer butuh waktu beberapa detik untuk mengerjakan tugasnya, maka anteran gNotice pasti kosong saat pertama kali dicek 
                    //dan pas banget disini QueueReceivenya non blocking, akibatnya, core CPU dipaksa melakukan tight busy wait 100% tanpa henti
                    //hal ini menyebabkan Callback tidak kebagian jatah.
                    if(localNotice.type == NOTICE_WARNING){
                        parkState = WARNING; 
                        countPark.totWarning++; 
                        Serial.printf("Sisa waktu parkir < 5 detik.\n"); 
                    }
                    else if(localNotice.type == NOTICE_EXPIRED){
                        digitalWrite(LED_BUILTIN, LOW);
                        parkState = IDLE; 
                        giveupParking = true;
                        theresParking = false; 
                        countPark.totExpire++; 
                        Serial.printf("Sesi parkir berakhir.\n"); 
                    }
                }
                break; 

                case WARNING: 
                parkState = periodChange(&changePeriod, &parkingTime, &parkState); 

                if(parkState != WARNING){ 
                    break; 
                }
                if(xQueueReceive(gNotice, &localNotice, pdMS_TO_TICKS(0))){
                    //pembacaan queue pada timer yang sebagian besar kosong harusnya noon blocking saja.
                    if(localNotice.type == NOTICE_EXPIRED){
                            digitalWrite(LED_BUILTIN, LOW);
                            parkState = IDLE; 
                            giveupParking = true;
                            theresParking = false; 
                            countPark.totExpire++; 
                            Serial.printf("Sesi parkir berakhir.\n"); 
                    }
                }
            }
        vTaskDelayUntil(&xLastWakeTime, periodTime);  
        }            
    }
    
        

static void Task_Led(void *pv){ 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[1].taskTime; 

    for(;;) { 
        if(parkState == IDLE && successParking != true && giveupParking != true) { 
            digitalWrite(LED_OUTPUT_FAIL, LOW); 
            digitalWrite(LED_OUTPUT_SUCCESS, LOW);
            digitalWrite(LED_WARNING, LOW); 
        }
        else if (parkState == IDLE && successParking == true && giveupParking != true) { 
            digitalWrite(LED_OUTPUT_SUCCESS, HIGH); 
            digitalWrite(LED_WARNING, LOW); 
        }
        else if (parkState == IDLE && successParking != true && giveupParking == true) { 
            digitalWrite(LED_OUTPUT_FAIL, HIGH); 
            digitalWrite(LED_WARNING, LOW); 
        }
        else if (parkState == PARKING){
            digitalWrite(LED_OUTPUT_SUCCESS, LOW); 
            digitalWrite(LED_OUTPUT_FAIL, LOW); 
            digitalWrite(LED_WARNING, LOW);  //gara gara ada pembalikan dan pengecekan periodChange, maka WARNING harus di low kan untuk verifikasi. 
        }
        else if(parkState == WARNING){
            digitalWrite(LED_WARNING, (digitalRead(LED_WARNING) ? LOW : HIGH));
        }
    vTaskDelayUntil(&xLastWakeTime, periodTime); 
    }
    //karena ini state machine bertingkat, setiap pengecekan HARUS DIBUAT SEJELAS JELAS MUNGKIN. 
    
}

TaskFunction_t nameTask[] = {Task_Parking, Task_Led};

void setup(){
    Serial.begin(115200); 
    pinMode(LED_INPUT, INPUT); 
    pinMode(LED_OUTPUT_SUCCESS, OUTPUT); 
    pinMode(LED_OUTPUT_FAIL, OUTPUT); 
    pinMode(LED_BUILTIN, OUTPUT); 
    pinMode(LED_WARNING, OUTPUT); 

    bool initFailed = false;

    gNotice = xQueueCreate(1, sizeof(TimerNotice)); 

    xParkingTimer = xTimerCreate(MyTimer[0].tName,
                                    1,
                                MyTimer[0].tType, 
                                (void *)MyTimer[0].tId, 
                                MyTimer[0].tFunc);

    xWarningTimer = xTimerCreate(MyTimer[1].tName,
                                    1,
                                MyTimer[1].tType, 
                                (void *)MyTimer[1].tId, 
                                MyTimer[1].tFunc);

    if(xParkingTimer == NULL || xWarningTimer == NULL || gNotice == NULL) { 
        initFailed = true;
    } 
    else {
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) { 
            if(xTaskCreatePinnedToCore(
                nameTask[i], 
                MyTask[i].taskName, 
                MyTask[i].taskStack, 
                nullptr, //integer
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

        if(xWarningTimer != NULL) {
            xTimerDelete(xWarningTimer, pdMS_TO_TICKS(50));
            xWarningTimer= NULL;
        }
        if(xParkingTimer != NULL) {
            xTimerDelete(xParkingTimer, pdMS_TO_TICKS(50));
            xParkingTimer= NULL;
        }
        if(gNotice != NULL) {
            vQueueDelete(gNotice);
            gNotice = NULL;
        }
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
