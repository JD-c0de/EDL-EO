#include <Arduino.h>
#include <LCD.h>

#define USER_LED_PIN  9 // Pin correct

#define SW2_PIN       4 // Pin correct
#define SW1_PIN       3 // Pin correct

#define OSC_IN_PIN    2 // Pin correct
#define RANGE_SEL_PIN 7 // Pin correct

#define MCP_RESET_PIN 8 // Pin correct

LCD lcd(MCP_RESET_PIN);

unsigned long prevOscInt = 0;
unsigned long oscPeriod;

typedef enum ranges{
  range_nF,
  range_uF,
  outOfRange,
  noCap
} Range_t;

Range_t range = range_nF;
bool autoRange = true;
volatile bool oscOff = false;

unsigned long updatePeriod = 1000;
unsigned long prevUpdate;
int startupCounter = 10;
bool oscRestartPending = false;
unsigned long oscRestartStarted;
bool sw2LastReading;
bool sw2StableState;
unsigned long sw2LastChange;

// set oscillator range
void setRange(Range_t r){
  range = r;
  switch (range){ // Might need to change this since some resistor pairs are different
    case noCap:{
      digitalWrite(RANGE_SEL_PIN, LOW);
    } break;

    case range_nF:{
      digitalWrite(RANGE_SEL_PIN, HIGH); // CHANGED: LOW to HIGH
    } break;

    case range_uF:{
      digitalWrite(RANGE_SEL_PIN, LOW); // CHANGED: HIGH to LOW
    } break;
    
    case outOfRange:{
      digitalWrite(RANGE_SEL_PIN, HIGH);
    } break;

    default:{
    } break;
  }
}

// function to compute the capacity from the oscillation period
float compute_c(){
  Serial.print("Osc period: ");
  Serial.println(oscPeriod);
  float c = 1.443*oscPeriod;

  if(range == range_uF){
    c /= 1000;
  }
  else{
    c /= 100;
  }

  if(autoRange){
    switch (range){
      case noCap:{
        if(c > 1) setRange(range_nF);
      } //break; // Might need a break; 

      case range_nF:{
        if(c < 1) setRange(noCap);
        if(c >= 1000){
          setRange(range_uF);
          c /= 1000;
        }
      } break;

      case range_uF:{
        if(c < 1) {
          setRange(range_nF);
          c *= 1000;
          if(c < 1) setRange(noCap);
        }
        else{
          if(c >= 200) setRange(outOfRange);
        }
      } break;
      
      case outOfRange:{
        if(c < 200) setRange(range_uF);
        if(c < 1) {
          setRange(range_nF);
          c *= 1000;
          if(c < 1) setRange(noCap);
        }
      } break;
    }
  }
  else{
    setRange(range_nF);
  }

#ifdef DEBUG
  Serial.print("range: ");
  switch (range){
    case noCap:{
      Serial.println(F("No cap"));
    } break;
    case range_nF:{
      Serial.println(F("nF"));
    } break;
    case range_uF:{
      Serial.println(F("µF"));
    } break;
    case outOfRange:{
      Serial.println(F("out of range"));
    } break;
    default:{
    } break;
  }
#endif
  return c;
}

void serialPrintC(float c){
  switch (range){
    case noCap:{
      Serial.println("No cap");
    } break;

    case range_nF:{
      Serial.print(c);
      Serial.println(" nF");
    } break;

    case range_uF:{
      Serial.print(c);
      Serial.println(" µF");
    } break;
    
    case outOfRange:{
      Serial.println("Out of range");
    } break;

    default:{
    } break;
  }
}

// oscillator interrupt isr
void osc_int(void){
  noInterrupts();
  EIFR = bit(INTF0);     //clear interrupt flag
  unsigned long now = micros();
  oscPeriod = (unsigned long) now - prevOscInt;
  prevOscInt = now;
  if(oscPeriod<20){
    oscOff = true;
    detachInterrupt(digitalPinToInterrupt(OSC_IN_PIN));
  }
  else{
    interrupts();
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println(F("Setup..."));

  // IO setup
  pinMode(SW1_PIN, INPUT);
  pinMode(SW2_PIN, INPUT);
  sw2LastReading = digitalRead(SW2_PIN);
  sw2StableState = sw2LastReading;
  sw2LastChange = millis();
  pinMode(USER_LED_PIN, OUTPUT);
  digitalWrite(USER_LED_PIN, HIGH);

  // display setup
  lcd.begin();
  lcd.setBacklight(true);

  // oscillator setup
  prevOscInt = micros();
  pinMode(OSC_IN_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(OSC_IN_PIN), &osc_int, RISING);

  pinMode(RANGE_SEL_PIN, OUTPUT);
  setRange(range_uF);

  pinMode(SW2_PIN, INPUT);

  lcd.write("Starting ", 0, 0);
  prevUpdate = millis();      

  compute_c();
  while((startupCounter--) > 0){
    lcd.write(".");
    float c = compute_c();
    if(c > 1){
      startupCounter = 0;
      Serial.print("break: ");
      Serial.println(c);
    }
    EIFR = bit(INTF0);
    oscOff = false;
    attachInterrupt(digitalPinToInterrupt(OSC_IN_PIN), &osc_int, RISING); 
    interrupts();
    delay(1000);
  }


  digitalWrite(USER_LED_PIN, LOW);
  Serial.println(F("Done"));
}

void loop() {
  // CHANGED: made code non-blocking to fix LCD Backlight toggle
  unsigned long now = millis();

  bool sw2Reading = digitalRead(SW2_PIN);
  if(sw2Reading != sw2LastReading){
    sw2LastReading = sw2Reading;
    sw2LastChange = now;
  }
  if(now - sw2LastChange >= 30 && sw2Reading != sw2StableState){
    sw2StableState = sw2Reading;
    if(sw2StableState == LOW){
      lcd.setBacklight(!lcd.getBacklight());
    }
  }

  // update display every "updatePeriod" ms
  if(!oscRestartPending && now - prevUpdate >= updatePeriod){
    prevUpdate = now;

    float c = compute_c();
    serialPrintC(c);

    char msg[16];
    char accMsg[16];
    uint16_t val1 = floor(c);
    uint16_t val2 = ((uint16_t)round(c*10)) % 10; // Could change the floor() to round() for more accuracy
    if(range == range_nF){
      sprintf(msg, "%d.%d nF", val1, val2);
      sprintf(accMsg, "acc:+-57.7 pF");
    }
    if(range == range_uF){
      sprintf(msg, "%d.%d uF", val1, val2);
      sprintf(accMsg, "acc:+-6.45 nF");
    }
    lcd.clear();
    lcd.write(msg, 0, 0); // Write capacitor value message
    lcd.write(accMsg, 1, 0); // CHANGED: Add accuracy message
  }

  // oscillator interrupts turned of because when no cap is present, osc freq. is to high
  // CHANGED: made code non-blocking to fix LCD Backlight toggle
  if(oscOff){
    oscOff = false;
    Serial.println("osc off");
    char msg[] = "Insert capacitor";
    lcd.clear();
    lcd.write(msg, 0, 0);

    // let's try again
    oscRestartPending = true;
    oscRestartStarted = now;
  }

  if(oscRestartPending && now - oscRestartStarted >= 1000){
    EIFR = bit(INTF0);
    prevOscInt = micros() - 100;
    attachInterrupt(digitalPinToInterrupt(OSC_IN_PIN), &osc_int, RISING);
    interrupts();
    oscRestartPending = false;
  }
}