#include <Arduino.h>

const int IR_PINS[4] = {3}; //赤外線の数に応じて変更

const int BPM = 88;   //bpm設定（　カエルのうたは88）　後で可変に変更
const unsigned long BEAT_INTERVAL_MS = 60000 / BPM; // 1拍の間隔（1分/BPM）

// カウントイン
int currentBeat = 0; // 0〜7拍

void setup() {
  Serial.begin(9600);
  for (int i = 0; i < 4; i++) {
    pinMode(IR_PINS[i], OUTPUT);
    digitalWrite(IR_PINS[i], LOW);
  }
  Serial.println("Conductor Initialized. BPM: 88");
}

// 1つの赤外線ピンに対して3bitデータをパルス送信する関数
void sendIRPacket(int pin, int beatData) {
  const int BIT_TIME = 10; // 赤外線の精度が良いのでもっと早くする
  // 1. スタートビット (HIGH)
  digitalWrite(pin, HIGH);
  delay(BIT_TIME);

  // 2. データビット (3bitを1bitずつ送信)
  for (int i = 2; i >= 0; i--) {
    int bitVal = (beatData >> i) & 0x01;
    digitalWrite(pin, bitVal);
    delay(BIT_TIME);
  }

  // 3. ストップビット (LOW)
  digitalWrite(pin, LOW);
}

void loop() {
  unsigned long startTime = millis();

  // 現在はテストとして，すべての演奏者に同時に現在の拍数を送信
  // （輪唱の際は，ここの送信タイミングをパートごとにずらす）
  for (int i = 0; i < 4; i++) {
    sendIRPacket(IR_PINS[i], currentBeat);
  }

  Serial.print("Sent Beat: ");
  Serial.println(currentBeat + 1);

  // 拍数のカウントアップ（1〜8拍のループ）
  currentBeat = (currentBeat + 1) % 8;

  // BPMに合わせた正確な待機処理（送信にかかった時間を差し引く）
  unsigned long elapsedTime = millis() - startTime;
  if (elapsedTime < BEAT_INTERVAL_MS) {
    delay(BEAT_INTERVAL_MS - elapsedTime);
  }
}