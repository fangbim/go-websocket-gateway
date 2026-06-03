/*
 * ESP32 + Quectel EC600K-CN WebSocket Client via TryCloudflare
 * 
 * Pin Configuration:
 *   ESP32 GPIO16 (RX) <-- EC600K TX
 *   ESP32 GPIO17 (TX) --> EC600K RX
 *   ESP32 GPIO5        --> EC600K PWREN (Power Enable)
 *   ESP32 GPIO4        --> EC600K PWRKEY (Power Key)
 * 
 * Flow:
 *   1. Power on EC600K module
 *   2. Initialize cellular (APN, PDP context)
 *   3. Connect TCP to TryCloudflare WebSocket server
 *   4. Perform WebSocket handshake
 *   5. Send/receive WebSocket frames
 */

#include <Arduino.h>
#include <base64.h>

// ===================== PIN DEFINITIONS =====================
#define EC600K_RX    16   // ESP32 RX <- EC600K TX
#define EC600K_TX    17   // ESP32 TX -> EC600K RX
#define EC600K_PWREN  5   // Power Enable
#define EC600K_PWRKEY 4   // Power Key

// ===================== CONFIGURATION =====================
// Ganti dengan URL TryCloudflare Anda (tanpa https://)
#define WS_HOST      "your-tunnel.trycloudflare.com"
#define WS_PORT      443
#define WS_PATH      "/ws"

// APN sesuai provider (contoh: Telkomsel="internet", XL="internet", Indosat="indosatgprs")
#define CELLULAR_APN "internet"

// ===================== GLOBALS =====================
HardwareSerial EC600K(2);  // UART2

String atResponse = "";
bool wsConnected = false;
unsigned long lastPing = 0;
unsigned long lastReconnect = 0;

#define AT_TIMEOUT     5000
#define PING_INTERVAL  30000
#define RECONNECT_INTERVAL 10000
#define MAX_RETRIES    3

// ===================== AT COMMAND HELPERS =====================

// Kirim AT command dan tunggu response
String sendAT(const char* cmd, unsigned long timeout = AT_TIMEOUT) {
  EC600K.println(cmd);
  Serial.print("[TX] ");
  Serial.println(cmd);

  String response = "";
  unsigned long start = millis();

  while (millis() - start < timeout) {
    while (EC600K.available()) {
      char c = EC600K.read();
      response += c;
    }
    if (response.indexOf("OK") >= 0 || response.indexOf("ERROR") >= 0 ||
        response.indexOf("CONNECT") >= 0 || response.indexOf(">") >= 0) {
      break;
    }
    delay(10);
  }

  Serial.print("[RX] ");
  Serial.println(response);
  return response;
}

// Kirim AT dan cek apakah response mengandung expected string
bool sendATCheck(const char* cmd, const char* expected, unsigned long timeout = AT_TIMEOUT) {
  String resp = sendAT(cmd, timeout);
  return resp.indexOf(expected) >= 0;
}

// Kirim AT dengan retry
bool sendATRetry(const char* cmd, const char* expected, int retries = MAX_RETRIES, unsigned long timeout = AT_TIMEOUT) {
  for (int i = 0; i < retries; i++) {
    if (sendATCheck(cmd, expected, timeout)) return true;
    Serial.printf("  Retry %d/%d...\n", i + 1, retries);
    delay(1000);
  }
  return false;
}

// ===================== MODULE POWER CONTROL =====================

void powerOnModule() {
  Serial.println(">> Powering on EC600K...");

  // Enable power supply
  digitalWrite(EC600K_PWREN, HIGH);
  delay(500);

  // Toggle PWRKEY (pull low ~600ms)
  digitalWrite(EC600K_PWRKEY, HIGH);
  delay(100);
  digitalWrite(EC600K_PWRKEY, LOW);
  delay(600);
  digitalWrite(EC600K_PWRKEY, HIGH);

  Serial.println(">> Waiting for module boot...");
  delay(3000);

  // Wait for AT response
  int attempts = 0;
  while (attempts < 10) {
    if (sendATCheck("AT", "OK", 2000)) {
      Serial.println(">> Module ready!");
      return;
    }
    attempts++;
    delay(1000);
  }
  Serial.println(">> ERROR: Module not responding!");
}

void powerOffModule() {
  Serial.println(">> Powering off EC600K...");
  sendAT("AT+QPOWD=1", 5000);
  delay(2000);
  digitalWrite(EC600K_PWREN, LOW);
}

// ===================== CELLULAR SETUP =====================

bool setupCellular() {
  Serial.println(">> Setting up cellular connection...");

  // Disable echo
  sendAT("ATE0");
  delay(200);

  // Check SIM card
  if (!sendATRetry("AT+CPIN?", "READY")) {
    Serial.println(">> ERROR: SIM card not ready!");
    return false;
  }

  // Wait for network registration
  Serial.println(">> Waiting for network registration...");
  int regAttempts = 0;
  while (regAttempts < 30) {
    String resp = sendAT("AT+CREG?", 3000);
    if (resp.indexOf(",1") >= 0 || resp.indexOf(",5") >= 0) {
      Serial.println(">> Registered to network!");
      break;
    }
    regAttempts++;
    delay(2000);
  }
  if (regAttempts >= 30) {
    Serial.println(">> ERROR: Network registration timeout!");
    return false;
  }

  // Check signal quality
  sendAT("AT+CSQ");

  // Configure PDP context with APN
  char cmd[128];
  snprintf(cmd, sizeof(cmd), "AT+QICSGP=1,1,\"%s\",\"\",\"\",1", CELLULAR_APN);
  sendATRetry(cmd, "OK");

  // Activate PDP context
  if (!sendATCheck("AT+QIACT=1", "OK", 15000)) {
    // Deactivate first then retry
    sendAT("AT+QIDEACT=1", 5000);
    delay(1000);
    if (!sendATCheck("AT+QIACT=1", "OK", 15000)) {
      Serial.println(">> ERROR: PDP activation failed!");
      return false;
    }
  }

  // Query IP address
  sendAT("AT+QIACT?", 5000);

  Serial.println(">> Cellular connection ready!");
  return true;
}

// ===================== SSL CONFIGURATION =====================

bool configureSSL() {
  Serial.println(">> Configuring SSL...");

  // SSL context 0, SSL version TLS 1.2
  sendATCheck("AT+QSSLCFG=\"sslversion\",0,4", "OK");

  // Cipher suite: all
  sendATCheck("AT+QSSLCFG=\"ciphersuite\",0,0xFFFF", "OK");

  // Security level 0 (no cert verification - for testing)
  sendATCheck("AT+QSSLCFG=\"seclevel\",0,0", "OK");

  // SNI enable
  char sniCmd[128];
  snprintf(sniCmd, sizeof(sniCmd), "AT+QSSLCFG=\"sni\",0,1");
  sendATCheck(sniCmd, "OK");

  Serial.println(">> SSL configured!");
  return true;
}

// ===================== WEBSOCKET =====================

// Generate random WebSocket key (16 bytes base64)
String generateWSKey() {
  uint8_t raw[16];
  for (int i = 0; i < 16; i++) {
    raw[i] = random(0, 256);
  }
  return base64::encode(raw, 16);
}

// Open SSL TCP connection
bool openTCPConnection() {
  Serial.println(">> Opening SSL connection...");

  // Close any existing connection
  sendAT("AT+QSSLCLOSE=0", 3000);
  delay(500);

  // Open SSL connection: AT+QSSLOPEN=<ctxID>,<sslctxID>,<clientID>,<host>,<port>,<access_mode>
  // access_mode: 0=buffer, 1=push, 2=direct push
  char cmd[256];
  snprintf(cmd, sizeof(cmd), "AT+QSSLOPEN=1,0,0,\"%s\",%d,0", WS_HOST, WS_PORT);

  String resp = sendAT(cmd, 30000);

  if (resp.indexOf("+QSSLOPEN: 0,0") >= 0 || resp.indexOf("OK") >= 0) {
    Serial.println(">> SSL connection opened!");
    delay(500);
    return true;
  }

  Serial.println(">> ERROR: SSL connection failed!");
  Serial.println(resp);
  return false;
}

// Send data via SSL
bool sslSend(const String& data) {
  char cmd[32];
  snprintf(cmd, sizeof(cmd), "AT+QSSLSEND=0,%d", data.length());

  String resp = sendAT(cmd, 3000);
  if (resp.indexOf(">") >= 0) {
    EC600K.print(data);
    delay(100);
    resp = "";
    unsigned long start = millis();
    while (millis() - start < 5000) {
      while (EC600K.available()) {
        resp += (char)EC600K.read();
      }
      if (resp.indexOf("SEND OK") >= 0 || resp.indexOf("OK") >= 0) return true;
      if (resp.indexOf("ERROR") >= 0) return false;
      delay(10);
    }
  }
  return false;
}

// Read data from SSL
String sslRead(unsigned long timeout = 5000) {
  // Request to read data
  String resp = sendAT("AT+QSSLRECV=0,1024", timeout);
  return resp;
}

// Perform WebSocket handshake
bool wsHandshake() {
  Serial.println(">> Performing WebSocket handshake...");

  String wsKey = generateWSKey();

  // Build HTTP upgrade request
  String request = "GET " + String(WS_PATH) + " HTTP/1.1\r\n";
  request += "Host: " + String(WS_HOST) + "\r\n";
  request += "Upgrade: websocket\r\n";
  request += "Connection: Upgrade\r\n";
  request += "Sec-WebSocket-Key: " + wsKey + "\r\n";
  request += "Sec-WebSocket-Version: 13\r\n";
  request += "Origin: https://" + String(WS_HOST) + "\r\n";
  request += "\r\n";

  Serial.println(">> Sending handshake request...");
  if (!sslSend(request)) {
    Serial.println(">> ERROR: Failed to send handshake!");
    return false;
  }

  // Wait for handshake response
  delay(2000);
  String resp = sslRead(10000);

  if (resp.indexOf("101") >= 0 && resp.indexOf("Upgrade") >= 0) {
    Serial.println(">> WebSocket handshake successful!");
    wsConnected = true;
    return true;
  }

  Serial.println(">> ERROR: WebSocket handshake failed!");
  Serial.println(resp);
  return false;
}

// Build a WebSocket frame (masked, as client)
// opcode: 0x1=text, 0x9=ping, 0xA=pong, 0x8=close
void buildWSFrame(uint8_t* buf, int& len, const uint8_t* payload, int payloadLen, uint8_t opcode) {
  int idx = 0;
  buf[idx++] = 0x80 | opcode; // FIN + opcode

  // Mask bit set (client must mask)
  if (payloadLen < 126) {
    buf[idx++] = 0x80 | payloadLen;
  } else {
    buf[idx++] = 0x80 | 126;
    buf[idx++] = (payloadLen >> 8) & 0xFF;
    buf[idx++] = payloadLen & 0xFF;
  }

  // Masking key
  uint8_t mask[4];
  for (int i = 0; i < 4; i++) {
    mask[i] = random(0, 256);
    buf[idx++] = mask[i];
  }

  // Masked payload
  for (int i = 0; i < payloadLen; i++) {
    buf[idx++] = payload[i] ^ mask[i % 4];
  }

  len = idx;
}

// Send a WebSocket text message
bool wsSendText(const String& message) {
  if (!wsConnected) return false;

  uint8_t frame[512];
  int frameLen = 0;

  buildWSFrame(frame, frameLen, (const uint8_t*)message.c_str(), message.length(), 0x01);

  // Send via AT+QSSLSEND
  char cmd[32];
  snprintf(cmd, sizeof(cmd), "AT+QSSLSEND=0,%d", frameLen);
  String resp = sendAT(cmd, 3000);

  if (resp.indexOf(">") >= 0) {
    EC600K.write(frame, frameLen);
    delay(100);

    resp = "";
    unsigned long start = millis();
    while (millis() - start < 5000) {
      while (EC600K.available()) resp += (char)EC600K.read();
      if (resp.indexOf("SEND OK") >= 0 || resp.indexOf("OK") >= 0) {
        Serial.printf(">> WS Sent: %s\n", message.c_str());
        return true;
      }
      if (resp.indexOf("ERROR") >= 0) return false;
      delay(10);
    }
  }
  return false;
}

// Send WebSocket ping
bool wsSendPing() {
  if (!wsConnected) return false;

  uint8_t frame[16];
  int frameLen = 0;
  uint8_t payload[] = "ping";
  buildWSFrame(frame, frameLen, payload, 4, 0x09);

  char cmd[32];
  snprintf(cmd, sizeof(cmd), "AT+QSSLSEND=0,%d", frameLen);
  String resp = sendAT(cmd, 3000);

  if (resp.indexOf(">") >= 0) {
    EC600K.write(frame, frameLen);
    delay(100);
    unsigned long start = millis();
    while (millis() - start < 3000) {
      while (EC600K.available()) resp += (char)EC600K.read();
      if (resp.indexOf("OK") >= 0) return true;
      delay(10);
    }
  }
  return false;
}

// Check for incoming data from module
void processIncomingData() {
  while (EC600K.available()) {
    String line = EC600K.readStringUntil('\n');
    line.trim();

    if (line.length() == 0) continue;

    Serial.print("[EC600K] ");
    Serial.println(line);

    // URC: data received notification
    if (line.indexOf("+QSSLRECV") >= 0) {
      // Read the data
      String data = sslRead(3000);
      Serial.print("[WS Data] ");
      Serial.println(data);
    }

    // URC: connection closed
    if (line.indexOf("+QSSLCLOSE") >= 0 || line.indexOf("CLOSED") >= 0) {
      Serial.println(">> Connection closed by server!");
      wsConnected = false;
    }
  }
}

// ===================== FULL CONNECTION FLOW =====================

bool connectWebSocket() {
  if (!setupCellular()) return false;
  if (!configureSSL()) return false;
  if (!openTCPConnection()) return false;
  if (!wsHandshake()) return false;

  lastPing = millis();
  return true;
}

void reconnect() {
  Serial.println(">> Attempting reconnect...");
  wsConnected = false;

  sendAT("AT+QSSLCLOSE=0", 3000);
  delay(1000);

  if (connectWebSocket()) {
    Serial.println(">> Reconnected successfully!");
  } else {
    Serial.println(">> Reconnect failed, will retry...");
  }
}

// ===================== SETUP & LOOP =====================

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n========================================");
  Serial.println("  ESP32 + EC600K-CN WebSocket Client");
  Serial.println("  via TryCloudflare Tunnel");
  Serial.println("========================================\n");

  // Initialize pins
  pinMode(EC600K_PWREN, OUTPUT);
  pinMode(EC600K_PWRKEY, OUTPUT);
  digitalWrite(EC600K_PWREN, LOW);
  digitalWrite(EC600K_PWRKEY, HIGH);

  // Initialize UART2 to EC600K
  EC600K.begin(115200, SERIAL_8N1, EC600K_RX, EC600K_TX);

  // Random seed for WebSocket masking
  randomSeed(analogRead(0) ^ micros());

  // Power on module
  powerOnModule();

  // Connect to WebSocket
  if (connectWebSocket()) {
    Serial.println("\n>> WebSocket connected! Ready to send/receive.\n");

    // Send initial message
    wsSendText("{\"type\":\"register\",\"device\":\"ESP32-EC600K\",\"id\":\"" + String((uint32_t)ESP.getEfuseMac(), HEX) + "\"}");
  } else {
    Serial.println("\n>> Failed to connect. Will retry in loop...\n");
  }
}

void loop() {
  unsigned long now = millis();

  // Process incoming data from EC600K
  processIncomingData();

  // Send periodic ping to keep connection alive
  if (wsConnected && (now - lastPing >= PING_INTERVAL)) {
    wsSendPing();
    lastPing = now;
  }

  // Auto reconnect if disconnected
  if (!wsConnected && (now - lastReconnect >= RECONNECT_INTERVAL)) {
    reconnect();
    lastReconnect = now;
  }

  // Example: send data setiap 60 detik
  static unsigned long lastDataSend = 0;
  if (wsConnected && (now - lastDataSend >= 60000)) {
    String payload = "{\"type\":\"heartbeat\",\"uptime\":" + String(millis() / 1000) + ",\"rssi\":0}";

    // Get actual signal strength
    String csq = sendAT("AT+CSQ", 2000);
    int csqIdx = csq.indexOf("+CSQ:");
    if (csqIdx >= 0) {
      String rssi = csq.substring(csqIdx + 6, csq.indexOf(",", csqIdx));
      rssi.trim();
      payload = "{\"type\":\"heartbeat\",\"uptime\":" + String(millis() / 1000) + ",\"rssi\":" + rssi + "}";
    }

    wsSendText(payload);
    lastDataSend = now;
  }

  // Forward Serial input to WebSocket (for testing)
  if (Serial.available()) {
    String input = Serial.readStringUntil('\n');
    input.trim();

    if (input == "AT" || input.startsWith("AT+")) {
      // Direct AT command passthrough
      sendAT(input.c_str(), 5000);
    } else if (input == "reconnect") {
      reconnect();
    } else if (input == "status") {
      Serial.printf("WS Connected: %s\n", wsConnected ? "YES" : "NO");
      Serial.printf("Uptime: %lu s\n", millis() / 1000);
      sendAT("AT+CSQ");
      sendAT("AT+CREG?");
    } else if (input.length() > 0) {
      // Send as WebSocket text message
      wsSendText(input);
    }
  }

  delay(50);
}
