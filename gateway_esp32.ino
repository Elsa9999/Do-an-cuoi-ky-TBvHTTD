// ========================= GATEWAY: Transparent LoRa <-> MQTT Bridge =========================
// - Chỉ làm nhiệm vụ CHUYỂN TIẾP (bridge) giữa LoRa và MQTT
// - KHÔNG chứa logic tưới tiêu (irrigation logic nằm ở Node)
// - Forward tin nhắn từ MQTT → LoRa (lệnh điều khiển)
// - Forward tin nhắn từ LoRa → MQTT (trạng thái node)
// - Tự động reconnect WiFi + MQTT
// - Watchdog bảo vệ khỏi treo
// - Gửi heartbeat định kỳ
// ============================================================================================
//
// COMMUNICATION PROTOCOL:
// -----------------------
// MQTT → LoRa (commands from Web):
//   Topic: wsn/tbht/gwA/cmd
//   Payload: (forwarded unchanged to LoRa)
//
// LoRa → MQTT (state from Nodes):
//   Topic: wsn/tbht/{node_id}/state
//   Payload: Node data + RSSI + SNR
//
// Gateway LWT:
//   Topic: wsn/tbht/gwA/online
//   Payload: "online" / "offline"
//
// ============================================================================================

#include <SPI.h>
#include <LoRa.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <esp_wifi.h>

// Watchdog - tương thích cả ESP-IDF v4.x và v5.x
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
  #include <esp_task_wdt.h>
  #define WDT_NEW_API 1
#else
  #include <esp_task_wdt.h>
  #define WDT_NEW_API 0
#endif

// ================= GATEWAY CONFIG =================
#define GW_NAME "gwA"

// ================= LORA CONFIG =================
#define L_SS       5
#define L_RST      14
#define L_DIO0     26
#define L_FREQ     433E6
#define L_SF       10         // Tăng từ 9 lên 10 để ổn định hơn (match với Node)
#define L_BW       125E3
#define L_CR4      6          // Tăng từ 5 lên 6 để có thêm error correction
#define L_SYNCWORD 0x34

// ================= WIFI CONFIG =================
const char* WIFI_SSID = "An Nguyet";
const char* WIFI_PASS = "Lilasom0163@@@";

// ================= MQTT CONFIG =================
const char* MQTT_HOST   = "d3885640cb7a4dc789b9e0215fcfaa4b.s1.eu.hivemq.cloud";
const int   MQTT_PORT   = 8883;
const char* MQTT_USER   = "liengiabao";
const char* MQTT_PASS   = "@Lgb010304";

// ================= MQTT TOPICS =================
// Gateway tự động tạo topic dựa trên GW_NAME
String TOPIC_LWT = String("wsn/tbht/") + GW_NAME + "/online";
String TOPIC_CMD = String("wsn/tbht/") + GW_NAME + "/cmd";

// ================= TIMING CONFIG =================
const uint32_t WIFI_TIMEOUT       = 15000;     // Timeout kết nối WiFi
const uint32_t MQTT_RETRY_DELAY   = 1000;      // Delay giữa các lần retry MQTT (giảm từ 2s xuống 1s)
const uint32_t MQTT_MAX_RETRIES   = 5;         // Số lần retry tối đa trước khi reset WiFi
const uint32_t HEARTBEAT_INTERVAL = 15000;     // Gửi heartbeat mỗi 15 giây (giảm từ 30s)
const uint32_t MQTT_KEEPALIVE_SEC  = 30;        // Keepalive 30 giây
const uint32_t WDT_TIMEOUT        = 60;        // Watchdog 60 giây

// ================= LED CONFIG =================
#define LED_PIN     2
#define LED_ENABLED true

// ================= CLIENTS =================
WiFiClientSecure wifiClient;
PubSubClient mqtt(wifiClient);

// ================= STATE VARIABLES =================
bool wifiConnected = false;
bool mqttConnected = false;
uint32_t mqttRetryCount = 0;
uint32_t lastHeartbeat = 0;
uint32_t lastMqttRetry = 0;
uint32_t lastDebug = 0;

// ================= STATISTICS =================
uint32_t loraRxCount = 0;
uint32_t loraTxCount = 0;
uint32_t mqttRxCount = 0;
uint32_t mqttTxCount = 0;

// ================= FUNCTION PROTOTYPES =================
void ledSet(bool on);
void ledBlink(int times, int delayMs);
bool connectWiFi();
void checkWiFi();
void onMqttMessage(char* topic, byte* payload, unsigned int length);
bool connectMQTT();
void checkMQTT();
void sendHeartbeat();
void checkLoRaReceive();
void printStatus();

// ================= LED CONTROL =================
void ledSet(bool on) {
#if LED_ENABLED
  digitalWrite(LED_PIN, on ? HIGH : LOW);
#endif
}

void ledBlink(int times, int delayMs = 100) {
#if LED_ENABLED
  for (int i = 0; i < times; i++) {
    digitalWrite(LED_PIN, HIGH);
    delay(delayMs);
    digitalWrite(LED_PIN, LOW);
    delay(delayMs);
  }
#endif
}

// ================= WIFI FUNCTIONS =================
bool connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    return true;
  }

  Serial.println("\n[WIFI] Đang kết nối...");
  Serial.printf("[WIFI] SSID: %s\n", WIFI_SSID);

  WiFi.disconnect(true, true);
  delay(100);
  
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);

  // Cấu hình WiFi cho Việt Nam
  wifi_country_t country = {
    .cc = "VN",
    .schan = 1,
    .nchan = 13,
    .policy = WIFI_COUNTRY_POLICY_AUTO
  };
  esp_wifi_set_country(&country);

  WiFi.begin(WIFI_SSID, WIFI_PASS);

  uint32_t startTime = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - startTime > WIFI_TIMEOUT) {
      Serial.println("[WIFI] ❌ Timeout!");
      wifiConnected = false;
      return false;
    }
    delay(500);
    Serial.print(".");
    esp_task_wdt_reset();
  }

  Serial.println();
  Serial.println("[WIFI] ✅ Đã kết nối!");
  Serial.printf("[WIFI] IP: %s\n", WiFi.localIP().toString().c_str());
  Serial.printf("[WIFI] RSSI: %d dBm\n", WiFi.RSSI());

  wifiConnected = true;
  ledBlink(2);
  
  return true;
}

void checkWiFi() {
  bool currentStatus = (WiFi.status() == WL_CONNECTED);
  
  if (currentStatus != wifiConnected) {
    wifiConnected = currentStatus;
    if (!wifiConnected) {
      Serial.println("[WIFI] ⚠️ Mất kết nối!");
      mqttConnected = false;
    }
  }

  if (!wifiConnected) {
    connectWiFi();
  }
}

// ================= MQTT CALLBACK =================
// Nhận lệnh từ Web qua MQTT và forward xuống LoRa (KHÔNG xử lý logic)
void onMqttMessage(char* topic, byte* payload, unsigned int length) {
  // Tạo string từ payload
  String message;
  message.reserve(length);
  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  mqttRxCount++;
  Serial.printf("[MQTT RX] %s: %s\n", topic, message.c_str());

  // Validate JSON trước khi forward
  StaticJsonDocument<512> doc;
  DeserializationError error = deserializeJson(doc, message);
  
  if (error) {
    Serial.printf("[MQTT] ❌ JSON parse error: %s\n", error.c_str());
    return;
  }

  // Kiểm tra có trường "id" để biết gửi cho node nào
  if (!doc.containsKey("id")) {
    Serial.println("[MQTT] ❌ Missing 'id' field - không thể forward");
    return;
  }

  // === TRANSPARENT BRIDGE ===
  // Forward TOÀN BỘ message xuống LoRa mà KHÔNG thay đổi
  // Gateway KHÔNG chứa logic tưới tiêu - chỉ là bridge
  LoRa.beginPacket();
  LoRa.print(message);
  bool result = LoRa.endPacket();
  
  if (result) {
    loraTxCount++;
    Serial.printf("[LORA TX] ✅ %s\n", message.c_str());
  } else {
    Serial.printf("[LORA TX] ❌ Gửi thất bại: %s\n", message.c_str());
  }
  
  // Delay nhỏ để đảm bảo packet được gửi hoàn toàn
  delay(10);
  
  // ledBlink(1, 50);  // Tắt để tránh delay trong callback
}

// ================= MQTT FUNCTIONS =================
bool connectMQTT() {
  if (mqtt.connected()) {
    mqttConnected = true;
    mqttRetryCount = 0;
    return true;
  }

  if (!wifiConnected) return false;

  // Rate limiting cho retry
  if (millis() - lastMqttRetry < MQTT_RETRY_DELAY) return false;
  lastMqttRetry = millis();

  // Quá nhiều lần thất bại → reset WiFi
  if (mqttRetryCount >= MQTT_MAX_RETRIES) {
    Serial.println("[MQTT] ❌ Quá nhiều lần thất bại, reset WiFi...");
    WiFi.disconnect();
    wifiConnected = false;
    mqttRetryCount = 0;
    return false;
  }

  mqttRetryCount++;
  Serial.printf("[MQTT] Đang kết nối... (lần %d/%d)\n", mqttRetryCount, MQTT_MAX_RETRIES);

  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(onMqttMessage);
  mqtt.setBufferSize(1024);  // Buffer lớn để nhận message phức tạp
  mqtt.setKeepAlive(MQTT_KEEPALIVE_SEC);  // Keepalive để phát hiện mất kết nối nhanh hơn
  mqtt.setSocketTimeout(5);  // Socket timeout 5 giây

  // TLS không verify certificate (cho HiveMQ Cloud)
  wifiClient.setInsecure();

  // Tạo Client ID unique
  String clientId = "gw-" + String((uint32_t)ESP.getEfuseMac(), HEX) + "-" + String(random(1000));

  // === MQTT CONNECT với LAST WILL AND TESTAMENT (LWT) ===
  // Nếu Gateway mất kết nối đột ngột, broker sẽ tự publish "offline"
  bool connected = mqtt.connect(
    clientId.c_str(),
    MQTT_USER,
    MQTT_PASS,
    TOPIC_LWT.c_str(),    // LWT topic
    1,                     // QoS 1
    true,                  // Retain
    "offline"              // LWT message
  );

  if (connected) {
    Serial.println("[MQTT] ✅ Đã kết nối!");
    Serial.printf("[MQTT] Client ID: %s\n", clientId.c_str());

    // Publish "online" (retained) để báo Gateway đã sẵn sàng
    // Dùng QoS 0 cho nhanh hơn (heartbeat không cần đảm bảo delivery)
    mqtt.publish(TOPIC_LWT.c_str(), "online", true);
    
    // Subscribe topic nhận lệnh từ Web (QoS 1 để đảm bảo nhận được lệnh)
    mqtt.subscribe(TOPIC_CMD.c_str(), 1);
    Serial.printf("[MQTT] Subscribed: %s (QoS 1)\n", TOPIC_CMD.c_str());

    mqttConnected = true;
    mqttRetryCount = 0;
    lastHeartbeat = millis();
    
    ledBlink(3);
    
    return true;
  } else {
    int state = mqtt.state();
    Serial.printf("[MQTT] ❌ Thất bại! Error code: %d\n", state);
    
    // Giải thích mã lỗi
    switch (state) {
      case -4: Serial.println("       → Connection timeout"); break;
      case -3: Serial.println("       → Connection lost"); break;
      case -2: Serial.println("       → Connect failed"); break;
      case -1: Serial.println("       → Disconnected"); break;
      case  1: Serial.println("       → Bad protocol"); break;
      case  2: Serial.println("       → Bad client ID"); break;
      case  3: Serial.println("       → Unavailable"); break;
      case  4: Serial.println("       → Bad credentials"); break;
      case  5: Serial.println("       → Unauthorized"); break;
    }
    
    mqttConnected = false;
    return false;
  }
}

void checkMQTT() {
  if (!mqtt.connected()) {
    if (mqttConnected) {
      Serial.println("[MQTT] ⚠️ Mất kết nối!");
      mqttConnected = false;
    }
    connectMQTT();
  }
}

// ================= HEARTBEAT =================
// Gửi "online" định kỳ để Web biết Gateway vẫn hoạt động
void sendHeartbeat() {
  if (!mqttConnected) return;
  
  if (millis() - lastHeartbeat >= HEARTBEAT_INTERVAL) {
    // Dùng QoS 0 + retained để nhanh hơn (heartbeat không cần đảm bảo delivery)
    mqtt.publish(TOPIC_LWT.c_str(), "online", true);
    lastHeartbeat = millis();
    // Serial.println("[HEARTBEAT] Sent 'online'");  // Tắt log để giảm overhead
  }
}

// ================= LORA RECEIVE =================
// Nhận dữ liệu từ Node qua LoRa và forward lên MQTT
void checkLoRaReceive() {
  int packetSize = LoRa.parsePacket();
  
  if (packetSize == 0) return;

  // Đọc payload từ LoRa - đọc đầy đủ packetSize bytes
  String received = "";
  received.reserve(packetSize + 1);
  
  // Đọc tất cả bytes có sẵn
  int bytesRead = 0;
  while (LoRa.available() && bytesRead < packetSize) {
    char c = (char)LoRa.read();
    received += c;
    bytesRead++;
  }
  
  // Kiểm tra đã đọc đủ chưa
  if (bytesRead != packetSize) {
    Serial.printf("[LORA] ⚠️ Đọc không đủ: %d/%d bytes\n", bytesRead, packetSize);
  }

  loraRxCount++;
  int rssi = LoRa.packetRssi();
  float snr = LoRa.packetSnr();
  
  Serial.printf("[LORA RX] %d bytes, RSSI=%d, SNR=%.1f\n", packetSize, rssi, snr);
  Serial.printf("[LORA RX] %s\n", received.c_str());

  // Kiểm tra JSON hợp lệ (bắt đầu bằng { và kết thúc bằng })
  received.trim();
  if (received.length() < 5 || received[0] != '{' || received[received.length()-1] != '}') {
    Serial.println("[LORA] ❌ Invalid packet - not a complete JSON");
    return;
  }

  // Parse JSON để lấy node ID
  StaticJsonDocument<384> doc;
  DeserializationError error = deserializeJson(doc, received);
  
  if (error) {
    Serial.printf("[LORA] ❌ JSON parse error: %s\n", error.c_str());
    Serial.printf("[LORA] Raw data: %s\n", received.c_str());
    return;
  }

  // Lấy node ID từ message
  const char* nodeId = doc["id"] | "unknown";

  // === THÊM THÔNG TIN TÍN HIỆU ===
  doc["rssi"] = rssi;
  doc["snr"]  = snr;

  // Tạo topic động theo node ID
  String topic = String("wsn/tbht/") + nodeId + "/state";
  
  // Serialize lại JSON
  String payload;
  serializeJson(doc, payload);

  // Forward lên MQTT (QoS 0 cho nhanh, không cần đảm bảo delivery cho state updates)
  if (mqttConnected && mqtt.connected()) {
    bool success = mqtt.publish(topic.c_str(), payload.c_str(), false);
    if (success) {
      mqttTxCount++;
      Serial.printf("[MQTT TX] %s → %s\n", topic.c_str(), payload.c_str());
      // ledBlink(1, 30);  // Tắt để tránh delay
    } else {
      Serial.println("[MQTT] ❌ Publish failed!");
    }
  } else {
    Serial.println("[MQTT] ⚠️ Không thể publish - chưa kết nối");
  }
}

// ================= DEBUG STATUS =================
void printStatus() {
  if (millis() - lastDebug < 10000) return;
  lastDebug = millis();

  Serial.println("\n========== GATEWAY STATUS ==========");
  Serial.printf("Gateway: %s\n", GW_NAME);
  Serial.printf("WiFi: %s (RSSI: %d dBm)\n", 
                wifiConnected ? "✅ Connected" : "❌ Disconnected", 
                WiFi.RSSI());
  Serial.printf("MQTT: %s\n", mqttConnected ? "✅ Connected" : "❌ Disconnected");
  Serial.printf("LoRa: RX=%d | TX=%d\n", loraRxCount, loraTxCount);
  Serial.printf("MQTT: RX=%d | TX=%d\n", mqttRxCount, mqttTxCount);
  Serial.printf("Uptime: %d phút\n", millis() / 60000);
  Serial.printf("Free Heap: %d bytes\n", ESP.getFreeHeap());
  Serial.println("=====================================\n");
}

// ================= SETUP =================
void setup() {
  Serial.begin(115200);
  delay(100);

  Serial.println("\n==========================================");
  Serial.printf("   Gateway: %s\n", GW_NAME);
  Serial.println("   Transparent LoRa <-> MQTT Bridge");
  Serial.println("==========================================\n");

  // ===== LED =====
#if LED_ENABLED
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
#endif

  // ===== Watchdog =====
#if WDT_NEW_API
  esp_task_wdt_config_t wdt_config = {
    .timeout_ms = WDT_TIMEOUT * 1000,
    .idle_core_mask = (1 << 0),
    .trigger_panic = true
  };
  esp_task_wdt_init(&wdt_config);
  esp_task_wdt_add(NULL);
#else
  esp_task_wdt_init(WDT_TIMEOUT, true);
  esp_task_wdt_add(NULL);
#endif
  Serial.printf("[WDT] Watchdog %ds đã bật\n", WDT_TIMEOUT);

  // ===== LoRa =====
  Serial.println("[LORA] Đang khởi tạo...");
  SPI.begin(18, 19, 23, L_SS);
  LoRa.setPins(L_SS, L_RST, L_DIO0);

  if (!LoRa.begin(L_FREQ)) {
    Serial.println("[LORA] ❌ Khởi tạo thất bại!");
    while (1) {
      ledBlink(5, 200);
      esp_task_wdt_reset();
    }
  }

  LoRa.setSpreadingFactor(L_SF);
  LoRa.setSignalBandwidth(L_BW);
  LoRa.setCodingRate4(L_CR4);
  LoRa.setSyncWord(L_SYNCWORD);
  LoRa.enableCrc();  // Bật CRC để phát hiện lỗi (phải match với Node)

  Serial.println("[LORA] ✅ Khởi tạo thành công");
  Serial.printf("[LORA] Freq: %.0f MHz, SF: %d, BW: %.0f kHz\n", 
                L_FREQ / 1E6, L_SF, L_BW / 1E3);

  // ===== WiFi =====
  connectWiFi();

  // ===== MQTT =====
  if (wifiConnected) {
    connectMQTT();
  }

  Serial.println("\n[SYSTEM] ✅ Gateway sẵn sàng hoạt động!");
  Serial.printf("[SYSTEM] Command topic: %s\n", TOPIC_CMD.c_str());
  Serial.printf("[SYSTEM] LWT topic: %s\n\n", TOPIC_LWT.c_str());
}

// ================= MAIN LOOP =================
void loop() {
  // Feed Watchdog
  esp_task_wdt_reset();

  // Kiểm tra kết nối
  checkWiFi();
  checkMQTT();

  // Xử lý MQTT messages (gọi nhiều lần để xử lý nhanh hơn)
  if (mqttConnected) {
    mqtt.loop();
    // Gọi thêm 1 lần nữa để đảm bảo xử lý kịp thời
    if (mqtt.connected()) {
      mqtt.loop();
    }
  }

  // Nhận và forward dữ liệu từ LoRa
  checkLoRaReceive();
  
  // Gửi heartbeat định kỳ
  sendHeartbeat();
  
  // In trạng thái debug
  printStatus();

  // LED status indicator (non-blocking)
#if LED_ENABLED
  static uint32_t lastLedUpdate = 0;
  static bool ledState = false;
  if (millis() - lastLedUpdate > 1000) {
    lastLedUpdate = millis();
    if (wifiConnected && mqttConnected) {
      // Nhấp nháy nhẹ khi online (non-blocking)
      ledState = !ledState;
      ledSet(ledState);
    } else {
      ledSet(false);
    }
  }
#endif
}
