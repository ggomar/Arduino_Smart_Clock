#include <TM1637Display.h>
#include <RTClib.h>
#include <DHT.h>

// Pins
#define TM1637_CLK 2
#define TM1637_DIO 3
#define DHT_PIN 4
#define BUZZER_PIN 5
#define BTN_SET 6
#define BTN_INC 7
#define BTN_DEC 8

// Display & Sensors
TM1637Display display(TM1637_CLK, TM1637_DIO);
RTC_DS3231 rtc;
DHT dht(DHT_PIN, DHT22);

// Global Variables
bool colonState = false;
unsigned long lastBlink = 0;
unsigned long lastModeChange = 0;
unsigned long lastAlarmCheck = 0;
int currentMode = 0; // 0=Time, 1=Date, 2=Year, 3=Temp

// Alarm Variables
int alarmHour = 12;
int alarmMinute = 0;
bool alarmEnabled = false;
bool alarmTriggered = false;
unsigned long alarmStartTime = 0;
bool alarmSettingMode = false;
int alarmSettingStep = 0; // 0=Hours, 1=Minutes
const unsigned long ALARM_DURATION = 15000; // 15 seconds

// Time/Date Setting Variables
bool settingMode = false;
int settingStep = 0; // 0=Hours, 1=Minutes, 2=Day, 3=Month, 4=Year, 5=Exit

void setup() {
  Serial.begin(9600);
  display.setBrightness(7);
  dht.begin();
  
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(BTN_SET, INPUT_PULLUP);
  pinMode(BTN_INC, INPUT_PULLUP);
  pinMode(BTN_DEC, INPUT_PULLUP);

  if (!rtc.begin()) {
    Serial.println("RTC not found!");
    while(1);
  }
  
  // Auto-adjust time from computer (only needed once)
  // rtc.adjust(DateTime(F(_DATE), F(TIME_)));
}

void loop() {
  DateTime now = rtc.now();
  float temp = dht.readTemperature();

  // Blinking colon (every 500ms)
  if (millis() - lastBlink >= 500) {
    colonState = !colonState;
    lastBlink = millis();
  }

  // Mode switching (Time→Date→Year→Temp)
  if (!settingMode && !alarmSettingMode) {
    if (millis() - lastModeChange >= 10000 && currentMode == 0) {
      currentMode = 1;
      lastModeChange = millis();
    } else if (millis() - lastModeChange >= 3000 && currentMode == 1) {
      currentMode = 2;
      lastModeChange = millis();
    } else if (millis() - lastModeChange >= 2000 && currentMode == 2) {
      currentMode = 3;
      lastModeChange = millis();
    } else if (millis() - lastModeChange >= 3000 && currentMode == 3) {
      currentMode = 0;
      lastModeChange = millis();
    }
  }

  // Display current mode
  if (alarmSettingMode) {
    displayAlarmTime();
  } else if (settingMode) {
    displaySettingMode(now);
  } else {
    switch(currentMode) {
      case 0: displayTime(now.hour(), now.minute()); break;
      case 1: displayDate(now.day(), now.month()); break;
      case 2: displayYear(now.year()); break;
      case 3: displayTemp(temp); break;
    }
  }

  // Check alarm every second
  if (millis() - lastAlarmCheck >= 1000) {
    checkAlarm(now.hour(), now.minute());
    lastAlarmCheck = millis();
  }

  checkButtons(now);
}

// Display Functions
void displayTime(int hours, int minutes) {
  uint8_t segments[4];
  segments[0] = display.encodeDigit(hours / 10);
  segments[1] = display.encodeDigit(hours % 10) | (colonState ? 0x80 : 0);
  segments[2] = display.encodeDigit(minutes / 10);
  segments[3] = display.encodeDigit(minutes % 10);
  display.setSegments(segments);
}

void displayDate(int day, int month) {
  uint8_t segments[4];
  segments[0] = display.encodeDigit(day / 10);
  segments[1] = display.encodeDigit(day % 10);
  segments[2] = display.encodeDigit(month / 10) | 0x80; // Add dot separator
  segments[3] = display.encodeDigit(month % 10);
  display.setSegments(segments);
}

void displayYear(int year) {
  uint8_t segments[4];
  segments[0] = display.encodeDigit((year / 1000) % 10);
  segments[1] = display.encodeDigit((year / 100) % 10);
  segments[2] = display.encodeDigit((year / 10) % 10);
  segments[3] = display.encodeDigit(year % 10);
  display.setSegments(segments);
}

void displayTemp(float temp) {
  int intTemp = round(temp);
  uint8_t segments[4];
  segments[0] = display.encodeDigit(intTemp / 10);
  segments[1] = display.encodeDigit(intTemp % 10);
  segments[2] = 0b01100011; // Degree symbol
  segments[3] = 0b00111001; // 'C' for Celsius
  display.setSegments(segments);
}

void displayAlarmTime() {
  uint8_t segments[4];
  segments[0] = display.encodeDigit(alarmHour / 10);
  segments[1] = display.encodeDigit(alarmHour % 10) | (colonState ? 0x80 : 0);
  segments[2] = display.encodeDigit(alarmMinute / 10);
  segments[3] = display.encodeDigit(alarmMinute % 10);
  display.setSegments(segments);
}

void displaySettingMode(DateTime now) {
  switch(settingStep) {
    case 0: displayTime(now.hour(), now.minute()); break;
    case 1: displayTime(now.hour(), now.minute()); break;
    case 2: displayDate(now.day(), now.month()); break;
    case 3: displayDate(now.day(), now.month()); break;
    case 4: displayYear(now.year()); break;
  }
}

void checkAlarm(int currentHour, int currentMinute) {
  // Check if alarm should trigger
  if (alarmEnabled && !alarmTriggered && 
      currentHour == alarmHour && currentMinute == alarmMinute) {
    alarmTriggered = true;
    alarmStartTime = millis();
    tone(BUZZER_PIN, 1000);
    Serial.println("ALARM TRIGGERED!");
  }
  
  // Check if alarm should stop (after duration or time changes)
  if (alarmTriggered) {
    if ((millis() - alarmStartTime >= ALARM_DURATION) || 
        (currentHour != alarmHour || currentMinute != alarmMinute)) {
      alarmTriggered = false;
      noTone(BUZZER_PIN);
      Serial.println("ALARM STOPPED");
    }
  }
}

void checkButtons(DateTime now) {
  static unsigned long decPressTime = 0;
  const int longPressDuration = 1000;

  // SET Button (D6) - Cycle through settings
  if (digitalRead(BTN_SET) == LOW) {
    delay(50);
    if (alarmSettingMode) {
      alarmSettingStep = (alarmSettingStep + 1) % 2;
      if (alarmSettingStep == 0) {
        alarmSettingMode = false;
        alarmEnabled = true;
      }
    } else {
      settingMode = true;
      settingStep = (settingStep + 1) % 6;
      if (settingStep == 5) settingMode = false;
    }
    while(digitalRead(BTN_SET) == LOW);
  }

  // INC Button (D7) - Increase values
  if (digitalRead(BTN_INC) == LOW) {
    delay(50);
    if (alarmSettingMode) {
      if (alarmSettingStep == 0) alarmHour = (alarmHour + 1) % 24;
      else alarmMinute = (alarmMinute + 1) % 60;
    } else if (settingMode) {
      switch(settingStep) {
        case 0: rtc.adjust(DateTime(now.year(), now.month(), now.day(), 
                                  (now.hour() + 1) % 24, now.minute(), 0)); break;
        case 1: rtc.adjust(DateTime(now.year(), now.month(), now.day(), 
                                  now.hour(), (now.minute() + 1) % 60, 0)); break;
        case 2: rtc.adjust(DateTime(now.year(), now.month(), now.day() + 1, 
                                  now.hour(), now.minute(), 0)); break;
        case 3: rtc.adjust(DateTime(now.year(), now.month() + 1, now.day(), 
                                  now.hour(), now.minute(), 0)); break;
        case 4: rtc.adjust(DateTime(now.year() + 1, now.month(), now.day(), 
                                  now.hour(), now.minute(), 0)); break;
      }
    }
    while(digitalRead(BTN_INC) == LOW);
  }

  // DEC Button (D8) - Decrease values or toggle alarm
  if (digitalRead(BTN_DEC) == LOW) {
    if (decPressTime == 0) decPressTime = millis();
    
    if (millis() - decPressTime > longPressDuration) {
      // Long press - enter alarm setting mode
      if (!alarmSettingMode && !settingMode) {
        alarmSettingMode = true;
        alarmSettingStep = 0;
      }
    }
  } else {
    if (decPressTime > 0) {
      // Short press action
      if (millis() - decPressTime < longPressDuration) {
        if (alarmSettingMode) {
          if (alarmSettingStep == 0) alarmHour = (alarmHour - 1 + 24) % 24;
          else alarmMinute = (alarmMinute - 1 + 60) % 60;
        } else if (settingMode) {
          switch(settingStep) {
            case 0: rtc.adjust(DateTime(now.year(), now.month(), now.day(), 
                                    (now.hour() - 1 + 24) % 24, now.minute(), 0)); break;
            case 1: rtc.adjust(DateTime(now.year(), now.month(), now.day(), 
                                    now.hour(), (now.minute() - 1 + 60) % 60, 0)); break;
            case 2: rtc.adjust(DateTime(now.year(), now.month(), max(1, now.day() - 1), 
                                    now.hour(), now.minute(), 0)); break;
            case 3: rtc.adjust(DateTime(now.year(), max(1, now.month() - 1), now.day(), 
                                    now.hour(), now.minute(), 0)); break;
            case 4: rtc.adjust(DateTime(max(2000, now.year() - 1), now.month(), now.day(), 
                                    now.hour(), now.minute(), 0)); break;
          }
        } else {
          // Toggle alarm on/off when not in any setting mode
          alarmEnabled = !alarmEnabled;
          // Show alarm status on display
          if (alarmEnabled) {
            display.showNumberDec(1, false, 1, 3); // Show "1" for on
          } else {
            display.showNumberDec(0, false, 1, 3); // Show "0" for off
          }
          delay(1000); // Show status for 1 second
        }
      }
      decPressTime = 0;
    }
  }
}