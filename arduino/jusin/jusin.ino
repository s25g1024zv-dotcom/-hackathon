#include <Arduino.h>
#include "WiFiS3.h"
#include <WiFiUdp.h>

// ================================================================
// 演奏者 Arduino: 輪唱GO信号を待ってから演奏する版
// ================================================================
// 流れ:
// 1. カウントイン 7,6,5,4,3,2,1,0 を受信する
// 2. 各拍を受け取るたびにACKを返す
// 3. カウントイン完了後も、まだ演奏しない
// 4. 指揮者からGO信号を受け取る
// 5. GO受信後、指揮者の演奏拍信号を受け取ったタイミングでNOTEを出す
//
// 輪唱は指揮者側がP0/P1/P2/P3へGOをずらして送ることで作る。
// そのため、演奏者側は全員同じコードでよい。

//WiFi通信用
char ssid[] = "HackathonCubeNet"; 
WiFiUDP Udp;
IPAddress remoteIP(192, 168, 4, 1); //Arduinoごとに変える
unsigned int remotePort = 8888; 
//Arduino識別用
int myID = 1; //楽器
int myCount = 0; //信号の数
//

const int IR_RX_PIN = A2;
const int IR_TX_PIN = 3;

const int BIT_TIME = 20;
const int IR_THRESHOLD = 300;
const bool IR_ACTIVE_LOW = true;

const int COUNTIN_BEATS = 8;
const int COUNTIN_SEQ[COUNTIN_BEATS] = {7, 6, 5, 4, 3, 2, 1, 0};
const int GO_CODE = 7;

#define REST -1
#define NO_BACK -2

const int SCORE_LEN = 32;

const int BEAT_NOTE[SCORE_LEN] = {
  0, 1, 2, 3, 2, 1, 0, REST,
  2, 3, 4, 5, 4, 3, 2, REST,
  0, REST, 0, REST,
  0, REST, 0, REST,
  0, 1, 2, 3,
  2, 1, 0, REST
};

const int BEAT_BACK[SCORE_LEN] = {
  NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK,
  NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK,
  NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK, NO_BACK,
  0, 1, 2, 3,
  NO_BACK, NO_BACK, NO_BACK, NO_BACK
};

enum Mode {
  MODE_COUNTIN,
  MODE_WAIT_GO,
  MODE_PERFORMANCE
};

Mode mode = MODE_COUNTIN;

volatile bool isTransmitting = false;

int countinReceived = 0;
int scoreIndex = 0;
int currentBeat = 0;

unsigned long lastClockMs = 0;
unsigned long beatIntervalMs = 60000UL / 88;
unsigned long ignoreUntilMs = 0;

bool halfBeatPending = false;
int pendingBackNote = NO_BACK;

bool isIRDetected() {
  if (isTransmitting) {
    return false;
  }

  int raw = analogRead(IR_RX_PIN);

  if (IR_ACTIVE_LOW) {
    return raw < IR_THRESHOLD;
  }

  return raw > IR_THRESHOLD;
}

void waitIREnd() {
  unsigned long start = millis();

  while (isIRDetected()) {
    delay(1);
    if (millis() - start > 250) {
      break;
    }
  }
}

int receiveIRPacket() {
  int decodedBeat = 0;

  delay(BIT_TIME + (BIT_TIME / 2) - 2);

  for (int i = 2; i >= 0; i--) {
    int high = 0;

    for (int s = 0; s < 3; s++) {
      if (isIRDetected()) {
        high++;
      }
      if (s < 2) {
        delay(2);
      }
    }

    int bitVal = (high >= 2) ? 1 : 0;
    decodedBeat |= (bitVal << i);

    delay(BIT_TIME - 4);
  }

  return decodedBeat;
}

void sendAckPacket(int data) {
  isTransmitting = true;

  digitalWrite(IR_TX_PIN, HIGH);
  delay(BIT_TIME);

  for (int i = 2; i >= 0; i--) {
    int bitVal = (data >> i) & 0x01;
    digitalWrite(IR_TX_PIN, bitVal ? HIGH : LOW);
    delay(BIT_TIME);
  }

  digitalWrite(IR_TX_PIN, LOW);
  delay(BIT_TIME);

  unsigned long recoverStart = millis();
  while (true) {
    int raw = analogRead(IR_RX_PIN);
    bool stillActive = IR_ACTIVE_LOW ? (raw < IR_THRESHOLD) : (raw > IR_THRESHOLD);

    if (!stillActive) {
      break;
    }

    if (millis() - recoverStart > 300) {
      break;
    }
  }

  delay(10);
  isTransmitting = false;
}

void resetCountInState() {
  countinReceived = 0;
}

void printNoteForScore(int score) {
  int note = BEAT_NOTE[score];
  int back = BEAT_BACK[score];

  if (note != REST) {
    Serial.print("NOTE,");
    Serial.println(note);
  } else {
    // ★【修正】休符(REST)のときは、残っている裏拍タイマーを完全にリセットして消す！
    Serial.println("REST");
    halfBeatPending = false; 
    pendingBackNote = NO_BACK;
  }

  // もし伴奏（裏拍）のデータがあるならタイマーをセットする
  if (back != NO_BACK) {
    halfBeatPending = true;
    pendingBackNote = back;
  } else {
    // 伴奏がない拍ならタイマーを消す
    halfBeatPending = false;
    pendingBackNote = NO_BACK;
  }
}

void runCountIn() {
  Serial.println("CountIn wait.");
  resetCountInState();

  while (countinReceived < COUNTIN_BEATS) {
    waitIREnd();

    while (!isIRDetected()) {
      delay(1);
    }

    int received = receiveIRPacket();
    int expected = COUNTIN_SEQ[countinReceived];

    if (received != expected) {
      Serial.print("CountIn mismatch: got ");
      Serial.print(received);
      Serial.print(", expected ");
      Serial.println(expected);

      resetCountInState();
      waitIREnd();
      delay(30);
      continue;
    }

    Serial.print("CountIn recv: ");
    Serial.print(received);
    Serial.println(" -> ACK sent");

    sendAckPacket(received);

    countinReceived++;

    waitIREnd();
    delay(30);
  }

  mode = MODE_WAIT_GO;
  Serial.println("CountIn done. Waiting GO signal.");
}

void waitForGoSignal() {
  while (mode == MODE_WAIT_GO) {
    waitIREnd();

    while (!isIRDetected()) {
      delay(1);
    }

    int received = receiveIRPacket();

    if (received == GO_CODE) {
      Serial.println("GO received. Waiting performance clock.");
      mode = MODE_PERFORMANCE;
      scoreIndex = 0;
      currentBeat = 0;
      lastClockMs = 0;
      ignoreUntilMs = millis() + 20; // 輪唱GO直後の余韻だけ短く無視する
      waitIREnd();
      return;
    }

    Serial.print("Waiting GO, ignored: ");
    Serial.println(received);
    waitIREnd();
    delay(30);
  }
}

void handlePerformanceClock(int beat) {
  unsigned long now = millis();

  if (lastClockMs > 0) {
    unsigned long interval = now - lastClockMs;
    if (interval > 200 && interval < 2000) {
      beatIntervalMs = interval;
    }
  }

  lastClockMs = now;
  currentBeat = beat;

  Serial.print("Beat received: ");
  Serial.println(beat + 1);

  // ▼▼▼ 【合流】指揮者からの拍（進捗）をWi-Fiで送信！ ▼▼▼
  uint8_t packetData[2];
  packetData[0] = (uint8_t)myID;
  packetData[1] = (uint8_t)scoreIndex; // 今全体（32拍）の何拍目か(0〜31)を送ると、受信側でLEDの計算が超楽になります！

  Udp.beginPacket(remoteIP, remotePort);
  Udp.write(packetData, 2); 
  Udp.endPacket();
  // ▲▲▲ ▲▲▲ ▲▲▲ ▲▲▲ ▲▲▲ ▲▲▲ ▲▲▲ ▲▲▲

  if (scoreIndex < SCORE_LEN) {
    printNoteForScore(scoreIndex);
    scoreIndex++;
  }

  if (scoreIndex >= SCORE_LEN) {
    Serial.println("演奏が終了しました。");
    while (true) {}
  }
}

void setup() {
  Serial.begin(9600); // 親機（キューブ）とシリアル速度を合わせるとデバッグしやすいです

  Serial.println("LEDキューブの電波に接続中...");
  while (WiFi.begin(ssid) != WL_CONNECTED) { delay(500); }
  Serial.println("接続成功！");

  delay(2000);
  Udp.begin(remotePort); // 自分のポート番号

  pinMode(IR_RX_PIN, INPUT);
  pinMode(IR_TX_PIN, OUTPUT);
  digitalWrite(IR_TX_PIN, LOW);

  Serial.println("PERFORMER GO VERSION START");
  Serial.println("IR_RX_PIN = A2");
  Serial.println("IR_TX_PIN = D3");

  runCountIn();
  waitForGoSignal();
}

void loop() {
  if (mode != MODE_PERFORMANCE) {
    return;
  }

  unsigned long now = millis();

  if (halfBeatPending && lastClockMs > 0 && (now - lastClockMs >= beatIntervalMs / 2)) {
    Serial.print("NOTE,");
    Serial.println(pendingBackNote);
    halfBeatPending = false;
  }

  if (millis() < ignoreUntilMs) {
    delay(1);
    return;
  }

  if (!isIRDetected()) {
    delay(1);
    return;
  }

  int beat = receiveIRPacket();

  if (beat >= 0 && beat < 8) {
    handlePerformanceClock(beat);
  }

  //waitIREnd();
  delay(10);
}
