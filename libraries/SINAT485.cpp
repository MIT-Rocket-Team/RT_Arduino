#include "Arduino.h"
#include "SINAT485.h"

SINAT485::SINAT485(HardwareSerial* incloSer) {
    _incloSer = incloSer;
}

void SINAT485::begin() {
    _incloSer->begin(9600, SERIAL_8N1);
}

uint16_t SINAT485::calculateCRC(
    const uint8_t* data,
    size_t length
) {
    uint16_t crc = 0xFFFF;

    for (size_t i = 0; i < length; i++) {
        crc ^= data[i];

        for (uint8_t j = 0; j < 8; j++) {
            if (crc & 1) {
                crc = (crc >> 1) ^ 0xA001;
            } else {
                crc >>= 1;
            }
        }
    }

    return crc;
}

bool SINAT485::readTilt(float& x, float& y) {
    // Standard WitMotion Modbus settings;
    // confirm these for the SINAT-485.
    const uint8_t address = 0x50;

    uint8_t request[8] = {
        address,
        0x03,
        0x00, 0x3D,
        0x00, 0x02,
        0x00, 0x00
    };

    // Calculate request CRC
    uint16_t crc = calculateCRC(request, 6);

    request[6] = crc & 0xFF;
    request[7] = crc >> 8;

    // Clear old received bytes
    while (_incloSer->available()) {
        _incloSer->read();
    }

    // Send request
    if (_incloSer->write(request, 8) != 8) {
        return false;
    }
    _incloSer->flush();

    // Receive response
    uint8_t response[9];
    size_t received = 0;

    unsigned long start = millis();

    while (received < sizeof(response)) {
        if (_incloSer->available()) {
            int data = _incloSer->read();

            if (data >= 0) {
                response[received++] =
                    static_cast<uint8_t>(data);
            }
        }

        if (millis() - start >= 200) {
            return false;
        }
    }

    // Verify response
    if (response[0] != address ||
        response[1] != 0x03 ||
        response[2] != 0x04) {
        return false;
    }

    // Check CRC
    uint16_t receivedCRC =
        response[7] |
        ((uint16_t)response[8] << 8);

    if (calculateCRC(response, 7) != receivedCRC) {
        return false;
    }

    // Extract 16-bit raw measurements
    uint16_t rawX =
        ((uint16_t)response[3] << 8) |
        response[4];

    uint16_t rawY =
        ((uint16_t)response[5] << 8) |
        response[6];

    // Convert to signed values
    int32_t signedX = (rawX >= 32768)
        ? (int32_t)rawX - 65536
        : rawX;

    int32_t signedY = (rawY >= 32768)
        ? (int32_t)rawY - 65536
        : rawY;

    // Convert raw measurements to degrees
    float newX = signedX * 180.0f / 32768.0f;
    float newY = signedY * 180.0f / 32768.0f;

    x = newX;
    y = newY;

    return true;
}
