// Performer Arduino
// A3 -> receive sensor signal from conductor SEND IR LED
// D3 -> resistor -> ACK IR LED long leg, ACK IR LED short leg -> GND
//
// Calibration mode:
//   This Arduino blinks ACK IR LED every 5 seconds for conductor ACK calibration.
//   At the same time, calibrate this performer receiver:
//     When conductor SEND IR is ON, send 'O' from this Serial Monitor.
//     When conductor SEND IR is OFF, send 'F' from this Serial Monitor.
//   After calibration, send 's' to start receive mode.
//
// Receive mode:
//   Detects a short IR pulse from conductor and sends ACK back.

const int RX_PIN = A3;
const int ACK_LED_PIN = 3;

const int MEASURE_TIME_MS = 1000;
const int MIN_PULSE_MS = 14;
const int MAX_PULSE_MS = 600;
const int ACK_PULSE_MS = 200;

int irOnValue = 0;
int irOffValue = 0;
int threshold = 0;

bool hasOnValue = false;
bool hasOffValue = false;
bool calibrationDone = false;
bool receiveMode = false;
bool lightMakesValueLower = true;

bool ackIrState = true;
unsigned long lastToggleTime = 0;

int readAverage(int pin, int ms) {
  long sum = 0;
  int count = 0;
  unsigned long start = millis();

  while (millis() - start < ms) {
    sum += analogRead(pin);
    count++;
    delay(5);
  }

  if (count == 0) return 0;
  return sum / count;
}

bool isSignalDetected() {
  int raw = analogRead(RX_PIN);

  if (lightMakesValueLower) {
    return raw <= threshold;
  } else {
    return raw >= threshold;
  }
}

void calculateCalibration() {
  threshold = (irOnValue + irOffValue) / 2;
  lightMakesValueLower = (irOnValue < irOffValue);
  calibrationDone = true;

  Serial.println("RECEIVE CALIBRATION FINISHED");
  Serial.print("IR ON value = ");
  Serial.println(irOnValue);
  Serial.print("IR OFF value = ");
  Serial.println(irOffValue);
  Serial.print("threshold = ");
  Serial.println(threshold);

  if (lightMakesValueLower) {
    Serial.println("mode: IR makes value LOWER");
  } else {
    Serial.println("mode: IR makes value HIGHER");
  }

  Serial.println("Send 's' to start receive mode");
}

void checkCalibrationCommand(char c) {
  if (c == 'O' || c == 'o') {
    Serial.println("Measuring conductor SEND IR ON value...");
    irOnValue = readAverage(RX_PIN, MEASURE_TIME_MS);
    hasOnValue = true;
    Serial.print("IR ON value = ");
    Serial.println(irOnValue);
  }

  if (c == 'F' || c == 'f') {
    Serial.println("Measuring conductor SEND IR OFF value...");
    irOffValue = readAverage(RX_PIN, MEASURE_TIME_MS);
    hasOffValue = true;
    Serial.print("IR OFF value = ");
    Serial.println(irOffValue);
  }

  if (hasOnValue && hasOffValue && !calibrationDone) {
    calculateCalibration();
  }
}

void startReceiveMode() {
  if (!calibrationDone) {
    Serial.println("Receive calibration is not finished. Send O/F first.");
    return;
  }

  receiveMode = true;
  digitalWrite(ACK_LED_PIN, LOW);
  Serial.println("RECEIVE MODE START");
  delay(500);
}

void checkSerialCommand() {
  while (Serial.available() > 0) {
    char c = Serial.read();

    if (!calibrationDone) {
      checkCalibrationCommand(c);
    }

    if (c == 's' || c == 'S') {
      startReceiveMode();
    }
  }
}

void updateCalibrationBlink() {
  if (millis() - lastToggleTime >= 5000) {
    ackIrState = !ackIrState;
    digitalWrite(ACK_LED_PIN, ackIrState ? HIGH : LOW);
    lastToggleTime = millis();

    if (ackIrState) {
      Serial.println("ACK IR ON");
    } else {
      Serial.println("ACK IR OFF");
    }
  }
}

void sendAck() {
  digitalWrite(ACK_LED_PIN, HIGH);
  delay(ACK_PULSE_MS);
  digitalWrite(ACK_LED_PIN, LOW);
}

void waitUntilSignalOff() {
  while (isSignalDetected()) {
    delay(5);
  }
}

void checkReceiveSignal() {
  if (!isSignalDetected()) {
    return;
  }

  unsigned long start = millis();

  while (isSignalDetected() && millis() - start <= MAX_PULSE_MS) {
    delay(5);
  }

  unsigned long pulseWidth = millis() - start;

  if (pulseWidth >= MIN_PULSE_MS && pulseWidth <= MAX_PULSE_MS) {
    Serial.print("RECEIVED pulse ms = ");
    Serial.println(pulseWidth);

    sendAck();
    Serial.println("ACK SENT");
  } else {
    Serial.print("IGNORED pulse ms = ");
    Serial.println(pulseWidth);
    waitUntilSignalOff();
  }

  delay(200);
}

void setup() {
  Serial.begin(9600);

  pinMode(ACK_LED_PIN, OUTPUT);
  digitalWrite(ACK_LED_PIN, LOW);

  delay(1000);

  Serial.println("PERFORMER START");
  Serial.println("CALIBRATION MODE");
  Serial.println("This Arduino blinks ACK IR every 5 seconds.");
  Serial.println("When conductor SEND IR is ON, send 'O'.");
  Serial.println("When conductor SEND IR is OFF, send 'F'.");
  Serial.println("After receive calibration, send 's' to start receive mode.");

  ackIrState = true;
  digitalWrite(ACK_LED_PIN, HIGH);
  lastToggleTime = millis();
  Serial.println("ACK IR ON");
}

void loop() {
  checkSerialCommand();

  if (!receiveMode) {
    updateCalibrationBlink();
    return;
  }

  checkReceiveSignal();
}