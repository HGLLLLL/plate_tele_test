
 
#include <Arduino.h>
#include <PS4Controller.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
// ================= 腳位定義 (與先前完全相同) =================
#define ENA_LF 13
#define IN1_LF 12
#define IN2_LF 14
#define ENB_LR 27
#define IN3_LR 25
#define IN4_LR 26

#define ENA_RF 17
#define IN1_RF 4
#define IN2_RF 16
#define ENB_RR 19
#define IN3_RR 5
#define IN4_RR 18

#define ENCA_LF 32
#define ENCB_LF 34
#define ENCA_LR 33
#define ENCB_LR 35
#define ENCA_RF 21
#define ENCB_RF 36
#define ENCA_RR 22
#define ENCB_RR 39



const int basePPR = 11;         
const float gearRatio = 30.0;   
const float totalPPR = basePPR * gearRatio; 

volatile long countLF = 0; volatile long countLR = 0;
volatile long countRF = 0; volatile long countRR = 0;

long prevCountLF = 0; long prevCountLR = 0;
long prevCountRF = 0; long prevCountRR = 0;

unsigned long previousMillis = 0;
const int reportInterval = 100; 
int defaultSpeed = 200; // 將 const 移除，方便未來可由搖桿按鍵調整預設速度

// 宣告馬達控制函式 (避免 FreeRTOS 任務找不到)
void setMotors(int leftSpeed, int rightSpeed);

// ================= 中斷函式 =================
void IRAM_ATTR isrLF() { if (digitalRead(ENCB_LF) == HIGH) countLF++; else countLF--; }
void IRAM_ATTR isrLR() { if (digitalRead(ENCB_LR) == HIGH) countLR++; else countLR--; }
void IRAM_ATTR isrRF() { if (digitalRead(ENCB_RF) == HIGH) countRF++; else countRF--; }
void IRAM_ATTR isrRR() { if (digitalRead(ENCB_RR) == HIGH) countRR++; else countRR--; }

// ================= 任務：PS4 搖桿處理 (核心 0) =================
void Task_Input(void *pvParameters) {
    bool wasPS4Pressed = false; // 紀錄上一次是否有按鍵被按下

    for (;;) {
        if (PS4.isConnected()) {
            bool currentPS4Pressed = true;

            // 判斷方向鍵並驅動馬達
            if (PS4.data.button.up) {
                setMotors(defaultSpeed, defaultSpeed);
            } 
            else if (PS4.data.button.down) {
                setMotors(-defaultSpeed, -defaultSpeed);
            } 
            else if (PS4.data.button.left) {
                setMotors(-defaultSpeed, defaultSpeed);
            } 
            else if (PS4.data.button.right) {
                setMotors(defaultSpeed, -defaultSpeed);
            } 
            else {
                currentPS4Pressed = false;
                // 只有在「剛放開按鍵」的那一瞬間才發送停止指令
                // 這樣就不會一直死鎖馬達，允許你繼續透過 Serial 測試
                if (wasPS4Pressed) {
                    setMotors(0, 0);
                }
            }
            wasPS4Pressed = currentPS4Pressed;

        } else {
            // Serial.println("PS4 手把等待連線中...");
        }
        
        // 延遲 50 毫秒，提升搖桿反應速度 (20Hz 取樣)
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

// ================= 初始化 =================
void setup() {
  Serial.begin(115200);
  delay(1000);

  // --- 硬體初始化 ---
  const int motorPins[] = {ENA_LF, IN1_LF, IN2_LF, ENB_LR, IN3_LR, IN4_LR, 
                           ENA_RF, IN1_RF, IN2_RF, ENB_RR, IN3_RR, IN4_RR};
  for (int i = 0; i < 12; i++) {
    pinMode(motorPins[i], OUTPUT);
    digitalWrite(motorPins[i], LOW);
  }

  pinMode(ENCA_LF, INPUT_PULLUP); pinMode(ENCB_LF, INPUT);
  pinMode(ENCA_LR, INPUT_PULLUP); pinMode(ENCB_LR, INPUT);
  pinMode(ENCA_RF, INPUT_PULLUP); pinMode(ENCB_RF, INPUT);
  pinMode(ENCA_RR, INPUT_PULLUP); pinMode(ENCB_RR, INPUT);

  attachInterrupt(digitalPinToInterrupt(ENCA_LF), isrLF, RISING);
  attachInterrupt(digitalPinToInterrupt(ENCA_LR), isrLR, RISING);
  attachInterrupt(digitalPinToInterrupt(ENCA_RF), isrRF, RISING);
  attachInterrupt(digitalPinToInterrupt(ENCA_RR), isrRR, RISING);

  // --- PS4 初始化與多執行緒 ---
  Serial.println("系統啟動，準備藍牙連線...");
  PS4.begin("70:4B:CA:57:BA:6A"); // 填入你設定的 MAC 位址
  Serial.println("PS4 藍牙監聽已啟動！請按下手把的 PS 鍵");

  xTaskCreatePinnedToCore(Task_Input, "InputTask", 4096, NULL, 2, NULL, 0);
}

// ================= 主迴圈 (核心 1) =================
void loop() {
  // --- 1. 處理 Serial 指令 (依舊可用) ---
  if (Serial.available() > 0) {
    String input = Serial.readStringUntil('\n');
    input.trim(); 
    if (input.length() > 0) {
      String command = input;
      int speedVal = defaultSpeed;
      int spaceIndex = input.indexOf(' ');
      
      if (spaceIndex > 0) {
        command = input.substring(0, spaceIndex);
        speedVal = input.substring(spaceIndex + 1).toInt();
      }
      speedVal = constrain(speedVal, 0, 255);

      if (command == "forward") setMotors(speedVal, speedVal);
      else if (command == "backwards") setMotors(-speedVal, -speedVal);
      else if (command == "left") setMotors(-speedVal, speedVal);
      else if (command == "right") setMotors(speedVal, -speedVal);
      else if (command == "stop") setMotors(0, 0);
    }
  }

  // --- 2. 定時計算並印出 RPM ---
  unsigned long currentMillis = millis();
  if (currentMillis - previousMillis >= reportInterval) {
    noInterrupts();
    long currentLF = countLF; long currentLR = countLR;
    long currentRF = countRF; long currentRR = countRR;
    interrupts();

    long deltaLF = currentLF - prevCountLF;
    long deltaLR = currentLR - prevCountLR;
    long deltaRF = currentRF - prevCountRF;
    long deltaRR = currentRR - prevCountRR;

    prevCountLF = currentLF; prevCountLR = currentLR;
    prevCountRF = currentRF; prevCountRR = currentRR;

    float multiplier = (60000.0 / reportInterval) / totalPPR;
    
    Serial.printf("RPM [LF:%6.2f | LR:%6.2f | RF:%6.2f | RR:%6.2f]\n", 
                  -deltaLF * multiplier, -deltaLR * multiplier, 
                  deltaRF * multiplier, deltaRR * multiplier);
    
    previousMillis = currentMillis;
  }
}

// ================= 底盤運動控制函式 =================
void setMotors(int leftSpeed, int rightSpeed) {
  leftSpeed = constrain(leftSpeed, -255, 255);
  rightSpeed = constrain(rightSpeed, -255, 255);

  digitalWrite(IN1_LF, leftSpeed > 0 ? HIGH : LOW);
  digitalWrite(IN2_LF, leftSpeed < 0 ? HIGH : LOW);
  analogWrite(ENA_LF, abs(leftSpeed));

  digitalWrite(IN3_LR, leftSpeed > 0 ? HIGH : LOW);
  digitalWrite(IN4_LR, leftSpeed < 0 ? HIGH : LOW);
  analogWrite(ENB_LR, abs(leftSpeed));

  digitalWrite(IN1_RF, rightSpeed > 0 ? HIGH : LOW);
  digitalWrite(IN2_RF, rightSpeed < 0 ? HIGH : LOW);
  analogWrite(ENA_RF, abs(rightSpeed));

  digitalWrite(IN3_RR, rightSpeed > 0 ? HIGH : LOW);
  digitalWrite(IN4_RR, rightSpeed < 0 ? HIGH : LOW);
  analogWrite(ENB_RR, abs(rightSpeed));
}