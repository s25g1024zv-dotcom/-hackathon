// Conductor Arduino
// D3 -> resistor -> SEND IR LED long leg, SEND IR LED short leg -> GND
// A3 -> ACK receive sensor signal
//
// Calibration mode:
//   This Arduino blinks SEND IR LED every 5 seconds for performer calibration.
//   At the same time, calibrate this conductor ACK receiver:
//     When performer ACK LED is ON, send 'O' from this Serial Monitor.
//     When performer ACK LED is OFF, send 'F' from this Serial Monitor.
//   After calibration, send 's' to start communication mode.
//
// Communication mode:
//   Sends a short IR pulse to performer.
//   Waits for ACK from performer.

const int SEND_LED_PIN = 3;
const int ACK_RX_PIN = A3;

const int MEASURE_TIME_MS = 1000;
const int SEND_PULSE_MS = 200;
const int SEND_INTERVAL_MS = 1000;
const int ACK_WAIT_MS = 700;
const int ACK_MIN_PULSE_MS = 14;
const int ACK_MAX_PULSE_MS = 459;

bool calibrationMode = true;
bool communicationMode = false;

bool sendIrState = true;
unsigned long lastToggleTime = 0;

int ackOnValue = 0;
int ackOffValue = 0;
int ackThreshold = 0;

bool hasAckOnValue = false;
bool hasAckOffValue = false;
bool ackCalibrationDone = false;
bool ackLightMakesValueLower = true;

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

bool isAckDetected() {
  int raw = analogRead(ACK_RX_PIN);

  if (ackLightMakesValueLower) {
    return raw <= ackThreshold;
  } else {
    return raw >= ackThreshold;
  }
}

void calculateAckCalibration() {
  ackThreshold = (ackOnValue + ackOffValue) / 2;
  ackLightMakesValueLower = (ackOnValue < ackOffValue);
  ackCalibrationDone = true;

  Serial.println("ACK CALIBRATION FINISHED");
  Serial.print("ACK ON value = ");
  Serial.println(ackOnValue);
  Serial.print("ACK OFF value = ");
  Serial.println(ackOffValue);
  Serial.print("ACK threshold = ");
  Serial.println(ackThreshold);

  if (ackLightMakesValueLower) {
    Serial.println("ACK mode: IR makes value LOWER");
  } else {
    Serial.println("ACK mode: IR makes value HIGHER");
  }

  Serial.println("Send 's' to start communication mode");
}

void checkCalibrationCommand(char c) {
  if (c == 'O' || c == 'o') {
    Serial.println("Measuring ACK IR ON value...");
    ackOnValue = readAverage(ACK_RX_PIN, MEASURE_TIME_MS);
    hasAckOnValue = true;
    Serial.print("ACK ON value = ");
    Serial.println(ackOnValue);
  }

  if (c == 'F' || c == 'f') {
    Serial.println("Measuring ACK IR OFF value...");
    ackOffValue = readAverage(ACK_RX_PIN, MEASURE_TIME_MS);
    hasAckOffValue = true;
    Serial.print("ACK OFF value = ");
    Serial.println(ackOffValue);
  }

  if (hasAckOnValue && hasAckOffValue && !ackCalibrationDone) {
    calculateAckCalibration();
  }
}

void startCommunicationMode() {
  if (!ackCalibrationDone) {
    Serial.println("ACK calibration is not finished. Send O/F first.");
    return;
  }

  calibrationMode = false;
  communicationMode = true;
  digitalWrite(SEND_LED_PIN, LOW);

  Serial.println("COMMUNICATION MODE START");
  delay(500);
}

void checkSerialCommand() {
  while (Serial.available() > 0) {
    char c = Serial.read();

    if (calibrationMode) {
      checkCalibrationCommand(c);
    }

    if (c == 's' || c == 'S') {
      startCommunicationMode();
    }
  }
}

void updateCalibrationBlink() {
  if (millis() - lastToggleTime >= 5000) {
    sendIrState = !sendIrState;
    digitalWrite(SEND_LED_PIN, sendIrState ? HIGH : LOW);
    lastToggleTime = millis();

    if (sendIrState) {
      Serial.println("SEND IR ON");
    } else {
      Serial.println("SEND IR OFF");
    }
  }
}

void sendSignal() {
  Serial.println("SEND");
  digitalWrite(SEND_LED_PIN, HIGH);
  delay(SEND_PULSE_MS);
  digitalWrite(SEND_LED_PIN, LOW);
}

bool waitForAck() {
  unsigned long waitStart = millis();

  while (millis() - waitStart < ACK_WAIT_MS) {
    if (!isAckDetected()) {
      delay(2);
      continue;
    }

    unsigned long pulseStart = millis();

    while (isAckDetected() && millis() - pulseStart <= ACK_MAX_PULSE_MS) {
      delay(5);
    }

    unsigned long pulseWidth = millis() - pulseStart;

    if (pulseWidth >= ACK_MIN_PULSE_MS && pulseWidth <= ACK_MAX_PULSE_MS) {
      Serial.print("ACK RECEIVED pulse ms = ");
      Serial.println(pulseWidth);
      return true;
    }

    Serial.print("ACK IGNORED pulse ms = ");
    Serial.println(pulseWidth);
  }

  return false;
}

void setup() {
  Serial.begin(9600);

  pinMode(SEND_LED_PIN, OUTPUT);
  digitalWrite(SEND_LED_PIN, LOW);

  delay(1000);

  Serial.println("CONDUCTOR START");
  Serial.println("CALIBRATION MODE");
  Serial.println("This Arduino blinks SEND IR every 5 seconds.");
  Serial.println("When performer ACK IR is ON, send 'O'.");
  Serial.println("When performer ACK IR is OFF, send 'F'.");
  Serial.println("After ACK calibration, send 's' to start communication.");

  sendIrState = true;
  digitalWrite(SEND_LED_PIN, HIGH);
  lastToggleTime = millis();
  Serial.println("SEND IR ON");
}

void loop() {
  checkSerialCommand();

  if (calibrationMode) {
    updateCalibrationBlink();
    return;
  }

  if (communicationMode) {
    sendSignal();

    if (!waitForAck()) {
      Serial.println("ACK NOT RECEIVED");
    }

    delay(SEND_INTERVAL_MS - SEND_PULSE_MS);
  }
}