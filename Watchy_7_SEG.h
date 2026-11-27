#ifndef WATCHY_7_SEG_H
#define WATCHY_7_SEG_H

#include <Watchy.h>
#include "Seven_Segment10pt7b.h"
#include "DSEG7_Classic_Bold_25.h"
#include "icons.h"
#include "forecast_icons.h"
#include "ancs_ble.h"

struct SpecialEvent {
    uint8_t month;
    uint8_t day;
    const char* text;         // Name or label
    const unsigned char* icon;
    int anniversaryBaseYear;  // 0 for birthdays, start year (e.g. 2018) for anniversaries
};

struct FaceSettings {
    int bleCycleIntervalMin;
    int bleSleepStartHour;
    int bleSleepEndHour;
    unsigned long forecastMinLeftDays;
    const SpecialEvent* events;
    size_t eventCount;
};

extern const FaceSettings faceSettings;

class Watchy7SEG : public Watchy{
    using Watchy::Watchy;
    public:
        void drawWatchFace();
        void drawTime();
        void drawDate();
        void drawSteps();
        void drawWeather();
        void drawForecast();
        void drawPreview();
        void refreshForecast();
        time_t forecastNow();
        bool forecastUsable();
        bool currentForecast(int &temp, int &id);
        bool fetchForecast();
        bool parseForecast(const String &payload);
        bool parseForecastBody(const String &payload);
        void drawBattery();
        void drawAlerts();
        void handleButtonPress();
        void runAwake();
        void runBleCycle();
        void showAwakeFace(bool partialRefresh);
        void drawBleScreen(uint32_t passkey);
};

#endif