#include "config.h"
#include <Arduino.h>

void setup()
{
    using namespace Pins;
    Serial.begin(115200);
    pinMode(RGB_DIN, OUTPUT);
    delay(5000);

    Serial.println("Beginning led pin toggle test in 5s...");

    while (true)
    {
        delay(5000);

        digitalWrite(RGB_DIN, HIGH);
        Serial.printf("Pin %d set to HIGH (5s)\n", RGB_DIN);

        delay(5000);

        digitalWrite(RGB_DIN, LOW);
        Serial.printf("Pin %d set to LOW (5s)\n", RGB_DIN);
    }
}

void loop()
{
}