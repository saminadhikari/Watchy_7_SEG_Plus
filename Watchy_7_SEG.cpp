#include "Watchy_7_SEG.h"

RTC_DATA_ATTR bool darkMode = false; // Regular variable so we can toggle it
RTC_DATA_ATTR bool forecastOpen = false;
RTC_DATA_ATTR int forecastTicks = 0;
RTC_DATA_ATTR bool previewOpen = false;
RTC_DATA_ATTR int previewTicks = 0;
RTC_DATA_ATTR int previewCount = 0;
RTC_DATA_ATTR AncsPreviewItem previewItems[ANCS_PREVIEW_MAX];

enum ForecastIcon { FC_SUN, FC_CLOUDSUN, FC_CLOUD, FC_RAIN, FC_SNOW, FC_MOON, FC_CLOUDMOON };

struct ForecastSlot { uint32_t time; int8_t temp; int8_t tmin; int8_t tmax; int16_t id; };
struct ForecastDay { char label[4]; uint8_t icon; int8_t low; int8_t high; };
struct ForecastData {
    bool valid;
    ForecastSlot slots[40];
    uint8_t slotCount;
    float lat;
    float lon;
    time_t fetchedAt;
};
RTC_DATA_ATTR ForecastData forecast;

// WEATHER REFRESH
RTC_DATA_ATTR time_t forecastAttempt = 0;

// Quiet hours: Bluetooth and hourly buzz pause, and background forecast refetches are allowed.
static bool bleSleepAt(const tmElements_t &t){
    int start = faceSettings.bleSleepStartHour;
    int end = faceSettings.bleSleepEndHour;
    if(start == end){
        return false;
    }
    int minutes = t.Hour * 60 + t.Minute;
    if(start > end){
        return minutes >= start * 60 || minutes < end * 60;
    }
    return minutes >= start * 60 && minutes < end * 60;
}

// Deep-sleep BLE sync cycle: advertise for a short window every N minutes
RTC_DATA_ATTR int bleCycleMinutes = 0;
RTC_DATA_ATTR int8_t bleBonded = -1; // -1 = unknown, 0 = no paired phone, 1 = paired phone exists
RTC_DATA_ATTR uint16_t bleCountCalls = 0;
RTC_DATA_ATTR uint16_t bleCountMessages = 0;
RTC_DATA_ATTR uint16_t bleCountAlerts = 0;
static bool awakeLoopRunning = false;
extern RTC_DATA_ATTR long gmtOffset;

const uint8_t BATTERY_SEGMENT_WIDTH = 7;
const uint8_t BATTERY_SEGMENT_HEIGHT = 11;
const uint8_t BATTERY_SEGMENT_SPACING = 9;
const uint8_t WEATHER_ICON_WIDTH = 48;
const uint8_t WEATHER_ICON_HEIGHT = 32;

const float VBAT_SURVIVAL = 3.55f; // <= 3.55V: time-only survival mode (no Wi-Fi, BLE, or vibration)

void Watchy7SEG::drawWatchFace(){
    display.fillScreen(darkMode ? GxEPD_BLACK : GxEPD_WHITE);
    display.setTextColor(darkMode ? GxEPD_WHITE : GxEPD_BLACK);
    esp_sleep_wakeup_cause_t wakeupCause = esp_sleep_get_wakeup_cause();
    bool lowBatt = getBatteryVoltage() <= VBAT_SURVIVAL;
    bool quietHours = !awakeLoopRunning && bleSleepAt(currentTime);
    if(lowBatt || quietHours){
        bleCountCalls = 0;
        bleCountMessages = 0;
        bleCountAlerts = 0;
        previewCount = 0;
    }
    settings.vibrateOClock = !lowBatt && (awakeLoopRunning || wakeupCause == ESP_SLEEP_WAKEUP_EXT0) && !quietHours;
    if(!lowBatt && !awakeLoopRunning && faceSettings.bleCycleIntervalMin > 0 && wakeupCause == ESP_SLEEP_WAKEUP_EXT0){
        bleCycleMinutes++;
        if(bleCycleMinutes >= faceSettings.bleCycleIntervalMin && !quietHours){
            bleCycleMinutes = 0;
            runBleCycle();
            if(getBatteryVoltage() <= VBAT_SURVIVAL){
                settings.vibrateOClock = false;
                bleCountCalls = 0;
                bleCountMessages = 0;
                bleCountAlerts = 0;
                previewCount = 0;
            }
        }
    }
    if(forecastOpen){
        if(forecastTicks < 0){
            forecastTicks = 0;
        }else if(++forecastTicks >= 2){
            forecastOpen = false;
        }
    }
    if(forecastOpen){
        settings.vibrateOClock = false;
        drawForecast();
        return;
    }
    if(previewOpen){
        if(previewTicks < 0){
            previewTicks = 0;
        }else if(++previewTicks >= 2){
            previewOpen = false;
        }
    }
    if(previewOpen){
        settings.vibrateOClock = false;
        drawPreview();
        return;
    }
    drawTime();
    drawDate();
    drawAlerts();
    drawSteps();
    drawWeather();
    if(awakeLoopRunning){
        display.setFont(&FreeMonoBold9pt7b);
        display.setCursor(116, 186);
        display.print("AO");
    }
    drawBattery();
    display.drawBitmap(116, 75, WIFI_CONFIGURED ? wifi : wifioff, 26, 18, darkMode ? GxEPD_WHITE : GxEPD_BLACK);
    if(ancsBleConnected()){
        display.drawBitmap(100, 73, bluetooth, 13, 21, darkMode ? GxEPD_WHITE : GxEPD_BLACK);
    }
    #ifdef ARDUINO_ESP32S3_DEV
    if(USB_PLUGGED_IN){
      display.drawBitmap(140, 75, charge, 16, 18, darkMode ? GxEPD_WHITE : GxEPD_BLACK);
    }
    #endif
}

void Watchy7SEG::drawTime(){
    display.setFont(&DSEG7_Classic_Bold_53);
    display.setCursor(5, 53+5);
    int displayHour;
    if(HOUR_12_24==12){
      displayHour = ((currentTime.Hour+11)%12)+1;
    } else {
      displayHour = currentTime.Hour;
    }
    if(displayHour < 10){
        display.print("0");
    }
    display.print(displayHour);
    display.print(":");
    if(currentTime.Minute < 10){
        display.print("0");
    }
    display.println(currentTime.Minute);
}

void Watchy7SEG::drawDate(){
    // Line 1: 17 OCT
    display.setFont(&DSEG7_Classic_Bold_25);
    display.setCursor(5, 95);
    if(currentTime.Day < 10){
        display.print("0");
    }
    display.println(currentTime.Day);

    display.setFont(&Seven_Segment10pt7b);
    String month = String(monthShortStr(currentTime.Month));
    month.toUpperCase();
    display.setCursor(50, 95);
    display.print(month);

    // Line 2: SUN 2026
    display.setFont(&Seven_Segment10pt7b);
    String dayOfWeek = String(dayShortStr(currentTime.Wday));
    dayOfWeek.toUpperCase();
    display.setCursor(5, 115);
    display.print(dayOfWeek);

    display.setFont(&Seven_Segment10pt7b);
    display.setCursor(45, 115);
    display.println(tmYearToCalendar(currentTime.Year));// offset from 1970, since year is stored in uint8_t
}

// Up to 3 items, each: label and time on one line, title below. About 18 characters per line.
void Watchy7SEG::drawPreview(){
    display.setFont(&FreeMonoBold9pt7b);
    display.setTextColor(darkMode ? GxEPD_WHITE : GxEPD_BLACK);
    if(previewCount == 0){
        display.setCursor(0, 20);
        display.print("No notifications");
    }
    for(int i = 0; i < previewCount; i++){
        int y = 20 + i * 54;
        display.setCursor(0, y);
        display.print(previewItems[i].label);
        display.setCursor(143, y);
        display.print(previewItems[i].time);

        char line[19];
        if(strlen(previewItems[i].title) > 18){
            snprintf(line, sizeof(line), "%.15s...", previewItems[i].title);
        }else{
            snprintf(line, sizeof(line), "%s", previewItems[i].title);
        }
        display.setCursor(0, y + 18);
        display.print(line);
    }
}

void Watchy7SEG::drawAlerts(){
    uint16_t color = darkMode ? GxEPD_WHITE : GxEPD_BLACK;
    bool lowBatt = getBatteryVoltage() <= VBAT_SURVIVAL;
    if(lowBatt || (!awakeLoopRunning && bleSleepAt(currentTime))){
        display.setFont(&Seven_Segment10pt7b);
        display.setTextColor(color);
        display.setCursor(5, 150);
        display.print(lowBatt ? "ECO" : "Zzz...");
        return;
    }
    AncsCounts counts = {bleCountCalls, bleCountMessages, bleCountAlerts};
    if(awakeLoopRunning){
        ancsBleCounts(counts);
    }
    int y = 135;
    int x = 5;
    display.setFont(&Seven_Segment10pt7b);

    // Alerts (bell), only when there is at least one
    if(counts.alerts > 0){
        display.drawBitmap(x, y, bell_icon, 16, 16, color);
        display.setCursor(x + 18, y + 14);
        display.print(counts.alerts);
        x += 40;
    }

    // Calls (phone), only when there is at least one
    if(counts.calls > 0){
        display.drawBitmap(x, y, phone_icon, 16, 16, color);
        display.setCursor(x + 18, y + 14);
        display.print(counts.calls);
        x += 40;
    }

    // Messages (envelope), only when there is at least one
    if(counts.messages > 0){
        display.drawBitmap(x, y, message_icon, 16, 16, color);
        display.setCursor(x + 18, y + 14);
        display.print(counts.messages);
    }
}

void Watchy7SEG::drawSteps(){
    display.setFont(&DSEG7_Classic_Bold_25);
    // Reset step counter at midnight
    if (currentTime.Hour == 0 && currentTime.Minute == 0){
        sensor.resetStepCounter();
    }

    int x = 10;
    int y = 165;
    uint16_t color = darkMode ? GxEPD_WHITE : GxEPD_BLACK;

    bool eventMatched = false;

    // Check configured special dates from settings.h
    if (faceSettings.events != nullptr) {
        for (size_t i = 0; i < faceSettings.eventCount; i++) {
            const SpecialEvent &event = faceSettings.events[i];
            if (currentTime.Month == event.month && currentTime.Day == event.day) {
                display.drawBitmap(x, y, event.icon, 24, 24, color);
                display.setFont(&Seven_Segment10pt7b);
                display.setCursor(x + 28, y + 18);

                if (event.anniversaryBaseYear > 0) {
                    // Calculate dynamic years for anniversaries
                    int years = (currentTime.Year + 1970) - event.anniversaryBaseYear;
                    display.print(years);
                    display.print(" ");
                    display.print(event.text);
                } else {
                    // Print name with auto-truncation if too long
                    String name = event.text;
                    if (name.length() > 8) {
                        name = name.substring(0, 7) + ".";
                    }
                    display.print(name);
                }

                eventMatched = true;
                break; // Stop checking once we found today's event
            }
        }
    }

    // Default: Regular Steps Counter for all other normal days
    if (!eventMatched) {
        uint32_t stepCount = sensor.getCounter();
        display.drawBitmap(x, y, steps, 19, 23, color);
        display.setCursor(35, 190);
        display.println(stepCount);
    }
}
void Watchy7SEG::drawBattery(){
    display.drawBitmap(158, 73, battery, 37, 21, darkMode ? GxEPD_WHITE : GxEPD_BLACK);
    display.fillRect(163, 78, 27, BATTERY_SEGMENT_HEIGHT, darkMode ? GxEPD_BLACK : GxEPD_WHITE);//clear battery segments
    int8_t batteryLevel = 0;
    float VBAT = getBatteryVoltage();
    if(VBAT > 4.0){
        batteryLevel = 3;
    }
    else if(VBAT > 3.6 && VBAT <= 4.0){
        batteryLevel = 2;
    }
    else if(VBAT > 3.20 && VBAT <= 3.6){
        batteryLevel = 1;
    }
    else if(VBAT <= 3.20){
        batteryLevel = 0;
    }

    for(int8_t batterySegments = 0; batterySegments < batteryLevel; batterySegments++){
        display.fillRect(163 + (batterySegments * BATTERY_SEGMENT_SPACING), 78, BATTERY_SEGMENT_WIDTH, BATTERY_SEGMENT_HEIGHT, darkMode ? GxEPD_WHITE : GxEPD_BLACK);
    }
}

void Watchy7SEG::drawWeather(){
    refreshForecast();

    int currentTemp = 0;
    int currentId = 0;
    bool hasCurrent = currentForecast(currentTemp, currentId);
    String temperature = hasCurrent ? String(currentTemp) : String("");
    int16_t weatherConditionCode = hasCurrent ? currentId : 0;
    bool isMetric = settings.weatherUnit == "metric";

    display.setFont(&DSEG7_Classic_Bold_25);
    int16_t  x1, y1;
    uint16_t w, h;
    display.getTextBounds(temperature, 0, 0, &x1, &y1, &w, &h);
    display.setCursor(159 - w - x1, 136);
    display.println(temperature);
    if(hasCurrent){
        display.drawBitmap(165, 110, isMetric ? celsius : fahrenheit, 26, 20, darkMode ? GxEPD_WHITE : GxEPD_BLACK);
    }
    const unsigned char* weatherIcon;

    //https://openweathermap.org/weather-conditions
    if(weatherConditionCode > 801){        // Cloudy
        weatherIcon = cloudy;
    }else if(weatherConditionCode == 801){ // Few Clouds
        weatherIcon = cloudsun;
    }else if(weatherConditionCode == 800){ // Clear
        weatherIcon = sunny;
    }else if(weatherConditionCode >= 700){ // Atmosphere
        weatherIcon = atmosphere;
    }else if(weatherConditionCode >= 600){ // Snow
        weatherIcon = snow;
    }else if(weatherConditionCode >= 500){ // Rain
        weatherIcon = rain;
    }else if(weatherConditionCode >= 300){ // Drizzle
        weatherIcon = drizzle;
    }else if(weatherConditionCode >= 200){ // Thunderstorm
        weatherIcon = thunderstorm;
    }else{
        weatherIcon = chip;
    }
    
    display.drawBitmap(145, 158, weatherIcon, WEATHER_ICON_WIDTH, WEATHER_ICON_HEIGHT, darkMode ? GxEPD_WHITE : GxEPD_BLACK);
}

static int conditionRank(int id){
    if(id >= 200 && id < 300) return 9;   // thunderstorm
    if(id >= 600 && id < 700) return 8;   // snow
    if(id >= 500 && id < 600) return 7;   // rain
    if(id >= 300 && id < 400) return 6;   // drizzle
    if(id >= 700 && id < 800) return 5;   // fog, mist, haze
    if(id >= 803) return 4;               // broken and overcast clouds
    if(id == 802) return 3;               // scattered clouds
    if(id == 801) return 2;               // few clouds
    return 1;                             // clear
}

static uint8_t forecastIconFor(int id, bool night){
    if(id >= 600 && id < 700) return FC_SNOW;
    // TODO: thunderstorm (2xx) and drizzle (3xx) use the rain icon until they have their own icons
    if(id >= 200 && id < 600) return FC_RAIN;
    // TODO: fog and mist (7xx) use the cloud icon until they have their own icon
    if(id >= 700 && id < 800) return FC_CLOUD;
    if(id >= 803) return FC_CLOUD;
    if(id >= 801) return night ? FC_CLOUDMOON : FC_CLOUDSUN;
    return night ? FC_MOON : FC_SUN;
}

static const unsigned char* forecastIconBitmap(uint8_t icon){
    switch(icon){
        case FC_SUN: return forecast_sun;
        case FC_CLOUDSUN: return forecast_cloudsun;
        case FC_RAIN: return forecast_rain;
        case FC_SNOW: return forecast_snow;
        case FC_MOON: return forecast_moon;
        case FC_CLOUDMOON: return forecast_cloudmoon;
        default: return forecast_cloud;
    }
}

static int roundTemp(double t){
    return (int)(t >= 0 ? t + 0.5 : t - 0.5);
}

void Watchy7SEG::refreshForecast(){
    // Auto-refresh only in quiet hours (skip on reboots, button taps, Always-On mode, missing API key, or low battery).
    if(awakeLoopRunning || settings.weatherAPIKey == "" ||
       esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT0 ||
       !bleSleepAt(currentTime) || getBatteryVoltage() <= VBAT_SURVIVAL){
        return;
    }
    time_t now = makeTime(currentTime);
    time_t forecastMinLeft = (time_t)faceSettings.forecastMinLeftDays * 24UL * 60UL * 60UL;
    if(forecastUsable() && (time_t)forecast.slots[forecast.slotCount - 1].time - forecastNow() >= forecastMinLeft){
        return;
    }
    if(forecastAttempt != 0 && now >= forecastAttempt && now - forecastAttempt < settings.weatherUpdateInterval * 60){
        return;
    }
    forecastAttempt = now;
    fetchForecast();
}

bool Watchy7SEG::fetchForecast(){
    if(awakeLoopRunning || settings.weatherAPIKey == "" || getBatteryVoltage() <= VBAT_SURVIVAL){
        return false;
    }
    if(!connectWiFi()){
        WiFi.mode(WIFI_OFF);
        btStop();
        return false;
    }

    String url = "http://api.openweathermap.org/data/2.5/forecast?units=" + settings.weatherUnit + "&appid=" + settings.weatherAPIKey;
    if(settings.cityID != ""){
        url += "&id=" + settings.cityID;
    }else{
        url += "&lat=" + settings.lat + "&lon=" + settings.lon;
    }

    HTTPClient http;
    http.setConnectTimeout(3000);
    http.setTimeout(15000);
    http.begin(url.c_str());
    String payload = "";
    if(http.GET() == 200){
        payload = http.getString();
    }
    http.end();
    bool ok = payload != "" && parseForecast(payload);
    WiFi.mode(WIFI_OFF);
    btStop();
    return ok;
}

bool Watchy7SEG::parseForecast(const String &payload){
    ForecastData previous = forecast;
    if(!parseForecastBody(payload)){
        forecast = previous;
        return false;
    }
    return true;
}

bool Watchy7SEG::parseForecastBody(const String &payload){
    JSONVar res = JSON.parse(payload);
    if(JSON.typeof(res) == "undefined"){
        return false;
    }
    int tz = int(res["city"]["timezone"]);
    gmtOffset = tz;
    syncNTP(gmtOffset);
    RTC.read(currentTime);
    forecast.lat = (float)double(res["city"]["coord"]["lat"]);
    forecast.lon = (float)double(res["city"]["coord"]["lon"]);
    JSONVar list = res["list"];
    int n = list.length();
    if(n < 1){
        return false;
    }

    forecast.slotCount = n < 40 ? n : 40;
    for(int i = 0; i < n && i < forecast.slotCount; i++){
        ForecastSlot &s = forecast.slots[i];
        s.time = (uint32_t)int(list[i]["dt"]);
        s.temp = roundTemp(double(list[i]["main"]["temp"]));
        s.tmin = roundTemp(double(list[i]["main"]["temp_min"]));
        s.tmax = roundTemp(double(list[i]["main"]["temp_max"]));
        s.id = int(list[i]["weather"][0]["id"]);
    }
    forecast.fetchedAt = makeTime(currentTime);
    forecast.valid = true;
    return true;
}

static void sunMinutes(int year, int month, int day, double lat, double lon, int tzSeconds, int &riseMin, int &setMin){
    static const int monthStart[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    int N = monthStart[month - 1] + day;
    if(month > 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)){
        N += 1;
    }
    double g = 2 * PI / 365 * (N - 1);
    double eqt = 229.18 * (0.000075 + 0.001868 * cos(g) - 0.032077 * sin(g) - 0.014615 * cos(2 * g) - 0.040849 * sin(2 * g));
    double decl = 0.006918 - 0.399912 * cos(g) + 0.070257 * sin(g) - 0.006758 * cos(2 * g) + 0.000907 * sin(2 * g) - 0.002697 * cos(3 * g) + 0.00148 * sin(3 * g);
    double la = lat * PI / 180;
    double c = cos(90.833 * PI / 180) / (cos(la) * cos(decl)) - tan(la) * tan(decl);
    if(c > 1) c = 1;
    if(c < -1) c = -1;
    double ha = acos(c) * 180 / PI;
    double rise = 720 - 4 * (lon + ha) - eqt + tzSeconds / 60.0;
    double set = 720 - 4 * (lon - ha) - eqt + tzSeconds / 60.0;
    rise = fmod(rise, 1440);
    if(rise < 0) rise += 1440;
    set = fmod(set, 1440);
    if(set < 0) set += 1440;
    riseMin = (int)(rise + 0.5) % 1440;
    setMin = (int)(set + 0.5) % 1440;
}

time_t Watchy7SEG::forecastNow(){
    return makeTime(currentTime) - gmtOffset;
}

bool Watchy7SEG::forecastUsable(){
    if(!forecast.valid || forecast.slotCount == 0){
        return false;
    }
    return forecastNow() <= (time_t)forecast.slots[forecast.slotCount - 1].time;
}

bool Watchy7SEG::currentForecast(int &temp, int &id){
    if(!forecastUsable()){
        return false;
    }
    time_t now = forecastNow();
    int prev = -1, next = -1;
    for(int i = 0; i < forecast.slotCount; i++){
        if((time_t)forecast.slots[i].time <= now){
            prev = i;
        }else if(next < 0){
            next = i;
        }
    }
    if(prev < 0){
        temp = forecast.slots[next].temp;
        id = forecast.slots[next].id;
        return true;
    }
    if(next < 0){
        temp = forecast.slots[prev].temp;
        id = forecast.slots[prev].id;
        return true;
    }
    double span = (double)((time_t)forecast.slots[next].time - (time_t)forecast.slots[prev].time);
    double frac = (double)(now - (time_t)forecast.slots[prev].time) / span;
    temp = roundTemp(forecast.slots[prev].temp + frac * (forecast.slots[next].temp - forecast.slots[prev].temp));
    id = forecast.slots[prev].id;
    return true;
}

static int buildDays(ForecastDay days[3], const tmElements_t &today, bool &hasToday, int &todayHigh, int &todayLow){
    hasToday = false;
    todayHigh = -128;
    todayLow = 127;
    int count = 0;
    int dayY[3], dayM[3], dayD[3], dayW[3], firstId[3], bestId[3], bestRank[3], lowT[3], highT[3];
    tmElements_t midnight = today;
    midnight.Hour = 0;
    midnight.Minute = 0;
    midnight.Second = 0;
    time_t todayStart = makeTime(midnight) - gmtOffset;
    for(int i = 0; i < forecast.slotCount; i++){
        ForecastSlot &s = forecast.slots[i];
        if((time_t)s.time < todayStart){
            continue;
        }
        tmElements_t t;
        breakTime((time_t)(s.time + gmtOffset), t);
        if(t.Year == today.Year && t.Month == today.Month && t.Day == today.Day){
            hasToday = true;
            if(s.tmin < todayLow) todayLow = s.tmin;
            if(s.tmax > todayHigh) todayHigh = s.tmax;
            continue;
        }
        int d = -1;
        for(int k = 0; k < count; k++){
            if(dayY[k] == t.Year && dayM[k] == t.Month && dayD[k] == t.Day){
                d = k;
            }
        }
        if(d < 0 && count < 3){
            d = count++;
            dayY[d] = t.Year;
            dayM[d] = t.Month;
            dayD[d] = t.Day;
            dayW[d] = t.Wday;
            firstId[d] = s.id;
            bestRank[d] = -1;
            lowT[d] = 127;
            highT[d] = -128;
        }
        if(d < 0){
            continue;
        }
        if(s.tmin < lowT[d]) lowT[d] = s.tmin;
        if(s.tmax > highT[d]) highT[d] = s.tmax;
        if(t.Hour >= 9 && t.Hour <= 18 && conditionRank(s.id) > bestRank[d]){
            bestRank[d] = conditionRank(s.id);
            bestId[d] = s.id;
        }
    }
    for(int k = 0; k < count; k++){
        String name = String(dayShortStr(dayW[k]));
        name.toUpperCase();
        name.toCharArray(days[k].label, 4);
        int id = bestRank[k] >= 0 ? bestId[k] : firstId[k];
        days[k].icon = forecastIconFor(id, false);
        days[k].low = lowT[k];
        days[k].high = highT[k];
    }
    return count;
}

void Watchy7SEG::drawForecast(){
    uint16_t color = darkMode ? GxEPD_WHITE : GxEPD_BLACK;
    display.setFont(&Seven_Segment10pt7b);

    if(!forecastUsable()){
        display.setCursor(65, 105);
        display.print("NO DATA");
        return;
    }

    // Today's date and the days that still have data
    tmElements_t today;
    breakTime(forecastNow() + gmtOffset, today);
    ForecastDay days[3];
    bool hasToday = false;
    int todayHigh = 0, todayLow = 0;
    int dayCount = buildDays(days, today, hasToday, todayHigh, todayLow);

    // Header: today's high and low
    if(hasToday){
        display.setCursor(5, 15);
        display.print("H");
        display.print(todayHigh);
        display.print(" L");
        display.print(todayLow);
    }

    // Sun row: sunrise left, sunset right, in local time for today
    int riseMin = 0, setMin = 0;
    sunMinutes(today.Year + 1970, today.Month, today.Day, forecast.lat, forecast.lon, gmtOffset, riseMin, setMin);
    display.drawBitmap(5, 22, forecast_sunrise, 20, 20, color);
    display.setCursor(30, 38);
    if(riseMin / 60 < 10){
        display.print("0");
    }
    display.print(riseMin / 60);
    display.print(":");
    if(riseMin % 60 < 10){
        display.print("0");
    }
    display.print(riseMin % 60);
    display.drawBitmap(110, 22, forecast_sunset, 20, 20, color);
    display.setCursor(135, 38);
    if(setMin / 60 < 10){
        display.print("0");
    }
    display.print(setMin / 60);
    display.print(":");
    if(setMin % 60 < 10){
        display.print("0");
    }
    display.print(setMin % 60);
    display.drawFastHLine(0, 46, 200, color);

    // Hourly strip: next six 3-hour steps after now, 33 px columns
    time_t now = forecastNow();
    int start = 0;
    while(start < forecast.slotCount && (time_t)forecast.slots[start].time <= now){
        start++;
    }
    for(int i = 0; i < 6 && start + i < forecast.slotCount; i++){
        ForecastSlot &slot = forecast.slots[start + i];
        tmElements_t t;
        breakTime((time_t)(slot.time + gmtOffset), t);
        int x = 2 + i * 33;
        display.setCursor(x + 6, 62);
        if(t.Hour < 10){
            display.print("0");
        }
        display.print((int)t.Hour);
        display.drawBitmap(x + 6, 66, forecastIconBitmap(forecastIconFor(slot.id, t.Hour < 6 || t.Hour >= 19)), 20, 20, color);
        display.setCursor(x + 1, 104);
        display.print((int)slot.temp);
        display.print(settings.weatherUnit == "metric" ? "C" : "F");
    }
    display.drawFastHLine(0, 110, 200, color);

    // Daily row: three days, 66 px columns
    for(int i = 0; i < dayCount; i++){
        int x = 5 + i * 66;
        display.setCursor(x + 18, 126);
        display.print(days[i].label);
        display.drawBitmap(x + 23, 130, forecastIconBitmap(days[i].icon), 20, 20, color);
        display.setCursor(x + 8, 170);
        display.print((int)days[i].low);
        display.print("/");
        display.print((int)days[i].high);
    }

    // Footer
    long ageMinutes = (long)(makeTime(currentTime) - forecast.fetchedAt) / 60;
    if(ageMinutes < 0){
        ageMinutes = 0;
    }
    display.setCursor(5, 192);
    display.print("UPD ");
    if(ageMinutes < 60){
        display.print((int)ageMinutes);
        display.print("M AGO");
    }else{
        display.print((int)(ageMinutes / 60));
        display.print("H AGO");
    }
}

void Watchy7SEG::handleButtonPress() {
    // Ask the ESP32 hardware directly for the full 64-bit wake-up pin mask
    uint64_t wakeupBit = esp_sleep_get_ext1_wakeup_status();

    // Any button press closes the preview. A quick DOWN press also toggles it back open.
    bool previewWasOpen = previewOpen;
    previewOpen = false;

    // While the forecast is open, only UP does anything (closes it)
    if (forecastOpen) {
        if (wakeupBit & UP_BTN_MASK) {
            forecastOpen = false;
            RTC.read(currentTime);
            showWatchFace(false);
        }
        return;
    }

    // DOWN on the watch face: hold for 1 s to open always-on mode, a quick press toggles the preview
    if ((wakeupBit & DOWN_BTN_MASK) && guiState == WATCHFACE_STATE) {
        const unsigned long DOWN_LONG_PRESS_MS = 1000;
        pinMode(DOWN_BTN_PIN, INPUT);
        unsigned long pressedAt = millis();
        while (digitalRead(DOWN_BTN_PIN) == HIGH && millis() - pressedAt < DOWN_LONG_PRESS_MS) {
            delay(10);
        }
        if (digitalRead(DOWN_BTN_PIN) == HIGH) {
            if (getBatteryVoltage() > VBAT_SURVIVAL) {
                runAwake();
            } else {
                RTC.read(currentTime);
                showWatchFace(false);
            }
            return;
        }
        RTC.read(currentTime);
        previewOpen = !previewWasOpen;
        previewTicks = -1;
        showWatchFace(false);
        return;
    }

    // UP on the watch face opens the forecast
    if ((wakeupBit & UP_BTN_MASK) && guiState == WATCHFACE_STATE) {
        RTC.read(currentTime);
        if(!forecastUsable()){
            forecastAttempt = makeTime(currentTime);
            fetchForecast();
        }
        forecastOpen = true;
        forecastTicks = -1;
        showWatchFace(false);
        return;
    }

    // Check if the top-left button (Back button) was pressed
    if (wakeupBit & BACK_BTN_MASK) {
        // Toggle dark mode state
        darkMode = !darkMode;

        // The ESP32 just woke up and its memory is blank (1970).
        // Read the time from the physical RTC chip before redrawing!
        RTC.read(currentTime);

        // Redraw the watch face immediately
        showWatchFace(true); 
    } else {
        // Pass other buttons to Watchy's default handler (like the menu)
        Watchy::handleButtonPress();
    }
}

void Watchy7SEG::drawBleScreen(uint32_t passkey){
    display.setFullWindow();
    display.fillScreen(GxEPD_BLACK);
    display.setFont(&FreeMonoBold9pt7b);
    display.setTextColor(GxEPD_WHITE);
    display.drawBitmap(175, 5, bluetooth, 13, 21, GxEPD_WHITE);
    display.setCursor(10, 35);
    display.print("BLE Pairing");
    display.setCursor(10, 58);
    display.print(ANCS_DEVICE_NAME);
    display.setCursor(10, 102);
    display.print("Passkey:");
    char code[8];
    snprintf(code, sizeof(code), "%06lu", (unsigned long)passkey);
    display.setTextSize(2);
    display.setCursor(10, 144);
    display.print(code);
    display.setTextSize(1);
    display.epd2.setBusyCallback(0); // no light sleep during refresh, it drops the BLE link
    display.display(false);
    display.epd2.setBusyCallback(WatchyDisplay::busyCallback);
}

// One sync window from deep sleep: advertise, hold any link for a few seconds, then sleep the radio
void Watchy7SEG::runBleCycle(){
    if (bleBonded == 0) {
        return;
    }
    const unsigned long ADV_TIMEOUT_MS     = 30000;
    const unsigned long SUBSCRIBED_HOLD_MS = 5000;
    const unsigned long LINKED_MAX_MS      = 15000;

    if (!ancsBleStart(true)) {
        bleBonded = 0;
        return;
    }
    bleBonded = 1;
    unsigned long started = millis();
    unsigned long linkedAt = 0;
    unsigned long subscribedAt = 0;
    while (!linkedAt ? (millis() - started < ADV_TIMEOUT_MS) : (millis() - linkedAt < LINKED_MAX_MS)) {
        ancsBleProcess();
        if (ancsBleConnected()) {
            if (!linkedAt) {
                linkedAt = millis();
            }
            if (ancsBleSubscribed()) {
                if (!subscribedAt) {
                    subscribedAt = millis();
                } else if (millis() - subscribedAt >= SUBSCRIBED_HOLD_MS && !ancsBleBusy()) {
                    break;
                }
            }
        } else if (linkedAt) {
            break;
        }
        delay(50);
    }

    bool newCall = false;
    if (ancsBleSubscribed()) {
        AncsCounts counts;
        ancsBleCounts(counts);
        newCall = counts.calls > bleCountCalls;
        bleCountCalls = counts.calls;
        bleCountMessages = counts.messages;
        bleCountAlerts = counts.alerts;
        previewCount = ancsBlePreview(previewItems, ANCS_PREVIEW_MAX);
    }

    ancsBleSleep();
    if (newCall && getBatteryVoltage() > VBAT_SURVIVAL) {
        vibMotor(75, 4);
    }
}

void Watchy7SEG::showAwakeFace(bool partialRefresh){
    display.epd2.setBusyCallback(0); // no light sleep during refresh, it drops the BLE link
    showWatchFace(partialRefresh);
    display.epd2.setBusyCallback(WatchyDisplay::busyCallback);
}

// Stays awake with Bluetooth on until MENU is pressed. Runs inside handleButtonPress,
// so init() never reaches deepSleep() while this loop is active.
void Watchy7SEG::runAwake(){
    awakeLoopRunning = true;
    pinMode(UP_BTN_PIN, INPUT);
    pinMode(BACK_BTN_PIN, INPUT);
    pinMode(MENU_BTN_PIN, INPUT);

    bool upLast = digitalRead(UP_BTN_PIN) == HIGH;
    bool backLast = digitalRead(BACK_BTN_PIN) == HIGH;
    bool menuLast = digitalRead(MENU_BTN_PIN) == HIGH;

    bool pairView = false;
    bool linked = false;
    uint32_t passkey = 0;
    AncsCounts counts = {0, 0, 0};

    RTC.read(currentTime);
    int lastMinute = currentTime.Minute;
    ancsBleStart();
    unsigned long lastRtcPoll = millis();
    showAwakeFace(false);

    while (true) {
        ancsBleProcess();

        bool upNow = digitalRead(UP_BTN_PIN) == HIGH;
        bool backNow = digitalRead(BACK_BTN_PIN) == HIGH;
        bool menuNow = digitalRead(MENU_BTN_PIN) == HIGH;

        if (menuNow && !menuLast) {
            break;
        }

        bool redrawFace = false;
        bool fullFace = false;
        bool minuteTick = false;
        bool justOpened = false;

        if (upNow && !upLast && !pairView) {
            if (forecastOpen) {
                forecastOpen = false;
            } else {
                RTC.read(currentTime);
                if (!forecastUsable()) {
                    forecastAttempt = makeTime(currentTime);
                    fetchForecast();
                }
                forecastOpen = true;
                forecastTicks = -1;
                justOpened = true;
            }
            redrawFace = true;
            fullFace = true;
        }
        upLast = upNow;

        if (backNow && !backLast) {
            darkMode = !darkMode;
            redrawFace = true;
            fullFace = true;
        }
        backLast = backNow;
        menuLast = menuNow;

        if (millis() - lastRtcPoll >= 1000) {
            lastRtcPoll = millis();
            RTC.read(currentTime);
            if (currentTime.Minute != lastMinute) {
                lastMinute = currentTime.Minute;
                if (getBatteryVoltage() <= VBAT_SURVIVAL) {
                    break;
                }
                redrawFace = true;
                minuteTick = true;
                if (currentTime.Minute == 0 && !bleSleepAt(currentTime) && settings.vibrateOClock) {
                    vibMotor(75, 4);
                }
            }
        }

        bool nowLinked = ancsBleConnected();
        uint32_t nowPasskey = ancsBlePasskey();
        AncsCounts nowCounts;
        ancsBleCounts(nowCounts);
        bool passkeyChanged = nowPasskey != passkey;
        bool bleChanged = nowLinked != linked || passkeyChanged ||
            nowCounts.calls != counts.calls || nowCounts.messages != counts.messages ||
            nowCounts.alerts != counts.alerts;
        linked = nowLinked;
        passkey = nowPasskey;
        counts = nowCounts;

        bool nowPairView = passkey != 0;
        bool pairChanged = nowPairView != pairView;
        pairView = nowPairView;

        int ticksBefore = forecastTicks;
        if (pairView) {
            if (passkeyChanged || pairChanged) {
                drawBleScreen(passkey);
            }
        } else if (pairChanged) {
            showAwakeFace(false);
        } else if (redrawFace || bleChanged) {
            showAwakeFace(!fullFace);
        }
        // The forecast closes after two minute ticks, so only minute redraws may advance it
        if (!minuteTick && !justOpened) {
            forecastTicks = ticksBefore;
        }
        delay(50);
    }

    if (ancsBleSubscribed()) {
        AncsCounts finalCounts;
        ancsBleCounts(finalCounts);
        bleCountCalls = finalCounts.calls;
        bleCountMessages = finalCounts.messages;
        bleCountAlerts = finalCounts.alerts;
        previewCount = ancsBlePreview(previewItems, ANCS_PREVIEW_MAX);
    }
    bleBonded = ancsBleHasBond() ? 1 : 0;
    ancsBleSleep();
    awakeLoopRunning = false;
    RTC.read(currentTime);
    showAwakeFace(false);
}