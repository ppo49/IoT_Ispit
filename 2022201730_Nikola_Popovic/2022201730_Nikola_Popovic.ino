#include <DHT.h>
#include <Servo.h>
#include <SoftwareSerial.h>

#define PIN_PHOTO       A0
#define PIN_RELAY_LED   2
#define PIN_BUTTON      3
#define PIN_RELAY_VENT  4
#define PIN_DHT         5
#define PIN_PIR         6
#define PIN_PIR_LED     7
#define PIN_HC_TRIG     8
#define PIN_HC_ECHO     9
#define PIN_SERVO       10
#define PIN_ESP_RX      11
#define PIN_ESP_TX      12

#define DHT_TYPE        DHT11
#define TEMP_ON         30.0
#define TEMP_OFF        24.0
#define PIR_LED_TIMEOUT 10000UL
#define DHT_INTERVAL    2000UL
#define PHOTO_INTERVAL  2000UL
#define HC_INTERVAL     200UL     
#define GARAGE_DIST_CM  10        
#define REPORT_INTERVAL 1200UL 
#define SERVO_MOVE_MS_OPEN   330UL   
#define SERVO_MOVE_MS_CLOSE  500UL   

DHT   dht(PIN_DHT, DHT_TYPE);
Servo garageServo;
/*SoftwareSerial espSerial(PIN_ESP_RX, PIN_ESP_TX);*/

//LED
bool autoModeLED    = true;
bool ledState       = false;
unsigned long lastPhotoRead = 0;

//Ventilacija
bool autoModeVent   = true;
bool ventState      = false;
unsigned long lastDHTRead   = 0;

//PIR
bool autoModePIR    = false;
bool pirLedState    = false;
unsigned long pirLedOnTime  = 0;

//Garaza
bool autoModeGarage = true;
bool garageOpen     = false;
unsigned long lastHCRead    = 0;


unsigned long lastReport    = 0;
int garageOpenCount         = 0;  // ukupno otvaranja
int motionCount             = 0;  // ukupno detekcija pokreta
float lastTemp              = 0;
int lastBrightness          = 0;

//Servo stanje
bool servoRunning    = false;
int  servoDirection  = 0;        
unsigned long servoStartTime = 0;


void updateServo() {
  if (!servoRunning) return;
  unsigned long moveTime = (servoDirection == 0) ? SERVO_MOVE_MS_OPEN : SERVO_MOVE_MS_CLOSE;
  if (millis() - servoStartTime >= moveTime) {
    garageServo.write(91);
    servoRunning = false;
  }
}



void setLED(bool on) {
  ledState = on;
  digitalWrite(PIN_RELAY_LED, on ? LOW : HIGH);
}

void setVent(bool on) {
  ventState = on;
  digitalWrite(PIN_RELAY_VENT, on ? LOW : HIGH);
}

void setPIRLed(bool on) {
  pirLedState = on;
  digitalWrite(PIN_PIR_LED, on ? HIGH : LOW);
  if (on) {
    pirLedOnTime = millis();
    motionCount++;                  // broji detekcije
  }
}

void setGarage(bool open) {
  if (garageOpen == open) return;
  garageOpen = open;

  if (open) {
    garageServo.write(0);      // brzo u jednom smeru
    servoDirection = 0;
    servoRunning   = true;
    servoStartTime = millis();
    Serial.println(">> Garazna vrata OTVORENA");
    garageOpenCount++;
    Serial.println("EVT:GARAGE_OPEN");
  } else {
    garageServo.write(180);     
    servoDirection = 180;
    servoRunning   = true;
    servoStartTime = millis();
    Serial.println(">> Garazna vrata ZATVORENA");
  }
}



long readDistanceCM() {
  // HARDVERSKI FIX ZA JEFTINE SENZORE: 
  // Prisilno postavljamo ECHO na OUTPUT i LOW da ispraznimo zaostali šum, pa ga vraćamo na INPUT
  pinMode(PIN_HC_ECHO, OUTPUT);
  digitalWrite(PIN_HC_ECHO, LOW);
  delayMicroseconds(2);
  pinMode(PIN_HC_ECHO, INPUT);

  // Standardno slanje okidača
  digitalWrite(PIN_HC_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_HC_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_HC_TRIG, LOW);

  // Timeout je smanjen na 20ms (~3.4 metra) da kod ne bi čekao predugo ako senzor blokira
  long duration = pulseIn(PIN_HC_ECHO, HIGH, 20000UL); 
  
  if (duration == 0) return -1; // -1 označava grešku/timeout senzora
  return duration / 58;
}




void processCommand(String cmd) {
  cmd.trim();

  if (cmd == "von") {
    autoModeVent = true;
    Serial.println(">> Auto-vent UKLJUCEN");
  } else if (cmd == "voff") {
    autoModeVent = false;
    setVent(false);
    Serial.println(">> Auto-vent ISKLJUCEN");
  } else if (cmd == "pon") {
    autoModePIR = true;
    autoModeLED = false;
    setLED(false);
    Serial.println(">> Auto-PIR UKLJUCEN, auto-LED UGASEN");
  } else if (cmd == "poff") {
    autoModePIR = false;
    autoModeLED = true;
    setPIRLed(false);
    Serial.println(">> Auto-PIR ISKLJUCEN");
  } else if (cmd == "gon") {
    autoModeGarage = true;
    Serial.println(">> Auto-garaza UKLJUCENA");
  } else if (cmd == "goff") {
    autoModeGarage = false;
    setGarage(false);
    Serial.println(">> Auto-garaza ISKLJUCENA");
  } else if (cmd == "lon") {
    autoModeLED = true;
    Serial.println(">> Auto-LED UKLJUCEN");
  } else if (cmd == "loff") {
    autoModeLED = false;
    setLED(false);
    Serial.println(">> Auto-LED ISKLJUCEN");
  } else {
    Serial.print(">> Nepoznata komanda: ");
    Serial.println(cmd);
  }
}




void handleSerial() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    processCommand(cmd);
  }

}



void handlePIR() {
  if (!autoModePIR) return;

  bool motion = digitalRead(PIN_PIR) == HIGH;

  if (motion) {
    if (!pirLedState) {             // samo pri prvoj detekciji
      setPIRLed(true);
      Serial.println(">> Pokret detektovan!");
      Serial.println("EVT:MOTION"); // Python salje email
    } else {
      pirLedOnTime = millis();      // resetuj tajmer bez ponovnog emaila
    }
  }

  if (pirLedState && !motion) {
    if (millis() - pirLedOnTime >= PIR_LED_TIMEOUT) {
      setPIRLed(false);
      Serial.println(">> PIR LED ugasena (timeout)");
    }
  }
}



void handleDHT() {
  if (millis() - lastDHTRead < DHT_INTERVAL) return;
  lastDHTRead = millis();
  if (!autoModeVent) return;

  float temp = dht.readTemperature();
  if (isnan(temp)) {
    Serial.println("DHT11 greska citanja!");
    return;
  }
  //1.
  lastTemp = temp;  
  /*
  Serial.print("Temperatura: ");
  Serial.print(temp);
  Serial.println(" C");*/

  if (!ventState && temp > TEMP_ON) {
    setVent(true);
    Serial.println(">> Ventilator UKLJUCEN");
  } else if (ventState && temp < TEMP_OFF) {
    setVent(false);
    Serial.println(">> Ventilator UGASEN");
  }
}




void handleGarage() {
  if (!autoModeGarage) return;
  if (servoRunning) return;       
  if (millis() - lastHCRead < HC_INTERVAL) return;
  lastHCRead = millis();

  long dist = readDistanceCM();
  
  // Ako je senzor vratio -1 (zaglupeo se ili je timeout), ignoriši ovo očitavanje
  if (dist == -1) {
    Serial.println("Senzor blokiran (timeout)... preskačem.");
    return; 
  }

  // Ignorišemo i prevelike distance (sum)
  if (dist > 400) return;
  /*
  Serial.print("Distanca: ");
  Serial.print(dist);
  Serial.println(" cm");*/

  static int rukaPrisutnaBrojac = 0;
  static int rukaSklonjenaBrojac = 0;
  const int POTREBNO_POTVRDA = 2; 

  // Ruka je ispred senzora
  if (dist <= GARAGE_DIST_CM) {
    rukaPrisutnaBrojac++;
    rukaSklonjenaBrojac = 0;

    if (rukaPrisutnaBrojac >= POTREBNO_POTVRDA) {
      rukaPrisutnaBrojac = 0;
      if (!garageOpen) {
        setGarage(true);
      }
    }
  } 
  // Ruka je sklonjena
  else {
    rukaSklonjenaBrojac++;
    rukaPrisutnaBrojac = 0;

    if (rukaSklonjenaBrojac >= POTREBNO_POTVRDA) {
      rukaSklonjenaBrojac = 0;
      if (garageOpen) {
        setGarage(false);
      }
    }
  }
}

void sendReport() {
  if (millis() - lastReport < REPORT_INTERVAL) return;
  lastReport = millis();

  Serial.print("Temp: "); Serial.print(lastTemp); Serial.print("C | ");
  Serial.print("Svetlo: "); Serial.print(lastBrightness); Serial.print("% | ");
  Serial.print("Garaza: "); Serial.print(garageOpenCount); Serial.print(" | ");
  Serial.print("Pokret: "); Serial.println(motionCount);
  
  Serial.print("DATA:");
  Serial.print(lastTemp);
  Serial.print(",");
  Serial.print(lastBrightness);
  Serial.print(",");
  Serial.print(garageOpenCount);
  Serial.print(",");
  Serial.println(motionCount);
}


void setup() {
  pinMode(PIN_PHOTO,      INPUT);
  pinMode(PIN_RELAY_LED,  OUTPUT);
  pinMode(PIN_RELAY_VENT, OUTPUT);
  pinMode(PIN_BUTTON,     INPUT_PULLUP);
  pinMode(PIN_PIR,        INPUT);
  pinMode(PIN_PIR_LED,    OUTPUT);
  pinMode(PIN_HC_TRIG,    OUTPUT);
  pinMode(PIN_HC_ECHO,    INPUT);

  garageServo.attach(PIN_SERVO);

  setLED(false);
  setVent(false);
  setPIRLed(false);
  setGarage(false);
  garageServo.write(90); 

  dht.begin();
  Serial.begin(9600);

  Serial.println("Komande:");
  Serial.println("  lon/loff  - auto LED");
  Serial.println("  von/voff  - auto ventilacija");
  Serial.println("  pon/poff  - auto PIR detekcija");
  Serial.println("  gon/goff  - auto garaza");
  
}



void loop() {
  handleSerial();
  updateServo(); 

  //Dugme (osvetljenje)
  if (digitalRead(PIN_BUTTON) == LOW) {
    delay(50);

    if (digitalRead(PIN_BUTTON) == LOW) {

      autoModeLED = !autoModeLED;

      if (!autoModeLED) {
        setLED(!ledState);
      }

      while (digitalRead(PIN_BUTTON) == LOW);
      delay(50);
    }
  }

  //Auto LED (fotootpornik)
  if (autoModeLED) {
    if (millis() - lastPhotoRead >= PHOTO_INTERVAL) {
      lastPhotoRead = millis();
      int raw        = analogRead(PIN_PHOTO);
      int brightness = map(raw, 0, 1023, 0, 100);
     //2.
      lastBrightness = constrain(map(raw, 0, 1023, 0, 100), 0, 100);
      /*
      Serial.print("Svetlost: ");
      Serial.print(brightness);
      Serial.println("%");*/
      setLED(brightness < 30);
    }
  }

  handleDHT();
  handlePIR();
  handleGarage();
  sendReport();
}

