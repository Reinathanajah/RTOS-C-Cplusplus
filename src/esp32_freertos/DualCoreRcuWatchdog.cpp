#include <Arduino.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <atomic> 
#include "esp_heap_caps.h"
#include "esp_rom_caps.h"
#include "esp_rom_crc.h"
//single producer single consumer. 

#define CORE_NEEDED 2
#define MAX_SIZE_BUFF 60 
#define MAX_DELAY 60
#define MAX_RETIRED 10
#define MAX_HISTORY 20

static_assert(configNUM_CORES == CORE_NEEDED, "Kompilasi gagal: Butuh 2 Core!");
//static_assert perlu 2 parameter, yang satu adalah check kondisinya. 
//lebih baik di luar fungsi, lingkup global.

struct Buffer{ 
    int seqBuf; 
    int payloadBuf; 
    uint16_t crcBuf;
};

Buffer ConfigBuffer{0, 0, 0};  
//mengalokasikan buffer secara dinamis via malloc, maka keberadaan array statis (yang sudah fixed ukurannya) tidak akan berguna. 
std::atomic<Buffer *>g_ActiveConfig(nullptr); //ini merupakan mekanisme Read Copy Update yang merupakan 
//mekanisme sinkronisasi tanpa lock yang akan berjalan sangat cepat. 
std::atomic<int>g_consumedCount(0);
std::atomic<int>g_corruptionDetected(0);

int seqCounter = 0;

//kita alokasikan juga Struct dalam Struct untuk yang sudah Retired. 
struct RetiredList{ 
    Buffer *retiredBuf; 
    TickType_t retiredTick;
    int cyclesBuf;
}; 

RetiredList g_retiredList[MAX_RETIRED] = {};
//buffer RetiredList alokasinya tidak boleh didalam loop, apabila di dalamnya, maka akan hilang begitu saja setelah loop.
int g_retiredCount = 0;

//ukuran lebih baiknya diinisialisasi terlebih dahulu. 
//pasalnya, ketika kita mencoba mengakses elemen ke [i] dan ternyata ukurannya tidak ada. 
//maka terdapat pointer liar. 
size_t historyHeap[MAX_HISTORY] = {0}; 
int historyCount = 0;

struct Task { 
    const char* taskName; 
    int taskTime; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
    //Ketika kita menginginkan TaskHandle *, maka taskhandle yang ditunjuk merupakan sebuah pointer. 
    //Tetapi saat kita mengakses struct dengan nullptr. 
    //Berarti sama saja, pada kerangka Struct, Task_Handle tidak menuju ke siapa siapa dan tidak ada nilai yang pasti. 
}; 

Task myTask[] { 
    {"BuilderTask", 2000, 1, 2048, 0, NULL},
    {"ConsumerTask",500, 1, 2048, 1, NULL},  //Variabel integer tidak boleh diisi dengan NULL, karena NULL adalah macro bawaan bersifat pointer. 
    {"HeapWatchdogTask", 3000, 2, 2048,  0, NULL}, 
    {"MainMonitorTask", 1000, 2, 2048, 1, NULL}, 
}; 

static void Task_Builder(void *pvParameters) { 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = (uint32_t)myTask[0].taskTime;
    for(;;) { 
        if(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) >= sizeof((ConfigBuffer))) { 
            Buffer *newConfig = (Buffer *)heap_caps_malloc(sizeof(ConfigBuffer), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); 
            //apabila void *Buffer, maka terjadi variabel shadowing, sistem bingung variabel yang mana yang dipakai.
            //baris tersebut mengambil alamat hasil alokasi dinamis.
            //jadi abis alokasi, langsung menunjuk ke alamat memorinya. 
                if(newConfig == nullptr ) { 
                    Serial.println("Malloc gagal. \n"); 
                }
                else { 
                    newConfig->seqBuf = ++seqCounter;
                    //++<> akan mengembalikan +1 pada iterasi pertama. 
                    newConfig->payloadBuf = random(10,1000);
                    newConfig->crcBuf = esp_rom_crc16_le(0, (const uint8_t *)newConfig, 2 * sizeof(int));
                    //fungsi crc16 membutuhkan array byte mentah, oleh karena itu tipe buffer *yang berupa 8 byte, harus  di cast menjadi memori byte uint8_t terlebih dahulu. 
                    //pada parameter ke 3, seq dan payload merupakan tipe data int. kita akan menyuruh crc untuk menghitung panjang memori yang akan dipindah ke algoritma crc yaitu 2 * int.
                    //kita tidak boleh langsung menghitung sizeof(Buffer) karena itu akan menginclude crc juga yang berupa 2 byte.
                    //ukuran struct adalah minimal 8 byte. 
                    //int 8 bit bernilai 1 byte.
                    for(int i = 0; i < MAX_RETIRED; i++) { 
                        if(g_retiredList[i].retiredBuf != nullptr) {
                            g_retiredList[i].cyclesBuf++;
                            if(g_retiredList[i].cyclesBuf >= 3) { 
                                heap_caps_free(g_retiredList[i].retiredBuf);
                                //mengakses ke retiredList itu akan CRASH. 
                                //jangan terkecoh, kalau retiredBuf sendiri sudah berbentuk pointer ya, jangan pakai ampersand
                                //karena array statis tersebut dismpan di .bss 
                                //yang harus di free adalah retiredBuf nya yang merupakan hasil pemberian dinamis. 
                                g_retiredList[i].retiredBuf = nullptr;
                                g_retiredCount--; //apabila kita menggunakan retiredCount di counter loop dan di logika loop, akan terjadi paradoks yang membuat loop menyusut sendiri. 
                            }
                        }
                    } //MENGAPA dipindahkan ke atas ? 
                    //Apabila di bawah, tepat setelah alokasi retirement. 
                    //kita langsung menambah retiredBuf cycle + 1 DALAM SIKLUS YANG SAMA. 
                    //secara kode ini aman, namun logika sekuensialnya kurang tepat. 
                    //lebih baik alokasi Retirement yang baru, BARU MENDAPATKAN treatment pada siklus selanjutnya.
                    Buffer *oldConfig = g_ActiveConfig.exchange(newConfig, std::memory_order_acq_rel);//ini membuat .load di awal loop menjadi redundant. karena operasi exchange. 
                    //exchange akan mengembalikan nilai lama. jadi yang di cek pada kondisi 
                    //di bawah adalah pointer activeConfig sebelumnya. 
                    if(oldConfig != nullptr) { 
                        if(g_retiredCount < 10) {
                        for(int i = 0; i < MAX_RETIRED; i++) {
                        if(g_retiredList[i].retiredBuf == nullptr) {
                         TickType_t retiredTick = xTaskGetTickCount();
                         g_retiredList[i] = {oldConfig, retiredTick, 0};
                         g_retiredCount++; 
                         break; //apabila loop mengecek nullptr trus, maka setiap slot akan diisi dong wkwkwk.
                         //untuk menghindari BENCANA MEMORI, pastikan ada guard yang mengecek dan memasukkan retiredList apabila memang belum ada apa apa disana yaitu == nullptr
                                }
                            }
                        }
                        else { 
                         heap_caps_free(oldConfig); //apabila sudah full, malloc yang tidak dialokasikan akan mengambang. 
                         //hal ini memicu leak. PENTING.
                         Serial.println("Retired list sudah full.\n");
                        }
                    }
                }
            }
        xTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
     }
}

static void Task_Consumer(void *pvParameters) { 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = (uint32_t)myTask[1].taskTime; 
    
    for(;;) {
        Buffer *activeConf = g_ActiveConfig.load(std::memory_order_acquire);
        //Kita jangan menyepelekan PERIOD TIME. 
        //di soal, period time dari Consumer, 4x lebih cepat daripada Task_Builder. 
        //dan apabila kita akan mengakses crcBuf, maka bisa saja ia akan crash karena tidak mengakses apa. 

        //kita harus pakai fungsi guard. 
        if(activeConf == nullptr) { 
            //langsung ke delay. 
            xTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime)); 
            continue; 
        }

        uint16_t oldCrc = activeConf->crcBuf;
        uint16_t checkCrc = esp_rom_crc16_le(0, (const uint8_t *)activeConf, 2 * sizeof(int));
        //CRC dilakukan dengan seed standar , untuk menghindari sirkula. 
        if(checkCrc == activeConf->crcBuf) { 
            Serial.printf("Seq : %d\n", activeConf->seqBuf);
            g_consumedCount.fetch_add(1, std::memory_order_relaxed);
        }
        else { 
            Serial.printf("Crc mismatch, harusnya : %d \n", oldCrc);
            g_corruptionDetected.fetch_add(1,std::memory_order_relaxed);
        }
        xTaskDelayUntil(&xLastWakeTime,pdMS_TO_TICKS(periodTime));
    }
}

static void Task_HeapWatchdog(void *pvParameters) { 
     TickType_t xLastWakeTime = xTaskGetTickCount(); 
     uint32_t periodTime = (uint32_t)myTask[2].taskTime;  
     
     for(;;) { 
        bool integrityHeap = heap_caps_check_integrity(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT,true);
        //parameter kedua dari check_integrity merupakan defaultnya. 
        //yang dimana di kasus ini harus bernilai true. 
        if(!integrityHeap) { 
            vTaskSuspend(myTask[1].taskHandle);
        }
        size_t freeHeap = heap_caps_get_free_size(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
        size_t minHeap = heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL); 
        size_t largestBlock = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL); 

        if(historyCount < MAX_HISTORY) {
        historyHeap[historyCount++] = minHeap; 
        }
        else if(historyCount == MAX_HISTORY) { 
            for(int i = 0; i < MAX_HISTORY - 1; i++) {
                historyHeap[i] = historyHeap[i+1];
            }
           historyHeap[MAX_HISTORY - 1] = minHeap; //memanipulasi array statis menjadi seperti dynamic array.
        }
        if(largestBlock < MAX_SIZE_BUFF) { 
            
            if(myTask[1].taskHandle != NULL) {

                if(uxTaskPriorityGet(myTask[1].taskHandle) == myTask[1].priorityTask){
                    vTaskPrioritySet(myTask[1].taskHandle, myTask[1].priorityTask - 1);
                }
                 Serial.printf("Rawan fragmentasi, ukuran Largest Block sekarang adalah : %d\n",largestBlock);
            }
        }
        else { 
            if(uxTaskPriorityGet(myTask[1].taskHandle) < myTask[1].priorityTask)  {         
                vTaskPrioritySet(myTask[1].taskHandle, myTask[1].priorityTask);
            }
            Serial.printf("Largest Block aman. Ukuran :%d\n", largestBlock);
        }
        xTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
     }
}

static void Task_MainMonitor(void *pvParameters) { 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = (uint32_t)myTask[3].taskTime; 

     for(;;) { 
        TickType_t currentTick = xTaskGetTickCount(); 
        int consCount = g_consumedCount.load(std::memory_order_acquire); 
        int corrCount = g_corruptionDetected.load(std::memory_order_acquire); 
        size_t freeHeap = heap_caps_get_free_size(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
        size_t minHeap = heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL); 
        size_t largestBlock = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL); 
        Serial.printf("Status : \n Consumed : %d, Corrupted : %d\n Free Heap : %d, Largest Block : %d\n",consCount, corrCount, freeHeap, largestBlock); 
        Serial.printf("Low-Water-Mark Journey : \n"); 
        for(int i = 0; i < historyCount; i++) { 
            if(i == historyCount - 1) { 
                printf(" %d\n", historyHeap[i]);
            }
            else { 
                printf("%d -> ",historyHeap[i]);
            }
        }
        xTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
     } 
}

TaskFunction_t taskFunc[] = {Task_Builder, Task_Consumer, Task_HeapWatchdog, Task_MainMonitor};

void setup() { 
    Serial.begin(115200); 
        int totalTask = sizeof(myTask) / sizeof(myTask[0]);   

        for(int i = 0; i < totalTask; i++) { 
            xTaskCreatePinnedToCore(taskFunc[i], myTask[i].taskName, myTask[i].taskStack, NULL, myTask[i].priorityTask, &myTask[i].taskHandle, myTask[i].coreId);
        //Handle merujuk ke pointer yang terdapat nilai dan alamat. 
        }
    }
void loop() { 
    vTaskDelay(pdMS_TO_TICKS(MAX_DELAY)); 
}
