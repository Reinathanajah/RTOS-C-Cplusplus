#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"


#define MISSION_TARGET 15 
#define ATTEMPT_LIMIT 100 
#define CONSOLE_WAIT_TICKS 120
#define REPORT_DEADLINE_TICKS 30000
#define OPERATOR_PRIORITY 2
#define OPERATOR_STACK_BYTES 3072

static  constexpr int OP_TOTAL = 3; 
static bool startGate = false; 

enum class ConsoleId : uint8_t {
    TELEMETRY  = 0,  // rank terendah
    COMMAND    = 1,
    DIAGNOSTIC = 2,  // rank tertinggi
    Count //penanda jumlah enum. 
};

SemaphoreHandle_t hierarchySemaphore[(size_t)ConsoleId::Count] = {NULL};
QueueHandle_t reportQueue = NULL; 

struct OperatorContext {
    uint8_t id;
    const char *name;
    ConsoleId consoleA;   // Konsol pertama yang dibutuhkan (logis)
    ConsoleId consoleB;   // Konsol kedua yang dibutuhkan (logis)
};

struct OperatorReport {
    uint8_t id;
    uint16_t missionsCompleted;
    uint16_t attempts;
    uint16_t firstConsoleTimeouts;
    uint16_t secondConsoleTimeouts;
    uint16_t maxConsecutiveFailures;
    TickType_t maxWaitTicks;
    bool targetReached;
};

struct Task { 
    const char* taskName; 
    uint32_t taskId; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"SupervisorTask", 0, 2, 4096, 0, NULL},
    {"NavigationOp", 1, 1, 4096, 0, NULL}, //flat loop
    {"CommunicationOp", 2, 1, 4096, 0, NULL}, 
    {"LifeSupportOp", 3, 1, 4096, 0, NULL},
};

static bool AcquireConsolePair(OperatorReport *localReport, ConsoleId firstRank, ConsoleId secondRank, TickType_t *Elapsed){
  
  //soal sesat. dasar teorinya. 
  if((int)firstRank > (int)secondRank){
    ConsoleId temp = firstRank; 
    firstRank = secondRank;  
    secondRank = temp; 
  }

  if(!xSemaphoreTake(hierarchySemaphore[((size_t)firstRank)], pdMS_TO_TICKS(CONSOLE_WAIT_TICKS))){
    localReport->firstConsoleTimeouts++; 
    return false;
  }

  if(!xSemaphoreTake(hierarchySemaphore[((size_t)secondRank)], pdMS_TO_TICKS(CONSOLE_WAIT_TICKS))){
    xSemaphoreGive(hierarchySemaphore[((size_t)firstRank)]);
    localReport->secondConsoleTimeouts++;
    //kalau pemanggilan kedua gagal, yang ke satu jangan lupa dilepas. INGAT 
    return false; 
  }

  *Elapsed = xTaskGetTickCount() - *Elapsed; 
  
  if(localReport->maxWaitTicks < *Elapsed){
    localReport->maxWaitTicks = *Elapsed; 
  }
  return true; 
}

static void CheckFailures(bool *missionSuc, bool *lastFailure, OperatorReport *localReport, int *tempMaxFail){ 

  if(!(*missionSuc)){
    if(!(*lastFailure) && *tempMaxFail == 0){
          (*tempMaxFail)++; 
          *lastFailure  = true; 
      }
      //pengecekan apralel, bukan sekeunsial.
    else if(*lastFailure && *tempMaxFail >= 1){
          (*tempMaxFail)++;
      }
  }
  else{
      *lastFailure = false;     
      if(*tempMaxFail > localReport->maxConsecutiveFailures){
          localReport->maxConsecutiveFailures = *tempMaxFail; 
      }
      *tempMaxFail = 0; //reset. 
  }
}

static void ReleasePair(ConsoleId firstRank, ConsoleId secondRank){
  
  //soal sesat. dasar teorinya. 
  if((int)firstRank > (int)secondRank){
    ConsoleId temp = firstRank; 
    firstRank = secondRank;  
    secondRank = temp; 
  }

  xSemaphoreGive(hierarchySemaphore[((size_t)secondRank)]);
  xSemaphoreGive(hierarchySemaphore[((size_t)firstRank)]);
}

static void Task_Operator(void *pv){

  int missionCompleted = 0, attemptsMission = 0; 
  int tempMaxFailure = 0;
  bool missionSuccess; 

  bool lastIsFailure = false; 
  OperatorContext locOperator{};
  OperatorReport localReport{}; //selalu isikan dengan data.
  TickType_t Elapsed;

  locOperator.id = (uint8_t)(uintptr_t)(pv); 
  for(;;){
    
    if(startGate){

      locOperator.name = (locOperator.id == 1) ? "Navigator Op" : (locOperator.id == 2) ? "Comm Op" : "LifeSupport Op";
      locOperator.consoleA = (ConsoleId)(locOperator.id - 1); 
      locOperator.consoleB = (ConsoleId)((locOperator.id == 3) ? 0 : locOperator.id); 

      while(missionCompleted != MISSION_TARGET && attemptsMission != ATTEMPT_LIMIT){
        vTaskDelay(pdMS_TO_TICKS(15 + locOperator.id * 5)); 

        attemptsMission++; 
        Elapsed = xTaskGetTickCount(); 
        missionSuccess = AcquireConsolePair(&localReport, locOperator.consoleA, locOperator.consoleB, &Elapsed); 
        CheckFailures(&missionSuccess, &lastIsFailure, &localReport, &tempMaxFailure);

        if(missionSuccess){
          vTaskDelay(pdMS_TO_TICKS(12 + (locOperator.id % 3) * 5)); 
          ReleasePair(locOperator.consoleA, locOperator.consoleB); 
          missionCompleted++; 
        }    
        else{
          //tambahkan backoff  delay apabila gagal.
          vTaskDelay(pdMS_TO_TICKS(100)); 
        }   
      }

      localReport.id = locOperator.id; 
      localReport.attempts = attemptsMission; 
      localReport.missionsCompleted = missionCompleted; 

      if(localReport.missionsCompleted == MISSION_TARGET){
        localReport.targetReached =  true; 
      }

      if(!xQueueSend(reportQueue, &localReport, pdMS_TO_TICKS(REPORT_DEADLINE_TICKS))){
        //harus bisa kekirim, karena kapasitas 3, pokoknya nunggu sampe berhasil.
        Serial.printf("Gak bisa ngirim, gak tau kenapa.\n"); 
      }
      vTaskDelete(nullptr); 
    }
  }
}

static void Task_Report(void *pv){ 
  OperatorReport localReport; 
  int targetReached = 0; 
  int receivedTotal = 0; 
  for(;;){ 
    if(receivedTotal < 3){
      if(xQueueReceive(reportQueue, &localReport, pdMS_TO_TICKS(REPORT_DEADLINE_TICKS))){ 
        if(localReport.targetReached){ 
          targetReached++;
        }
        Serial.printf("Operator : %s\nMission Completed : %d\nAttempts: %d\nFirst Console to. : %d\nSecond Console to. : %d\nMax Consecutive Failures: %d\nMax Wait Ticks: %lu\nOperator Status : %s\n", (localReport.id == 1) ? "Navigator" : (localReport.id == 2) ? "Communication" : "Life Support", localReport.missionsCompleted, localReport.attempts, localReport.firstConsoleTimeouts, localReport.secondConsoleTimeouts, localReport.maxConsecutiveFailures, localReport.maxWaitTicks, (localReport.targetReached) ? "Success" : "Failed");
        receivedTotal++; 
      }
    }
    else{
      if(targetReached != 3){ 
        Serial.printf("Terdapat Operator yang gagal memenuhi tugas.\n"); 
      }
      else{
        Serial.printf("Semua Operator sukses memenuhi tugas.\n"); 
      }
      vTaskDelay(portMAX_DELAY); 
    }
  }
}

TaskFunction_t nameTask[] = {Task_Operator, Task_Report};

void setup(){

    Serial.begin(115200);  
    bool initFailed = false;
    //inisialisasi output. 

    for(int i = 0; i < ((size_t)ConsoleId::Count); i++){  
      hierarchySemaphore[i] = xSemaphoreCreateMutex(); 
      if(hierarchySemaphore[i] == NULL){
          initFailed = true; 
          break;
      } 
    }

    reportQueue = xQueueCreate(OP_TOTAL, sizeof(OperatorReport)); 
    
    if(reportQueue == NULL){ 
      initFailed = true;
    }

    if(!initFailed){
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) { 
            if(i > 0){
              if(xTaskCreatePinnedToCore(
                  nameTask[0], 
                  MyTask[i].taskName, 
                  MyTask[i].taskStack, 
                  (void *)MyTask[i].taskId, //kirim integer gausa  pake &
                  MyTask[i].priorityTask, 
                  &MyTask[i].taskHandle, 
                  MyTask[i].coreId
                  ) != pdPASS) {
                  initFailed = true;
                  break;
              }
            }
            else{
              if(xTaskCreatePinnedToCore(
                  nameTask[1], 
                  MyTask[i].taskName, 
                  MyTask[i].taskStack, 
                  (void *)&MyTask[i].taskId, 
                  MyTask[i].priorityTask, 
                  &MyTask[i].taskHandle, 
                  MyTask[i].coreId
                  ) != pdPASS) {
                  initFailed = true;
                  break;
              }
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
        for(int i = 0; i < ((size_t)ConsoleId::Count); i++){  
            if(hierarchySemaphore[i] != NULL){
                    vSemaphoreDelete(hierarchySemaphore[i]); 
                    hierarchySemaphore[i] = NULL; 
            }
        }
        if(reportQueue != NULL){ 
          vQueueDelete(reportQueue); 
          reportQueue = NULL; 
        }
        return;
    }
    startGate = true; 
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
