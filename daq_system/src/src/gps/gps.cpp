#include "gps.h"

#include <SD.h>

#include <cstdio>

#include "../config.h"
#include "../datastruct/dataTypes.h"
#include "../fileInformation/file.h"
#include "../hud/hud.h"
#include "../sdCard/sdCard.h"
#include "../statusLED/statusLED.h"
SFE_UBLOX_GNSS myGNSS;
// serial pins on 7/8

// Initializations
uint8_t GPS_fixType = 0;

uint8_t GPS_month = 1;
uint8_t GPS_day = 1;
uint8_t GPS_hour = 1;
uint8_t GPS_minute = 30;
uint8_t GPS_seconds = 25;
uint16_t GPS_year = 2026;

uint16_t year_data = 0;
uint8_t month_data = 1;
uint8_t day_data = 1;
uint8_t hour_data = 1;
uint8_t min_data = 30;
uint8_t sec_data = 25;

float GPS_speed = 0.0f;
float GPS_latRaw = 0.0f;
float GPS_headingRaw = 0.0f;
float GPS_longRaw = 0.0f;

uint32_t gpsTimer = millis();

bool GPS_timesend = false;
bool EN_GPS = true;
bool GPS_active = false;


volatile bool newGPSData = false;

void gpsPVTCallback(UBX_NAV_PVT_data_t *pvt) {
    GPS_fixType = pvt->fixType;

    month_data = pvt->month;
    day_data = pvt->day;
    hour_data = pvt->hour;
    min_data = pvt->min;
    sec_data = pvt->sec;
    year_data = pvt->year;

    GPS_latRaw = pvt->lat;
    GPS_longRaw = pvt->lon;
    GPS_headingRaw = pvt->headMot;
    GPS_speed = pvt->gSpeed;

    Serial.println("CALLBACK FIRED");
    Serial.println(pvt->fixType);


    newGPSData = true;
}

void timezoneAdjust(uint16_t& year, uint8_t& month, uint8_t& day,
                    uint8_t& hour) {
    // Make a signed copy for calculation
    int16_t signedHour = (int16_t)hour;
    signedHour += TIMEZONE_OFFSET;  // negative offsets are safe now

    // Days in each month
    uint8_t daysInMonth[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0))
        daysInMonth[1] = 29;

    // Backward rollover only (hour < 0 → previous day)
    while (signedHour < 0) {
        signedHour += 24;
        day--;
    }

    // Handle day < 1 → previous month/year
    while (day < 1) {
        month--;
        if (month < 1) {
            month = 12;
            year--;
        }
        day += daysInMonth[month - 1];
    }

    // Write the adjusted hour back to the original unsigned variable
    hour = (uint8_t)signedHour;
}

// Function Definitions
void dateTime(uint16_t* date, uint16_t* time) {
    if (ENABLE_PROFILING) {
        Serial.printf("%d: dateTime\n", millis());
    }
    uint16_t year;
    uint8_t month, day, hour, minute, second;

    if (GPS_active) {
        year = myGNSS.packetUBXNAVPVT->data.year;
        month = myGNSS.packetUBXNAVPVT->data.month;
        day = myGNSS.packetUBXNAVPVT->data.day;
        hour = myGNSS.packetUBXNAVPVT->data.hour;
        minute = myGNSS.packetUBXNAVPVT->data.min;
        second = myGNSS.packetUBXNAVPVT->data.sec;
        timezoneAdjust(year, month, day, hour);

    } else {  // default if no fix.
        year = 2030;
        month = 3;
        day = 1;
        hour = 13;
        minute = 0;
        second = 0;
    }

    *date = FAT_DATE(year, month, day);
    // Return time using FAT_TIME macro to format fields
    *time = FAT_TIME(hour, minute, second);
}

// TODO: Cleanup this function
void handleGPS() {
    //uint8_t fixType = GPS_fixType;
    uint8_t fixType = myGNSS.getFixType();
    if (ENABLE_PROFILING) {
        Serial.printf("\t\t%d: getFixType\n", millis());
    }

    /*GPS_year = year_data;
    GPS_month = month_data;
    GPS_day = day_data;
    GPS_hour = hour_data;
    GPS_minute = min_data;
    GPS_seconds = sec_data;*/
    GPS_year = myGNSS.getYear();
    GPS_month = myGNSS.getMonth();
    GPS_day = myGNSS.getDay();
    GPS_hour = myGNSS.getHour();
    GPS_minute = myGNSS.getMinute();
    GPS_seconds = myGNSS.getSecond();
    if (ENABLE_PROFILING) {
        Serial.printf("\t\t%d: getTime\n", millis());
    }
    GPS_timesend = true;
    bool hasFix = (fixType == 2 || fixType == 3);  // 2D or better fix
    if (ENABLE_PROFILING) {
        Serial.printf("\t\t%d: if hasFix\n", millis());
    }
    if (hasFix) {
        if (GPS_active == false) {
            if (ENABLE_PROFILING) {
                Serial.printf("\t\t%d: updateGPSStatus\n", millis());
            }
            updateGPSStatus(GPS_STATUS_HAS_FIX);
            if (ENABLE_PROFILING) {
                Serial.printf("\t\t%d: getting date\n", millis());
            }

            if (ENABLE_PROFILING) {
                Serial.printf("\t\t%d: timezoneAdjust\n", millis());
            }
            timezoneAdjust(GPS_year, GPS_month, GPS_day, GPS_hour);
            Serial.println("GPS fix found");

            digitalWrite(STATUS_PIN, HIGH);
            delay(1000);
            statusLED = true;
        }
        GPS_active = true;
    }
}

void gpsData() {
    if (EN_GPS && GPS_timesend && GPS_active) {
        float lat = (float)myGNSS.getLatitude() * 0.0000001;
        float lon = (float)myGNSS.getLongitude() * 0.0000001;
        float heading = (float)myGNSS.getHeading() * 0.00001;
        // speed in mm/s to km/h
        GPS_speed = myGNSS.getGroundSpeed() * 0.0036;

        // Convert latitude and longitude to DDMM.MMMM format because that's
        // what the old library did And that's what the bin parser library
        // expects
        int lat_deg = (int)lat;
        float lat_min = (lat - lat_deg) * 60.0;
        lat = lat_deg * 100 + lat_min;

        int lon_deg = (int)lon;
        float lon_min = (lon - lon_deg) * 60.0;
        lon = lon_deg * 100 + lon_min;
        if (lon < 0) {
            lon = -lon;
        }

        buffPush(GPS_LATITUDE, lat);
        buffPush(GPS_LAT, (unsigned long)(lat >= 0 ? 'N' : 'S'));

        buffPush(GPS_LONGITUTE, lon);
        buffPush(GPS_LON, (unsigned long)(lon >= 0 ? 'E' : 'W'));

        buffPush(GPS_ANGLE, (heading));

        // GPS speed is in mm/s, convert to km/h

        buffPush(GPS_SPEED, GPS_speed);

        buffPush(GPS_DAYMONTHYEAR,
                 (unsigned long)((GPS_day << 16) + (GPS_month << 8) + (GPS_year % 100)));
        buffPush(GPS_SECONDMINUTEHOUR,
                 (unsigned long)((GPS_seconds << 16) + (GPS_minute << 8) + (GPS_hour)));
        GPS_timesend = false;
    }
}

void gps() {
    
    /*myGNSS.checkUblox();
    myGNSS.checkCallbacks();*/

    /*if (millis() - gpsTimer < (GPS_INTERVAL - 1)) {
        //return;
    }*/

    //static u_int32_t pvt = 0;
    
    gpsTimer = millis();

    if (ENABLE_PROFILING || ENABLE_GPS_PROFILING) {
        Serial.printf("\t%d: getPVT\n", millis());
    }

    bool newInfo = myGNSS.getPVT();  // Continuously check for new GPS data.

    if(!newInfo) {
       //return;
       Serial.println("\nno new info\n");
       
    }
    else {
        Serial.println("\nNEW INFO RECEIVED\n");
        //pvt++;
    }

    /*if(!newGPSData) {
       //return;
       Serial.println("no info");
    }
    else {
        Serial.println("\nNEW INFO RECEIVED\n");
    } */
    if (ENABLE_PROFILING || ENABLE_GPS_PROFILING) {
        Serial.printf("\t%d: handleGPS\n", millis());
    }
    handleGPS();
    if (ENABLE_PROFILING || ENABLE_GPS_PROFILING) {
        Serial.printf("\t%d: gpsData\n", millis());
    }
    gpsData(); 
    
    /*static uint32_t lastPrint = 0;
    static uint32_t pvtCount = 0;

    bool newInfo = myGNSS.getPVT();

    if (newInfo) {
        pvtCount++;

        handleGPS();
        gpsData();
    }

    // Print once every second
    if (millis() - lastPrint >= 1000) {
        lastPrint = millis();

        Serial.print("PVT packets/sec: ");
        Serial.println(pvtCount);

        pvtCount = 0;
    }*/

}
