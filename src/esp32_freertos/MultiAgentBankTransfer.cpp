#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#define ATTEMPT_LIMIT 100 
#define ACCOUNT_WAIT_TICKS 80 
#define REPORT_DEADLINE_TICKS 30000
#define ACCOUNT_COUNT 4

constexpr uint8_t AGENT_COUNT = 3;  
constexpr int32_t INITIAL_BALANCE = 1000; 
constexpr int32_t TRANSFER_AMOUNT = 10; //nominal transfer.
constexpr int32_t TRANSFER_TARGET = 20; //nominal transfer.

portMUX_TYPE muxGLO = portMUX_INITIALIZER_UNLOCKED; 
static bool startGate = false; 
static bool lastCall = false;
static int AgentCompleted = 0, AgentSuccess = 0;

struct AccountSystem{ 
  int32_t balancesTrans[ACCOUNT_COUNT];
  SemaphoreHandle_t locksTrans[ACCOUNT_COUNT]; //mutex
}; 

struct TransferAgent{ 
  uint8_t idAgent; 
  const char *nameAgent; 
  uint8_t sourceAccount; 
  uint8_t destAccount; 
};

struct AgentReport{
  uint8_t reportId; 
  uint16_t transferCompleted; 
  uint16_t attempsCompleted; 
  uint16_t sourceTimeout; //gagal kunci rekening sumber. 
  uint16_t destTimeout; 
  uint16_t insufficientFunds; //saldo tidak cukup, bussiness logic. 
  uint16_t maxConsecutiveFailures; 
  TickType_t maxWaitTicks;
  bool targetReached;
}; 

TransferAgent agentConfig[AGENT_COUNT]{
  {1, "Alpha", 0, 1},
  {2, "Beta", 1, 2},
  {3, "Gamma", 2, 0}
};

struct Task { 
    const char* taskName; 
    uint32_t taskParam; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"AuditorTask", 5000, 1, 4096, 0, NULL}, 
};

Task AgentTask[] = { 
    {"AgentTaskA", 0, 2, 4096, 0, NULL},
    {"AgentTaskB", 1, 2, 4096, 0, NULL},
    {"AgentTaskC", 2, 2, 4096, 0, NULL}
};

AccountSystem GlobalSystem; 
QueueHandle_t reportQueue = NULL; 

static bool acquireAccountPair(AgentReport *localReport, int lowAccount, int highAccount, TickType_t *Elapsed){
  
  if(!xSemaphoreTake(GlobalSystem.locksTrans[lowAccount], pdMS_TO_TICKS(ACCOUNT_WAIT_TICKS))){
    localReport->sourceTimeout++;
    return false; 
  }
  if(!xSemaphoreTake(GlobalSystem.locksTrans[highAccount], pdMS_TO_TICKS(ACCOUNT_WAIT_TICKS))){
   localReport->destTimeout++; 
   xSemaphoreGive(GlobalSystem.locksTrans[lowAccount]); 
   return false; 
  }

  *Elapsed = xTaskGetTickCount() - *Elapsed; 
  
  if(*Elapsed > localReport->maxWaitTicks){
    localReport->maxWaitTicks = *Elapsed;
  }
  return true;
}

static void ReleasePair(int lowAccount, int highAccount){ 
  xSemaphoreGive(GlobalSystem.locksTrans[highAccount]); 
  xSemaphoreGive(GlobalSystem.locksTrans[lowAccount]); 
}

static void CheckFailure(AgentReport *localReport, bool *lastIsFalse, int *tempMaxFail){
  
  if(!(*lastIsFalse) && *tempMaxFail == 0){
    *lastIsFalse = true; 
    (*tempMaxFail)++;
  }
  else { 
  (*tempMaxFail)++;
  }
}

static void CleanConsecutives(AgentReport *localReport, bool *lastIsFalse, int *tempMaxFail){
  if(*lastIsFalse){
    *lastIsFalse = false; 
    if(*tempMaxFail > localReport->maxConsecutiveFailures){
      localReport->maxConsecutiveFailures = *tempMaxFail; 
    }
    *tempMaxFail = 0; 
  }
}

inline void Final_Audit(int *localBalance){

  portENTER_CRITICAL(&muxGLO); 
  for(int i  = 0; i < ACCOUNT_COUNT; i++){
    localBalance[i] = GlobalSystem.balancesTrans[i];
  }
  portEXIT_CRITICAL(&muxGLO); 
  int runtimeBalance = 0; 
  
  Serial.printf("Audit Final\n");
  for(int i  = 0; i < ACCOUNT_COUNT; i++){
  Serial.printf("Account ke - %d, jumlah saldo : %d\n", i + 1, localBalance[i]);
  runtimeBalance += localBalance[i];
  }
  Serial.printf("Total Saldo: %d\n", runtimeBalance); 
  if(runtimeBalance != 4000){
    Serial.printf("INVARIANT VIOLATION\n"); 
    configASSERT(runtimeBalance);
  }
  else{
    if(AgentSuccess == AGENT_COUNT){
      Serial.printf("Semua agent mencapai target.\n");
    }
    Serial.printf("Semua invariant terjaga.\n");
  }
}

static void Task_Agent(void *pv){

  TransferAgent localAgent = agentConfig[(uint8_t)(uintptr_t)pv];
  AgentReport   localReport{}; 

  int transferCompleted =  0, attemptsCompleted = 0, tempMaxFail = 0;
  int highAccount = localAgent.destAccount; 
  int lowAccount = localAgent.sourceAccount;

  bool lastIsFalse = false;
  TickType_t Elapsed; 

  for(;;){
    if(startGate){
      while(transferCompleted != TRANSFER_TARGET && attemptsCompleted != ATTEMPT_LIMIT){

        bool successTrans = false;

        vTaskDelay(pdMS_TO_TICKS(10 + localAgent.idAgent * 3)); 
        if(lowAccount > highAccount){
          int temp = highAccount;
          highAccount = lowAccount; 
          lowAccount = temp; 
        }
        
        Elapsed = xTaskGetTickCount();
        if(acquireAccountPair(&localReport, lowAccount, highAccount, &Elapsed)){

          CleanConsecutives(&localReport, &lastIsFalse, &tempMaxFail);
          if(GlobalSystem.balancesTrans[localAgent.sourceAccount] >= TRANSFER_AMOUNT){

            GlobalSystem.balancesTrans[localAgent.sourceAccount] -= TRANSFER_AMOUNT;
            GlobalSystem.balancesTrans[localAgent.destAccount] += TRANSFER_AMOUNT;
            ReleasePair(lowAccount, highAccount);
            successTrans = true; 
            transferCompleted++;
          }
          else if(GlobalSystem.balancesTrans[localAgent.sourceAccount] < TRANSFER_AMOUNT){
            vTaskDelay(pdMS_TO_TICKS(10));
            ReleasePair(lowAccount, highAccount);
            localReport.insufficientFunds++;
            attemptsCompleted++; 
            continue;
          }      
        }
        else{ 
          vTaskDelay(pdMS_TO_TICKS(10));
          CheckFailure(&localReport, &lastIsFalse, &tempMaxFail);
        }

        if(successTrans){
          int localInvariant  = 0;//jangan deklarasikan di luar loop, maka akan terus bertambah
          portENTER_CRITICAL(&muxGLO); 
          for(int i = 0; i < ACCOUNT_COUNT; i++){
            localInvariant += GlobalSystem.balancesTrans[i];
          }
          portEXIT_CRITICAL(&muxGLO); 
          //belum diconfig, gw gatau caranya. 
          configASSERT(localInvariant == 4000);//cara pengecekan configASSERT 
        }
        attemptsCompleted++; 
      }
      localReport.reportId = localAgent.idAgent; 
      localReport.attempsCompleted = attemptsCompleted; 
      localReport.transferCompleted = transferCompleted; 

      if(transferCompleted == TRANSFER_TARGET){
        localReport.targetReached = true; 
      }

      if(!xQueueSend(reportQueue, &localReport, pdMS_TO_TICKS(REPORT_DEADLINE_TICKS))){
        Serial.printf("Gak bisa kirim Queue, gak tau kenapa.\n");
      }
      AgentCompleted++; 
      vTaskDelete(nullptr);
    }
  }
}

static void Task_Auditor(void *pv){

  int32_t localBalance[ACCOUNT_COUNT];
  TickType_t xLastWakeTime = xTaskGetTickCount(); 
  uint32_t periodTime = MyTask[0].taskParam;
  
  for(;;){

    portENTER_CRITICAL(&muxGLO); 
    for(int i  = 0; i < ACCOUNT_COUNT; i++){
      localBalance[i] = GlobalSystem.balancesTrans[i];
    }
    portEXIT_CRITICAL(&muxGLO); 
    int runtimeBalance = 0; 

    for(int i  = 0; i < ACCOUNT_COUNT; i++){
    Serial.printf("Account ke - %d, jumlah saldo : %d\n", i + 1, localBalance[i]);
    runtimeBalance += localBalance[i];
    }
    Serial.printf("Total Saldo: %d\n", runtimeBalance); 
    if(runtimeBalance != 4000){
      Serial.printf("INVARIANT VIOLATION\n"); 
      configASSERT(runtimeBalance == 4000);
    }
    else{
      Serial.printf("Invariant  terjaga.\n"); 
    }

    if(lastCall){
      Final_Audit(localBalance); 
      vTaskDelete(nullptr); 
    }
      
  vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
  } 
}

TaskFunction_t nameTask[] = {Task_Agent, Task_Auditor};

void setup(){

    Serial.begin(115200);  
    bool initFailed = false;
    //inisialisasi output. 

    for(int i =  0; i < ACCOUNT_COUNT; i++){ 
      GlobalSystem.balancesTrans[i] = INITIAL_BALANCE; 

      if(i < AGENT_COUNT){
        GlobalSystem.locksTrans[i] = xSemaphoreCreateMutex(); 

        if(GlobalSystem.locksTrans[i] == NULL){
          initFailed = true; 
          break;
        }
      }
    }

    reportQueue = xQueueCreate(ACCOUNT_COUNT, sizeof(AgentReport)); 

    if(reportQueue == NULL){ 
      initFailed = true; 
    }   

    if(!initFailed){
        for(int i = 0; i < sizeof(AgentTask)/sizeof(AgentTask[0]); i++) { 
            if(xTaskCreatePinnedToCore(
                nameTask[0], 
                AgentTask[i].taskName, 
                AgentTask[i].taskStack, 
                (void *)AgentTask[i].taskParam,
                AgentTask[i].priorityTask, 
                &AgentTask[i].taskHandle, 
                AgentTask[i].coreId
                ) != pdPASS) {
                initFailed = true;
                break;
            }
        } 
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) { 
            if(xTaskCreatePinnedToCore(
                nameTask[1], 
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
        for(int i = 0; i < sizeof(AgentTask)/sizeof(AgentTask[0]); i++) {
            if(AgentTask[i].taskHandle != NULL) { 
                    vTaskDelete(AgentTask[i].taskHandle);
                    AgentTask[i].taskHandle = NULL;           
            }
        }
        for(int i = 0; i < AGENT_COUNT; i++){
          if(GlobalSystem.locksTrans[i] != NULL){
            vSemaphoreDelete(GlobalSystem.locksTrans[i]); 
            GlobalSystem.locksTrans[i] = NULL; 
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
  //begitu board nyala, (loop langsung dieksekusi. jadi pengecekan agent completed akan diskip.
    AgentReport localReport;
      for(int i = 0; i < AGENT_COUNT; i++){
        if(xQueueReceive(reportQueue, &localReport, portMAX_DELAY)){
          if (localReport.targetReached){
            AgentSuccess++;
          }
          Serial.printf("Agent : %s\nTransfer Completed: %d\nAttempts Completed: %d\nSource to. :%d\nDest to. :%d\nInsufficient Occurence: %d\nMax Consecutive Fail: %d\nMax Wait Ticks: %lu\nStatus: %s\n", (localReport.reportId == 1) ? "Alpha" : (localReport.reportId == 2) ? "Beta" : "Gamma", localReport.transferCompleted, localReport.attempsCompleted, localReport.sourceTimeout, localReport.destTimeout, localReport.insufficientFunds, localReport.maxConsecutiveFailures, localReport.maxWaitTicks, (localReport.targetReached) ? "Success" : "Failed");
        }
      }
    lastCall =  true; 
    vTaskDelay(portMAX_DELAY);
}
