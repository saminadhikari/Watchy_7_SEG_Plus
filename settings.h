#ifndef SETTINGS_H
#define SETTINGS_H

// Weather Settings
#define CITY_ID "5128581" // New York City https://openweathermap.org/current#cityid

// You can also use LAT,LON for your location instead of CITY_ID, but not both
//#define LAT "40.7127" // New York City, Looked up on https://www.latlong.net/
//#define LON "-74.0059"

#ifdef CITY_ID
    #define OPENWEATHERMAP_URL "http://api.openweathermap.org/data/2.5/weather?id={cityID}&lang={lang}&units={units}&appid={apiKey}" // open weather api using city ID
#else
    #define OPENWEATHERMAP_URL "http://api.openweathermap.org/data/2.5/weather?lat={lat}&lon={lon}&lang={lang}&units={units}&appid={apiKey}" // open weather api using lat lon
#endif

#define OPENWEATHERMAP_APIKEY "" // Add your own API key from https://openweathermap.org/api
#define TEMP_UNIT "metric" // metric = Celsius, imperial = Fahrenheit
#define TEMP_LANG "en"
#define WEATHER_UPDATE_INTERVAL 30 // minimum retry interval in minutes (must be > 5)

// NTP Settings
#define NTP_SERVER "pool.ntp.org"
#define GMT_OFFSET_SEC 3600 * -5 // New York is UTC-5 EST (-4 EDT), updated from weather data

// BLE (iOS ANCS) & Forecast Schedule Settings
#define BLE_CYCLE_INTERVAL_MIN 10 // Deep-sleep BLE sync interval in minutes
#define BLE_SLEEP_START_HOUR   22 // Quiet hours start (0-23); set equal to END to disable
#define BLE_SLEEP_END_HOUR     8  // Quiet hours end (0-23): BLE & hourly buzz pause, forecast refetches allowed
#define FORECAST_MIN_LEFT_DAYS 4  // Background forecast refetch threshold (days remaining in 5-day forecast)

// Special Dates (optional: replaces the step counter on matching dates)
// Set to 1 and add entries below using cake_icon, ring_icon, heart_icon, or dog_icon from icons.h.
#define ENABLE_SPECIAL_EVENTS 0

#if ENABLE_SPECIAL_EVENTS
static const SpecialEvent specialEvents[] = {
    // {month, day, "Label", icon, anniversaryBaseYear (0 for birthdays)}
    {1,  1,  "New Year", cake_icon,  0},
    {6,  15, "yrs",      ring_icon,  2020},
    {2,  14, "Val",      heart_icon, 0},
};
#endif

watchySettings settings{
    #ifdef CITY_ID
        .cityID = CITY_ID,
    #else
        .cityID = "",
        .lat = LAT,
        .lon = LON,
    #endif
    .weatherAPIKey = OPENWEATHERMAP_APIKEY,
    .weatherURL = OPENWEATHERMAP_URL,
    .weatherUnit = TEMP_UNIT,
    .weatherLang = TEMP_LANG,
    .weatherUpdateInterval = WEATHER_UPDATE_INTERVAL,
    .ntpServer = NTP_SERVER,
    .gmtOffset = GMT_OFFSET_SEC,
    .vibrateOClock = true,
};

extern const FaceSettings faceSettings = {
    .bleCycleIntervalMin = BLE_CYCLE_INTERVAL_MIN,
    .bleSleepStartHour = BLE_SLEEP_START_HOUR,
    .bleSleepEndHour = BLE_SLEEP_END_HOUR,
    .forecastMinLeftDays = FORECAST_MIN_LEFT_DAYS,
    #if ENABLE_SPECIAL_EVENTS
        .events = specialEvents,
        .eventCount = sizeof(specialEvents) / sizeof(specialEvents[0]),
    #else
        .events = nullptr,
        .eventCount = 0,
    #endif
};

#endif
