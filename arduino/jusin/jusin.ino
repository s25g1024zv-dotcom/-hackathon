#include <Arduino.h>

const int IR_RX_PIN = 2; // 赤外線受信モジュールのピン
const int BIT_TIME = 10; // 送信側と合わせる．赤外線の精度が良いのでもっと早くする．
void setup() {
  Serial.begin(9600);
  pinMode(IR_RX_PIN, INPUT);
  Serial.println("Performer Initialized. Waiting for IR signal...");
}

// 赤外線パケットを受信してデコードする関数
int receiveIRPacket() {
  int decodedBeat = 0;

  // 1. スタートビットの確認 (HIGHになるのを待つ)
  if (digitalWrite(IR_RX_PIN) == HIGH) {
    // ビットの中央でサンプリングするため、1.5ビット分待つ
    delay(BIT_TIME + (BIT_TIME / 2));

    // 2. 3bitのデータビットを読み取る
    for (int i = 2; i >= 0; i--) {
      int bitVal = digitalRead(IR_RX_PIN);
      decodedBeat |= (bitVal << i);
      delay(BIT_TIME);
    }
    
    return decodedBeat;
  }
  return -1; // 信号がない場合
}

void loop() {
  // 赤外線ピンの立ち上がり（信号の開始）を監視
  if (digitalRead(IR_RX_PIN) == HIGH) {
    int beat = receiveIRPacket();
    
    if (beat >= 0 && beat < 8) {
      Serial.print("Received Beat: ");
      Serial.println(beat + 1); // 1〜8拍として表示
      
    }
    
    // 次の拍の誤検知を防ぐため、一時的にチャタリング防止のウェイト
    delay(50);
  }
}
