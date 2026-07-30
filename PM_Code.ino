// ================= ตั้งค่า BLYNK (ต้องอยู่บนสุด) =================
#define BLYNK_TEMPLATE_ID "TMPL6saTU3aJV"
#define BLYNK_TEMPLATE_NAME "PM25 Monitor"
#define BLYNK_AUTH_TOKEN "mGKOg4uxSRg9OMFtZJ9rTXVcI-P975Ct"

#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <WiFiClient.h>
#include <BlynkSimpleEsp32.h>
#include <WiFiManager.h> // <--- ไลบรารีอัจฉริยะสำหรับจัดการ WiFi

#include <SPI.h>
#include <TFT_eSPI.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <PMS.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ---------------- ตั้งค่า PIN ----------------
#define TRIG_PIN   13
#define ECHO_PIN   14
#define LED_GREEN  26
#define LED_RED    25
#define BUZZER_PIN 27

// --- ตั้งค่าจอ OLED 0.96" ---
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SSD1306 oled(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
#include <time.h>
const char* ntpServer = "pool.ntp.org";
const long  gmtOffset_sec = 7 * 3600; 
const int   daylightOffset_sec = 0;

// ฟังก์ชันสำหรับดึงเวลามาเป็นข้อความ
String getDateTime() {
  struct tm timeinfo;
  if(!getLocalTime(&timeinfo)){
    return "Time Syncing..."; 
  }
  char timeStringBuff[50];
  strftime(timeStringBuff, sizeof(timeStringBuff), "%d/%m/%Y  %H:%M", &timeinfo);
  return String(timeStringBuff);
}

// ---------------- สร้างออบเจ็กต์ ----------------
TFT_eSPI tft = TFT_eSPI();
Adafruit_BME280 bme;

HardwareSerial SerialPMS(2);
HardwareSerial SerialRadar(1);
PMS pms(SerialPMS);
PMS::DATA data;

// ---------------- ตัวแปรระบบ ----------------
unsigned long previousMillis = 0;
const long interval = 1000;
unsigned long lastTouchTime = 0;

unsigned long lastOledUpdate = 0;
const long oledInterval = 3000;
byte oledPage = 0;

float currentTemp = 0, currentHum = 0, currentPress = 0;
int currentPm25 = 0; // โฟกัสเฉพาะ PM2.5 เท่านั้น
long currentDist = 0;
byte radarState = 0; 
int radarDist = 0; 

byte currentPage = 0;
bool pageChanged = true; 

bool simHighDust = false;
bool simNoPerson = false;

// ================= ฟังก์ชันสร้างสีรุ้ง (Rainbow RGB565) =================
uint16_t getRainbowColor(uint8_t pos) {
  pos = 255 - pos;
  if (pos < 85) return tft.color565(255 - pos * 3, 0, pos * 3);
  if (pos < 170) { pos -= 85; return tft.color565(0, pos * 3, 255 - pos * 3); }
  pos -= 170; return tft.color565(pos * 3, 255 - pos * 3, 0);
}

// ================= ฟังก์ชันหน้าจอ WiFi Manager =================
// ฟังก์ชันนี้จะทำงานอัตโนมัติถ้าบอร์ดหาเน็ตไม่เจอ เพื่อบอกผู้ใช้บนจอ TFT ว่าต้องทำยังไง
void configModeCallback (WiFiManager *myWiFiManager) {
  tft.fillScreen(TFT_BLACK);
  tft.drawRect(10, 10, 300, 220, TFT_RED);
  
  tft.setTextColor(TFT_YELLOW);
  tft.drawCentreString("WIFI NOT FOUND!", 160, 40, 4);
  
  tft.setTextColor(TFT_WHITE);
  tft.drawCentreString("Connect to: VSEG_Monitor", 160, 90, 2);
  
  tft.setTextColor(TFT_CYAN);
  tft.drawCentreString("Wait for login page...", 160, 130, 2);
  
  // --- เปลี่ยนจาก And เป็น OR เพื่อความชัดเจน ---
  tft.setTextColor(TFT_GREEN);
  tft.drawCentreString("OR go to 192.168.4.1", 160, 180, 2);
}

// ================= ฟังก์ชันหน้าจอเปิดเครื่อง OLED =================
void showOledBootScreen() {
  oled.clearDisplay();
  oled.setTextColor(WHITE);
  oled.drawRoundRect(44, 5, 40, 35, 10, WHITE);
  oled.fillRect(50, 15, 10, 10, WHITE);
  oled.fillRect(68, 15, 10, 10, WHITE);
  oled.fillTriangle(60, 30, 64, 25, 68, 30, WHITE);
  oled.setTextSize(1);
  oled.setCursor(30, 48);
  oled.print("SYSTEM BOOT");
  oled.display();
}

// ================= ฟังก์ชันหน้าจอเปิดเครื่อง TFT (Sci-Fi Loading) =================
void showTftBootScreen() {
  tft.fillScreen(TFT_BLACK);
  tft.drawRect(10, 10, 300, 220, TFT_DARKGREY);
  tft.drawLine(10, 30, 310, 30, TFT_DARKGREY);
  tft.setTextColor(TFT_CYAN);
  tft.drawString("VSEG.OS BOOT SEQUENCE", 15, 12, 2);
  tft.setTextColor(TFT_YELLOW);
  tft.drawCentreString("SYSTEM INITIALIZATION", 160, 65, 4);
  tft.drawRect(30, 150, 260, 20, TFT_WHITE);

  String loadText[] = { "Waking up sensors...", "Calibrating PM 2.5 Laser...", "Testing mmWave Radar...", "Connecting Neural Net...", "System Ready. Booting..." };
  int step = 0;
  for (int i = 0; i <= 100; i++) {
    int barWidth = map(i, 0, 100, 0, 256);
    int prevWidth = (i == 0) ? 0 : map(i - 1, 0, 100, 0, 256); 
    for (int w = prevWidth; w < barWidth; w++) {
      uint16_t color = getRainbowColor(map(w, 0, 256, 0, 255)); 
      tft.drawFastVLine(32 + w, 152, 16, color); 
    }
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawCentreString("LOADING " + String(i) + "%", 160, 120, 2);

    if (i == 0) step = 0; else if (i == 25) step = 1; else if (i == 50) step = 2; else if (i == 75) step = 3; else if (i == 100) step = 4;
    if (i == 0 || i == 25 || i == 50 || i == 75 || i == 100) {
      tft.fillRect(15, 180, 290, 20, TFT_BLACK); 
      tft.setTextColor(TFT_GREEN, TFT_BLACK);
      tft.drawCentreString(loadText[step], 160, 180, 2);
    }
    if (i % 8 == 0) tft.fillCircle(290, 20, 4, TFT_RED);
    else if (i % 4 == 0) tft.fillCircle(290, 20, 4, TFT_DARKGREY);
    delay(40); 
  }
  delay(1000); 
  tft.fillScreen(TFT_BLACK); 
}

// ================= SETUP =================
void setup() {
  Serial.begin(115200);

  // เริ่มหน้าจอ TFT ก่อน เพื่อให้แสดงหน้า WiFiManager ได้ถ้าจำเป็น
  tft.init();
  tft.setRotation(3); 
  uint16_t calData[5] = { 300, 3600, 300, 3600, 1 }; 
  tft.setTouch(calData);

  // --- การตั้งค่า WiFiManager แบบขั้นสุด ---
  WiFiManager wm;
  //wm.resetSettings(); // เปิดคอมเมนต์บรรทัดนี้เพื่อล้างรหัสผ่านเก่า (เทสเสร็จแล้วคอมเมนต์กลับ)
  
  // โชว์หน้าจอเชื่อมต่อระหว่างพยายามต่อเน็ตเดิม
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_CYAN);
  tft.drawCentreString("Connecting to WiFi...", 160, 110, 4);

  // ตั้งค่า Callback เมื่อต่อไม่ได้ ให้เข้าโหมด AP แล้วโชว์ข้อความที่จอ TFT
  wm.setAPCallback(configModeCallback);
  
  // เริ่มกระบวนการต่อเน็ต (ถ้าต่อไม่ได้ จะปล่อย AP ชื่อ VSEG_Monitor)
  if (!wm.autoConnect("VSEG_Monitor")) {
    Serial.println("Failed to connect and hit timeout");
    delay(3000);
    ESP.restart(); // ถ้าระบบค้าง รีสตาร์ทตัวเอง
  }
  // ----------------------------------------

  // มาถึงตรงนี้แสดงว่าต่อเน็ตสำเร็จแล้ว!
  Blynk.config(BLYNK_AUTH_TOKEN);
  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_RED, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  SerialPMS.begin(9600, SERIAL_8N1, 16, 17);
  SerialRadar.begin(256000, SERIAL_8N1, 32, 33);
  
  Wire.begin(21, 22);
  bme.begin(0x76, &Wire);

  if(!oled.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("OLED failed to initialize"));
  }
  showOledBootScreen();

  tone(BUZZER_PIN, 2000, 100); delay(150); tone(BUZZER_PIN, 2500, 150);
  
  showTftBootScreen();
}

// ================= ฟังก์ชันอ่านเซนเซอร์ระดับลึก =================
int getAccurateDistance() {
  int val[3];
  for (int i = 0; i < 3; i++) {
    digitalWrite(TRIG_PIN, LOW); delayMicroseconds(2);
    digitalWrite(TRIG_PIN, HIGH); delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);
    long duration = pulseIn(ECHO_PIN, HIGH, 15000); 
    val[i] = (duration == 0) ? 999 : duration * 0.034 / 2;
    delay(5);
  }
  if (val[0] > val[1]) { int t = val[0]; val[0] = val[1]; val[1] = t; }
  if (val[1] > val[2]) { int t = val[1]; val[1] = val[2]; val[2] = t; }
  if (val[0] > val[1]) { int t = val[0]; val[0] = val[1]; val[1] = t; }

  return (val[1] >= 300 || val[1] == 999) ? 0 : val[1];
}

void readRadarData() {
  while (SerialRadar.available() >= 24) { 
    if (SerialRadar.read() == 0xF4) {
      if (SerialRadar.read() == 0xF3 && SerialRadar.read() == 0xF2 && SerialRadar.read() == 0xF1) {
        byte buf[20];
        SerialRadar.readBytes(buf, 20);
        if (buf[2] == 0x02 && buf[3] == 0xAA) { 
          radarState = buf[4]; 
          if (radarState == 1) radarDist = buf[5] | (buf[6] << 8);
          else if (radarState == 2) radarDist = buf[8] | (buf[9] << 8);
          else if (radarState == 3) radarDist = buf[11] | (buf[12] << 8);
          else radarDist = 0;
        }
        break; 
      }
    }
  }
}

// ================= ฟังก์ชันระบบสัมผัส (TOUCH) =================
void checkTouch() {
  uint16_t x = 0, y = 0;
  boolean pressed = tft.getTouch(&x, &y);

  if (pressed && (millis() - lastTouchTime > 300)) {
    tone(BUZZER_PIN, 3000, 20); 

    if (currentPage == 3 && x > 60 && x < 260) {
      if (y < 120) simHighDust = !simHighDust; 
      else simNoPerson = !simNoPerson;         
      pageChanged = true; 
    } 
    else {
      if (x < 60) { 
        currentPage = (currentPage == 0) ? 3 : currentPage - 1;
        pageChanged = true;
      } else if (x > 260) { 
        currentPage = (currentPage + 1) % 4;
        pageChanged = true;
      }
    }
    lastTouchTime = millis();
  }
}

// ================= ฟังก์ชันอัปเดต OLED =================
void updateOLED() {
  oled.clearDisplay();
  oled.setTextColor(WHITE);

  if (oledPage == 0) {
    oled.setTextSize(2);
    oled.setCursor(20, 25); oled.print("By VSEG");
  } else if (oledPage == 1) {
    oled.setTextSize(1);
    oled.setCursor(5, 20); oled.print("Name: Phuwadon");
    oled.setCursor(5, 32); oled.print("      Phiwbangkol");
    oled.setCursor(15, 50); oled.print("ID: 1660702067");
  } else if (oledPage == 2) {
    oled.setTextSize(1);
    oled.setCursor(5, 20); oled.print("Name: Thanakorn");
    oled.setCursor(5, 32); oled.print("  Jamnongprakhon");
    oled.setCursor(15, 50); oled.print("ID: 1660701168");
  } else if (oledPage == 3) {
    oled.setTextSize(1);
    oled.setCursor(5, 20); oled.print("Name: Darunpob");
    oled.setCursor(5, 32); oled.print("      Najaroon");
    oled.setCursor(15, 50); oled.print("ID: 1660704741"); 
  }

  oled.drawRect(0, 0, 128, 64, WHITE);
  oled.display();
}

// ================= ฟังก์ชันควบคุม Output & Test Mode =================
void controlAlarms() {
  int checkPm = simHighDust ? 150 : currentPm25; 
  bool isPerson = simNoPerson ? false : (radarState > 0); 
  bool isClose = (currentDist > 0 && currentDist <= 30);

  if (isPerson && isClose) {
    if (checkPm > 37) {
      digitalWrite(LED_RED, HIGH);
      digitalWrite(LED_GREEN, LOW);
      tone(BUZZER_PIN, 1000, 200); 
    } else {
      digitalWrite(LED_GREEN, HIGH);
      digitalWrite(LED_RED, LOW);
    }
  } else {
    digitalWrite(LED_GREEN, LOW);
    digitalWrite(LED_RED, LOW);
  }
}

// ================= วาดโครงสร้าง UI (TFT) =================
void drawPageFrame() {
  tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
  tft.drawString("< BACK", 5, 110, 2);
  tft.drawString("NEXT >", 265, 110, 2);

  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  String pageText = "[ " + String(currentPage + 1) + " / 4 ]";
  tft.drawCentreString(pageText, 160, 220, 2);

  if (currentPage == 0) {
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.drawCentreString("--- WEATHER STATION ---", 160, 10, 4);
  } else if (currentPage == 1) {
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
    tft.drawCentreString("--- AIR QUALITY ---", 160, 10, 4);
  } else if (currentPage == 2) {
    tft.setTextColor(TFT_ORANGE, TFT_BLACK);
    tft.drawCentreString("--- TARGET A.I. ---", 160, 10, 4);
  } else if (currentPage == 3) {
    tft.setTextColor(TFT_PINK, TFT_BLACK);
    tft.drawCentreString("--- SYSTEM TEST ---", 160, 10, 4);
  }
}

// ================= อัปเดตข้อมูลบนจอ (TFT) =================
// ================= อัปเดตข้อมูลบนจอ (TFT) =================
// ================= อัปเดตข้อมูลบนจอ (TFT) =================
void updatePageData() {
  tft.setTextColor(TFT_WHITE, TFT_BLACK); 
  
  if (currentPage == 0) {
    // ปรับ Padding ให้แคบลง (160) เพื่อไม่ให้ล้นไปทับ BACK / NEXT ที่อยู่ขอบจอ
    tft.setTextPadding(160); 
    
    String tempStr = "TEMP: " + String(currentTemp, 1) + " C";
    String humStr = "HUM: " + String(currentHum, 1) + " %";

    tft.drawCentreString(tempStr, 160, 60, 4);
    tft.drawCentreString(humStr, 160, 100, 4);

    // บรรทัด STATUS ไม่มีปุ่มขอบจอขนาบข้าง ปรับ Padding กว้างๆ ได้
    tft.setTextPadding(260);
    tft.setTextColor(currentPress < 1005 ? TFT_RED : TFT_GREEN, TFT_BLACK);
    tft.drawCentreString(currentPress < 1005 ? "STATUS: RAIN LIKELY" : "STATUS: CLEAR", 160, 150, 4);

    static byte rainbowIndex = 0;      
    rainbowIndex += 20;                
    uint16_t timeColor = getRainbowColor(rainbowIndex); 
    
    tft.setTextColor(timeColor, TFT_BLACK); 
    tft.drawCentreString(getDateTime(), 160, 185, 4);
    
    tft.setTextPadding(0); 
  } 
  else if (currentPage == 1) {
    int displayPm25 = simHighDust ? 150 : currentPm25; 

    // 1. แบ่งระดับสีและข้อความตามเกณฑ์ PM2.5 มาตรฐานสากล
    String airStatus;
    uint16_t pmColor;

    if (displayPm25 <= 15) {
        airStatus = "GOOD AIR";
        pmColor = TFT_GREEN;           // สีเขียว: ดี
    } else if (displayPm25 <= 37) {
        airStatus = "MODERATE";
        pmColor = TFT_YELLOW;          // สีเหลือง: ปานกลาง
    } else if (displayPm25 <= 55) {
        airStatus = "POOR AIR";
        pmColor = TFT_ORANGE;          // สีส้ม: เริ่มมีผลกระทบ
    } else if (displayPm25 <= 75) {
        airStatus = "DANGER!";
        pmColor = TFT_RED;             // สีแดง: อันตราย
    } else {
        airStatus = "HAZARDOUS!";
        pmColor = TFT_MAGENTA;         // สีม่วง: วิกฤต (อันตรายมาก)
    }

    // หัวข้อหน้าจอ
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextPadding(240);
    tft.drawCentreString("PM 2.5 LEVEL", 160, 45, 4);

    // 2. พิมพ์เฉพาะตัวเลขด้วย Font 6 จะได้อยู่กึ่งกลางเป๊ะๆ
    tft.setTextColor(pmColor, TFT_BLACK);
    tft.setTextPadding(150); 
    tft.drawCentreString(String(displayPm25), 160, 80, 6); 
    
    // 3. แยกหน่วย (ug/m3) มาพิมพ์ตัวเล็กๆ ไว้ใต้ตัวเลข 
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setTextPadding(100);
    tft.drawCentreString("ug/m3", 160, 125, 2); 

    // 4. พิมพ์สถานะคุณภาพอากาศ (เปลี่ยนสีตามความอันตราย)
    tft.setTextColor(pmColor, TFT_BLACK);
    tft.setTextPadding(280); 
    tft.drawCentreString(airStatus, 160, 155, 4);
    
    tft.setTextPadding(0);
  } 
  else if (currentPage == 2) {
    static bool lastDrawAsPerson = false;
    static long lastDisplayDist = -1;
    
    bool drawAsPerson = false;
    long displayDist = currentDist;

    if (simNoPerson) {
      drawAsPerson = false;
      displayDist = (currentDist == 0) ? 20 : currentDist; 
    } else {
      drawAsPerson = (radarState > 0);
      displayDist = currentDist;
    }

    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextPadding(180);
    tft.drawCentreString("DISTANCE: " + String(displayDist) + " cm", 160, 45, 4);
    tft.setTextPadding(0);

    if(drawAsPerson != lastDrawAsPerson || pageChanged) {
        
        // 1. ปาดดำลบ "บรรทัดข้อความ" (กวาดเต็มความกว้างจอ จะได้ลบตัว O มิดชัวร์ๆ)
        tft.fillRect(0, 75, 320, 30, TFT_BLACK); 
        
        // 2. ปาดดำลบ "พื้นที่รูปกราฟิก" (เว้นขอบซ้ายขวาไว้ ไม่ให้ทับปุ่ม BACK/NEXT)
        tft.fillRect(60, 105, 200, 95, TFT_BLACK); 

        if (drawAsPerson) {
          tft.setTextColor(TFT_PINK, TFT_BLACK);
          tft.drawCentreString("PERSON DETECTED!", 160, 80, 4);
          tft.drawCircle(160, 125, 10, TFT_PINK); 
          tft.drawLine(160, 135, 160, 160, TFT_PINK); 
          tft.drawLine(160, 140, 145, 155, TFT_PINK); 
          tft.drawLine(160, 140, 175, 155, TFT_PINK); 
          tft.drawLine(160, 160, 150, 185, TFT_PINK); 
          tft.drawLine(160, 160, 170, 185, TFT_PINK); 
        } else {
          tft.setTextColor(TFT_SKYBLUE, TFT_BLACK);
          tft.drawCentreString("OBJECTS DETECTED", 160, 80, 4); 
          
          tft.fillRect(120, 140, 30, 30, TFT_SKYBLUE); 
          tft.drawRect(120, 140, 30, 30, TFT_WHITE);   
          
          tft.fillCircle(185, 155, 15, TFT_YELLOW);
          tft.drawCircle(185, 155, 15, TFT_WHITE);
    
          tft.fillTriangle(155, 120, 175, 150, 135, 150, TFT_MAGENTA);
          tft.drawTriangle(155, 120, 175, 150, 135, 150, TFT_WHITE);
    
          tft.fillRect(145, 155, 30, 15, TFT_GREEN);
          tft.drawRect(145, 155, 30, 15, TFT_WHITE);
        }
        
        lastDrawAsPerson = drawAsPerson;
    }
  }
  else if (currentPage == 3) {
    if(pageChanged) {
        tft.fillRect(60, 40, 200, 170, TFT_BLACK); 
        
        tft.drawRect(60, 50, 200, 50, simHighDust ? TFT_RED : TFT_DARKGREY);
        tft.setTextColor(simHighDust ? TFT_RED : TFT_WHITE, TFT_BLACK);
        tft.drawCentreString("1. HIGH DUST = " + String(simHighDust ? "ON" : "OFF"), 160, 65, 4);
    
        tft.drawRect(60, 110, 200, 50, simNoPerson ? TFT_CYAN : TFT_DARKGREY);
        tft.setTextColor(simNoPerson ? TFT_CYAN : TFT_WHITE, TFT_BLACK);
        tft.drawCentreString("2. FORCE OBJECT = " + String(simNoPerson ? "ON" : "OFF"), 160, 125, 4);
    
        tft.setTextColor(TFT_YELLOW, TFT_BLACK);
        tft.drawCentreString("( TAP BOX TO TOGGLE )", 160, 180, 2);
    }
  }
}

// ================= LOOP =================
void loop() {
  Blynk.run(); 

  if (SerialPMS.available() >= 32) {
    if (pms.read(data)) { 
      currentPm25 = data.PM_AE_UG_2_5; 
    }
  }

  readRadarData();
  checkTouch(); 

  if (millis() - lastOledUpdate >= oledInterval) {
    lastOledUpdate = millis();
    updateOLED(); 
    oledPage++;
    if(oledPage > 3) oledPage = 0; 
  }

  if (millis() - previousMillis >= interval) {
    previousMillis = millis();

    currentTemp = bme.readTemperature();
    currentHum = bme.readHumidity();
    currentPress = bme.readPressure() / 100.0F; 
    currentDist = getAccurateDistance();

    controlAlarms(); 
    
    // --- จุดที่แก้ไข: ยังไม่ปรับ pageChanged เป็น false ตรงนี้ ---
    if (pageChanged) {
      tft.fillScreen(TFT_BLACK);
      drawPageFrame();
    }
    
    // อัปเดตข้อมูล (ฟังก์ชันนี้ยังจะได้ใช้ค่า pageChanged = true อยู่)
    updatePageData();

    // --- จุดที่แก้ไข: เลื่อนมาปรับ pageChanged เป็น false หลังจากอัปเดตจอเสร็จแล้ว ---
    if (pageChanged) {
      pageChanged = false;
    }

    Blynk.virtualWrite(V0, currentTemp);   
    Blynk.virtualWrite(V1, currentHum);    
    Blynk.virtualWrite(V2, currentPm25);   
    Blynk.virtualWrite(V3, currentDist);   
    
    String targetStatus;
    if (currentDist == 0) {
      targetStatus = "No Object"; 
    } else {
      bool isPerson = simNoPerson ? false : (radarState > 0);
      targetStatus = isPerson ? "Person" : "Object"; 
    }
    
    Blynk.virtualWrite(V4, targetStatus); 
  }
}