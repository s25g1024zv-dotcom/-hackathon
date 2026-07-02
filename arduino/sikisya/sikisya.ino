#include <Arduino.h>

// ================================================================
// 指揮者 Arduino: ACK確認後にGO信号を送る版
// ================================================================
// 使い方:
// 1台テスト: PLAYER_COUNT = 1
// 4台本番  : PLAYER_COUNT = 4
//
// 流れ:
// 1. 7,6,5,4,3,2,1,0 を送る
// 2. 各拍ごとに演奏者ACKを確認する
// 3. 全演奏者のACKが全部そろったらGO信号を送る
// 4. 4拍待ってから演奏フェーズの拍信号を送り始める

const int PLAYER_COUNT = 1; // 1台テストなら1、本番4台なら4に変更

const int MAX_PLAYERS = 4;

const int IR_TX_PINS[MAX_PLAYERS] = {
  2, // P0: 指揮者 -> 演奏者0
  3, // P1: 指揮者 -> 演奏者1
  4, // P2: 指揮者 -> 演奏者2
  5  // P3: 指揮者 -> 演奏者3
};

const int IR_ACK_PINS[MAX_PLAYERS] = {
  A5, // P0: 演奏者0 -> 指揮者 ACK
  A4, // P1: 演奏者1 -> 指揮者 ACK
  A3, // P2: 演奏者2 -> 指揮者 ACK
  A2  // P3: 演奏者3 -> 指揮者 ACK
};

int BPM = 88;
unsigned long beat_interval_ms = 60000UL / BPM;

const int BIT_TIME = 20;
const int ACK_TIMEOUT_MS = 900;
const int ACK_THRESHOLD = 300;
const bool ACK_ACTIVE_LOW = true;

const int COUNTIN_BEATS = 8;
const int MAX_RETRY = 3;
const int GO_CODE = 7; // GO待機状態で受け取った7を演奏開始合図として扱う

const int SCORE_LEN = 32;
const int STAGGER_BEATS = 4;
const int PERFORMANCE_BEATS = SCORE_LEN + (PLAYER_COUNT - 1) * STAGGER_BEATS;

// バーコード機能は必要なときだけtrueにする
const bool USE_BARCODE = true;
const int BARCODE_PIN_A = A1;
const int BARCODE_PIN_B = A0;
int thresholdLowA = 0;
int thresholdHighA = 0;
int thresholdLowB = 0;
bool barcodeTriggered = false;

int currentBeat = 0;
int performanceBeatCount = 0;

void sendIRPacket(int pin, int data) {
  digitalWrite(pin, HIGH);
  delay(BIT_TIME);

  for (int i = 2; i >= 0; i--) {
    int bitVal = (data >> i) & 0x01;
    digitalWrite(pin, bitVal ? HIGH : LOW);
    delay(BIT_TIME);
  }

  digitalWrite(pin, LOW);
  delay(BIT_TIME);
}

bool isAckDetected(int ackPin) {
  int raw = analogRead(ackPin);

  if (ACK_ACTIVE_LOW) {
    return raw < ACK_THRESHOLD;
  }

  return raw > ACK_THRESHOLD;
}

void waitAckEnd(int ackPin) {
  unsigned long start = millis();

  while (isAckDetected(ackPin)) {
    delay(1);
    if (millis() - start > 200) {
      break;
    }
  }
}

int receiveAck(int ackPin) {
  waitAckEnd(ackPin);

  unsigned long start = millis();

  while (!isAckDetected(ackPin)) {
    if (millis() - start > ACK_TIMEOUT_MS) {
      return -1;
    }
  }

  delay(BIT_TIME + (BIT_TIME / 2) - 2);

  int decoded = 0;

  for (int i = 2; i >= 0; i--) {
    int high = 0;

    for (int s = 0; s < 3; s++) {
      if (isAckDetected(ackPin)) {
        high++;
      }
      if (s < 2) {
        delay(2);
      }
    }

    int bitVal = (high >= 2) ? 1 : 0;
    decoded |= (bitVal << i);

    delay(BIT_TIME - 4);
  }

  waitAckEnd(ackPin);
  return decoded;
}

bool sendBeatAndWaitAck(int playerIndex, int beat) {
  Serial.print("P");
  Serial.print(playerIndex);
  Serial.print(" send: ");
  Serial.println(beat);

  sendIRPacket(IR_TX_PINS[playerIndex], beat);

  int ack = receiveAck(IR_ACK_PINS[playerIndex]);

  if (ack < 0) {
    Serial.print("P");
    Serial.print(playerIndex);
    Serial.println(" ACK timeout");
    return false;
  }

  if (ack != beat) {
    Serial.print("P");
    Serial.print(playerIndex);
    Serial.print(" ACK mismatch: got ");
    Serial.print(ack);
    Serial.print(", expected ");
    Serial.println(beat);
    return false;
  }

  Serial.print("P");
  Serial.print(playerIndex);
  Serial.print(" ACK OK: ");
  Serial.println(ack);
  return true;
}

bool runCountIn() {
  for (int beat = 7; beat >= 0; beat--) {
    unsigned long beatStart = millis();

    Serial.print("CountIn beat: ");
    Serial.println(beat);

    for (int i = 0; i < PLAYER_COUNT; i++) {
      if (!sendBeatAndWaitAck(i, beat)) {
        return false;
      }
      delay(20);
    }

    unsigned long elapsed = millis() - beatStart;
    if (elapsed < beat_interval_ms) {
      delay(beat_interval_ms - elapsed);
    }
  }

  return true;
}

void sendGoSignal() {
  Serial.println("All ACK OK. Sending GO signal.");

  // GOを少しだけ複数回送る。演奏者側はGO受信後しばらく無視時間を作るので誤演奏しない。
  for (int repeat = 0; repeat < 3; repeat++) {
    for (int i = 0; i < PLAYER_COUNT; i++) {
      Serial.print("GO -> P");
      Serial.println(i);
      sendIRPacket(IR_TX_PINS[i], GO_CODE);
      delay(25);
    }
    delay(80);
  }
}

void calibrateBarcodeSensors() {
  if (!USE_BARCODE) {
    return;
  }

  Serial.println("Barcode calibration start.");
  Serial.println("Show white/black to sensors, then press Enter.");

  int minA = 1023;
  int maxA = 0;
  int minB = 1023;
  int maxB = 0;

  while (Serial.available() > 0) {
    Serial.read();
  }

  while (true) {
    int valA = analogRead(BARCODE_PIN_A);
    int valB = analogRead(BARCODE_PIN_B);

    if (valA < minA) minA = valA;
    if (valA > maxA) maxA = valA;
    if (valB < minB) minB = valB;
    if (valB > maxB) maxB = valB;

    if (Serial.available() > 0) {
      char c = Serial.read();
      if (c == '\n' || c == '\r') {
        break;
      }
    }
  }

  thresholdLowA = minA + (maxA - minA) * 0.3;
  thresholdHighA = minA + (maxA - minA) * 0.7;
  thresholdLowB = minB + (maxB - minB) * 0.4;

  Serial.println("Barcode calibration done.");
}

void readBarcodeAndUpdateBPM() {
  if (!USE_BARCODE) {
    return;
  }

  int valA = analogRead(BARCODE_PIN_A);
  int valB = analogRead(BARCODE_PIN_B);

  if (valA < thresholdLowA) {
    barcodeTriggered = false;
    return;
  }

  if (barcodeTriggered) {
    return;
  }

  bool isMinusMode = (valB > thresholdLowB);
  int bpmChange = 0;

  if (valA > thresholdHighA) {
    bpmChange = 10;
  } else if (valA > thresholdLowA) {
    bpmChange = 1;
  }

  if (isMinusMode) {
    bpmChange = -bpmChange;
  }

  if (bpmChange != 0) {
    BPM += bpmChange;
    BPM = constrain(BPM, 40, 240);
    beat_interval_ms = 60000UL / BPM;

    Serial.print("BPM changed: ");
    Serial.println(BPM);
    barcodeTriggered = true;
  }
}

void setup() {
  Serial.begin(9600);

  for (int i = 0; i < PLAYER_COUNT; i++) {
    pinMode(IR_TX_PINS[i], OUTPUT);
    digitalWrite(IR_TX_PINS[i], LOW);
    pinMode(IR_ACK_PINS[i], INPUT);
  }

  pinMode(BARCODE_PIN_A, INPUT);
  pinMode(BARCODE_PIN_B, INPUT);

  Serial.println("CONDUCTOR GO VERSION START");
  Serial.print("PLAYER_COUNT = ");
  Serial.println(PLAYER_COUNT);
  Serial.println("P0: TX D2 / ACK A5");
  Serial.println("P1: TX D3 / ACK A4");
  Serial.println("P2: TX D4 / ACK A3");
  Serial.println("P3: TX D5 / ACK A2");

  calibrateBarcodeSensors();

  bool countinSuccess = false;

  for (int attempt = 1; attempt <= MAX_RETRY; attempt++) {
    Serial.print("CountIn attempt ");
    Serial.print(attempt);
    Serial.print(" / ");
    Serial.println(MAX_RETRY);

    countinSuccess = runCountIn();

    if (countinSuccess) {
      Serial.println("CountIn OK.");
      break;
    }

    Serial.println("CountIn FAILED. Retry.");
  }

  if (!countinSuccess) {
    Serial.println("ERROR: CountIn failed 3 times. Halt.");
    while (true) {}
  }

  sendGoSignal();

  Serial.println("Wait 4 beats before performance clock.");
  for (int i = 0; i < 4; i++) {
    unsigned long beatStart = millis();

    Serial.print("Wait beat: ");
    Serial.println(i + 1);

    unsigned long elapsed = millis() - beatStart;
    if (elapsed < beat_interval_ms) {
      delay(beat_interval_ms - elapsed);
    }
  }

  Serial.println("Performance clock start.");
}

void loop() {
  unsigned long startTime = millis();

  readBarcodeAndUpdateBPM();

  for (int i = 0; i < PLAYER_COUNT; i++) {
    sendIRPacket(IR_TX_PINS[i], currentBeat);
    delay(20);
  }

  Serial.print("送信拍: ");
  Serial.println(currentBeat + 1);

  currentBeat = (currentBeat + 1) % 8;
  performanceBeatCount++;

  if (performanceBeatCount >= PERFORMANCE_BEATS) {
    Serial.println("演奏が終了しました。");
    while (true) {}
  }

  unsigned long elapsed = millis() - startTime;
  if (elapsed < beat_interval_ms) {
    delay(beat_interval_ms - elapsed);
  }
}

