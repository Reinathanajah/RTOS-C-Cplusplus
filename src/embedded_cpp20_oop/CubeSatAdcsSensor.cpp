#include <cstdio> 
#include <cstdint> 
#include <array> 
#include <concepts> 
#include <type_traits>

//menghitung saat kompilasi. 
//UNTUK NILAI RELOAD counter
consteval uint32_t calcTimerReloadValue(uint32_t timerClockHz, uint32_t targetSampleRateHz){
    return (timerClockHz + (targetSampleRateHz / 2u)) / targetSampleRateHz;
}
//menghasilkan tabel konversi ADC 8 bit 0...255
//array function
constexpr std::array<float, 256> generateSunAngleLUT(){
    std::array<float, 256> lut{}; //array kosong. 

    for(int raw = 0; raw < 256; ++raw){
        //normalize ke nilai -1.0f ,1.0f
        float normalized  = (static_cast<float>(raw) - 127.5f) / 127.5f; 
        float linearDeg = normalized * 55.0f; 
        float cubicLensCorrection = 5.0f * (normalized * normalized * normalized); 
        lut[raw] = linearDeg + cubicLensCorrection;
    }

    return lut; 
}

constexpr uint32_t kAdcsTimerReload = calcTimerReloadValue(80'000'000, 400);
//adcs ke 400 Hz. 

//static asssert, auto agar kompiler  tau ap tipe datanya otomatis
constexpr auto kSunSensorLUT = generateSunAngleLUT(); 
static_assert(kAdcsTimerReload ==  200'000, "Meleset.");

template <typename T> //template. 
concept ValidAdcChannel = std::is_integral_v<T> && !std::same_as<T, bool> && (sizeof(T) <= sizeof(uint8_t)); 
//impleentasi template dan concept. 


template <typename T> 
concept AttitudeSensor = requires(T mutableObj, const T constObj){
    { mutableObj.sampleHardware() } -> std::same_as<void>; 
    { constObj.readMeasurement() } -> std::convertible_to<float>; 
    { constObj.sensorIdStr() } -> std::same_as<const char*>; 
}; 

//implementasi CRTP 
template <typename Derived> 
//Derived untuk anak kelas. 
class AdcSensorBase{
public:
    void sampleHardware(){
        static_cast<Derived*>(this)->sampleHardwareImpl(); 
    }

    float readMeasurement() const{
        return static_cast<const Derived*>(this)->readMeasurementImpl(); 
    }

    const char* sensorIdStr() const{
        return static_cast<const Derived*>(this)->sensorIdStrImpl(); 
    }
}; 

template <ValidAdcChannel auto Channel> 
class MagnetometerDriver : public AdcSensorBase<MagnetometerDriver<Channel>>{
    static_assert(Channel <= 7, "Periferal ADC Internal hanya memiliki kanal 0 hingga 7!");

    private:
        uint16_t rawAdc12Bit_ = 0; //untuk  private variabel pakai _
        float magneticFieldMicroTesla_ = 0.0f; 
    
    public: 
        explicit MagnetometerDriver(uint16_t simAdc) : rawAdc12Bit_(simAdc) {}

        void sampleHardwareImpl(){
            float ratio = static_cast<float>(rawAdc12Bit_)/ 4095.0f; 
            magneticFieldMicroTesla_ = -100.0f + (ratio * 200.0f); 
        }

        float readMeasurementImpl() const{
            return magneticFieldMicroTesla_; 
        }

        const  char* sensorIdStrImpl() const{
            return "MAG-3Axis";
        }
};

template <ValidAdcChannel auto Channel>
class SunSensorDriver : public AdcSensorBase<SunSensorDriver<Channel>>{
    static_assert(Channel <= 7, "Periferal ADC Internal hanya memiliki kanal 0 hingga 7!");

    private:
        uint8_t rawAdc8Bit_ = 0; 
        float sunAngleDeg_ = 0.0f; 

    public:
        explicit SunSensorDriver(uint8_t simAdc) : rawAdc8Bit_(simAdc){}
        void sampleHardwareImpl(){
            sunAngleDeg_ = kSunSensorLUT[rawAdc8Bit_];
        }

        float readMeasurementImpl() const{
            return sunAngleDeg_; 
        }

        const char* sensorIdStrImpl() const{
            return "SUN-Coarse";
        }
};


//fungsi GENERIK hasil dari CRTP dan dilindungi concept.
template <AttitudeSensor S> 
void sampleAdcsSensor(S& sensor){
    sensor.sampleHardware(); 
    std::printf("  [ADCS Poll] %-12s | Nilai: %+7.2f\n",
                sensor.sensorIdStr(), sensor.readMeasurement());
}


int main(){
    //impleementasi crtp dan template
    MagnetometerDriver<uint8_t(4)> magX(3072);
    SunSensorDriver<uint8_t(6)>    sunAlpha(200);

    // Bukti ketiadaan vptr: ukuran objek murni sebesar variabel datanya (8 byte)
    static_assert(sizeof(magX) == 8, "Objek CRTP tidak boleh memiliki overhead vptr!");
    static_assert(sizeof(sunAlpha) == 8, "Objek CRTP tidak boleh memiliki overhead vptr!");

    sampleAdcsSensor(magX);
    sampleAdcsSensor(sunAlpha);

    return 0;
}
