# **RT Firmware Libs**

## Structure
Arduino code is at the top level. For other files, see the directory `.other`, in which the following can be found:

- `docs/system_architecture`: documentation regarding the structure of the code
- `src/java.sim.nocompile/*`: java code for the OR simulator at [`MDNich/ActiveControl_MIT_RktTeam`](https://github.com/MDNich/ActiveControl_MIT_RktTeam). It will not compile in this repository, and it is purely for reference purposes.


See [this diagram](https://github.com/MIT-Rocket-Team/RT_Firmware_Libs/blob/master/.other/docs/system_architecture/UML_FC_sim.pdf) for an overview of the simulation clases (updated continually).


## Arduino Libraries

---

### Accelerometer Library

#### `ADXL357(SPIClass* SPI, SPISettings settings, int cs)`
constructor
#### `void setup()`
Set range to +/- 40G, Set LPF to 125Hz and ODR to 500HZ, begin measurements
#### `void update()`
updates accelerometer values if available
#### `float getAccelX()`
returns x axis acceleration in m/s^2
#### `float getAccelY()`
returns y axis acceleration in m/s^2
#### `float getAccelZ()`
returns z axis acceleration in m/s^2

---

### GPS library

#### `GPS(Uart* gpsSer)`
hardware serial constructor
#### `GPS(USBSerial* gpsSer)`
USB serial constructor
#### `void setup()`
begins serial port
#### `void updateAndParse()`
moves any available serial data into the data buffer, and if any data is available, parses the buffer
#### `float getPDOP()`
returns PDOP
#### `float getVDOP()`
returns VDOP
#### `float getHDOP()`
returns HDOP
#### `float getLatitude()`
returns latitude
#### `float getLongitude()`
returns longitude
#### `float getAltitude()`
returns altitude in meters
#### `bool getFix()`
returns true if GPS fix; false otherwise

---

### **Roll Control Library**

#### `rollControl()`
constructor
#### `void setup()`
starts the servo drive signal to the zero (+offset) point
#### `void updateRollControl(ServoState state, float angle, float velo, float roll, float rollRate)`
updates the servo control mode, rocket velocity for scaling, and angle (if in SERVO_ANGLE mode).

`SERVO_STATE` is either `SERVO_ZERO`, `SERVO_ANGLE`, or `SERVO_PD`
#### `uint16_t getServo6Us()`
returns time in us the servo 6 drive signal is a logic high

conversion to degrees is `(us - 1500) / 500 * 60`
#### `uint16_t getServo7Us()`
returns time in us the servo 7 drive signal is a logic high

conversion to degrees is `(us - 1500) / 500 * 60`

---

### Digital VTX OSD Library (Walksnail Avatar / HDZero / DJI O3)

Talks MSP v1 at 115200 baud and pretends to be a Betaflight flight controller, so the VTX draws our text in the goggles (MSP DisplayPort). See [Betaflight DisplayPort docs](https://betaflight.com/docs/development/API/DisplayPort). Wire MCU TX to VTX RX, MCU RX to VTX TX, and share ground.

#### `digitalVTX(Uart* ser)`
constructor
#### `void begin()`
begins serial port at 115200
#### `void update()`
call every loop. answers the VTX's MSP requests and sends a DisplayPort heartbeat every 500 ms
#### `void clear()`
clears the OSD frame being built
#### `void writeString(uint8_t row, uint8_t col, const char* str, bool blink = false, uint8_t fontPage = 0)`
writes text at row/col. strings over 30 chars are split across frames automatically
#### `void draw()`
shows the frame. typical frame is `clear()` -> `writeString()`... -> `draw()` at ~10 Hz
#### `void release()`
clears our OSD and hands the screen back to the VTX
#### `void setOptions(uint8_t fontIndex, uint8_t resolution)`
optional. resolution 0 = SD 30x16, 1 = HD 50x18, 3 = 60x22. not needed for Walksnail with the default Betaflight identity
#### `void setArmed(bool armed)` / `bool getArmed()`
arm flag reported to the VTX in `MSP_STATUS`. Walksnail leaves standby and starts DVR recording when armed
#### `void setName(const char* name)`
craft name returned for `MSP_NAME` (max 16 chars)
#### `uint8_t getCanvasCols()` / `uint8_t getCanvasRows()`
OSD grid size the VTX reported via `MSP_SET_OSD_CANVAS`. defaults to 53x20
#### `bool isConnected()`
true if the VTX sent a valid request in the last second
