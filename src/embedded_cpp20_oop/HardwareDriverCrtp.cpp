#include <iostream> 
#include <vector> 
#include <concepts> 
#include <cstdint>
#include <cstdio>
#include <type_traits>
#include <utility>

template <typename T>
concept ValidDriver = requires(T dev){
    {dev.initImpl()} -> std::same_as<void>; //return kembaliannya harus  sama.
    {dev.readRawImpl()} -> std::convertible_to<float>;
    {dev.getChannelNameImpl()} -> std::convertible_to<const char* >;  
}; 


//template crtp
template <typename Derived> 
class HardwareDriver{
    //memasukkan consecpt langsung.
    
    public: 
    HardwareDriver(){
        static_assert(ValidDriver<Derived>, "Derived harus sesuai.\n"); 
    } //terapin constructor disini, dan static assert disini juga untuk mencegah pengecekan incomplete type.

    ~HardwareDriver() = default; 

    void init(){
        //ke fungsi implementasi anak.
        //mengubah pointer this yang dari kelas induk ke pointer kelas anak.
        return static_cast<Derived*>(this)->initImpl(); 
    }

    float readRaw(){
        return static_cast<Derived*>(this)->readRawImpl(); 
    }

    const char* getChannelName(){
        return static_cast<Derived*>(this)->getChannelNameImpl(); 
    }

    //fungsi template. 
    //lgsg aja tulis logikanya
    //parameter yang di pass lewat template tidak boleh ada di () pada  fungsi.
    template<size_t N> 
    float sampleAverage(){
        static_assert(N > 0, "Sample count N harus lebih besar dari 0!\n");
        float sum = 0.0f; 

        for(size_t i = 0; i < N; i++){
            sum += readRaw();
        }

    return (sum > 0) ? sum / (float)N : 0.0f;
    }
}; 

//penerapan crtp memasukkan lgnsg dirinya.
class AdcVoltageDriver : public HardwareDriver<AdcVoltageDriver>{
    private:
    uint8_t pinNumber; 
    float simulatedMv; 

    public: 
    AdcVoltageDriver(uint8_t initialPin, float initialMv) : pinNumber(initialPin), simulatedMv(initialMv){}
    //kalau pakai crtp, dianjurkan tidak override, karena sudah return ke fungsi anak.
    void initImpl(){
        printf("[ADC Pin %d] Initialized hardware register\n", pinNumber); 
    } 

    float readRawImpl(){
        return simulatedMv; 
    }

    const char* getChannelNameImpl(){
        return "ADC_VOLTAGE\n";
    }
};

class I2cPressureDriver : public HardwareDriver<I2cPressureDriver>{
    private:
    uint8_t i2cAddress; 
    float simulatedBar; 

    public: 
    I2cPressureDriver(uint8_t initialAddress, float initialBar) : i2cAddress(initialAddress), simulatedBar(initialBar){}
    //kalau pakai crtp, dianjurkan tidak override, karena sudah return ke fungsi anak.
    void initImpl(){
        //%0 padding 0, 2 panjang karakter minimum,X menjadi hexa. 
        printf("[I2C 0x%02X] ACK Received, Sensor Online\n", i2cAddress); 
    } 

    float readRawImpl(){
        return simulatedBar; 
    }

    const char* getChannelNameImpl(){
        return "I2C_Pressure\n";
    }
};

//class yang ngawur. 
class MalformedDriver : public HardwareDriver<MalformedDriver>{

    public: 
    void initImpl(){}
};

//meakanisme fold expression untuk menerima sembarang jumlah Driver.
template <ValidDriver... Drivers>
void pollAllBatch(Drivers&... drivers){
    
    (drivers.init(), ...); //mengeksekusi init semua driver. 
    //panggil method dari interface publik CRTP. 
    //dan harus ada kata kunci template. 
    ((std::cout << "Batch Telemetry\n" << drivers.getChannelName()  << "\nRaw : " << drivers.readRaw() << "\nAvg 4x : " << drivers.template sampleAverage<4>() << "\n"), ...   );
    //fungsi fold harus ditutup terlebih dahulu sebelum oeprator , ...
}

int main(){
    static_assert(!std::is_polymorphic_v<AdcVoltageDriver>, "ADC musnt be vtable.\n"); 
    static_assert(!std::is_polymorphic_v<I2cPressureDriver>, "I2c musnt be vtable.\n"); 

    static_assert(sizeof(AdcVoltageDriver) <= 8, "Memory layout must have zero vtable overhead!\n");  

    std::cout << ">> Static Assertion PASSED: 0 Byte vtable overhead terbukti!\n";
    std::cout << ">> Size of AdcVoltageDriver: " << sizeof(AdcVoltageDriver) << " bytes\n";
    std::cout << ">> Size of I2cPressureDriver: " << sizeof(I2cPressureDriver) << " bytes\n\n";
    // 2. Instansiasi Driver di Stack (Nol Dynamic Allocation)
    AdcVoltageDriver batteryVolt(34, 3300.0f);     // ADC pin 34, 3300 mV
    I2cPressureDriver manifoldPress(0x68, 1.013f); // I2C addr 0x68, 1.013 bar
    AdcVoltageDriver auxVolt(35, 12000.0f);        // ADC pin 35, 12000 mV
    // 3. Eksekusi Batch Polling Variadic (Heterogen: 3 Driver Sekaligus)
    std::cout << "--- EKSEKUSI VARIADIC BATCH PIPELINE (FOLD EXPRESSION) ---\n";
    pollAllBatch(batteryVolt, manifoldPress, auxVolt);
    // 4. Uji Template Method sampleAverage<N>
    std::cout << "\n--- UJI COMPILE-TIME AVERAGING SAMPLE<N> ---\n";
    std::cout << "Battery Average (8 samples): " << batteryVolt.sampleAverage<8>() << " mV\n";
    std::cout << "Pressure Average (16 samples): " << manifoldPress.sampleAverage<16>() << " bar\n";
    std::cout << "\nProgram selesai dengan sukses.\n";
    return 0;
}
