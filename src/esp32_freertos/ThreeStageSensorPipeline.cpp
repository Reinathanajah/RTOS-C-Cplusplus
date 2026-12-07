#include <Arduino.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

//kapasitas sensor maksimal, drop oldest
#define MAX_SENSOR 25
QueueHandle_t dataQueue = NULL; 
QueueHandle_t processedQueue = NULL; 
//variabel global diganti dengan alokasi heap dengan variabel lokal.

static  void DropOldest(int **queueSen, QueueHandle_t targetQueue){ 

    int *dumpSen = NULL; //inisialisasi NULL //jadiin variabel lokal.
    //apabila kita pass sebagai double pointer, hal ini berakibat fatal karena yang ditunjuk adalah memori stack.
    //queueSen akan tetap menunjuk ke memori alokasi heap.
    if(!xQueueSendToBack(targetQueue, queueSen, pdMS_TO_TICKS(50))){
        //drop oldest. 
        if(!xQueueReceive(targetQueue, &dumpSen, 0)){ 
            Serial.printf("Mekanisme Drop-Oldest tidak berhasil.\n");  
            vPortFree(*queueSen); 
            //kegagalan kedua 
        }
        else {
            vPortFree(dumpSen); 
            if(!xQueueSendToBack(targetQueue, queueSen, pdMS_TO_TICKS(50))){ 
                Serial.printf("Pengiriman data sensor tidak berhasil.\n"); 
                vPortFree(*queueSen); //bebasin heap memory, * ke heap ** ke stack void
                //membandingkan stack lokal dengan pemberian heap tidak akan bernilai true.
                //selalu TaskC yang akan melepas free nya untuk menghindari race condition
            }
        }
    }
}

void TaskA(void *pvParams) {
  
    int *dataLoc;//data ini akan di pass terus ke variabel di task task lain dan diisi terus.
    //ada chainnya.
    while (1) {
        dataLoc = (int *)pvPortMalloc(sizeof(int));
        if (dataLoc != NULL) {
            *dataLoc = random(1, 101); // Menghasilkan nilai acak 1 - 100
            DropOldest(&dataLoc, dataQueue); 
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

void TaskB(void *pvParams) {
 
  int *dataLocB = NULL; 
    while (1) {
            //guard variabel global, apakah ada yang dituju? 
            if(xQueueReceive(dataQueue, &dataLocB, portMAX_DELAY)){ 
                if (dataLocB != NULL) {
                    if (*dataLocB > 50) {
                        *dataLocB = 100; // Kategori Tinggi
                    } 
                    else if (*dataLocB < 50) {
                        *dataLocB = 0;   // Kategori Rendah
                    } 
                    else {
                        *dataLocB = 50;  // Kategori Netral
                    }     
                DropOldest(&dataLocB, processedQueue); 
                //portMAX_DELAY akan berarti timeout 0 apabila terdapat data pada queue. 
                //dalam kasus ini, kita seperti memanipulasi task agar berjalan seperti sekuensial. 
                //task a memproduces, kemudian task b filtering, dan task C akan mencetak , B dan C queuenya dipisah agar tidak 
                //terjadi jalur paralel. 
            }  
        }
     vTaskDelay(pdMS_TO_TICKS(200));
    }
}

void TaskC(void *pvParams) {

    int *dataLocC = NULL; 
    while (1) {
        //karena kedua task membentuk rantai, maka portMAX_DELAY aja karna sequential
        if(xQueueReceive(processedQueue, &dataLocC, portMAX_DELAY)){
            if (dataLocC != NULL) {

                Serial.print("Hasil Data Sensor = ");
                Serial.println(*dataLocC);
                //berhasil print. dan consumerlah yang harus menbersihkan.
                vPortFree(dataLocC); 
            }
        //memang diimplementasikan memori dinamis, tapi setelah dibaca, alangkah baiknya ptr itu difreekan
        }
        vTaskDelay(pdMS_TO_TICKS(300));
    }
}

void setup() {
    Serial.begin(115200);
    delay(1000);
    randomSeed(analogRead(0));

    //pemisahan data yang mentah dan yang sudah diproses.
    dataQueue = xQueueCreate(MAX_SENSOR, sizeof(int *)); //menunjuk ke memmori  heap
    processedQueue = xQueueCreate(MAX_SENSOR, sizeof(int *)); 

    // Menjalankan task pada core yang berbeda
    xTaskCreatePinnedToCore(TaskA, "TaskA", 2048, NULL, 1, NULL, 0);
    xTaskCreatePinnedToCore(TaskB, "TaskB", 2048, NULL, 1, NULL, 1);
    xTaskCreatePinnedToCore(TaskC, "TaskC", 2048, NULL, 1, NULL, 1);
}

void loop() {

}
