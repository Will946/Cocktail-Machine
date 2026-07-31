#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <SdFat.h>
#include <Adafruit_ImageReader.h>
#include <SPI.h>

// ─── LCD pins ───────────────────────────────────────────────────
#define TFT_CS    41
#define TFT_RESET 40
#define TFT_DC    39
#define TFT_MOSI  37
#define TFT_SCK   36
#define TFT_MISO  35

// ─── SD card ────────────────────────────────────────────────────
#define SD_CS 15

// ─── Motor pins ─────────────────────────────────────────────────
#define PUMP_A_IN1 4
#define PUMP_A_IN2 5
#define PUMP_B_IN1 6
#define PUMP_B_IN2 7
#define PUMP_C_IN1 1
#define PUMP_C_IN2 2
#define PUMP_D_IN1 47
#define PUMP_D_IN2 48

// ─── Button pins ────────────────────────────────────────────────
#define BTN1 8   // Cancel / hold 3s to abort dispensing
#define BTN2 3   // Resume dispensing
#define BTN3 18  // Pause dispensing

// ─── Flow rate calibration ──────────────────────────────────────
// Adjust based on measured pump output: new = current × (actual_ml / expected_ml)
#define ML_PER_SECOND 1.31

// ─── Text x offset from left edge ───────────────────────────────
#define X 10

// ─── Colors (contrast on cream background) ──────────────────────
#define COL_DARK   0x0A26   // dark navy
#define COL_RED    0x8000   // dark maroon
#define COL_MID    0x2945   // dark slate blue
#define COL_ACCENT 0x4810   // dark teal
#define COL_CREAM  0xFFDB   // cream background

// ─── System states ──────────────────────────────────────────────
#define STATE_IDLE       0
#define STATE_READY      1
#define STATE_DISPENSING 2
#define STATE_DONE       3

int systemState = STATE_IDLE;

// ─── Pending cocktail storage ───────────────────────────────────
struct Ingredient {
  String name;
  int    amount_ml;
  int    pumpIndex;  // -1 if not a pump ingredient (manual add)
};

#define MAX_INGREDIENTS 8
Ingredient pendingIngredients[MAX_INGREDIENTS];
int    pendingIngredientCount = 0;
String pendingCocktailName    = "";
String pendingGlass           = "";
String pendingServing         = "";
String pendingNote            = "";

// ─── LCD + SD ───────────────────────────────────────────────────
Adafruit_ILI9341 tft = Adafruit_ILI9341(TFT_CS, TFT_DC, TFT_RESET);
SdFat32 SD;
Adafruit_ImageReader reader(SD);

#define MAX_LINES 10
String lcdLines[MAX_LINES];
int lcdLineCount = 0;

// ─── WiFi + API credentials ─────────────────────────────────────
const char* ssid       = "YOUR_WIFI_NAME";
const char* password   = "YOUR_WIFI_PASSWORD";
const char* groqApiKey = "YOUR_GROQ_API_KEY";
const char* groqHost   = "api.groq.com";

AsyncWebServer server(80);
bool isProcessing = false;

String pumpIngredient[4] = {"", "", "", ""};

// ════════════════════════════════════════════════════════════════
// MOTOR CONTROL
// ════════════════════════════════════════════════════════════════

void pumpOn(int pumpIndex) {
  switch (pumpIndex) {
    case 0: digitalWrite(PUMP_A_IN1, HIGH); digitalWrite(PUMP_A_IN2, LOW);  break;
    case 1: digitalWrite(PUMP_B_IN1, HIGH); digitalWrite(PUMP_B_IN2, LOW);  break;
    case 2: digitalWrite(PUMP_C_IN1, LOW);  digitalWrite(PUMP_C_IN2, HIGH); break; // reversed polarity
    case 3: digitalWrite(PUMP_D_IN1, HIGH); digitalWrite(PUMP_D_IN2, LOW);  break;
  }
}

void pumpOff(int pumpIndex) {
  switch (pumpIndex) {
    case 0: digitalWrite(PUMP_A_IN1, LOW); digitalWrite(PUMP_A_IN2, LOW); break;
    case 1: digitalWrite(PUMP_B_IN1, LOW); digitalWrite(PUMP_B_IN2, LOW); break;
    case 2: digitalWrite(PUMP_C_IN1, LOW); digitalWrite(PUMP_C_IN2, LOW); break;
    case 3: digitalWrite(PUMP_D_IN1, LOW); digitalWrite(PUMP_D_IN2, LOW); break;
  }
}

void allPumpsOff() {
  for (int i = 0; i < 4; i++) pumpOff(i);
}

// ════════════════════════════════════════════════════════════════
// BUTTON
// ════════════════════════════════════════════════════════════════

bool anyButtonPressed() {
  return (digitalRead(BTN1) == LOW ||
          digitalRead(BTN2) == LOW ||
          digitalRead(BTN3) == LOW);
}

// ════════════════════════════════════════════════════════════════
// LCD HELPERS
// ════════════════════════════════════════════════════════════════

void lcdRedraw() {
  tft.fillScreen(ILI9341_BLACK);
  tft.setTextSize(1);
  for (int i = 0; i < lcdLineCount; i++) {
    uint16_t color = ILI9341_WHITE;
    if      (lcdLines[i].startsWith("==="))           color = ILI9341_YELLOW;
    else if (lcdLines[i].startsWith("Dispensing"))    color = ILI9341_GREEN;
    else if (lcdLines[i].startsWith("Skip"))          color = ILI9341_CYAN;
    else if (lcdLines[i].startsWith("WiFi"))          color = ILI9341_GREEN;
    else if (lcdLines[i].startsWith("IP"))            color = ILI9341_GREEN;
    else if (lcdLines[i].startsWith("Error")  ||
             lcdLines[i].startsWith("failed") ||
             lcdLines[i].startsWith("timeout"))       color = ILI9341_RED;
    else if (lcdLines[i].startsWith("Connecting"))    color = ILI9341_YELLOW;
    tft.setTextColor(color);
    tft.setCursor(X, i * 14 + 2);
    tft.println(lcdLines[i]);
  }
}

void logPrint(String msg) {
  Serial.println(msg);
  if (lcdLineCount >= MAX_LINES) {
    for (int i = 0; i < MAX_LINES - 1; i++) lcdLines[i] = lcdLines[i + 1];
    lcdLines[MAX_LINES - 1] = msg;
  } else {
    lcdLines[lcdLineCount] = msg;
    lcdLineCount++;
  }
  lcdRedraw();
}

// ════════════════════════════════════════════════════════════════
// SCREEN FUNCTIONS
// ════════════════════════════════════════════════════════════════

// Show start.bmp with up to 4 lines of text overlay
void showStartScreen(String l1, String l2 = "", String l3 = "", String l4 = "", uint16_t col = COL_DARK) {
  tft.fillScreen(ILI9341_WHITE);
  lcdLineCount = 0;
  reader.drawBMP("/start.bmp", tft, 0, 0);
  tft.setTextSize(2);
  int y = 70;
  if (l1 != "") { tft.setTextColor(col);        tft.setCursor(X, y); tft.println(l1); y += 30; }
  if (l2 != "") { tft.setTextColor(col);        tft.setCursor(X, y); tft.println(l2); y += 30; }
  if (l3 != "") { tft.setTextColor(COL_ACCENT); tft.setCursor(X, y); tft.println(l3); y += 30; }
  if (l4 != "") { tft.setTextColor(COL_ACCENT); tft.setCursor(X, y); tft.println(l4); }
}

// Pump assignment confirmation screen (cream background + start.bmp)
void showPumpScreen() {
  tft.fillScreen(COL_CREAM);
  lcdLineCount = 0;

  char labels[] = {'A', 'B', 'C', 'D'};
  int y = 60;
  for (int i = 0; i < 4; i++) {
    tft.setTextSize(2);
    tft.setTextColor(COL_DARK);
    tft.setCursor(X, y);
    String ing = pumpIngredient[i] != "" ? pumpIngredient[i] : "-";
    tft.println("Pump " + String(labels[i]) + ": " + ing);
    y += 30;
  }

  // Note if present
  if (pendingNote != "") {
    tft.setTextSize(1);
    tft.setTextColor(COL_MID);
    tft.setCursor(X, y + 5);
    tft.println("Note: " + pendingNote);
  }

  // Confirm prompt
  tft.setTextSize(2);
  tft.setTextColor(COL_RED);
  tft.setCursor(X, 210);
  tft.println("Press to confirm");
}

// Map glass name to BMP filename
String getGlassImage(String glass) {
  glass.toLowerCase();
  if (glass == "martini")                          return "/martini.bmp";
  if (glass == "rocks")                            return "/rocks.bmp";
  if (glass == "highball")                         return "/highball.bmp";
  if (glass == "champagne")                        return "/champagne.bmp";
  if (glass == "mule_mug" || glass == "mule mug") return "/mulemug.bmp";
  return "";
}

// Cocktail ready screen — glass BMP background + details
void showReadyScreen() {
  tft.fillScreen(ILI9341_WHITE);
  lcdLineCount = 0;

  String imgPath = getGlassImage(pendingGlass);
  if (imgPath != "") reader.drawBMP(imgPath.c_str(), tft, 0, 0);

  // READY banner
  tft.fillRect(0, 0, 320, 32, COL_RED);
  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(2);
  tft.setCursor(X, 8);
  tft.println("READY");

  // Cocktail name
  tft.setTextColor(COL_DARK);
  tft.setTextSize(2);
  tft.setCursor(X, 40);
  tft.println(pendingCocktailName);

  // Glass
  tft.setTextColor(COL_MID);
  tft.setTextSize(2);
  tft.setCursor(X, 66);
  tft.println("Glass: " + pendingGlass);

  // Ingredients with pump label
  int yPos = 96;
  for (int i = 0; i < pendingIngredientCount && i < 5; i++) {
    tft.setTextSize(1);
    tft.setCursor(X, yPos);
    if (pendingIngredients[i].pumpIndex >= 0) {
      tft.setTextColor(COL_DARK);
      String pumpLabel = "Pump " + String((char)('A' + pendingIngredients[i].pumpIndex));
      tft.println(pendingIngredients[i].name + " " + pendingIngredients[i].amount_ml + "ml (" + pumpLabel + ")");
    } else {
      tft.setTextColor(COL_MID);
      tft.println(pendingIngredients[i].name + " " + pendingIngredients[i].amount_ml + "ml (manual)");
    }
    yPos += 14;
  }

  // Serving style — bold uppercase at bottom
  String serving = pendingServing;
  serving.replace("_", " ");
  serving.toUpperCase();
  tft.setTextColor(COL_RED);
  tft.setTextSize(2);
  tft.setCursor(X, 210);
  tft.println(serving);
}

// ════════════════════════════════════════════════════════════════
// DISPENSE
// ════════════════════════════════════════════════════════════════

void dispenseAll() {
  systemState = STATE_DISPENSING;
  Serial.println("=== Starting dispense: " + pendingCocktailName + " ===");

  for (int i = 0; i < pendingIngredientCount; i++) {
    if (pendingIngredients[i].pumpIndex < 0) {
      Serial.println("Skip (manual): " + pendingIngredients[i].name);
      continue;
    }

    int    pumpIdx   = pendingIngredients[i].pumpIndex;
    int    amount    = pendingIngredients[i].amount_ml;
    int    runTimeMs = (int)((float)amount / ML_PER_SECOND * 1000.0);
    String pumpLabel = "Pump " + String((char)('A' + pumpIdx));

    Serial.println("Dispensing " + String(amount) + "ml via " + pumpLabel +
                   " (" + pendingIngredients[i].name + ") for " + runTimeMs + "ms");

    // ─── Dispensing screen ───────────────────────────────────
    tft.fillScreen(ILI9341_BLACK);
    tft.fillRect(0, 0, 320, 32, COL_RED);
    tft.setTextColor(ILI9341_WHITE);
    tft.setTextSize(2);
    tft.setCursor(X, 8);
    tft.println("DISPENSING");

    tft.setTextColor(ILI9341_WHITE);
    tft.setTextSize(2);
    tft.setCursor(X, 50);
    tft.println(pendingIngredients[i].name);

    tft.setTextColor(ILI9341_YELLOW);
    tft.setTextSize(1);
    tft.setCursor(X, 82);
    tft.println(String(amount) + "ml via " + pumpLabel);

    tft.setCursor(X, 100);
    tft.println("Ingredient " + String(i + 1) + " of " + String(pendingIngredientCount));

    tft.drawRect(X, 120, 300, 20, ILI9341_WHITE);

    tft.setTextSize(1);
    tft.setTextColor(0x4A69);
    tft.setCursor(X, 150);
    tft.println("BTN3=Stop  Hold BTN1 3s=Cancel");

    // ─── Run pump with pause / resume / cancel ───────────────
    bool paused = false;
    bool cancelled = false;
    unsigned long elapsed = 0;
    unsigned long lastTick = millis();
    unsigned long btn1HoldStart = 0;
    bool btn1Holding = false;

    pumpOn(pumpIdx);

    while (elapsed < (unsigned long)runTimeMs) {
      unsigned long now = millis();

      if (!paused) elapsed += (now - lastTick);
      lastTick = now;

      // BTN1 hold 3s = cancel all
      if (digitalRead(BTN1) == LOW) {
        if (!btn1Holding) {
          btn1Holding = true;
          btn1HoldStart = millis();
        } else {
          float holdProgress = (float)(millis() - btn1HoldStart) / 3000.0f;
          int holdBar = (int)(holdProgress * 298);
          tft.fillRect(X, 175, holdBar, 6, ILI9341_RED);
          if (millis() - btn1HoldStart >= 3000) {
            pumpOff(pumpIdx);
            Serial.println("CANCELLED by hold");
            cancelled = true;
            break;
          }
        }
      } else {
        btn1Holding = false;
        btn1HoldStart = 0;
      }

      // BTN3 = pause
      if (digitalRead(BTN3) == LOW && !paused) {
        paused = true;
        pumpOff(pumpIdx);
        Serial.println("PAUSED");
        tft.fillRect(X, 165, 300, 16, ILI9341_BLACK);
        tft.setTextColor(ILI9341_YELLOW);
        tft.setTextSize(1);
        tft.setCursor(X, 165);
        tft.println("PAUSED: Press BTN2 to resume");
        delay(300);
      }

      // BTN2 = resume
      if (digitalRead(BTN2) == LOW && paused) {
        paused = false;
        lastTick = millis();
        pumpOn(pumpIdx);
        Serial.println("RESUMED");
        tft.fillRect(X, 165, 300, 16, ILI9341_BLACK);
        delay(300);
      }

      // Progress bar (only updates when running)
      if (!paused) {
        float progress = (float)elapsed / (float)runTimeMs;
        if (progress > 1.0f) progress = 1.0f;
        int barWidth = (int)(progress * 298);
        tft.fillRect(X + 1, 121, barWidth, 18, COL_RED);
      }

      delay(10);
    }

    pumpOff(pumpIdx);

    // If cancelled, return to idle immediately
    if (cancelled) {
      allPumpsOff();
      systemState = STATE_IDLE;
      showStartScreen("Waiting for", "Selection", "", "", COL_DARK);
      Serial.println("Cancelled — waiting for new selection");
      return;
    }

    delay(500);
  }

  // ─── ENJOY screen ────────────────────────────────────────────
  Serial.println("=== Done ===");
  tft.fillScreen(ILI9341_BLACK);
  tft.setTextColor(ILI9341_GREEN);
  tft.setTextSize(3);
  tft.setCursor(X, 80);
  tft.println("ENJOY!");
  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(2);
  tft.setCursor(X, 140);
  tft.println(pendingCocktailName);
  tft.setTextSize(1);
  tft.setCursor(X, 168);
  String serving = pendingServing;
  serving.replace("_", " ");
  tft.println("Glass: " + pendingGlass + "  |  " + serving);

  systemState = STATE_DONE;
  delay(4000);

  // Return to idle
  systemState = STATE_IDLE;
  showStartScreen("Waiting for", "Selection", "", "", COL_DARK);
  Serial.println("Waiting for new selection...");
}

// ════════════════════════════════════════════════════════════════
// PUMP INDEX LOOKUP
// ════════════════════════════════════════════════════════════════

int findPumpIndex(String ingredient) {
  ingredient.trim();
  ingredient.toLowerCase();
  for (int i = 0; i < 4; i++) {
    String p = pumpIngredient[i];
    p.trim();
    p.toLowerCase();
    if (p == ingredient) return i;
  }
  return -1;
}

// ════════════════════════════════════════════════════════════════
// GROQ API
// ════════════════════════════════════════════════════════════════

String callGroq(String pumpIngredients, String extraIngredients) {
  WiFiClientSecure client;
  client.setInsecure();

  Serial.println("Connecting to Groq...");
  if (!client.connect(groqHost, 443)) {
    Serial.println("Connection failed!");
    return "[]";
  }
  Serial.println("Connected. Sending...");

  String prompt =
    "I am building cocktails with an automated machine. "
    "Here is exactly what I have available: "
    "PUMP INGREDIENTS (dispensed automatically): " + pumpIngredients + ". ";

  if (extraIngredients != "") {
    prompt += "EXTRA INGREDIENTS (I have these but they are added manually, not by pump): " + extraIngredients + ". ";
  }

  prompt +=
    "Suggest up to 15 cocktails. Follow these rules STRICTLY: "
    "RULE 1 - AVAILABLE INGREDIENTS: Every ingredient listed above (both pump and extra) is 100% available to me. "
    "Do NOT mark any of these as missing. If vodka is in my list, vodka is available. "
    "RULE 2 - EXACT MATCH: If a cocktail can be made using ONLY ingredients from my lists above, suggest it normally. "
    "You do NOT need to use all of my ingredients — just use what that specific cocktail needs. "
    "RULE 3 - MOCKTAIL VERSION: If a well-known cocktail is missing exactly ONE ingredient that is NOT in my lists, "
    "you may suggest a mocktail version using only what I have. "
    "Use the original cocktail name. Add a 'note' field explaining what unlisted ingredient is missing. "
    "IMPORTANT: The missing ingredient must be something I did NOT list above. "
    "Never omit an ingredient I already have. "
    "RULE 4 - MORE THAN ONE MISSING: Do NOT suggest cocktails missing more than one ingredient. "
    "RULE 5 - RECIPE ACCURACY: Use well-known, authoritative recipes. "
    "Do NOT omit required ingredients to force a match. "
    "A daiquiri requires rum, lime juice, AND simple syrup. "
    "RULE 6 - QUANTITIES: Provide exact measurements in milliliters. Total around 150-200ml. Never 0ml. "
    "RULE 7 - GLASS: Use one of these exact values only: martini, rocks, highball, champagne, mule_mug. "
    "RULE 8 - SERVING: Use one of: straight_up, on_the_rocks, blended, neat. "
    "Water, ice, and salt/sugar as rim garnish are always assumed available. "
    "Simple syrup, grenadine, triple sec etc. are real ingredients — only available if I listed them. "
    "Quality over quantity — only suggest real, valid cocktails. "
    "IMPORTANT: Reply ONLY with a raw JSON array. No markdown, no backticks. Start with [ end with ]. "
    "[{\"name\":\"Screwdriver\","
    "\"ingredients\":[{\"name\":\"vodka\",\"amount_ml\":50},{\"name\":\"orange juice\",\"amount_ml\":150}],"
    "\"glass\":\"highball\",\"serving\":\"on_the_rocks\",\"note\":null}]";

  StaticJsonDocument<1024> doc;
  doc["model"] = "llama-3.3-70b-versatile";
  doc["max_tokens"] = 1800;
  JsonArray messages = doc.createNestedArray("messages");
  JsonObject msg = messages.createNestedObject();
  msg["role"] = "user";
  msg["content"] = prompt;

  String payload;
  serializeJson(doc, payload);

  client.println("POST /openai/v1/chat/completions HTTP/1.0");
  client.println("Host: api.groq.com");
  client.println("Content-Type: application/json");
  client.println("Accept-Encoding: identity");
  client.print("Authorization: Bearer ");
  client.println(groqApiKey);
  client.print("Content-Length: ");
  client.println(payload.length());
  client.println("Connection: close");
  client.println();
  client.println(payload);

  unsigned long timeout = millis();
  while (client.connected() && !client.available()) {
    if (millis() - timeout > 15000) { Serial.println("API timeout!"); return "[]"; }
    delay(10);
  }

  while (client.available()) {
    String line = client.readStringUntil('\n');
    if (line == "\r") break;
  }

  String response = "";
  while (client.available()) response += client.readStringUntil('\n');

  Serial.println("Raw response: " + response);

  DynamicJsonDocument responseDoc(16384);
  DeserializationError err = deserializeJson(responseDoc, response);
  if (err) {
    Serial.println("JSON parse failed: " + String(err.c_str()));
    return "[]";
  }

  String content = responseDoc["choices"][0]["message"]["content"].as<String>();
  Serial.println("Raw content: " + content);

  // Strip markdown code fences if present
  content.trim();
  if (content.startsWith("```")) {
    int start = content.indexOf('\n');
    int end   = content.lastIndexOf("```");
    if (start != -1 && end != -1 && end > start) {
      content = content.substring(start + 1, end);
      content.trim();
    }
  }

  // Find start of JSON array
  int arrayStart = content.indexOf('[');
  if (arrayStart > 0) content = content.substring(arrayStart);

  Serial.println("Cleaned content: " + content);
  return content;
}

// ════════════════════════════════════════════════════════════════
// WEB PAGE
// ════════════════════════════════════════════════════════════════

String buildSetupPage() {
  String html = "<!DOCTYPE html><html><head>";
  html += "<title>Cocktail Machine</title>";
  html += "<meta name='viewport' content='width=device-width, initial-scale=1'>";
  html += "<style>";
  html += "body { font-family: Arial; max-width: 500px; margin: 40px auto; padding: 20px; background: #1a1a2e; color: #eee; }";
  html += "h1, h2 { color: #e94560; }";
  html += "input[type=text] { width: 100%; padding: 10px; font-size: 16px; margin: 6px 0 12px 0; border-radius: 8px; border: none; box-sizing: border-box; }";
  html += "label { color: #aaa; font-size: 14px; }";
  html += "button { width: 100%; padding: 15px; font-size: 18px; background: #e94560; color: white; border: none; cursor: pointer; border-radius: 8px; margin-top: 10px; }";
  html += "button:hover { background: #c73652; }";
  html += "button:disabled { background: #888; cursor: not-allowed; }";
  html += ".cocktail { padding: 15px; margin: 10px 0; background: #16213e; border-radius: 8px; cursor: pointer; border: 1px solid #0f3460; }";
  html += ".cocktail:hover { background: #0f3460; }";
  html += ".cocktail strong { color: #e94560; font-size: 18px; }";
  html += ".cocktail small { color: #aaa; line-height: 1.8; }";
  html += "#status { color: #aaa; font-style: italic; margin-top: 10px; }";
  html += ".making { color: #4CAF50; font-weight: bold; font-size: 16px; }";
  html += ".section { background: #16213e; padding: 15px; border-radius: 8px; margin-bottom: 15px; border: 1px solid #0f3460; }";
  html += ".custom-btn { background: #0f3460; }";
  html += ".custom-btn:hover { background: #2945; }";
  html += "</style></head><body>";
  html += "<h1>Cocktail Machine</h1>";

  html += "<div class='section'>";
  html += "<h2>Assign Ingredients to Pumps</h2>";
  html += "<label>Pump A:</label><input type='text' id='pumpA' placeholder='e.g. vodka'>";
  html += "<label>Pump B:</label><input type='text' id='pumpB' placeholder='e.g. tequila'>";
  html += "<label>Pump C:</label><input type='text' id='pumpC' placeholder='e.g. orange juice'>";
  html += "<label>Pump D:</label><input type='text' id='pumpD' placeholder='e.g. cranberry juice'>";
  html += "</div>";

  html += "<div class='section'>";
  html += "<h2>Other Available Ingredients</h2>";
  html += "<label>Ingredients not in a pump (comma separated):</label>";
  html += "<input type='text' id='extras' placeholder='e.g. simple syrup, salt, ice'>";
  html += "</div>";

  html += "<button id='suggestBtn' onclick='getSuggestions()'>Get Cocktail Suggestions</button>";
  html += "<button class='custom-btn' onclick='customPour()'>Custom Pour</button>";
  html += "<p id='status'></p>";
  html += "<div id='results'></div>";
  html += "<script>";

  html += "var isLoading = false;";

  // ─── getSuggestions ─────────────────────────────────────────
  html += "async function getSuggestions() {";
  html += "  if (isLoading) return;";
  html += "  var pumpA = document.getElementById('pumpA').value.trim();";
  html += "  var pumpB = document.getElementById('pumpB').value.trim();";
  html += "  var pumpC = document.getElementById('pumpC').value.trim();";
  html += "  var pumpD = document.getElementById('pumpD').value.trim();";
  html += "  var extras = document.getElementById('extras').value.trim();";
  html += "  var pumps = [pumpA, pumpB, pumpC, pumpD].filter(function(x) { return x !== ''; });";
  html += "  if (pumps.length === 0) { alert('Assign at least one pump ingredient!'); return; }";
  html += "  isLoading = true;";
  html += "  document.getElementById('suggestBtn').disabled = true;";
  html += "  document.getElementById('suggestBtn').innerText = 'Please wait...';";
  html += "  document.getElementById('status').innerHTML = 'Asking AI, please wait...';";
  html += "  document.getElementById('results').innerHTML = '';";
  html += "  var formData = 'pumpA=' + encodeURIComponent(pumpA);";
  html += "  formData += '&pumpB=' + encodeURIComponent(pumpB);";
  html += "  formData += '&pumpC=' + encodeURIComponent(pumpC);";
  html += "  formData += '&pumpD=' + encodeURIComponent(pumpD);";
  html += "  formData += '&extras=' + encodeURIComponent(extras);";
  html += "  try {";
  html += "    var response = await fetch('/suggest', {";
  html += "      method: 'POST',";
  html += "      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },";
  html += "      body: formData";
  html += "    });";
  html += "    var text = await response.text();";
  html += "    console.log('Response:', text);";
  html += "    var cocktails = JSON.parse(text);";
  html += "    if (!cocktails || cocktails.length === 0) {";
  html += "      document.getElementById('status').innerHTML = 'No cocktails found. Try different ingredients.';";
  html += "    } else {";
  html += "      document.getElementById('status').innerHTML = 'Found ' + cocktails.length + ' cocktail(s). Tap one to make it!';";
  html += "      var html = '';";
  html += "      for (var i = 0; i < cocktails.length; i++) {";
  html += "        var ingredientList = '';";
  html += "        for (var j = 0; j < cocktails[i].ingredients.length; j++) {";
  html += "          ingredientList += cocktails[i].ingredients[j].name + ': ' + cocktails[i].ingredients[j].amount_ml + 'ml';";
  html += "          if (j < cocktails[i].ingredients.length - 1) ingredientList += '<br>';";
  html += "        }";
  html += "        var glassServe = '';";
  html += "        if (cocktails[i].glass || cocktails[i].serving) {";
  html += "          glassServe = '<br><span style=\"color:#4CAF50;\">Glass: ' + (cocktails[i].glass || 'n/a') + ' | Serve: ' + (cocktails[i].serving || 'n/a').replace(/_/g, ' ') + '</span>';";
  html += "        }";
  html += "        var noteHtml = '';";
  html += "        if (cocktails[i].note) {";
  html += "          noteHtml = '<br><span style=\"color:#f0a500;font-style:italic;\">Note: ' + cocktails[i].note + '</span>';";
  html += "        }";
  html += "        html += '<div class=\"cocktail\" onclick=\"selectCocktail(' + i + ')\"><strong>' + cocktails[i].name + '</strong><br><small>' + ingredientList + glassServe + noteHtml + '</small></div>';";
  html += "      }";
  html += "      document.getElementById('results').innerHTML = html;";
  html += "      window._cocktails = cocktails;";
  html += "    }";
  html += "  } catch(e) {";
  html += "    document.getElementById('status').innerHTML = 'Error: ' + e.message;";
  html += "    console.log('Error:', e);";
  html += "  }";
  html += "  isLoading = false;";
  html += "  document.getElementById('suggestBtn').disabled = false;";
  html += "  document.getElementById('suggestBtn').innerText = 'Get Cocktail Suggestions';";
  html += "}";

  // ─── selectCocktail ─────────────────────────────────────────
  html += "function selectCocktail(index) {";
  html += "  var cocktail = window._cocktails[index];";
  html += "  var msg = 'Queue ' + cocktail.name + ' for dispensing?\\n\\n';";
  html += "  for (var j = 0; j < cocktail.ingredients.length; j++) {";
  html += "    msg += cocktail.ingredients[j].name + ': ' + cocktail.ingredients[j].amount_ml + 'ml\\n';";
  html += "  }";
  html += "  if (cocktail.glass) msg += '\\nGlass: ' + cocktail.glass;";
  html += "  if (cocktail.serving) msg += '\\nServe: ' + cocktail.serving.replace(/_/g, ' ');";
  html += "  if (cocktail.note) msg += '\\nNote: ' + cocktail.note;";
  html += "  if (confirm(msg)) {";
  html += "    fetch('/make', {";
  html += "      method: 'POST',";
  html += "      headers: { 'Content-Type': 'application/json' },";
  html += "      body: JSON.stringify(cocktail)";
  html += "    }).then(function(r) { return r.text(); })";
  html += "    .then(function(t) {";
  html += "      document.getElementById('status').className = 'making';";
  html += "      document.getElementById('status').innerHTML = t;";
  html += "      document.getElementById('results').innerHTML = '';";
  html += "    }).catch(function(e) {";
  html += "      document.getElementById('status').innerHTML = 'Error: ' + e.message;";
  html += "    });";
  html += "  }";
  html += "}";

  // ─── customPour ─────────────────────────────────────────────
  html += "function customPour() {";
  html += "  var pumpA = document.getElementById('pumpA').value.trim();";
  html += "  var pumpB = document.getElementById('pumpB').value.trim();";
  html += "  var pumpC = document.getElementById('pumpC').value.trim();";
  html += "  var pumpD = document.getElementById('pumpD').value.trim();";
  html += "  var formData = 'pumpA=' + encodeURIComponent(pumpA);";
  html += "  formData += '&pumpB=' + encodeURIComponent(pumpB);";
  html += "  formData += '&pumpC=' + encodeURIComponent(pumpC);";
  html += "  formData += '&pumpD=' + encodeURIComponent(pumpD);";
  html += "  var xhr = new XMLHttpRequest();";
  html += "  xhr.open('POST', '/setpumps', false);";
  html += "  xhr.setRequestHeader('Content-Type', 'application/x-www-form-urlencoded');";
  html += "  xhr.send(formData);";
  html += "  var pumps = [pumpA, pumpB, pumpC, pumpD];";
  html += "  var labels = ['A', 'B', 'C', 'D'];";
  html += "  var ingredients = [];";
  html += "  for (var i = 0; i < 4; i++) {";
  html += "    if (pumps[i] === '') continue;";
  html += "    var ml = prompt('Pump ' + labels[i] + ' (' + pumps[i] + ') — how many ml?', '0');";
  html += "    if (ml === null) return;";
  html += "    var amount = parseFloat(ml);";
  html += "    if (isNaN(amount) || amount < 0) { alert('Invalid amount for Pump ' + labels[i]); return; }";
  html += "    if (amount > 0) {";
  html += "      ingredients.push({ name: pumps[i], amount_ml: Math.round(amount) });";
  html += "    }";
  html += "  }";
  html += "  if (ingredients.length === 0) { alert('No ingredients selected!'); return; }";
  html += "  var cocktail = { name: 'Custom', ingredients: ingredients, glass: 'highball', serving: 'on_the_rocks', note: null };";
  html += "  var confirmMsg = 'Custom Pour:\\n\\n';";
  html += "  for (var j = 0; j < ingredients.length; j++) {";
  html += "    confirmMsg += ingredients[j].name + ': ' + ingredients[j].amount_ml + 'ml\\n';";
  html += "  }";
  html += "  if (confirm(confirmMsg)) {";
  html += "    fetch('/make', {";
  html += "      method: 'POST',";
  html += "      headers: { 'Content-Type': 'application/json' },";
  html += "      body: JSON.stringify(cocktail)";
  html += "    }).then(function(r) { return r.text(); })";
  html += "    .then(function(t) {";
  html += "      document.getElementById('status').className = 'making';";
  html += "      document.getElementById('status').innerHTML = t;";
  html += "    }).catch(function(e) {";
  html += "      document.getElementById('status').innerHTML = 'Error: ' + e.message;";
  html += "    });";
  html += "  }";
  html += "}";

  html += "</script></body></html>";
  return html;
}

// ════════════════════════════════════════════════════════════════
// SETUP
// ════════════════════════════════════════════════════════════════

void setup() {
  Serial.begin(115200);
  delay(1000);

  // Motor pins
  pinMode(PUMP_A_IN1, OUTPUT); pinMode(PUMP_A_IN2, OUTPUT);
  pinMode(PUMP_B_IN1, OUTPUT); pinMode(PUMP_B_IN2, OUTPUT);
  pinMode(PUMP_C_IN1, OUTPUT); pinMode(PUMP_C_IN2, OUTPUT);
  pinMode(PUMP_D_IN1, OUTPUT); pinMode(PUMP_D_IN2, OUTPUT);
  allPumpsOff();

  // Button pins
  pinMode(BTN1, INPUT_PULLUP);
  pinMode(BTN2, INPUT_PULLUP);
  pinMode(BTN3, INPUT_PULLUP);

  // Deselect SPI devices before init
  pinMode(TFT_CS, OUTPUT);
  pinMode(SD_CS, OUTPUT);
  digitalWrite(TFT_CS, HIGH);
  digitalWrite(SD_CS, HIGH);

  // LCD init
  SPI.begin(TFT_SCK, TFT_MISO, TFT_MOSI);
  tft.begin(40000000);
  tft.setRotation(3);
  tft.fillScreen(ILI9341_WHITE);
  digitalWrite(TFT_CS, HIGH);

  // SD card init
  SdSpiConfig sdConfig(SD_CS, SHARED_SPI, SD_SCK_MHZ(4), &SPI);
  if (!SD.begin(sdConfig)) {
    Serial.println("SD card failed!");
    tft.setTextColor(COL_RED);
    tft.setTextSize(2);
    tft.setCursor(X, 100);
    tft.println("SD card failed!");
    delay(3000);
  } else {
    Serial.println("SD card OK!");
  }

  // ── Boot screen ──
  showStartScreen("Press", "Button", "To", "Start");
  Serial.println("Waiting for button press...");
  while (!anyButtonPressed()) { delay(10); }
  delay(50);
  while (anyButtonPressed()) { delay(10); }

  // ── WiFi ──
  showStartScreen("Connecting", "to WiFi...", "", "", COL_DARK);
  Serial.print("Connecting to WiFi");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println();
  Serial.println("WiFi connected! IP: " + WiFi.localIP().toString());

  showStartScreen("Connected!", "to WiFi", "", "", COL_DARK);
  delay(1500);
  showStartScreen("Go to:", WiFi.localIP().toString(), "Check browser", "", COL_DARK);

  // ── Server routes ──
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "text/html", buildSetupPage());
  });

  server.on("/suggest", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (isProcessing) { request->send(503, "application/json", "[]"); return; }
    isProcessing = true;

    pumpIngredient[0] = request->hasParam("pumpA", true) ? request->getParam("pumpA", true)->value() : "";
    pumpIngredient[1] = request->hasParam("pumpB", true) ? request->getParam("pumpB", true)->value() : "";
    pumpIngredient[2] = request->hasParam("pumpC", true) ? request->getParam("pumpC", true)->value() : "";
    pumpIngredient[3] = request->hasParam("pumpD", true) ? request->getParam("pumpD", true)->value() : "";
    String extras      = request->hasParam("extras", true) ? request->getParam("extras", true)->value() : "";

    String pumpList = "";
    for (int i = 0; i < 4; i++) {
      if (pumpIngredient[i] != "") {
        if (pumpList != "") pumpList += ", ";
        pumpList += pumpIngredient[i];
      }
    }

    Serial.println("Pumps: " + pumpList);
    if (extras != "") Serial.println("Extras: " + extras);

    String suggestions = callGroq(pumpList, extras);
    isProcessing = false;
    request->send(200, "application/json", suggestions);
  });

  server.on("/setpumps", HTTP_POST, [](AsyncWebServerRequest *request) {
    pumpIngredient[0] = request->hasParam("pumpA", true) ? request->getParam("pumpA", true)->value() : "";
    pumpIngredient[1] = request->hasParam("pumpB", true) ? request->getParam("pumpB", true)->value() : "";
    pumpIngredient[2] = request->hasParam("pumpC", true) ? request->getParam("pumpC", true)->value() : "";
    pumpIngredient[3] = request->hasParam("pumpD", true) ? request->getParam("pumpD", true)->value() : "";
    Serial.println("Pumps set via /setpumps: " + pumpIngredient[0] + ", " + pumpIngredient[1] + ", " + pumpIngredient[2] + ", " + pumpIngredient[3]);
    request->send(200, "text/plain", "OK");
  });

  server.on("/make", HTTP_POST, [](AsyncWebServerRequest *request) {}, NULL,
    [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
      if (systemState == STATE_DISPENSING) {
        request->send(503, "text/plain", "Machine is busy dispensing!");
        return;
      }

      String body = "";
      for (size_t i = 0; i < len; i++) body += (char)data[i];

      DynamicJsonDocument doc(2048);
      deserializeJson(doc, body);

      pendingCocktailName    = doc["name"].as<String>();
      pendingGlass           = doc["glass"].as<String>();
      pendingServing         = doc["serving"].as<String>();
      pendingNote            = doc["note"].isNull() ? "" : doc["note"].as<String>();
      pendingIngredientCount = 0;

      JsonArray ingredients = doc["ingredients"].as<JsonArray>();
      for (JsonObject ing : ingredients) {
        if (pendingIngredientCount >= MAX_INGREDIENTS) break;
        pendingIngredients[pendingIngredientCount].name      = ing["name"].as<String>();
        pendingIngredients[pendingIngredientCount].amount_ml = ing["amount_ml"].as<int>();
        pendingIngredients[pendingIngredientCount].pumpIndex = findPumpIndex(ing["name"].as<String>());
        pendingIngredientCount++;
      }

      Serial.println("Cocktail queued: " + pendingCocktailName);
      systemState = STATE_READY;
      showPumpScreen();

      request->send(200, "text/plain",
        pendingCocktailName + " queued! Check the LCD and press any button to confirm.");
    }
  );

  server.begin();
  Serial.println("Server started! IP: " + WiFi.localIP().toString());
}

// ════════════════════════════════════════════════════════════════
// LOOP
// ════════════════════════════════════════════════════════════════

void loop() {
  if (systemState == STATE_READY && anyButtonPressed()) {
    delay(50);
    if (!anyButtonPressed()) return;

    // Any button confirms pump screen → show ready screen
    while (anyButtonPressed()) { delay(10); }
    Serial.println("Confirmed — showing ready screen");
    showReadyScreen();

    // Wait for press on ready screen
    while (!anyButtonPressed()) { delay(10); }
    delay(50);

    // BTN1 = cancel, go back to idle
    if (digitalRead(BTN1) == LOW) {
      while (anyButtonPressed()) { delay(10); }
      Serial.println("Cancelled — waiting for new selection");
      systemState = STATE_IDLE;
      showStartScreen("Waiting for", "Selection", "", "", COL_DARK);
      return;
    }

    // Any other button = start dispensing
    while (anyButtonPressed()) { delay(10); }
    Serial.println("Starting dispense!");
    dispenseAll();
  }
}
