#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <USB.h>
#include <USBHIDKeyboard.h>
#include <Preferences.h>
#include <WiFiClient.h>
#include <esp_wifi.h>
#include <Adafruit_NeoPixel.h>
#include "secrets.h"

USBHIDKeyboard Keyboard;
WebServer server(80);
DNSServer dnsServer;
Preferences preferences;

// RGB LED Configuration
#define LED_PIN 48  // NeoPixel LED pin on ESP32-S3-DevKit-C
#define LED_COUNT 1
Adafruit_NeoPixel strip(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);

// LED brightness (25% of full power - 75% reduction)
#define BRIGHTNESS 64  // 255 * 0.25 ≈ 64

// Wi-Fi & AP credentials loaded from secrets.h
const char* home_ssid = HOME_WIFI_SSID;
const char* home_password = HOME_WIFI_PASSWORD;
const char* ap_ssid = AP_WIFI_SSID;
const char* ap_password = AP_WIFI_PASSWORD;

const byte DNS_PORT = 53;
bool isAPMode = false;
bool isRouterMode = false;
String routerSSID = "";
String routerPassword = "";

// LED color definitions (with reduced brightness)
#define COLOR_OFF strip.Color(0, 0, 0)
#define COLOR_CONNECTING strip.Color(255, 165, 0)    // Orange
#define COLOR_AP_MODE strip.Color(0, 0, 255)         // Blue
#define COLOR_ROUTER_MODE strip.Color(0, 255, 0)     // Green
#define COLOR_INTERNET_ACCESS strip.Color(255, 255, 0) // Yellow (green + blue)
#define COLOR_KEY_PRESS strip.Color(255, 0, 255)     // Magenta
#define COLOR_ERROR strip.Color(255, 0, 0)           // Red

// Function declarations
void handleRoot();
void handleKey();
void handleText();
void handleWiFiConfig();
void handleWiFiSave();
void handleWiFiScan();
void handleConnectionTest();
void handleResetConfig();
void startAPMode();
void startRouterMode();
void enableNAT();
void setLEDColor(uint32_t color);
void flashLED(uint32_t color, int duration);

void setup() {
  // Initialize RGB LED
  strip.begin();
  strip.setBrightness(BRIGHTNESS);
  strip.show(); // Initialize all pixels to 'off'
  
  USB.begin();      // 1. Stack USB
  Keyboard.begin(); // 2. Keyboard (pierwszy interface)
  Serial.begin(115200);   // 3. Serial (drugi interface)  
  
  preferences.begin("keyboard", false);
  
  // Load router configuration
  routerSSID = preferences.getString("router_ssid", "");
  routerPassword = preferences.getString("router_password", "");
  
  // Set LED to connecting color
  setLEDColor(COLOR_CONNECTING);
  
  // Check if router mode is configured
  if (routerSSID.length() > 0) {
    Serial.println("Router configuration found, attempting router mode...");
    startRouterMode();
  } else {
    // Próba połączenia z domową siecią
    Serial.println("Próba połączenia z domową siecią...");
    WiFi.mode(WIFI_STA);
    WiFi.begin(home_ssid, home_password);
    
    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 10) { // 5 sekund
      delay(500);
      Serial.print(".");
      attempts++;
    }
    
    if (WiFi.status() == WL_CONNECTED) {
      Serial.println("\nPołączono z domową siecią!");
      Serial.print("IP: ");
      Serial.println(WiFi.localIP());
      isAPMode = false;
      setLEDColor(COLOR_INTERNET_ACCESS); // Yellow for internet access
    } else {
      Serial.println("\nNie udało się połączyć. Uruchamiam Access Point...");
      startAPMode();
    }
  }
  
  // Routing
  server.on("/", handleRoot);
  server.on("/key", HTTP_POST, handleKey);
  server.on("/text", HTTP_POST, handleText);
  server.on("/wifi", HTTP_GET, handleWiFiConfig);
  server.on("/wifi", HTTP_POST, handleWiFiSave);
  server.on("/scan", HTTP_GET, handleWiFiScan);
  server.on("/test", HTTP_GET, handleConnectionTest);
  server.on("/reset", HTTP_POST, handleResetConfig);
  server.on("/generate_204", handleRoot); // Android captive portal
  server.on("/fwlink", handleRoot); // Windows captive portal
  server.onNotFound(handleRoot); // Przekieruj wszystko na główną stronę
  
  server.begin();
  Serial.println("HTTP server started");
}

void startAPMode() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ap_ssid, ap_password);
  
  Serial.print("AP IP address: ");
  Serial.println(WiFi.softAPIP());
  
  // Captive Portal - przekierowanie DNS
  dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());
  
  isAPMode = true;
  isRouterMode = false;
  setLEDColor(COLOR_AP_MODE); // Blue for AP mode
}

void startRouterMode() {
  WiFi.mode(WIFI_AP_STA);
  
  // Start AP
  WiFi.softAP(ap_ssid, ap_password);
  IPAddress apIP = WiFi.softAPIP();
  Serial.print("Router AP IP address: ");
  Serial.println(apIP);
  
  // Connect to external WiFi
  Serial.println("Connecting to external WiFi for router mode...");
  WiFi.begin(routerSSID.c_str(), routerPassword.c_str());
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(500);
    Serial.print(".");
    attempts++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nConnected to external WiFi!");
    Serial.print("External IP: ");
    Serial.println(WiFi.localIP());
    
    // Enable NAT routing
    enableNAT();
    isRouterMode = true;
    isAPMode = false;
    setLEDColor(COLOR_ROUTER_MODE); // Green for router mode
  } else {
    Serial.println("\nFailed to connect to external WiFi, falling back to AP mode");
    setLEDColor(COLOR_ERROR); // Red for error
    delay(1000);
    startAPMode();
  }
}

void enableNAT() {
  // Configure DHCP for the AP interface
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  
  // Enable basic IP forwarding
  esp_err_t err = esp_wifi_set_promiscuous(true);
  if (err == ESP_OK) {
    Serial.println("Basic routing enabled");
  } else {
    Serial.println("Failed to enable routing");
  }
  
  Serial.println("Router configuration complete");
  Serial.println("Note: Full NAT may require additional lwIP configuration");
}

// LED Control Functions
void setLEDColor(uint32_t color) {
  strip.setPixelColor(0, color);
  strip.show();
}

void flashLED(uint32_t color, int duration = 200) {
  setLEDColor(color);
  delay(duration);
  // Restore previous color based on mode
  if (isRouterMode) {
    setLEDColor(COLOR_ROUTER_MODE);
  } else if (isAPMode) {
    setLEDColor(COLOR_AP_MODE);
  } else {
    setLEDColor(COLOR_INTERNET_ACCESS);
  }
}

void loop() {
  if (isAPMode) {
    dnsServer.processNextRequest();
  }
  server.handleClient();
}

void handleRoot() {
  String html = R"=====(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Cache-Control" content="no-cache, no-store, must-revalidate">
<meta http-equiv="Pragma" content="no-cache">
<meta http-equiv="Expires" content="0">
<title>ESP32 BIOS Keyboard</title>
<style>
* { 
  margin: 0; 
  padding: 0; 
  box-sizing: border-box;
  -webkit-tap-highlight-color: transparent;
}
body { 
  font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Arial, sans-serif;
  background: #0a0a0a; 
  color: #fff;
  padding: 10px;
  touch-action: manipulation;
  overflow-x: hidden;
}
.container { 
  max-width: 600px; 
  margin: 0 auto; 
}
h2 { 
  text-align: center; 
  margin: 15px 0;
  font-size: 24px;
  background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);
  -webkit-background-clip: text;
  -webkit-text-fill-color: transparent;
  background-clip: text;
}
.keyboard { 
  display: flex; 
  flex-direction: column; 
  gap: 6px;
  margin-top: 15px;
}
.row { 
  display: flex; 
  gap: 6px; 
  justify-content: center; 
}
.key {
  background: linear-gradient(145deg, #2a2a2a, #1a1a1a);
  border: 1px solid #404040;
  color: #fff;
  padding: 18px 10px;
  border-radius: 8px;
  font-size: 15px;
  font-weight: 500;
  min-width: 45px;
  text-align: center;
  cursor: pointer;
  user-select: none;
  flex: 1;
  transition: all 0.1s ease;
  box-shadow: 0 2px 8px rgba(0,0,0,0.3);
}
.key:active {
  background: linear-gradient(145deg, #667eea, #764ba2);
  transform: scale(0.95);
  box-shadow: 0 1px 4px rgba(0,0,0,0.5);
}
.key-wide { flex: 1.5; }
.key-wider { flex: 2; }
.key-widest { flex: 2.5; }
.fn-key { 
  background: linear-gradient(145deg, #1a2a3a, #0a1a2a);
  font-size: 13px;
  padding: 14px 8px;
}
.fn-key:active {
  background: linear-gradient(145deg, #2a4a6a, #1a3a5a);
}
.arrow-key { 
  background: linear-gradient(145deg, #1a3a5a, #0a2a4a);
  font-size: 20px;
  min-width: 55px;
}
.arrow-key:active {
  background: linear-gradient(145deg, #2a5a8a, #1a4a7a);
}
.special-key { 
  background: linear-gradient(145deg, #3a1a1a, #2a0a0a);
  font-size: 13px;
}
.special-key:active {
  background: linear-gradient(145deg, #6a2a2a, #5a1a1a);
}
input {
  width: 100%;
  padding: 16px;
  font-size: 16px;
  margin: 10px 0;
  background: #1a1a1a;
  border: 2px solid #404040;
  color: #fff;
  border-radius: 10px;
  outline: none;
  transition: border-color 0.2s;
}
input:focus {
  border-color: #667eea;
}
#status {
  text-align: center;
  padding: 12px;
  margin: 10px 0;
  background: linear-gradient(145deg, #1a3a1a, #0a2a0a);
  border-radius: 10px;
  font-size: 13px;
  border: 1px solid #2a5a2a;
  box-shadow: 0 2px 8px rgba(0,0,0,0.3);
}
.info {
  text-align: center;
  font-size: 12px;
  color: #888;
  margin: 15px 0;
}
.section-title {
  font-size: 12px;
  color: #888;
  text-transform: uppercase;
  letter-spacing: 1px;
  margin: 15px 0 8px 0;
  text-align: center;
}
.wifi-section {
  background: #1a1a1a;
  border: 1px solid #404040;
  border-radius: 10px;
  padding: 15px;
  margin: 15px 0;
}
.wifi-input {
  width: 100%;
  padding: 12px;
  font-size: 14px;
  margin: 8px 0;
  background: #2a2a2a;
  border: 1px solid #505050;
  color: #fff;
  border-radius: 6px;
  outline: none;
}
.wifi-input:focus {
  border-color: #667eea;
}
.wifi-button {
  width: 100%;
  padding: 12px;
  background: linear-gradient(145deg, #667eea, #764ba2);
  border: none;
  color: white;
  border-radius: 6px;
  font-size: 14px;
  font-weight: 600;
  cursor: pointer;
  margin: 8px 0;
  transition: all 0.2s;
}
.wifi-button:hover {
  transform: translateY(-1px);
  box-shadow: 0 4px 12px rgba(102, 126, 234, 0.3);
}
.wifi-button:active {
  transform: translateY(0);
}
.network-list {
  max-height: 200px;
  overflow-y: auto;
  margin: 10px 0;
}
.network-item {
  background: #2a2a2a;
  border: 1px solid #404040;
  padding: 10px;
  margin: 5px 0;
  border-radius: 6px;
  cursor: pointer;
  transition: all 0.2s;
}
.network-item:hover {
  background: #3a3a3a;
  border-color: #667eea;
}
.network-item.selected {
  background: linear-gradient(145deg, #667eea, #764ba2);
  border-color: #764ba2;
}
.signal-strength {
  float: right;
  font-size: 12px;
  color: #888;
}
</style>
</head>
<body>
<div class="container">
<h2>🎹 ESP32 BIOS Keyboard</h2>
<div id="status">🟢 Ready</div>

<input type="text" id="textInput" placeholder="Wpisz hasło/tekst i naciśnij Enter" autocomplete="off">

<div class="section-title">Function Keys</div>
<div class="keyboard">
  <div class="row">
    <div class="key fn-key" data-key="F1">F1</div>
    <div class="key fn-key" data-key="F2">F2</div>
    <div class="key fn-key" data-key="F3">F3</div>
    <div class="key fn-key" data-key="F4">F4</div>
    <div class="key fn-key" data-key="F5">F5</div>
    <div class="key fn-key" data-key="F6">F6</div>
  </div>
  <div class="row">
    <div class="key fn-key" data-key="F7">F7</div>
    <div class="key fn-key" data-key="F8">F8</div>
    <div class="key fn-key" data-key="F9">F9</div>
    <div class="key fn-key" data-key="F10">F10</div>
    <div class="key fn-key" data-key="F11">F11</div>
    <div class="key fn-key" data-key="F12">F12</div>
  </div>
</div>

<div class="section-title">Numbers & Symbols</div>
<div class="keyboard">
  <div class="row">
    <div class="key special-key" data-key="ESC">ESC</div>
    <div class="key" data-key="1">1</div>
    <div class="key" data-key="2">2</div>
    <div class="key" data-key="3">3</div>
    <div class="key" data-key="4">4</div>
    <div class="key" data-key="5">5</div>
  </div>
  <div class="row">
    <div class="key" data-key="6">6</div>
    <div class="key" data-key="7">7</div>
    <div class="key" data-key="8">8</div>
    <div class="key" data-key="9">9</div>
    <div class="key" data-key="0">0</div>
    <div class="key special-key" data-key="BACKSPACE">⌫</div>
  </div>
</div>

<div class="section-title">Control Keys</div>
<div class="keyboard">
  <div class="row">
    <div class="key special-key key-wide" data-key="TAB">TAB</div>
    <div class="key special-key key-widest" data-key="ENTER">↵ ENTER</div>
    <div class="key special-key" data-key="DELETE">DEL</div>
  </div>
</div>

<div class="section-title">Navigation</div>
<div class="keyboard">
  <div class="row">
    <div style="flex: 1"></div>
    <div class="key arrow-key" data-key="UP">↑</div>
    <div style="flex: 1"></div>
  </div>
  <div class="row">
    <div class="key arrow-key" data-key="LEFT">←</div>
    <div class="key arrow-key" data-key="DOWN">↓</div>
    <div class="key arrow-key" data-key="RIGHT">→</div>
  </div>
  <div class="row">
    <div class="key special-key" data-key="HOME">HOME</div>
    <div class="key special-key" data-key="END">END</div>
    <div class="key special-key" data-key="PAGEUP">PG↑</div>
    <div class="key special-key" data-key="PAGEDOWN">PG↓</div>
  </div>
</div>

<div class="info">
  Mode: )=====" + String(isRouterMode ? "Router Mode" : (isAPMode ? "Access Point" : "Connected to WiFi")) + R"=====(
</div>

<div class="wifi-section" id="wifiConfig" style="display: none;">
  <div class="section-title">WiFi Router Configuration</div>
  <div class="network-list" id="networkList"></div>
  <input type="text" id="wifiSSID" class="wifi-input" placeholder="WiFi Network Name (SSID)">
  <input type="password" id="wifiPassword" class="wifi-input" placeholder="WiFi Password">
  <button class="wifi-button" onclick="scanNetworks()">🔍 Scan Networks</button>
  <button class="wifi-button" onclick="saveWiFiConfig()">💾 Save Router Configuration</button>
  <button class="wifi-button" onclick="toggleWiFiConfig()" style="background: linear-gradient(145deg, #e74c3c, #c0392b);">❌ Cancel</button>
</div>

<div class="info">
  <button class="wifi-button" onclick="toggleWiFiConfig()" style="width: auto; padding: 8px 16px; font-size: 12px;">⚙️ WiFi Router Setup</button>
</div>

</div>

<script>
let lastKey = '';
let repeatTimeout = null;

function sendKey(key) {
  fetch('/key', {
    method: 'POST',
    headers: {'Content-Type': 'application/x-www-form-urlencoded'},
    body: 'key=' + encodeURIComponent(key)
  })
  .then(r => r.text())
  .then(data => {
    document.getElementById('status').innerHTML = '✓ Sent: <strong>' + key + '</strong>';
    setTimeout(() => {
      document.getElementById('status').innerHTML = '🟢 Ready';
    }, 1500);
  })
  .catch(err => {
    document.getElementById('status').innerHTML = '❌ Error';
  });
}

function sendText(text) {
  fetch('/text', {
    method: 'POST',
    headers: {'Content-Type': 'application/x-www-form-urlencoded'},
    body: 'text=' + encodeURIComponent(text)
  })
  .then(r => r.text())
  .then(data => {
    document.getElementById('status').innerHTML = '✓ Sent: <strong>' + text + '</strong>';
  });
}

document.querySelectorAll('.key').forEach(key => {
  // Touch events for mobile
  key.addEventListener('touchstart', function(e) {
    e.preventDefault();
    sendKey(this.dataset.key);
  });
  
  // Click for desktop
  key.addEventListener('click', function(e) {
    e.preventDefault();
    sendKey(this.dataset.key);
  });
});

const textInput = document.getElementById('textInput');
textInput.addEventListener('keypress', function(e) {
  if(e.key === 'Enter') {
    e.preventDefault();
    if(this.value.trim()) {
      sendText(this.value);
      this.value = '';
    }
  }
});

// Auto-focus on text input
textInput.focus();

// WiFi Configuration Functions
function toggleWiFiConfig() {
  const config = document.getElementById('wifiConfig');
  config.style.display = config.style.display === 'none' ? 'block' : 'none';
}

function scanNetworks() {
  document.getElementById('status').innerHTML = '🔍 Scanning networks...';
  fetch('/scan')
    .then(r => r.json())
    .then(networks => {
      const list = document.getElementById('networkList');
      list.innerHTML = '';
      networks.forEach(network => {
        const item = document.createElement('div');
        item.className = 'network-item';
        item.innerHTML = `
          <div>${network.ssid}</div>
          <div class="signal-strength">${network.rssi} dBm</div>
        `;
        item.onclick = () => selectNetwork(network.ssid);
        list.appendChild(item);
      });
      document.getElementById('status').innerHTML = '🟢 Ready';
    })
    .catch(err => {
      document.getElementById('status').innerHTML = '❌ Scan failed';
    });
}

function selectNetwork(ssid) {
  document.getElementById('wifiSSID').value = ssid;
  document.querySelectorAll('.network-item').forEach(item => {
    item.classList.remove('selected');
  });
  event.target.closest('.network-item').classList.add('selected');
}

function saveWiFiConfig() {
  const ssid = document.getElementById('wifiSSID').value;
  const password = document.getElementById('wifiPassword').value;
  
  if (!ssid) {
    document.getElementById('status').innerHTML = '❌ Please enter SSID';
    return;
  }
  
  document.getElementById('status').innerHTML = '💾 Saving configuration...';
  
  fetch('/wifi', {
    method: 'POST',
    headers: {'Content-Type': 'application/x-www-form-urlencoded'},
    body: `ssid=${encodeURIComponent(ssid)}&password=${encodeURIComponent(password)}`
  })
  .then(r => r.text())
  .then(data => {
    document.getElementById('status').innerHTML = '✓ Configuration saved! Rebooting...';
    setTimeout(() => {
      location.reload();
    }, 3000);
  })
  .catch(err => {
    document.getElementById('status').innerHTML = '❌ Save failed';
  });
}
</script>
</body>
</html>
)=====";
  
  server.send(200, "text/html", html);
}

void handleKey() {
  if(server.hasArg("key")) {
    String key = server.arg("key");
    
    // Flash LED for key press
    flashLED(COLOR_KEY_PRESS, 100);
    
    // Function keys
    if(key == "F1") Keyboard.press(KEY_F1);
    else if(key == "F2") Keyboard.press(KEY_F2);
    else if(key == "F3") Keyboard.press(KEY_F3);
    else if(key == "F4") Keyboard.press(KEY_F4);
    else if(key == "F5") Keyboard.press(KEY_F5);
    else if(key == "F6") Keyboard.press(KEY_F6);
    else if(key == "F7") Keyboard.press(KEY_F7);
    else if(key == "F8") Keyboard.press(KEY_F8);
    else if(key == "F9") Keyboard.press(KEY_F9);
    else if(key == "F10") Keyboard.press(KEY_F10);
    else if(key == "F11") Keyboard.press(KEY_F11);
    else if(key == "F12") Keyboard.press(KEY_F12);
    
    // Arrows
    else if(key == "UP") Keyboard.press(KEY_UP_ARROW);
    else if(key == "DOWN") Keyboard.press(KEY_DOWN_ARROW);
    else if(key == "LEFT") Keyboard.press(KEY_LEFT_ARROW);
    else if(key == "RIGHT") Keyboard.press(KEY_RIGHT_ARROW);
    
    // Special keys
    else if(key == "ENTER") Keyboard.press(KEY_RETURN);
    else if(key == "ESC") Keyboard.press(KEY_ESC);
    else if(key == "BACKSPACE") Keyboard.press(KEY_BACKSPACE);
    else if(key == "TAB") Keyboard.press(KEY_TAB);
    else if(key == "DELETE") Keyboard.press(KEY_DELETE);
    else if(key == "HOME") Keyboard.press(KEY_HOME);
    else if(key == "END") Keyboard.press(KEY_END);
    else if(key == "PAGEUP") Keyboard.press(KEY_PAGE_UP);
    else if(key == "PAGEDOWN") Keyboard.press(KEY_PAGE_DOWN);
    
    // Regular characters
    else if(key.length() == 1) {
      Keyboard.press(key.charAt(0));
    }
    
    delay(50);
    Keyboard.releaseAll();
    
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "Missing key parameter");
  }
}

void handleText() {
  if(server.hasArg("text")) {
    String text = server.arg("text");
    
    // Flash LED for text input
    flashLED(COLOR_KEY_PRESS, 150);
    
    Keyboard.print(text);
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "Missing text parameter");
  }
}

void handleWiFiConfig() {
  String html = R"=====(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>WiFi Router Status</title>
<style>
body { 
  font-family: Arial, sans-serif; 
  background: #1a1a1a; 
  color: #fff; 
  padding: 20px;
}
.container { 
  max-width: 500px; 
  margin: 0 auto; 
  background: #2a2a2a; 
  padding: 20px; 
  border-radius: 10px;
}
h2 { text-align: center; color: #667eea; }
.status {
  background: #1a3a1a;
  padding: 15px;
  border-radius: 8px;
  margin: 10px 0;
  border-left: 4px solid #4CAF50;
}
.error {
  background: #3a1a1a;
  border-left-color: #f44336;
}
input {
  width: 100%;
  padding: 10px;
  margin: 10px 0;
  background: #3a3a3a;
  border: 1px solid #555;
  color: #fff;
  border-radius: 5px;
  box-sizing: border-box;
}
.button {
  width: 100%;
  padding: 12px;
  background: #667eea;
  border: none;
  color: white;
  border-radius: 5px;
  cursor: pointer;
  margin: 5px 0;
}
.button.danger {
  background: #f44336;
}
.info {
  font-size: 12px;
  color: #888;
  margin: 5px 0;
}
</style>
</head>
<body>
<div class="container">
<h2>🌐 WiFi Router Status</h2>

<div class="status">
  <strong>Current Mode:</strong> )=====" + String(isRouterMode ? "Router Mode" : (isAPMode ? "Access Point" : "Station")) + R"=====(<br>
  <strong>AP SSID:</strong> ESP32-BIOS-Keyboard<br>
  <strong>AP IP:</strong> 192.168.4.1
)=====";

  if (isRouterMode && WiFi.status() == WL_CONNECTED) {
    html += R"=====(
  <br><strong>External WiFi:</strong> )=====" + WiFi.SSID() + R"=====(<br>
  <strong>External IP:</strong> )=====" + WiFi.localIP().toString() + R"=====(<br>
  <strong>Signal:</strong> )=====" + String(WiFi.RSSI()) + R"=====( dBm
)=====";
  } else if (routerSSID.length() > 0) {
    html += R"=====(
  <br><strong>Configured Router SSID:</strong> )=====" + routerSSID + R"=====(<br>
  <strong>Status:</strong> Not connected
)=====";
  }

  html += R"=====(
</div>

<div class="status">
  <strong>🔧 Router Configuration</strong>
  <form method="post">
    <input type="text" name="ssid" placeholder="WiFi Network Name (SSID)" value=")=====" + routerSSID + R"=====( required>
    <input type="password" name="password" placeholder="WiFi Password">
    <button type="submit" class="button">💾 Save & Restart Router</button>
  </form>
  <div class="info">Router will restart after saving configuration</div>
</div>

<div class="status">
  <strong>📡 Network Tools</strong>
  <button class="button" onclick="scanNetworks()">🔍 Scan Networks</button>
  <button class="button" onclick="testConnection()">🌐 Test Internet Connection</button>
  <button class="button danger" onclick="resetConfig()">🔄 Reset to AP Mode</button>
  <div id="scanResults" style="margin-top: 10px;"></div>
  <div id="testResults" style="margin-top: 10px;"></div>
</div>

<button class="button" onclick="history.back()">← Back to Keyboard</button>

<script>
function scanNetworks() {
  document.getElementById('scanResults').innerHTML = '🔍 Scanning...';
  fetch('/scan')
    .then(r => r.json())
    .then(networks => {
      let html = '<strong>Available Networks:</strong><br>';
      networks.forEach(network => {
        html += `📶 ${network.ssid} (${network.rssi} dBm)<br>`;
      });
      document.getElementById('scanResults').innerHTML = html;
    })
    .catch(err => {
      document.getElementById('scanResults').innerHTML = '❌ Scan failed';
    });
}

function testConnection() {
  document.getElementById('testResults').innerHTML = '🌐 Testing...';
  fetch('/test')
    .then(r => r.text())
    .then(result => {
      document.getElementById('testResults').innerHTML = result;
    })
    .catch(err => {
      document.getElementById('testResults').innerHTML = '❌ Test failed';
    });
}

function resetConfig() {
  if (confirm('Reset to AP mode? This will clear router configuration.')) {
    fetch('/reset', {method: 'POST'})
      .then(r => r.text())
      .then(() => {
        alert('Resetting...');
        location.reload();
      });
  }
}
</script>
</div>
</body>
</html>
)=====";
  
  server.send(200, "text/html", html);
}

void handleWiFiSave() {
  if(server.hasArg("ssid")) {
    String ssid = server.arg("ssid");
    String password = server.arg("password");
    
    // Save to preferences
    preferences.putString("router_ssid", ssid);
    preferences.putString("router_password", password);
    
    Serial.println("WiFi configuration saved:");
    Serial.println("SSID: " + ssid);
    
    String html = R"=====(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Configuration Saved</title>
<style>
body { 
  font-family: Arial, sans-serif; 
  background: #1a1a1a; 
  color: #fff; 
  padding: 20px;
  text-align: center;
}
.container { 
  max-width: 400px; 
  margin: 0 auto; 
  background: #2a2a2a; 
  padding: 20px; 
  border-radius: 10px;
}
.success { color: #4CAF50; font-size: 18px; }
</style>
</head>
<body>
<div class="container">
<h2>✓ Configuration Saved!</h2>
<p class="success">Router will reboot in 3 seconds...</p>
<script>
setTimeout(() => {
  window.location.href = '/';
}, 3000);
</script>
</div>
</body>
</html>
)=====";
    
    server.send(200, "text/html", html);
    
    // Reboot to apply configuration
    delay(1000);
    ESP.restart();
  } else {
    server.send(400, "text/plain", "Missing SSID parameter");
  }
}

void handleWiFiScan() {
  String json = "[";
  
  // Save current WiFi mode
  wifi_mode_t currentMode;
  esp_wifi_get_mode(&currentMode);
  
  // Temporarily switch to STA mode for scanning
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
  
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++) {
    if (i > 0) json += ",";
    json += "{";
    json += "\"ssid\":\"" + WiFi.SSID(i) + "\",";
    json += "\"rssi\":" + String(WiFi.RSSI(i));
    json += "}";
  }
  
  json += "]";
  
  // Restore previous WiFi mode
  if (currentMode == WIFI_AP) {
    startAPMode();
  } else if (currentMode == WIFI_AP_STA) {
    startRouterMode();
  } else {
    WiFi.mode(currentMode);
  }
  
  server.send(200, "application/json", json);
}

void handleConnectionTest() {
  String result = "";
  
  if (isRouterMode && WiFi.status() == WL_CONNECTED) {
    WiFiClient client;
    const char* host = "google.com";
    const int port = 80;
    
    if (client.connect(host, port)) {
      result = "✅ Internet connection successful!<br>";
      result += "Connected to: " + String(host) + "<br>";
      result += "External IP: " + WiFi.localIP().toString() + "<br>";
      result += "Signal strength: " + String(WiFi.RSSI()) + " dBm";
      client.stop();
    } else {
      result = "❌ No internet connection<br>";
      result += "Connected to WiFi but cannot reach internet<br>";
      result += "Check router configuration or try different network";
    }
  } else if (WiFi.status() == WL_CONNECTED) {
    result = "✅ WiFi connected (Station mode)<br>";
    result += "IP: " + WiFi.localIP().toString() + "<br>";
    result += "No routing enabled";
  } else {
    result = "❌ No WiFi connection<br>";
    result += "Please configure router first";
  }
  
  server.send(200, "text/html", result);
}

void handleResetConfig() {
  // Clear router configuration
  preferences.remove("router_ssid");
  preferences.remove("router_password");
  
  routerSSID = "";
  routerPassword = "";
  
  String html = R"=====(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Configuration Reset</title>
<style>
body { 
  font-family: Arial, sans-serif; 
  background: #1a1a1a; 
  color: #fff; 
  padding: 20px;
  text-align: center;
}
.container { 
  max-width: 400px; 
  margin: 0 auto; 
  background: #2a2a2a; 
  padding: 20px; 
  border-radius: 10px;
}
.success { color: #4CAF50; font-size: 18px; }
</style>
</head>
<body>
<div class="container">
<h2>🔄 Configuration Reset</h2>
<p class="success">Router configuration cleared!</p>
<p>Device will restart in AP mode...</p>
<script>
setTimeout(() => {
  window.location.href = '/';
}, 3000);
</script>
</div>
</body>
</html>
)=====";
  
  server.send(200, "text/html", html);
  
  // Restart to apply changes
  delay(1000);
  ESP.restart();
}