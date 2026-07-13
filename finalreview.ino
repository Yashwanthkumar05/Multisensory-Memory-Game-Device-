#include <Wire.h>
#include <U8g2lib.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include <HTTPClient.h>

// ---------- TCA9548A Multiplexer ----------
#define TCA_ADDR 0x70   // Default I2C address of TCA9548A

void tcaSelect(uint8_t channel) {
  if (channel > 7) return;
  Wire.beginTransmission(TCA_ADDR);
  Wire.write(1 << channel);  
  Wire.endTransmission();
}

// ---------- 1.3" SH1106 OLED (INSTRUCTIONS/TEXT ONLY) ----------
U8G2_SH1106_128X64_NONAME_F_HW_I2C textDisplay(U8G2_R0, /* reset=*/ U8X8_PIN_NONE);

// ---------- 0.96" SSD1306 OLED (SHAPES AND COUNTDOWN ONLY) ----------
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 shapeDisplay(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// ---------- Pins ----------
#define LED_RED   13
#define LED_BLUE  14
#define LED_GREEN 27
#define BUZZER    25

#define BTN_A 26   // Button A - GREEN
#define BTN_B 33   // Button B - RED  
#define BTN_C 32   // Button C - BLUE
#define BTN_D 4    // Button D (Start game only)

// ---------- Game params ----------
const int START_LEN = 3;   // starting sequence length
const int MAX_LEN   = 5;   // maximum sequence length

int sequenceArr[10];       // stores generated sequence (values 0..2)
int playerArr[10];         // stores player's input
int currentLen;            // current sequence length for the round
int level = 1;             // 1 = lights only, 2 = shapes only, 3 = random mix

// Updated mapping: 0=GREEN, 1=RED, 2=BLUE
int tonesHz[3] = {600, 900, 1200}; // tone for each value
int leds[3] = {LED_GREEN, LED_RED, LED_BLUE}; // Updated LED mapping

// ---------- Networking ----------
const char* ssid = "Yash";
const char* password = "123456789";

const char* serverName = "http://10.183.40.100:5000/submit";
const char* nameServerName = "http://10.183.40.100:5000/get_current_name";

String playerName = "Player1"; // This will be updated from web

// Function declarations
void showIntro();
void displayText(String line1, String line2 = "", String line3 = "", String line4 = "");
void showMessage(String message);
void showButtonMapping();
void showCountdown(int seconds, String label = "");
int waitForButtonPress();
int waitForButtonPressWithCountdown(int totalButtons, int currentButton);
void debounceWait(int pin);
void waitForButtonD(String msg);
void lightValue(int v, int dur = 350);
void flashAll(int times = 2);
void drawShapeOnly(int s);
void clearShapeDisplay();
void sendResultToServer(const String &name, int lvl, float timeSec, float accuracyPct, int correctCnt, int wrongCnt, float score, const String &suggestion);
String generateSuggestion(float accuracyPct, float timeSec);
String getPlayerNameFromWeb();
void playLevel1_LightsOnly();
void playLevel2_ShapesOnly();
void playLevel3_RandomMix();
void showWin();

// Global variables for countdown
bool countdownActive = false;
unsigned long countdownStart = 0;
int remainingTime = 10;

// ---------- Setup ----------
void setup() {
  Serial.begin(115200);
  delay(100);

  // Initialize I2C with custom pins (SDA=21, SCL=22)
  Wire.begin(21, 22);

  // random seed from noise
  unsigned long seed = 0;
  for (int i=0; i<10; i++) {
    seed ^= analogRead(34) << i;
    delay(10);
  }
  randomSeed(seed);

  // Test multiplexer first
  Serial.println("Testing TCA9548A multiplexer...");
  
  // 1.3" SH1106 OLED init (TEXT ONLY)
  tcaSelect(0);   // Select channel 0 for text OLED
  delay(10);
  textDisplay.begin();
  textDisplay.clearBuffer();
  Serial.println("Text display (Channel 0) initialized");

  // 0.96" SSD1306 OLED init (SHAPES AND COUNTDOWN ONLY)  
  tcaSelect(1);   // Select channel 1 for shape OLED
  delay(10);
  if (!shapeDisplay.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("0.96 OLED init failed on Channel 1");
    tcaSelect(0);
    textDisplay.setFont(u8g2_font_6x10_tr);
    textDisplay.setCursor(0, 20);
    textDisplay.print("0.96 OLED FAILED!");
    textDisplay.sendBuffer();
    while (true) delay(1000);
  }
  clearShapeDisplay();
  Serial.println("Shape display (Channel 1) initialized");
  
  // Clear shape display and keep it clear during setup
  clearShapeDisplay();

  // Pin modes
  pinMode(LED_RED, OUTPUT);
  pinMode(LED_BLUE, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(BUZZER, OUTPUT);

  pinMode(BTN_A, INPUT_PULLUP);
  pinMode(BTN_B, INPUT_PULLUP);
  pinMode(BTN_C, INPUT_PULLUP);
  pinMode(BTN_D, INPUT_PULLUP);

  showIntro();
  delay(2000);

  // Connect WiFi here
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  displayText("CONNECTING", "TO WIFI", "PLEASE WAIT");
  Serial.print("Connecting WiFi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print(".");
  }
  Serial.println();
  Serial.print("WiFi connected, IP: ");
  Serial.println(WiFi.localIP());

  // Show IP on 1.3" OLED (text display)
  String ip = WiFi.localIP().toString();
  displayText("WIFI CONNECTED", "IP: " + ip);
  delay(2000);

  // Get player name from web server
  playerName = getPlayerNameFromWeb();

  // Show player name on 1.3" OLED (text display)
  String displayName = playerName;
  if (displayName.length() > 16) displayName = displayName.substring(0, 16);
  displayText("PLAYER NAME:", displayName);
  delay(2000);

  // Show button mapping after player name
  showButtonMapping();
  
  // Wait for Button D to START the game
  waitForButtonD("PRESS D TO START");
  
  currentLen = START_LEN;
}

// ---------- Main loop ----------
void loop() {
  if (level == 1)      playLevel1_LightsOnly();
  else if (level == 2)  playLevel2_ShapesOnly();
  else if (level == 3)  playLevel3_RandomMix();
  else                  showWin();
}

// Function - Get player name from web server
String getPlayerNameFromWeb() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected - using default name");
    return "Player1";
  }

  HTTPClient http;
  http.begin(nameServerName);
  int httpCode = http.GET();

  String name = "Player1"; // Default fallback
  if (httpCode > 0) {
    String payload = http.getString();
    payload.trim(); // Remove any whitespace
    if (payload.length() > 0) {
      name = payload;
      Serial.println("Got name from web: " + name);
    }
  } else {
    Serial.println("Failed to get name from web, using default");
  }
  http.end();
  return name;
}

// ---------- Button Mapping Display ----------
void showButtonMapping() {
  // Use a compact display to fit on one screen
  displayText("BUTTON MAPPING:", "A=GREEN/CIRCLE", "B=RED/SQUARE", "C=BLUE/TRIANGLE");
  delay(3000);
}

// ---------- TEXT Display helpers (1.3" OLED ONLY - INSTRUCTIONS ONLY) ----------
void showIntro() {
  displayText("MEMORY GAME", "ESP32 ADVANCED", "LIGHTS & SHAPES", "GET READY!");
}

// Function to display text on 1.3" OLED using U8g2 (INSTRUCTIONS ONLY)
void displayText(String line1, String line2, String line3, String line4) {
  tcaSelect(0);   // Ensure writing to text OLED (Channel 0) ONLY
  delay(5);       // Small delay for channel switching
  textDisplay.clearBuffer();
  textDisplay.setFont(u8g2_font_6x10_tr); // Small readable font

  if (line1.length() > 0) {
    textDisplay.setCursor(0, 12);
    textDisplay.print(line1);
  }
  if (line2.length() > 0) {
    textDisplay.setCursor(0, 26);
    textDisplay.print(line2);
  }
  if (line3.length() > 0) {
    textDisplay.setCursor(0, 40);
    textDisplay.print(line3);
  }
  if (line4.length() > 0) {
    textDisplay.setCursor(0, 54);
    textDisplay.print(line4);
  }

  textDisplay.sendBuffer();
  Serial.println("Instruction displayed on 1.3\" OLED (Channel 0)");
}

// Alternative function for long messages on 1.3" OLED (INSTRUCTIONS ONLY)
void showMessage(String message) {
  tcaSelect(0);   // Ensure writing to text OLED ONLY
  textDisplay.clearBuffer();
  textDisplay.setFont(u8g2_font_6x10_tr);

  int maxCharsPerLine = 21; // Approximate for 128px width
  int totalLines = 4; // Max lines for 64px height

  int startPos = 0;
  for (int line = 0; line < totalLines && startPos < message.length(); line++) {
    int endPos = min(startPos + maxCharsPerLine, (int)message.length());
    String lineText = message.substring(startPos, endPos);

    textDisplay.setCursor(0, 12 + (line * 14));  
    textDisplay.print(lineText);   
      
    startPos = endPos;
  }

  textDisplay.sendBuffer();
  Serial.println("Message displayed on 1.3\" OLED (Channel 0)");
}

// ---------- SHAPE Display helpers (0.96" OLED ONLY - SHAPES AND COUNTDOWN ONLY) ----------
void drawShapeOnly(int s) {
  tcaSelect(1);   // Ensure writing to shape OLED (Channel 1) ONLY
  delay(5);       // Small delay for channel switching
  shapeDisplay.clearDisplay();

  if (s == 0) {
    // CIRCLE for GREEN (Button A)
    shapeDisplay.fillCircle(64, 32, 25, SSD1306_WHITE);
  }
  else if (s == 1) {
    // SQUARE for RED (Button B)
    shapeDisplay.fillRect(39, 7, 50, 50, SSD1306_WHITE);
  }
  else {
    // TRIANGLE for BLUE (Button C)
    shapeDisplay.fillTriangle(64, 7, 39, 57, 89, 57, SSD1306_WHITE);
  }

  shapeDisplay.display();
  Serial.println("Shape " + String(s) + " displayed on 0.96\" OLED (Channel 1)");
}

void clearShapeDisplay() {
  tcaSelect(1);   // Ensure clearing shape OLED only (Channel 1)
  delay(5);       // Small delay for channel switching
  shapeDisplay.clearDisplay();
  shapeDisplay.display();
  Serial.println("Shape display cleared (Channel 1)");
}

// Function to show countdown on 0.96" OLED ONLY with optional label
void showCountdown(int seconds, String label) {
  tcaSelect(1);   // Ensure writing to shape OLED (Channel 1) ONLY
  delay(5);
  
  for (int i = seconds; i >= 1; i--) {
    shapeDisplay.clearDisplay();
    
    // Show label if provided (smaller text at top)
    if (label.length() > 0) {
      shapeDisplay.setTextSize(1);
      shapeDisplay.setTextColor(SSD1306_WHITE);
      
      int16_t x1_label, y1_label;
      uint16_t w_label, h_label;
      shapeDisplay.getTextBounds(label, 0, 0, &x1_label, &y1_label, &w_label, &h_label);
      int x_label = (SCREEN_WIDTH - w_label) / 2;
      
      shapeDisplay.setCursor(x_label, 5);
      shapeDisplay.print(label);
    }
    
    // Set large font and center the number
    shapeDisplay.setTextSize(4);
    shapeDisplay.setTextColor(SSD1306_WHITE);
    
    // Calculate position to center the number
    int16_t x1, y1;
    uint16_t w, h;
    shapeDisplay.getTextBounds(String(i), 0, 0, &x1, &y1, &w, &h);
    int x = (SCREEN_WIDTH - w) / 2;
    int y = (SCREEN_HEIGHT - h) / 2 + 5; // Offset down slightly if label present
    
    shapeDisplay.setCursor(x, y);
    shapeDisplay.print(i);
    shapeDisplay.display();
    
    // Beep for countdown
    tone(BUZZER, 800, 200);
    delay(1000);
    noTone(BUZZER);
  }
  
  clearShapeDisplay();
  Serial.println("Countdown completed on 0.96\" OLED (Channel 1)");
}

// Function to update countdown display during input
void updateCountdownDisplay(int timeLeft) {
  tcaSelect(1);
  delay(5);
  
  shapeDisplay.clearDisplay();
  shapeDisplay.setTextSize(3);
  shapeDisplay.setTextColor(SSD1306_WHITE);
  
  int16_t x1, y1;
  uint16_t w, h;
  shapeDisplay.getTextBounds(String(timeLeft), 0, 0, &x1, &y1, &w, &h);
  int x = (SCREEN_WIDTH - w) / 2;
  int y = (SCREEN_HEIGHT - h) / 2;
  
  shapeDisplay.setCursor(x, y);
  shapeDisplay.print(timeLeft);
  shapeDisplay.display();
}

// ---------- Input wait & debounce ----------
int waitForButtonPress() {
  while (true) {
    if (digitalRead(BTN_A) == LOW) {
      debounceWait(BTN_A);
      return 0; // GREEN
    }
    if (digitalRead(BTN_B) == LOW) {
      debounceWait(BTN_B);
      return 1; // RED
    }
    if (digitalRead(BTN_C) == LOW) {
      debounceWait(BTN_C);
      return 2; // BLUE
    }
    delay(5);
  }
}

// Modified function to wait for button press with 10-second countdown
int waitForButtonPressWithCountdown(int totalButtons, int currentButton) {
  // Start countdown if it's the first button
  if (currentButton == 0) {
    countdownActive = true;
    countdownStart = millis();
    remainingTime = 10;
    updateCountdownDisplay(remainingTime);
  }
  
  unsigned long lastCountdownUpdate = millis();
  
  while (true) {
    unsigned long currentTime = millis();
    
    // Update countdown every second
    if (countdownActive && (currentTime - lastCountdownUpdate >= 1000)) {
      unsigned long elapsed = (currentTime - countdownStart) / 1000;
      remainingTime = 10 - elapsed;
      
      if (remainingTime <= 0) {
        countdownActive = false;
        clearShapeDisplay();
        return -1; // Time's up!
      }
      
      updateCountdownDisplay(remainingTime);
      tone(BUZZER, 600, 100); // Quick beep each second
      delay(100);
      noTone(BUZZER);
      lastCountdownUpdate = currentTime;
    }
    
    // Check for button presses
    if (digitalRead(BTN_A) == LOW) {
      debounceWait(BTN_A);
      // Stop countdown if all buttons pressed
      if (currentButton == totalButtons - 1) {
        countdownActive = false;
        clearShapeDisplay();
      }
      return 0; // GREEN
    }
    if (digitalRead(BTN_B) == LOW) {
      debounceWait(BTN_B);
      // Stop countdown if all buttons pressed
      if (currentButton == totalButtons - 1) {
        countdownActive = false;
        clearShapeDisplay();
      }
      return 1; // RED
    }
    if (digitalRead(BTN_C) == LOW) {
      debounceWait(BTN_C);
      // Stop countdown if all buttons pressed
      if (currentButton == totalButtons - 1) {
        countdownActive = false;
        clearShapeDisplay();
      }
      return 2; // BLUE
    }
    
    delay(5);
  }
}

void debounceWait(int pin) {
  delay(20);
  while (digitalRead(pin) == LOW) delay(5);
  delay(20);
}

// ---------- Button D (start game only) ----------
void waitForButtonD(String msg) {
  displayText(msg);   // Show message on 1.3" text display ONLY

  // Wait for button D to be released first (ensures clean start)
  while (digitalRead(BTN_D) == LOW) {
    delay(10);
  }
  delay(50);

  while (true) {
    if (digitalRead(BTN_D) == LOW) {
      debounceWait(BTN_D);
      break;
    }
    delay(10);
  }
}

// ---------- LED helpers ----------
void lightValue(int v, int dur) {
  // Updated mapping: 0=GREEN, 1=RED, 2=BLUE
  int pin = leds[v];
  digitalWrite(pin, HIGH);
  tone(BUZZER, tonesHz[v]);
  delay(dur);
  digitalWrite(pin, LOW);
  noTone(BUZZER);
}

void flashAll(int times) {
  for (int i=0; i<times; i++) {
    digitalWrite(LED_RED, HIGH);
    digitalWrite(LED_BLUE, HIGH);
    digitalWrite(LED_GREEN, HIGH);
    delay(120);
    digitalWrite(LED_RED, LOW);
    digitalWrite(LED_BLUE, LOW);
    digitalWrite(LED_GREEN, LOW);
    delay(80);
  }
}

// ---------- Networking POST helper ----------
void sendResultToServer(const String &name, int lvl, float timeSec, float accuracyPct, int correctCnt, int wrongCnt, float score, const String &suggestion) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi not connected - cannot send");
    return;
  }

  HTTPClient http;
  http.begin(serverName);
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");

  String postData = "";
  postData += "name=" + name;
  postData += "&level=" + String(lvl);
  postData += "&time=" + String(timeSec, 2);
  postData += "&accuracy=" + String(accuracyPct, 2);
  postData += "&correct=" + String(correctCnt);
  postData += "&wrong=" + String(wrongCnt);
  postData += "&score=" + String(score, 2);
  postData += "&suggestion=" + suggestion;

  Serial.println("Sending data for player: " + name);

  int httpCode = http.POST(postData);
  if (httpCode > 0) {
    Serial.print("POST ok, code=");
    Serial.println(httpCode);
    String payload = http.getString();
    Serial.print("Response: ");
    Serial.println(payload);
  } else {
    Serial.print("POST failed, err=");
    Serial.println(httpCode);
  }
  http.end();
}

// ---------- Suggestion generator ----------
String generateSuggestion(float accuracyPct, float timeSec) {
  if (accuracyPct >= 90.0 && timeSec <= 3.0) return "Excellent";
  if (accuracyPct >= 80.0) return "Good - improve speed";
  if (accuracyPct >= 60.0) return "Average";
  return "Need practice";
}

// ---------- Level 1: LIGHTS ONLY ----------
void playLevel1_LightsOnly() {
  const int rounds = 3;
  int seqLengths[3] = {3, 4, 5};

  displayText("LEVEL 1", "LIGHTS GAME", "STARTING NOW");
  clearShapeDisplay(); // Clear shapes display
  delay(2000);

  for (int r=0; r<rounds; r++) {
    // 5-second countdown between rounds on small OLED
    if (r > 0) {
      displayText("NEXT ROUND", "COMING UP...", "ROUND " + String(r+1));
      showCountdown(5, "NEXT ROUND");
    }

    int seqLen = seqLengths[r];  
    int sequenceArrLocal[10];  
    for (int i = 0; i < seqLen; i++) {  
      sequenceArrLocal[i] = random(0, 3);  
    }  

    displayText("LVL1 ROUND " + String(r+1), "LIGHTS SEQ " + String(seqLen), "A=GREEN B=RED", "C=BLUE");  
    clearShapeDisplay(); // Keep shapes clear for lights-only level  
    delay(2000);  

    displayText("WATCH THE", "SEQUENCE", "GET READY NOW");  
    delay(1500);

    // play sequence - LIGHTS ONLY (no shapes shown)  
    for (int i=0; i<seqLen; i++) {  
      int v = sequenceArrLocal[i];  
      lightValue(v, 350);  
      delay(150);  
    }  

    displayText("YOUR TURN", "10 SEC LIMIT", "A=GREEN B=RED", "C=BLUE");  
    delay(500);  

    unsigned long roundStart = millis();  
    bool timeExpired = false;

    for (int i=0; i<seqLen; i++) {  
      int btn = waitForButtonPressWithCountdown(seqLen, i);
      if (btn == -1) {
        timeExpired = true;
        break; // Time expired
      }
      playerArr[i] = btn;  
      lightValue(btn, 150);  
      delay(100);  
    }  

    unsigned long roundMs = millis() - roundStart;  
    float roundSec = (float)roundMs / 1000.0;  

    if (timeExpired) {
      displayText("TIME UP!", "TOO SLOW", "TRY FASTER", "NEXT TIME");
      tone(BUZZER, 300, 800);
      delay(1000);
      noTone(BUZZER);
      // Send failure result
      sendResultToServer(playerName, 1, roundSec, 0.0, 0, seqLen, 0.0, "Time expired - practice speed");
      delay(2000);
      continue; // Skip to next round
    }

    int correctCnt = 0;  
    for (int i=0; i<seqLen; i++) {  
      if (playerArr[i] == sequenceArrLocal[i]) correctCnt++;  
    }  
    int wrongCnt = seqLen - correctCnt;  
    bool ok = (wrongCnt == 0);  

    float accuracyPct = ( (float)correctCnt / (float)seqLen ) * 100.0;  
    float score = accuracyPct - 10.0 * roundSec;  
    if (score < 0) score = 0;  

    if (ok) {  
      displayText("CORRECT!", "GREAT JOB", "TIME " + String(roundSec, 1) + "s", "SCORE " + String(score, 1));  
      tone(BUZZER, 1400, 300);  
      delay(400);  
      noTone(BUZZER);  
      flashAll(1);  
    } else {  
      displayText("INCORRECT", "TRY AGAIN", "CORRECT " + String(correctCnt), "TIME " + String(roundSec, 1) + "s");  
      tone(BUZZER, 350, 500);  
      delay(600);  
      noTone(BUZZER);  
    }  

    delay(2000);  

    String suggestion = generateSuggestion(accuracyPct, roundSec);  
    sendResultToServer(playerName, 1, roundSec, accuracyPct, correctCnt, wrongCnt, score, suggestion);  
    delay(300);
  }

  displayText("LEVEL 1", "COMPLETE!", "WELL DONE", "NEXT LEVEL...");
  delay(2000);
  
  // 10-second countdown before next level on small OLED
  displayText("LEVEL 2", "STARTING SOON", "GET READY!");
  showCountdown(10, "LEVEL 2");
  
  level = 2;
}

// ---------- Level 2: SHAPES ONLY ----------
void playLevel2_ShapesOnly() {
  const int rounds = 3;
  int seqLengths[3] = {3, 4, 5};

  displayText("LEVEL 2", "SHAPES GAME", "STARTING NOW");
  clearShapeDisplay();
  delay(2000);

  for (int r=0; r<rounds; r++) {
    // 5-second countdown between rounds on small OLED
    if (r > 0) {
      displayText("NEXT ROUND", "COMING UP...", "ROUND " + String(r+1));
      showCountdown(5, "NEXT ROUND");
    }

    int seqLen = seqLengths[r];  
    int sequenceArrLocal[10];  
    for (int i = 0; i < seqLen; i++) {  
      sequenceArrLocal[i] = random(0, 3);  
    }  

    displayText("LVL2 ROUND " + String(r+1), "SHAPES SEQ " + String(seqLen), "A=CIRCLE B=SQR", "C=TRIANGLE");  
    delay(2000);  

    displayText("WATCH SHAPES", "ON SMALL SCREEN", "GET READY");  
    delay(1500);

    // play sequence - SHAPES ONLY (on 0.96" OLED)  
    for (int i=0; i<seqLen; i++) {  
      int v = sequenceArrLocal[i];  
      drawShapeOnly(v);  // Show on 0.96" shapes display ONLY  
      tone(BUZZER, tonesHz[v], 350);  
      delay(350);  
      noTone(BUZZER);  
      clearShapeDisplay();  
      delay(150);  
    }  

    displayText("YOUR TURN", "10 SEC LIMIT", "A=CIRCLE B=SQR", "C=TRIANGLE");  
    delay(500);  

    unsigned long roundStart = millis();  
    bool timeExpired = false;

    for (int i=0; i<seqLen; i++) {  
      int btn = waitForButtonPressWithCountdown(seqLen, i);
      if (btn == -1) {
        timeExpired = true;
        break; // Time expired
      }
      playerArr[i] = btn;  
      drawShapeOnly(btn);  // Show feedback on 0.96" shapes display ONLY  
      tone(BUZZER, tonesHz[btn], 150);  
      delay(170);  
      noTone(BUZZER);  
      clearShapeDisplay();  
      delay(100);  
    }  

    unsigned long roundMs = millis() - roundStart;  
    float roundSec = (float)roundMs / 1000.0;  

    if (timeExpired) {
      displayText("TIME UP!", "TOO SLOW", "TRY FASTER", "NEXT TIME");
      tone(BUZZER, 300, 800);
      delay(1000);
      noTone(BUZZER);
      // Send failure result
      sendResultToServer(playerName, 2, roundSec, 0.0, 0, seqLen, 0.0, "Time expired - practice speed");
      delay(2000);
      continue; // Skip to next round
    }

    int correctCnt = 0;  
    for (int i=0; i<seqLen; i++) {  
      if (playerArr[i] == sequenceArrLocal[i]) correctCnt++;  
    }  
    int wrongCnt = seqLen - correctCnt;  
    bool ok = (wrongCnt == 0);  

    float accuracyPct = ( (float)correctCnt / (float)seqLen ) * 100.0;  
    float score = accuracyPct - 10.0 * roundSec;  
    if (score < 0) score = 0;  

    if (ok) {  
      displayText("CORRECT!", "EXCELLENT", "TIME " + String(roundSec, 1) + "s", "SCORE " + String(score, 1));  
      tone(BUZZER, 1400, 300);  
      delay(400);  
      noTone(BUZZER);  
      flashAll(1);  
    } else {  
      displayText("INCORRECT", "KEEP TRYING", "CORRECT " + String(correctCnt), "TIME " + String(roundSec, 1) + "s");  
      tone(BUZZER, 350, 500);  
      delay(600);  
      noTone(BUZZER);  
    }  

    delay(2000);  

    String suggestion = generateSuggestion(accuracyPct, roundSec);  
    sendResultToServer(playerName, 2, roundSec, accuracyPct, correctCnt, wrongCnt, score, suggestion);  
    delay(300);
  }

  displayText("LEVEL 2", "COMPLETE!", "AMAZING WORK", "FINAL LEVEL...");
  delay(2000);
  
  // 10-second countdown before next level on small OLED
  displayText("LEVEL 3", "STARTING SOON", "GET READY!");
  showCountdown(10, "LEVEL 3");
  
  level = 3;
}

// ---------- Level 3: MIXED SEQUENCE ----------
void playLevel3_RandomMix() {
  const int rounds = 3;
  int seqLengths[3] = {3, 4, 5};

  displayText("LEVEL 3", "MIXED MODE", "LIGHTS & SHAPES", "FINAL CHALLENGE");
  clearShapeDisplay();
  delay(2000);

  for (int r=0; r<rounds; r++) {
    // 5-second countdown between rounds on small OLED
    if (r > 0) {
      displayText("NEXT ROUND", "COMING UP...", "ROUND " + String(r+1));
      showCountdown(5, "NEXT ROUND");
    }

    int seqLen = seqLengths[r];  
      
    int sequenceArrLocal[10];  
    bool isShapeStep[10];  
      
    for (int i = 0; i < seqLen; i++) {  
      sequenceArrLocal[i] = random(0, 3);  
      isShapeStep[i] = (random(0, 2) == 1);  
    }  

    displayText("LVL3 ROUND " + String(r+1), "MIXED SEQ " + String(seqLen), "LIGHTS + SHAPES", "WATCH CAREFULLY");  
    delay(2000);  

    displayText("WATCH THE", "SEQUENCE", "LIGHTS & SHAPES", "GET READY");  
    delay(1500);

    for (int i=0; i<seqLen; i++) {  
      int v = sequenceArrLocal[i];  
      if (isShapeStep[i]) {  
        drawShapeOnly(v);  // Show shape on 0.96" display ONLY  
        tone(BUZZER, tonesHz[v], 350);  
        delay(350);  
        noTone(BUZZER);  
        clearShapeDisplay();  
      } else {  
        lightValue(v, 350);  // Show light only (no shape)  
      }  
      delay(150);  
    }  

    displayText("YOUR TURN", "10 SEC LIMIT", "A=GREEN/CIRCLE", "B=RED/SQUARE");  
    delay(500);  

    unsigned long roundStart = millis();  
    bool timeExpired = false;

    for (int i=0; i<seqLen; i++) {  
      int btn = waitForButtonPressWithCountdown(seqLen, i);
      if (btn == -1) {
        timeExpired = true;
        break; // Time expired
      }
      playerArr[i] = btn;  
        
      // Show both light and shape feedback  
      lightValue(btn, 80);  
      delay(30);  
      drawShapeOnly(btn);  // Show shape on 0.96" display ONLY  
      tone(BUZZER, tonesHz[btn], 100);  
      delay(120);  
      noTone(BUZZER);  
      clearShapeDisplay();  
      delay(70);  
    }  

    unsigned long roundMs = millis() - roundStart;  
    float roundSec = (float)roundMs / 1000.0;  

    if (timeExpired) {
      displayText("TIME UP!", "TOO SLOW", "TRY FASTER", "NEXT TIME");
      tone(BUZZER, 300, 800);
      delay(1000);
      noTone(BUZZER);
      // Send failure result
      sendResultToServer(playerName, 3, roundSec, 0.0, 0, seqLen, 0.0, "Time expired - practice speed");
      delay(2000);
      continue; // Skip to next round
    }

    int correctCnt = 0;  
    for (int i=0; i<seqLen; i++) {  
      if (playerArr[i] == sequenceArrLocal[i]) correctCnt++;  
    }  
    int wrongCnt = seqLen - correctCnt;  
    bool ok = (wrongCnt == 0);  

    float accuracyPct = ( (float)correctCnt / (float)seqLen ) * 100.0;  
    float score = accuracyPct - 10.0 * roundSec;  
    if (score < 0) score = 0;  

    if (ok) {  
      displayText("PERFECT!", "OUTSTANDING", "TIME " + String(roundSec, 1) + "s", "SCORE " + String(score, 1));  
      tone(BUZZER, 1400, 300);  
      delay(400);  
      noTone(BUZZER);  
      flashAll(1);  
    } else {  
      displayText("INCORRECT", "GOOD EFFORT", "CORRECT " + String(correctCnt), "TIME " + String(roundSec, 1) + "s");  
      tone(BUZZER, 350, 500);  
      delay(600);  
      noTone(BUZZER);  
    }  

    delay(2000);  

    String suggestion = generateSuggestion(accuracyPct, roundSec);  
    sendResultToServer(playerName, 3, roundSec, accuracyPct, correctCnt, wrongCnt, score, suggestion);  
    delay(300);
  }

  displayText("ALL LEVELS", "COMPLETE!", "CHECK WEB", "AMAZING WORK!");
  delay(3000);
  level = 4;
}

// ---------- Win screen ----------
void showWin() {
  displayText("GAME COMPLETE", "ALL LEVELS DONE", "CHECK WEB", "FOR RESULTS");
  clearShapeDisplay();

  for (int i=0; i<5; i++) {
    flashAll(1);
    delay(500);
  }

  tone(BUZZER, 1000, 200);
  delay(250);
  tone(BUZZER, 1200, 200);
  delay(250);
  tone(BUZZER, 1400, 400);
  delay(500);
  noTone(BUZZER);

  delay(3000);
  
  // Reset game to level 1
  level = 1;
  
  // Show restart message and wait for Button D
  displayText("PRESS D TO", "PLAY AGAIN");
  waitForButtonD("PRESS D TO START");
}