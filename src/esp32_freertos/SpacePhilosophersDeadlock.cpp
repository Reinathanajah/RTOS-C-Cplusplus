#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

//PERCOBAAN DEMO DEADLOCK.

#define OP_TOTAL 3
#define CONSOLE_PER_TASK 2

static bool startGate = false; 
static bool firstConsoleHeld = false; 
static bool trySecondConsole = false; 

SemaphoreHandle_t TELEMETRY = NULL; 
SemaphoreHandle_t DIAGNOSTIC = NULL; 
SemaphoreHandle_t COMMAND = NULL;

QueueHandle_t firstcompletionQueue = NULL; 
QueueHandle_t secondcompletionQueue = NULL; 

int GlobalStats[OP_TOTAL][CONSOLE_PER_TASK] = {}; 
int GlobalIndex[OP_TOTAL] ={};


struct IndividualWatch{
  int idOp; 
  bool consoleTask[CONSOLE_PER_TASK];
};

struct Task { 
    const char* taskName; 
    uint32_t taskTime; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"NavigationOp", 0, 1, 4096, 0, NULL}, //flat loop
    {"CommunicationOp", 0, 1, 4096, 0, NULL}, 
    {"LifeSupportOp", 0, 1, 4096, 0, NULL},
    {"SupervisorTask", 0, 2, 4096, 0, NULL}
};



static void SpacePiloshopher(int myId, IndividualWatch *locInd, bool *First, bool *Second, SemaphoreHandle_t myFirst, SemaphoreHandle_t mySecond, bool *firstTrySecond){

  locInd->idOp = myId; 
  if(startGate && !(*First)){
    if(xSemaphoreTake(myFirst, pdMS_TO_TICKS(100))){
        Serial.printf("%s Op: memegang %s. Menunggu Selanjutnya.\n", (locInd->idOp == 1) ? "Nav" : (locInd->idOp == 2) ? "Comm" : "LifeSupport",(locInd->idOp == 1) ? "TELEMETRY" : (locInd->idOp == 2) ? "COMMAND" : "DIAGNOSTIC"); 
        locInd->consoleTask[0] = true; 
        *First = true;

      if(!xQueueSend(firstcompletionQueue, locInd, pdMS_TO_TICKS(100))){
        Serial.printf("Tidak bisa mengirimkan status pekerjaan.\n"); 
      }
    }
  return;
  }
    //fase kedua 
  if((trySecondConsole && !(*Second)) && (trySecondConsole && !(*firstTrySecond))){
    if(xSemaphoreTake(mySecond, pdMS_TO_TICKS(100))){
        Serial.printf("%s Op: memegang %s.Done\n",(locInd->idOp == 1) ? "Nav" : (locInd->idOp == 2) ? "Comm" : "LifeSupport", (locInd->idOp == 1) ? "COMMAND" : (locInd->idOp == 2) ? "DIAGNOSTIC" : "TELEMETRY"); 
        locInd->consoleTask[1] = true; 
        *Second = true; 

      if(!xQueueSend(firstcompletionQueue, locInd, pdMS_TO_TICKS(100))){
        Serial.printf("Tidak bisa mengirimkan status pekerjaan.\n"); 
      }
    }
    else { 
      locInd->consoleTask[1] = false; 
      *firstTrySecond = true; 
      if(!xQueueSend(secondcompletionQueue, locInd, pdMS_TO_TICKS(100))){
        Serial.printf("Tidak bisa mengirimkan status pekerjaan.\n"); 
      }
    }
  return; 
  }
  vTaskDelay(pdMS_TO_TICKS(10));
}


static bool CheckFirstCompletion(){

  bool Complete = true; 

  for(int i = 0; i < OP_TOTAL; i++){
    if(GlobalIndex[i] == 0){
      Complete = false; 
      break;
    }
    for(int j = 0; j < CONSOLE_PER_TASK - 1; j++){
      if(GlobalStats[i][j] == 0){
        Complete = false; 
        break; 
      }
    }
  }

  if(Complete){
    return true; 
  }
  return false; 
}

static bool checkSecondCompletion(){
  int Attempts = 0;

  for(int i = 0; i < OP_TOTAL ; i++){ 
    for(int j = 1; j < CONSOLE_PER_TASK; j++){
        if(GlobalStats[i][j] == 0){
          Attempts++;  
        }
      }
    }
  if(Attempts == 3){
    return false;
  }
  return true;
}

static void Task_Nav(void *pv){ 

  IndividualWatch locInd; 
  bool gotFirst = false; 
  bool gotSecond = false; 
  bool imRetired = false; 

  for(;;){ 
    SpacePiloshopher(1, &locInd, &gotFirst, &gotSecond, TELEMETRY, COMMAND, &imRetired);
  }
}

static void Task_Comm(void *pv){ 

  IndividualWatch locInd; 
  bool gotFirst = false; 
  bool gotSecond = false; 
  bool imRetired = false; 

  for(;;){ 
    SpacePiloshopher(2, &locInd, &gotFirst, &gotSecond, COMMAND, DIAGNOSTIC, &imRetired);
  }
}

static void Task_LifeSup(void *pv){ 

  IndividualWatch locInd; 
  bool gotFirst = false; 
  bool gotSecond = false; 
  bool imRetired = false; 

  for(;;){ 
    SpacePiloshopher(3, &locInd, &gotFirst, &gotSecond, DIAGNOSTIC, TELEMETRY, &imRetired);
  }
}

static void Task_Supervise(void *pv){

  IndividualWatch consLoc; 
  
  int tempFirst = 0; 
  int tempSecond = 0;
  int totalIndex = 0;

  bool firstTrySecond = true; 
  bool deliverMessage = false; 

  for(;;){

    if(!firstConsoleHeld){
      if(xQueueReceive(firstcompletionQueue, &consLoc, portMAX_DELAY)){

        //tutorial mempersulit  hidup.
        for(int i = 0; i < OP_TOTAL ; i++){ 
              if(GlobalIndex[i] == 0){
                if(consLoc.idOp > 0 && tempFirst == 0){
                  GlobalIndex[i]= 1; 
                  tempFirst = consLoc.idOp;
                }
                else if(consLoc.idOp > 0 && tempFirst != 0 && tempSecond == 0){
                  if(consLoc.idOp != tempFirst){
                  GlobalIndex[i] = 1; 
                  tempSecond = consLoc.idOp;
                  }
                }
                else if(consLoc.idOp > 0 && tempFirst != 0 && tempSecond != 0){
                  if(consLoc.idOp != tempFirst && consLoc.idOp != tempSecond){
                  GlobalIndex[i] = 1; 
                  }
                }          
              }
              for(int j = 0; j < CONSOLE_PER_TASK; j++){
                if(consLoc.consoleTask[j] == true){
                  GlobalStats[i][j] = 1; 
                }
              }
            }
          }
          firstConsoleHeld = CheckFirstCompletion(); 
          if(firstConsoleHeld){
            trySecondConsole = true; 
            //tunggu satu detik.
            vTaskDelay(pdMS_TO_TICKS(1000)); 
          }
        }
      if(trySecondConsole && firstConsoleHeld && firstTrySecond){
        if(xQueueReceive(secondcompletionQueue, &consLoc, portMAX_DELAY)){
          
          for(int i = 0; i < OP_TOTAL ; i++){ 
            for(int j = 0; j < CONSOLE_PER_TASK; j++){
                if(consLoc.consoleTask[j] == true && j == 1){
                  GlobalStats[i][j] = 1; 
                }
              }
            }
            firstTrySecond = checkSecondCompletion();
          }   
        }
      else if(trySecondConsole && firstConsoleHeld && !firstTrySecond && !deliverMessage){
          Serial.printf("Semua operator telah mencoba konsol kedua.\nTidak ada misi yang selesai selama observation window.\nCircular Wait telah dibentuk oleh test barier.\nReset Board sebelum menjalankan solusi.\n");
          deliverMessage = true; 
      }
      else { 
        vTaskDelay(portMAX_DELAY); 
      }
    }
  }

TaskFunction_t nameTask[] = {Task_Nav, Task_Comm, Task_LifeSup, Task_Supervise};

void setup(){

    Serial.begin(115200);  
    bool initFailed = false;
    //inisialisasi output. 

    TELEMETRY = xSemaphoreCreateMutex(); 
    COMMAND = xSemaphoreCreateMutex(); 
    DIAGNOSTIC = xSemaphoreCreateMutex(); 

    firstcompletionQueue = xQueueCreate(OP_TOTAL, sizeof(IndividualWatch)); 
    secondcompletionQueue = xQueueCreate(OP_TOTAL, sizeof(IndividualWatch)); 

    if(DIAGNOSTIC == NULL || COMMAND == NULL || TELEMETRY == NULL || firstcompletionQueue == NULL || secondcompletionQueue == NULL){ 
      initFailed = true; 
    }   

    if(!initFailed){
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
    if(initFailed) {
        Serial.println("ERR: Startup gagal sebagian, melakukan rollback resource...");
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) {
            if(MyTask[i].taskHandle != NULL) { 
                    vTaskDelete(MyTask[i].taskHandle);
                    MyTask[i].taskHandle = NULL;           
            }
        }
        if(TELEMETRY != NULL) {
            vSemaphoreDelete(TELEMETRY); 
            TELEMETRY = NULL;
        }
        if(DIAGNOSTIC != NULL) {
            vSemaphoreDelete(DIAGNOSTIC); 
            DIAGNOSTIC = NULL;
        }
        if(COMMAND != NULL) {
            vSemaphoreDelete(COMMAND); 
            COMMAND = NULL;
        }
        if(firstcompletionQueue != NULL){
          vQueueDelete(firstcompletionQueue); 
          firstcompletionQueue = NULL; 
        }
        if(secondcompletionQueue != NULL){
          vQueueDelete(secondcompletionQueue); 
          secondcompletionQueue = NULL; 
        }
        return;
    }

    startGate = true; 
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
