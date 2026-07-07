#include <Arduino.h>

// ================================================================
// 指揮者 Arduino: P0-P2輪唱 + P3ドラム常時送信 + バーコードBPM変更版
// ================================================================
// 変更点:
// - Enterを押したら、すぐ読むのではなく「読取予約」にする
// - 拍信号を送った直後の余り時間でバーコードを短時間読み取る
// - BPM変更後は次の拍から新しい間隔を使う
// - バーコード平均化を軽量化し、演奏停止を減らす
//
// バーコード:
// 輪唱:
// P0には演奏開始前にGOを送る。
// P1/P2には、演奏フェーズ中に8拍ずつ遅らせてGOを送る。
// P3はドラム担当なので、P0と同時にGOを送り、演奏中ずっと拍信号を送る。
// まだGOを送っていないP1/P2には、通常の拍信号を送らない。
//
// バーコード:
// 黒黒 -> BPM -10
// 黒白 -> BPM -1
// 白黒 -> BPM +1
// 白白 -> BPM +10

const int PLAYER_COUNT = 4; // P0-P2: 輪唱、P3: ドラム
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

const int BARCODE_PIN_A = A1;
const int BARCODE_PIN_B = A0;

int BPM = 88;
unsigned long beat_interval_ms = 60000UL / BPM;

const int BIT_TIME = 20;
const int ACK_TIMEOUT_MS = 900;
const int ACK_THRESHOLD = 300;
const bool ACK_ACTIVE_LOW = true;

const int COUNTIN_BEATS = 8;
const int MAX_RETRY = 3;
const int GO_CODE = 7;

const int SCORE_LEN = 32;
const int STAGGER_BEATS = 8; // 「カエルの歌が 聞こえて」単位で8拍ずらす
const int MELODY_PLAYER_COUNT = 3;
const int DRUM_PLAYER = 3;
const int PERFORMANCE_BEATS = SCORE_LEN + (MELODY_PLAYER_COUNT - 1) * STAGGER_BEATS;

int blackA = 0;
int blackB = 0;
int whiteA = 0;
int whiteB = 0;
int thresholdA = 0;
int thresholdB = 0;
bool blackIsHighA = false;
bool blackIsHighB = false;
bool barcodeCalibrated = false;
bool barcodeReadRequested = false;

int currentBeat = 0;
int performanceBeatCount = 0;
unsigned long lastBeatStartMs = 0;
unsigned long nextBeatAtMs = 0;
bool playerStarted[MAX_PLAYERS] = {false, false, false, false};

void clearSerialBuffer() {
  while (Serial.available() > 0) {
    Serial.read();
  }
}

char waitSerialCommand() {
  while (true) {
    if (Serial.available() > 0) {
      char c = Serial.read();
      if (c == '\n' || c == '\r') {
        continue;
      }
      return c;
    }
    delay(10);
  }
}

int readAverageAnalogFast(int pin) {
  long sum = 0;
  const int samples = 5;

  for (int i = 0; i < samples; i++) {
    sum += analogRead(pin);
    delay(1);
  }

  return sum / samples;
}

int readAverageAnalogStable(int pin) {
  long sum = 0;
  const int samples = 20;

  for (int i = 0; i < samples; i++) {
    sum += analogRead(pin);
    delay(5);
  }

  return sum / samples;
}

void calibrateBarcodeTwoStep() {
  Serial.println("=========================================");
  Serial.println("バーコード用キャリブレーションを開始します。");
  Serial.println("A側センサー: A1");
  Serial.println("B側センサー: A0");
  Serial.println("=========================================");

  clearSerialBuffer();

  Serial.println("1回目: 黒黒をセンサーに当ててください。");
  Serial.println("準備できたら b を送信してください。");

  while (true) {
    char c = waitSerialCommand();
    if (c == 'b' || c == 'B') {
      blackA = readAverageAnalogStable(BARCODE_PIN_A);
      blackB = readAverageAnalogStable(BARCODE_PIN_B);
      break;
    }
    Serial.println("黒黒の測定は b を送信してください。");
  }

  Serial.print("黒黒 測定値 A1=");
  Serial.print(blackA);
  Serial.print(" A0=");
  Serial.println(blackB);

  clearSerialBuffer();

  Serial.println("2回目: 白白をセンサーに当ててください。");
  Serial.println("準備できたら w を送信してください。");

  while (true) {
    char c = waitSerialCommand();
    if (c == 'w' || c == 'W') {
      whiteA = readAverageAnalogStable(BARCODE_PIN_A);
      whiteB = readAverageAnalogStable(BARCODE_PIN_B);
      break;
    }
    Serial.println("白白の測定は w を送信してください。");
  }

  Serial.print("白白 測定値 A1=");
  Serial.print(whiteA);
  Serial.print(" A0=");
  Serial.println(whiteB);

  thresholdA = (blackA + whiteA) / 2;
  thresholdB = (blackB + whiteB) / 2;
  blackIsHighA = blackA > whiteA;
  blackIsHighB = blackB > whiteB;
  barcodeCalibrated = true;

  Serial.println("キャリブレーション完了。");
  Serial.print("A1しきい値=");
  Serial.print(thresholdA);
  Serial.print(" 黒判定=");
  Serial.println(blackIsHighA ? "値が大きい側" : "値が小さい側");
  Serial.print("A0しきい値=");
  Serial.print(thresholdB);
  Serial.print(" 黒判定=");
  Serial.println(blackIsHighB ? "値が大きい側" : "値が小さい側");
  Serial.println("演奏中は、バーコードを当ててEnterを押すとBPM変更を予約します。");
  Serial.println("=========================================");
  delay(1000);
  clearSerialBuffer();
}

bool isBlackA(int raw) {
  if (blackIsHighA) {
    return raw > thresholdA;
  }
  return raw < thresholdA;
}

bool isBlackB(int raw) {
  if (blackIsHighB) {
    return raw > thresholdB;
  }
  return raw < thresholdB;
}

void readBarcodeOnceAndUpdateBPM() {
  if (!barcodeCalibrated) {
    Serial.println("バーコード未キャリブレーションです。BPM変更できません。");
    return;
  }

  int rawA = readAverageAnalogFast(BARCODE_PIN_A);
  int rawB = readAverageAnalogFast(BARCODE_PIN_B);

  bool blackPatternA = isBlackA(rawA);
  bool blackPatternB = isBlackB(rawB);

  int bpmChange = 0;
  String pattern = "";

  if (blackPatternA && blackPatternB) {
    pattern = "黒黒";
    bpmChange = -10;
  } else if (blackPatternA && !blackPatternB) {
    pattern = "黒白";
    bpmChange = -1;
  } else if (!blackPatternA && blackPatternB) {
    pattern = "白黒";
    bpmChange = +1;
  } else {
    pattern = "白白";
    bpmChange = +10;
  }

  BPM += bpmChange;
  BPM = constrain(BPM, 40, 240);
  beat_interval_ms = 60000UL / BPM;

  // BPM変更は「次の拍」から効くよう、次回送信時刻を作り直す。
  nextBeatAtMs = lastBeatStartMs + beat_interval_ms;
  if ((long)(nextBeatAtMs - millis()) < 20) {
    nextBeatAtMs = millis() + 20;
  }

  Serial.println("-----------------------------------------");
  Serial.print("バーコード読取: ");
  Serial.println(pattern);
  Serial.print("raw A1=");
  Serial.print(rawA);
  Serial.print(" raw A0=");
  Serial.println(rawB);
  Serial.print("BPM変化: ");
  if (bpmChange > 0) {
    Serial.print("+");
  }
  Serial.println(bpmChange);
  Serial.print("現在のBPM: ");
  Serial.println(BPM);
  Serial.println("次の拍から新しいBPMを反映します。");
  Serial.println("-----------------------------------------");
}

void checkEnterForBarcodeRequest() {
  while (Serial.available() > 0) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      barcodeReadRequested = true;
      Serial.println("バーコード読取予約を受け付けました。");
    }
  }
}

void handleBarcodeIfThereIsTime() {
  if (!barcodeReadRequested) {
    return;
  }

  // 次拍まで少し余裕があるときだけ読む。拍送信を優先する。
  unsigned long now = millis();
  if ((long)(nextBeatAtMs - now) < 40) {
    return;
  }

  barcodeReadRequested = false;
  readBarcodeOnceAndUpdateBPM();
}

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
  Serial.print(" 送信: ");
  Serial.println(beat);

  sendIRPacket(IR_TX_PINS[playerIndex], beat);

  int ack = receiveAck(IR_ACK_PINS[playerIndex]);

  if (ack < 0) {
    Serial.print("P");
    Serial.print(playerIndex);
    Serial.println(" ACKタイムアウト");
    return false;
  }

  if (ack != beat) {
    Serial.print("P");
    Serial.print(playerIndex);
    Serial.print(" ACK不一致: 受信=");
    Serial.print(ack);
    Serial.print(", 期待値=");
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

    Serial.print("カウントイン拍: ");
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

void sendGoToPlayer(int playerIndex) {
  if (playerIndex < 0 || playerIndex >= PLAYER_COUNT) {
    return;
  }

  if (playerStarted[playerIndex]) {
    return;
  }

  if (playerIndex == DRUM_PLAYER) {
    Serial.println("ドラムGO -> P3 / P0と同時開始");
  } else {
    Serial.print("輪唱GO -> P");
    Serial.print(playerIndex);
    Serial.print(" / 遅れ拍数=");
    Serial.println(playerIndex * STAGGER_BEATS);
  }

  sendIRPacket(IR_TX_PINS[playerIndex], GO_CODE);
  playerStarted[playerIndex] = true;
  delay(30);
}

void sendInitialGoSignal() {
  Serial.println("全員のACK確認完了。P0とP3(ドラム)へ最初のGO信号を送信します。");
  sendGoToPlayer(0);
  sendGoToPlayer(DRUM_PLAYER);
}

void updateRoundGoSignals() {
  for (int i = 1; i < MELODY_PLAYER_COUNT; i++) {
    int startBeat = i * STAGGER_BEATS;

    if (!playerStarted[i] && performanceBeatCount >= startBeat) {
      sendGoToPlayer(i);
    }
  }
}

void sendPerformanceBeat() {
  lastBeatStartMs = millis();

  updateRoundGoSignals();

  for (int i = 0; i < MELODY_PLAYER_COUNT; i++) {
    if (playerStarted[i]) {
      sendIRPacket(IR_TX_PINS[i], currentBeat);
      delay(20);
    }
  }

  // P3はドラム担当なので、輪唱の遅れとは関係なく毎拍送り続ける。
  if (playerStarted[DRUM_PLAYER]) {
    sendIRPacket(IR_TX_PINS[DRUM_PLAYER], currentBeat);
    delay(20);
  }

  Serial.print("送信拍: ");
  Serial.println(currentBeat + 1);
  Serial.print("全体拍数: ");
  Serial.println(performanceBeatCount);

  currentBeat = (currentBeat + 1) % 8;
  performanceBeatCount++;

  if (performanceBeatCount >= PERFORMANCE_BEATS) {
    Serial.println("演奏が終了しました。");
    while (true) {}
  }

  nextBeatAtMs = lastBeatStartMs + beat_interval_ms;

  // 送信処理が長くなりすぎて次拍予定を過ぎた場合は、暴走を避ける。
  if ((long)(nextBeatAtMs - millis()) < 0) {
    nextBeatAtMs = millis() + 5;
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

  Serial.println("指揮者 Arduino 起動");
  Serial.print("演奏者数 PLAYER_COUNT = ");
  Serial.println(PLAYER_COUNT);
  Serial.println("P0: 送信D2 / ACK受信A5");
  Serial.println("P1: 送信D3 / ACK受信A4");
  Serial.println("P2: 送信D4 / ACK受信A3");
  Serial.println("P3: 送信D5 / ACK受信A2");
  Serial.print("初期BPM: ");
  Serial.println(BPM);

  calibrateBarcodeTwoStep();

  bool countinSuccess = false;

  for (int attempt = 1; attempt <= MAX_RETRY; attempt++) {
    Serial.print("カウントイン試行 ");
    Serial.print(attempt);
    Serial.print(" / ");
    Serial.println(MAX_RETRY);

    countinSuccess = runCountIn();

    if (countinSuccess) {
      Serial.println("カウントイン成功。");
      break;
    }

    Serial.println("カウントイン失敗。再試行します。");
  }

  if (!countinSuccess) {
    Serial.println("エラー: カウントインが3回失敗しました。停止します。");
    while (true) {}
  }

  sendInitialGoSignal();

  Serial.println("4拍待機してからP0とP3(ドラム)の演奏用拍信号を送信します。");
  for (int i = 0; i < 4; i++) {
    unsigned long beatStart = millis();

    Serial.print("待機拍: ");
    Serial.println(i + 1);

    unsigned long elapsed = millis() - beatStart;
    if (elapsed < beat_interval_ms) {
      delay(beat_interval_ms - elapsed);
    }
  }

  clearSerialBuffer();
  nextBeatAtMs = millis();
  Serial.println("演奏フェーズ開始。Enterを押すとバーコード読取を予約します。");
}

void loop() {
  checkEnterForBarcodeRequest();

  unsigned long now = millis();

  if ((long)(now - nextBeatAtMs) >= 0) {
    sendPerformanceBeat();
  }

  handleBarcodeIfThereIsTime();

  delay(1);
}
