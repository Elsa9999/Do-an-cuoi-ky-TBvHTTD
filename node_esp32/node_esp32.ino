// ========================= NODE SENSOR: Dynamic Config + Adaptive Learning =========================
// - Đọc cảm biến độ ẩm đất qua ADC
// - Điều khiển relay tưới tiêu theo cấu hình ĐỘNG (nhận từ Gateway)
// - Nhận CONFIG và SCHEDULE từ Gateway qua LoRa
// - Gửi trạng thái + THỐNG KÊ định kỳ qua LoRa
// - Hỗ trợ ADAPTIVE THRESHOLD (ngưỡng tự học)
// - KHÔNG CẦN FLASH LẠI FIRMWARE để thay đổi thông số
// ====================================================================================================
//
// COMMUNICATION PROTOCOL:
// -----------------------
// Node → Gateway (state + stats):
//   {"id":"n1","soil":42.5,"relay":true,"mode":"AUTO","state":"IRRIGATING",
//    "watering_duration_min":5,"soil_threshold_low":35,"soil_threshold_high":45,
//    "stats":{"cycles":3,"on_sec":180,"avg_soil":38.5,"samples":120}}
//
// Gateway → Node (config):
//   {"id":"n1","type":"config","mode":"AUTO","watering_duration_min":5,
//    "soil_threshold_low":35,"soil_threshold_high":45}
//
// Gateway → Node (schedule - tưới theo lịch):
//   {"id":"n1","type":"schedule","watering_duration_min":10}
//
// ====================================================================================================

#include <SPI.h>
#include <LoRa.h>
#include <ArduinoJson.h>
#include <driver/adc.h>
#include <EEPROM.h>

// Watchdog - tương thích cả ESP-IDF v4.x và v5.x
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
  #include <esp_task_wdt.h>
  #define WDT_NEW_API 1
#else
  #include <esp_task_wdt.h>
  #define WDT_NEW_API 0
#endif

// ================= PINOUT =================
#define RELAY_PIN        27        // Chân điều khiển relay
#define RELAY_ACTIVE_LOW 0         // 1 = LOW để bật, 0 = HIGH để bật
#define SOIL_PIN         34        // Chân ADC đọc cảm biến độ ẩm

// ================= LORA CONFIG =================
#define L_SS       5
#define L_RST      14
#define L_DIO0     26
#define L_FREQ     433E6
#define L_SF       10         // Tăng từ 9 lên 10 để ổn định hơn (chậm hơn nhưng ít lỗi)
#define L_BW       125E3
#define L_CR4      6          // Tăng từ 5 lên 6 để có thêm error correction
#define L_SYNCWORD 0x34
#define LORA_BUFFER_SIZE 256  // Fixed buffer size for LoRa TX/RX (prevents heap fragmentation)

// ================= NODE CONFIG =================
// ⚠️ ĐỔI THÀNH "n2" CHO NODE 2
#define NODE_ID  "n1"

// ================= TIMING (không đổi) =================
const uint32_t SEND_INTERVAL = 15000;             // Gửi state mỗi 15 giây (giảm mất gói)
const uint32_t WDT_TIMEOUT   = 30;                // Watchdog 30 giây
const uint32_t COOLDOWN_MS   = 60UL * 1000;       // Nghỉ 1 phút sau khi tắt (cố định)
const uint32_t STATS_SAMPLE_INTERVAL = 30000;     // Lấy mẫu thống kê mỗi 30 giây
const uint32_t MIN_ON_TIME_MS = 10UL * 1000;      // Tối thiểu bật 10 giây (tránh bật/tắt quá nhanh)
const uint32_t MIN_OFF_TIME_MS = 30UL * 1000;     // Tối thiểu tắt 30 giây (tránh bật/tắt quá nhanh)
const float HYSTERESIS = 3.0f;                    // Hysteresis 3% để tránh dao động quanh ngưỡng
const uint32_t DIAGNOSTICS_INTERVAL = 60000;      // Diagnostics logging interval (60 seconds)

// ================= ADC CALIBRATION =================
#define DRY_ADC  2600     // Giá trị ADC khi khô (0%)
#define WET_ADC  1100     // Giá trị ADC khi ướt (100%)

// ================= EEPROM =================
#define EEPROM_SIZE 256
#define EEPROM_MAGIC 0xAD  // Magic byte mới (thay đổi để reset EEPROM cũ)
#define EEPROM_STATS_ADDR 64  // Địa chỉ lưu stats (sau config)

// ================= DYNAMIC CONFIGURATION =================
struct NodeConfig {
  uint8_t magic;                  // Magic byte để validate EEPROM
  uint8_t mode;                   // 0 = AUTO, 1 = MANUAL, 2 = SCHEDULE
  uint8_t soilThresholdLow;       // Ngưỡng thấp (%)
  uint8_t soilThresholdHigh;      // Ngưỡng cao (%)
  uint8_t wateringDurationMin;    // Thời gian tưới tối đa (phút)
  uint8_t adaptiveEnabled;        // 1 = bật adaptive, 0 = tắt
  uint8_t reserved[2];            // Dự phòng
};

// Giá trị mặc định
NodeConfig config = {
  .magic = EEPROM_MAGIC,
  .mode = 0,                      // AUTO mặc định
  .soilThresholdLow = 35,
  .soilThresholdHigh = 45,
  .wateringDurationMin = 5,
  .adaptiveEnabled = 1,           // Bật adaptive mặc định
  .reserved = {0, 0}
};

// ================= STATISTICS FOR ADAPTIVE LEARNING =================
// Thống kê để Web tính toán ngưỡng tự học
// Lưu vào EEPROM để không mất khi restart
struct DailyStats {
  uint8_t  magic;                 // Magic byte để validate
  uint16_t pumpCycles;            // Số lần bật bơm trong ngày
  uint32_t totalOnSeconds;        // Tổng thời gian bơm bật (giây)
  float    soilSum;               // Tổng độ ẩm (để tính trung bình)
  uint16_t soilSamples;           // Số mẫu độ ẩm đã lấy
  uint32_t startTimestamp;        // Timestamp bắt đầu (giây từ boot)
  uint8_t  reserved[8];           // Dự phòng
};

#define STATS_MAGIC 0xBE
DailyStats stats = {STATS_MAGIC, 0, 0, 0.0f, 0, 0, {0}};

// Biến để track thời gian lưu EEPROM
uint32_t lastStatsSave = 0;
const uint32_t STATS_SAVE_INTERVAL = 5 * 60 * 1000;  // Lưu mỗi 5 phút

// ================= STATE MACHINE =================
enum State {
  IDLE,         // Chờ, không tưới
  IRRIGATING,   // Đang tưới
  COOLDOWN,     // Nghỉ sau khi tưới
  MANUAL,       // Điều khiển thủ công
  FAULT         // Lỗi cảm biến
};

State state = IDLE;

// ================= MODE DEFINITIONS =================
enum Mode {
  MODE_AUTO = 0,
  MODE_MANUAL = 1,
  MODE_SCHEDULE = 2
};

// ================= RUNTIME VARIABLES =================
bool relayOn      = false;
bool fault        = false;
bool manualRelay  = false;

uint32_t pumpStart     = 0;
uint32_t lastOff       = 0;
uint32_t lastSend      = 0;
uint32_t lastDebug     = 0;
uint32_t lastStatsSample = 0;
uint32_t lastDiagnostics = 0;      // Timestamp of last diagnostics output
uint32_t scheduledEnd  = 0;
uint32_t currentCycleStart = 0;   // Thời điểm bắt đầu chu kỳ bơm hiện tại
uint32_t lastOnTime = 0;           // Thời điểm bật relay lần cuối
uint32_t lastOffTime = 0;          // Thời điểm tắt relay lần cuối

// ================= ACK MECHANISM =================
uint16_t packetCounter = 0;        // Monotonically increasing packet counter
uint16_t lastSentCounter = 0;      // Last packet counter sent (for retry)
uint16_t lastAckReceived = 0;      // Last ACK counter received
uint8_t retryCount = 0;            // Current retry attempt (0-3)
uint32_t lastPacketSentTime = 0;   // Timestamp when last packet was sent (original send time, not updated on retry)
uint32_t lastRetryTime = 0;        // Timestamp of last retry attempt (prevents multiple retries per timeout)
static char lastPacketPayload[LORA_BUFFER_SIZE];  // Store last packet for retry
size_t lastPacketLen = 0;          // Length of last packet

// ================= TX BACKOFF & FLOODING PREVENTION =================
uint32_t txBackoffUntil = 0;       // Timestamp until which TX is blocked (non-blocking backoff after RX)
int8_t lastSentState = -1;         // Last sent state value (for change detection)
bool lastSentRelay = false;        // Last sent relay state
uint8_t lastSentMode = 255;        // Last sent mode (255 = uninitialized)
int16_t lastSentSoil = -1;         // Last sent soil value (rounded to 0.1%)
bool lastCycleSkipped = false;     // Track if we skipped the last cycle (allow max 1 skip)

// ================= DIAGNOSTICS =================
uint32_t ackSuccessCount = 0;      // Total successful ACKs received
uint32_t txRetryCount = 0;         // Total TX retries performed
uint32_t rxParseErrorCount = 0;    // Total RX JSON parse errors

float currentSoil = 0;
float filteredSoil = 0;            // Giá trị độ ẩm đã lọc (moving average)
const int FILTER_SIZE = 5;         // Kích thước bộ lọc moving average
float soilHistory[FILTER_SIZE];    // Lịch sử giá trị độ ẩm
int soilHistoryIndex = 0;          // Chỉ số hiện tại trong lịch sử
bool soilHistoryFilled = false;    // Đã đủ dữ liệu trong lịch sử chưa

// ================= FUNCTION PROTOTYPES =================
void loadConfig();
void saveConfig();
void relayWrite(bool on);
float readSoil();
void sendState(bool isRetry = false);  // Default argument in declaration only
void handleCommand(const char* cmdStr);
void checkLoRaReceive();
void updateStateMachine(float soil, uint32_t now);
void updateStats(float soil, uint32_t now);
void resetDailyStats();

// ================= EEPROM FUNCTIONS =================
void loadConfig() {
  EEPROM.begin(EEPROM_SIZE);
  
  NodeConfig temp;
  EEPROM.get(0, temp);
  
  if (temp.magic == EEPROM_MAGIC) {
    config = temp;
    Serial.println("[CONFIG] Đã tải cấu hình từ EEPROM");
  } else {
    Serial.println("[CONFIG] EEPROM trống, dùng cấu hình mặc định");
    saveConfig();
  }
  
  Serial.printf("[CONFIG] Mode: %s\n", config.mode == MODE_AUTO ? "AUTO" : 
                                        config.mode == MODE_MANUAL ? "MANUAL" : "SCHEDULE");
  Serial.printf("[CONFIG] Ngưỡng: %d%% - %d%%\n", config.soilThresholdLow, config.soilThresholdHigh);
  Serial.printf("[CONFIG] Thời gian tưới: %d phút\n", config.wateringDurationMin);
  Serial.printf("[CONFIG] Adaptive: %s\n", config.adaptiveEnabled ? "BẬT" : "TẮT");
}

void saveConfig() {
  config.magic = EEPROM_MAGIC;
  EEPROM.put(0, config);
  EEPROM.commit();
  Serial.println("[CONFIG] Đã lưu cấu hình vào EEPROM");
}

// ================= STATISTICS FUNCTIONS =================
void loadStats() {
  DailyStats temp;
  EEPROM.get(EEPROM_STATS_ADDR, temp);
  
  if (temp.magic == STATS_MAGIC && temp.soilSamples > 0) {
    stats = temp;
    Serial.println("[STATS] ✅ Đã tải thống kê từ EEPROM");
    Serial.printf("[STATS] cycles=%d, on_time=%ds, samples=%d\n", 
                  stats.pumpCycles, stats.totalOnSeconds, stats.soilSamples);
  } else {
    Serial.println("[STATS] EEPROM trống, bắt đầu thống kê mới");
    resetDailyStats();
  }
}

void saveStats() {
  stats.magic = STATS_MAGIC;
  EEPROM.put(EEPROM_STATS_ADDR, stats);
  EEPROM.commit();
  Serial.println("[STATS] 💾 Đã lưu thống kê vào EEPROM");
}

void resetDailyStats() {
  stats.magic = STATS_MAGIC;
  stats.pumpCycles = 0;
  stats.totalOnSeconds = 0;
  stats.soilSum = 0.0f;
  stats.soilSamples = 0;
  stats.startTimestamp = millis() / 1000;
  saveStats();
  Serial.println("[STATS] 🔄 Reset thống kê mới");
}

void updateStats(float soil, uint32_t now) {
  // Reset thống kê mỗi 24 giờ (dựa trên số mẫu, ~2880 mẫu/ngày với 30s interval)
  // Hoặc reset thủ công từ Web
  if (stats.soilSamples > 2880) {
    Serial.println("[STATS] Đủ 24h dữ liệu, reset để học tiếp");
    resetDailyStats();
    return;
  }
  
  // Lấy mẫu độ ẩm định kỳ (mỗi 30 giây)
  if (now - lastStatsSample >= STATS_SAMPLE_INTERVAL) {
    stats.soilSum += soil;
    stats.soilSamples++;
    lastStatsSample = now;
  }
  
  // Lưu stats vào EEPROM định kỳ (mỗi 5 phút)
  if (now - lastStatsSave >= STATS_SAVE_INTERVAL) {
    saveStats();
    lastStatsSave = now;
  }
}

float getAverageSoil() {
  if (stats.soilSamples == 0) return currentSoil;
  return stats.soilSum / stats.soilSamples;
}

// ================= RELAY CONTROL =================
void relayWrite(bool on) {
  uint32_t now = millis();
  
  // Tính thời gian bơm đã bật (nếu đang tắt)
  if (relayOn && !on && currentCycleStart > 0) {
    uint32_t onDuration = (now - currentCycleStart) / 1000;
    stats.totalOnSeconds += onDuration;
    currentCycleStart = 0;
    Serial.printf("[STATS] Chu kỳ bơm kết thúc: %d giây\n", onDuration);
    
    // Lưu stats ngay khi kết thúc chu kỳ bơm (quan trọng!)
    saveStats();
  }
  
  // Nếu đang bật bơm mới
  if (!relayOn && on) {
    stats.pumpCycles++;
    currentCycleStart = now;
    Serial.printf("[STATS] Bắt đầu chu kỳ bơm #%d\n", stats.pumpCycles);
  }

#if RELAY_ACTIVE_LOW
  digitalWrite(RELAY_PIN, on ? LOW : HIGH);
#else
  digitalWrite(RELAY_PIN, on ? HIGH : LOW);
#endif
  relayOn = on;
  
  Serial.printf("[RELAY] %s\n", on ? "BẬT" : "TẮT");
}

// ================= ĐỌC CẢM BIẾN ĐỘ ẨM =================
float readSoil() {
  analogSetPinAttenuation(SOIL_PIN, ADC_11db);

  // Đọc nhiều lần để giảm nhiễu
  int64_t acc = 0;
  for (int i = 0; i < 10; i++) {
    acc += analogRead(SOIL_PIN);
    delay(2);
  }
  int adc = acc / 10;

  float pct = (float)(DRY_ADC - adc) * 100.0f / (DRY_ADC - WET_ADC);
  pct = constrain(pct, 0.0f, 100.0f);

  // Thêm vào lịch sử để lọc moving average
  soilHistory[soilHistoryIndex] = pct;
  soilHistoryIndex = (soilHistoryIndex + 1) % FILTER_SIZE;
  
  if (!soilHistoryFilled && soilHistoryIndex == 0) {
    soilHistoryFilled = true;
  }
  
  // Tính trung bình từ lịch sử
  float sum = 0.0f;
  int count = soilHistoryFilled ? FILTER_SIZE : soilHistoryIndex;
  for (int i = 0; i < count; i++) {
    sum += soilHistory[i];
  }
  filteredSoil = sum / count;

  return pct;
}

// ================= GỬI TRẠNG THÁI + THỐNG KÊ QUA LORA =================
// Sử dụng key ngắn để giảm kích thước packet LoRa (giới hạn ~150 bytes)
// Key mapping:
//   s = soil, r = relay, m = mode, st = state
//   d = duration, lo = low, hi = high
//   c = cycles, t = on_time, a = avg_soil, n = samples, u = uptime
//   seq = sequence counter (for ACK mechanism)
// HEAP-SAFE: Uses fixed char buffer instead of String to prevent fragmentation
// ACK-SAFE: Includes packet counter for reliability tracking
void sendState(bool isRetry) {  // Default argument specified in declaration only
  StaticJsonDocument<256> doc;
  
  doc["id"] = NODE_ID;
  doc["s"]  = round(currentSoil * 10) / 10.0;  // soil
  doc["r"]  = relayOn ? 1 : 0;                  // relay (1/0 thay vì true/false)
  
  // Mode: 0=AUTO, 1=MANUAL, 2=SCHEDULE
  doc["m"] = config.mode;
  
  // State: 0=IDLE, 1=IRRIGATING, 2=COOLDOWN, 3=MANUAL, 4=FAULT
  doc["st"] = (int)state;
  
  // Config (chỉ gửi giá trị số)
  doc["d"]  = config.wateringDurationMin;
  doc["lo"] = config.soilThresholdLow;
  doc["hi"] = config.soilThresholdHigh;
  
  // Stats cho Adaptive Learning
  doc["c"] = stats.pumpCycles;
  doc["t"] = stats.totalOnSeconds;
  doc["a"] = round(getAverageSoil() * 10) / 10.0;
  doc["n"] = stats.soilSamples;
  // Uptime = số mẫu * 30 giây / 60 = số phút đã thu thập dữ liệu
  doc["u"] = (stats.soilSamples * STATS_SAMPLE_INTERVAL / 1000) / 60;
  
  // ACK mechanism: Add packet counter (increment only on new packets, not retries)
  if (!isRetry) {
    packetCounter++;
    if (packetCounter == 0) packetCounter = 1;  // Skip 0 (use 1-65535)
  }
  doc["seq"] = packetCounter;  // Sequence counter for ACK tracking

  // Fixed-size buffer avoids String heap allocations
  static char payload[LORA_BUFFER_SIZE];
  size_t len = serializeJson(doc, payload, sizeof(payload));
  
  if (len == 0 || len >= sizeof(payload)) {
    Serial.println("[LORA TX] ❌ JSON serialization failed (buffer overflow)");
    return;
  }
  
  // If retry, use stored payload; otherwise store for potential retry
  const char* txPayload = payload;
  if (isRetry && lastPacketLen > 0) {
    txPayload = lastPacketPayload;  // Resend exact same packet
    len = lastPacketLen;
    Serial.printf("[LORA TX] 🔄 RETRY #%d (seq=%d)\n", retryCount, lastSentCounter);
  } else {
    // Store payload for potential retry (copy to static buffer)
    memcpy(lastPacketPayload, payload, len);
    lastPacketPayload[len] = '\0';
    lastPacketLen = len;
    lastSentCounter = packetCounter;
  }

  LoRa.beginPacket();
  LoRa.print(txPayload);
  bool result = LoRa.endPacket();
  
  if (result) {
    Serial.printf("[LORA TX] ✅ %s (%d bytes, seq=%d)\n", txPayload, len, lastSentCounter);
    if (!isRetry) {
      // New packet: reset retry state and record send time
      lastPacketSentTime = millis();
      retryCount = 0;
      lastRetryTime = 0;
      // Update tracked state values after successful send
      lastSentState = (int8_t)state;
      lastSentRelay = relayOn;
      lastSentMode = config.mode;
      lastSentSoil = (int16_t)(round(currentSoil * 10));
      lastCycleSkipped = false;  // Reset skip flag after successful send
    }
    // Note: On retry, we keep the original lastPacketSentTime to measure from first send
  } else {
    Serial.printf("[LORA TX] ❌ Gửi thất bại: %s\n", txPayload);
  }
  
  // Delay nhỏ để đảm bảo packet được gửi hoàn toàn
  delay(10);
}

// ================= XỬ LÝ LỆNH TỪ GATEWAY =================
// HEAP-SAFE: Accepts const char* instead of String to avoid unnecessary copies
void handleCommand(const char* cmdStr) {
  StaticJsonDocument<256> doc;
  
  DeserializationError error = deserializeJson(doc, cmdStr);
  if (error) {
    rxParseErrorCount++;  // Increment diagnostics counter
    Serial.printf("[CMD] JSON parse error: %s\n", error.c_str());
    return;
  }

  const char* id = doc["id"] | "";
  if (strcmp(id, NODE_ID) != 0) {
    return;
  }

  uint32_t now = millis();
  bool configChanged = false;

  const char* type = doc["type"] | "";
  
  // ----- CONFIG: Cập nhật cấu hình -----
  if (strcmp(type, "config") == 0) {
    Serial.println("[CMD] Nhận CONFIG từ Gateway");
    
    if (doc.containsKey("mode")) {
      const char* modeStr = doc["mode"];
      if (strcmp(modeStr, "AUTO") == 0) {
        config.mode = MODE_AUTO;
        state = IDLE;
        if (relayOn) {
          relayWrite(false);
          lastOff = now;
        }
      } else if (strcmp(modeStr, "MANUAL") == 0) {
        config.mode = MODE_MANUAL;
        state = MANUAL;
      }
      configChanged = true;
    }
    
    if (doc.containsKey("watering_duration_min")) {
      int dur = doc["watering_duration_min"];
      if (dur >= 1 && dur <= 60) {
        config.wateringDurationMin = dur;
        configChanged = true;
      }
    }
    
    if (doc.containsKey("soil_threshold_low")) {
      int low = doc["soil_threshold_low"];
      if (low >= 0 && low <= 100) {
        config.soilThresholdLow = low;
        configChanged = true;
      }
    }
    
    if (doc.containsKey("soil_threshold_high")) {
      int high = doc["soil_threshold_high"];
      if (high >= 0 && high <= 100) {
        config.soilThresholdHigh = high;
        configChanged = true;
      }
    }
    
    // Adaptive enable/disable
    if (doc.containsKey("adaptive")) {
      config.adaptiveEnabled = doc["adaptive"] ? 1 : 0;
      configChanged = true;
    }
    
    // Validate ngưỡng (adjusts thresholds if invalid, ensuring valid config is sent to Web UI)
    if (config.soilThresholdLow >= config.soilThresholdHigh) {
      config.soilThresholdHigh = config.soilThresholdLow + 10;
      if (config.soilThresholdHigh > 100) {
        config.soilThresholdHigh = 100;
        config.soilThresholdLow = 90;
      }
      configChanged = true;  // Thresholds were adjusted, ensure state is sent with corrected values
    }
    
    if (configChanged) {
      Serial.printf("[CONFIG] Đã cập nhật: mode=%d, dur=%d, low=%d, high=%d\n",
                    config.mode, config.wateringDurationMin,
                    config.soilThresholdLow, config.soilThresholdHigh);
      // saveConfig() called in final unified block after all command processing
    }
  }
  
  // ----- SCHEDULE: Tưới theo lịch -----
  else if (strcmp(type, "schedule") == 0) {
    Serial.println("[CMD] Nhận SCHEDULE từ Gateway");
    
    if (!fault) {
      int duration = doc["watering_duration_min"] | config.wateringDurationMin;
      duration = constrain(duration, 1, 60);
      
      config.mode = MODE_SCHEDULE;
      scheduledEnd = now + (duration * 60UL * 1000UL);
      relayWrite(true);
      pumpStart = now;
      state = IRRIGATING;
      
      Serial.printf("[SCHEDULE] Bắt đầu tưới %d phút\n", duration);
      configChanged = true;
    } else {
      Serial.println("[SCHEDULE] Từ chối: đang FAULT");
    }
  }
  
  // ----- RESET_STATS: Reset thống kê -----
  else if (strcmp(type, "reset_stats") == 0) {
    resetDailyStats();
    // Note: reset_stats doesn't change config thresholds, but resets stats which are included in state
    // Still send state to update stats display, but don't set configChanged (no config save needed)
    configChanged = false;  // Stats reset doesn't require config save, but we'll still send state below
  }
  
  // ----- LEGACY: Hỗ trợ lệnh cũ -----
  else if (doc.containsKey("cmd")) {
    // HEAP-SAFE: Use const char* instead of String to avoid heap allocation
    const char* cmd = doc["cmd"] | "";
    Serial.printf("[CMD] Nhận lệnh legacy: %s\n", cmd);
    
    if (strcmp(cmd, "FORCE_ON") == 0) {
      if (!fault) {
        config.mode = MODE_MANUAL;
        manualRelay = true;
        state = MANUAL;
        relayWrite(true);
        configChanged = true;
      }
    }
    else if (strcmp(cmd, "FORCE_OFF") == 0) {
      config.mode = MODE_MANUAL;
      manualRelay = false;
      state = MANUAL;
      relayWrite(false);
      configChanged = true;
    }
    else if (strcmp(cmd, "AUTO") == 0) {
      config.mode = MODE_AUTO;
      if (relayOn) {
        relayWrite(false);
        lastOff = now;
      }
      state = IDLE;
      configChanged = true;
    }
    else if (strcmp(cmd, "RESET_FAULT") == 0) {
      fault = false;
      config.mode = MODE_AUTO;
      state = IDLE;
      configChanged = true;
    }
  }

  // Send immediate state update after ANY config change or stats reset
  // This ensures Web UI reflects new thresholds/config immediately, not after next periodic update
  // Critical for adaptive learning and manual config to appear reliable
  if (configChanged || strcmp(type, "reset_stats") == 0) {
    if (configChanged) {
      saveConfig();  // Ensure config is saved before sending state
    }
    // Small delay to ensure LoRa is ready after previous RX
    delay(50);
    sendState(false);  // Send new packet immediately with updated config/thresholds
    lastSend = millis();  // Update send timestamp to prevent immediate retrigger in periodic send logic
  }
}

// ================= NHẬN DỮ LIỆU LORA =================
// HEAP-SAFE: Uses fixed char buffer instead of String to prevent heap fragmentation
// ACK-AWARE: Checks for ACK packets and updates retry state
void checkLoRaReceive() {
  int packetSize = LoRa.parsePacket();
  
  if (packetSize > 0) {
    // Safety check: reject packets larger than buffer
    if (packetSize >= LORA_BUFFER_SIZE) {
      Serial.printf("[LORA RX] ❌ Packet quá lớn: %d bytes (max %d)\n", packetSize, LORA_BUFFER_SIZE - 1);
      // Drain the buffer to prevent blocking
      while (LoRa.available()) LoRa.read();
      return;
    }
    
    // Fixed-size buffer avoids String heap allocations and reallocations
    static char received[LORA_BUFFER_SIZE];
    int bytesRead = 0;
    
    // Read packet into fixed buffer with explicit size limit
    while (LoRa.available() && bytesRead < packetSize && bytesRead < (LORA_BUFFER_SIZE - 1)) {
      received[bytesRead] = (char)LoRa.read();
      bytesRead++;
    }
    
    // Null-terminate the string (critical for C string functions)
    received[bytesRead] = '\0';
    
    if (bytesRead == packetSize) {
      // Check if this is an ACK packet (minimal JSON: {"ack":<counter>})
      StaticJsonDocument<64> ackDoc;
      DeserializationError error = deserializeJson(ackDoc, received);
      
      if (!error && ackDoc.containsKey("ack")) {
        // This is an ACK packet
        uint16_t ackCounter = ackDoc["ack"] | 0;
        if (ackCounter == lastSentCounter && ackCounter > 0) {
          lastAckReceived = ackCounter;
          retryCount = 0;  // Reset retry count on successful ACK
          lastRetryTime = 0;  // Reset retry timestamp
          lastPacketSentTime = 0;  // Clear waiting state (packet acknowledged)
          ackSuccessCount++;  // Increment diagnostics counter
          Serial.printf("[LORA ACK] ✅ Received ACK for seq=%d\n", ackCounter);
        } else if (ackCounter > 0) {
          Serial.printf("[LORA ACK] ⚠️ ACK mismatch: received=%d, expected=%d\n", ackCounter, lastSentCounter);
        }
        // TX BACKOFF: Also apply backoff after ACK to prevent TX collisions
        uint32_t backoffMs = 50 + (esp_random() % 151);  // 50-200ms range
        txBackoffUntil = millis() + backoffMs;
        // ACK SAFETY: Return immediately to prevent ACK packets from falling through to handleCommand()
        // This ensures ACK packets are never misinterpreted as commands, even with future protocol extensions
        return;
      } else {
        // Regular command packet (not ACK)
        Serial.printf("[LORA RX] ✅ %d bytes: %s\n", packetSize, received);
        // TX BACKOFF: Set random backoff 50-200ms after receiving any packet (prevents collisions)
        uint32_t backoffMs = 50 + (esp_random() % 151);  // 50-200ms range
        txBackoffUntil = millis() + backoffMs;
        Serial.printf("[LORA] TX backoff: %lums\n", backoffMs);
        handleCommand(received);
      }
    } else {
      Serial.printf("[LORA RX] ❌ Đọc không đủ: %d/%d bytes\n", bytesRead, packetSize);
    }
  }
}

// ================= STATE MACHINE =================
void updateStateMachine(float soil, uint32_t now) {
  // ===== FAULT: Ưu tiên cao nhất =====
  if (fault) {
    if (relayOn) relayWrite(false);
    state = FAULT;
    return;
  }

  // ===== Kiểm tra lỗi cảm biến =====
  if (isnan(soil) || soil < 0 || soil > 100) {
    fault = true;
    relayWrite(false);
    state = FAULT;
    Serial.println("[ERROR] Lỗi đọc cảm biến!");
    return;
  }

  // ===== MANUAL MODE =====
  if (config.mode == MODE_MANUAL) {
    state = MANUAL;
    return;
  }

  // ===== SCHEDULE MODE =====
  if (config.mode == MODE_SCHEDULE) {
    if (state == IRRIGATING) {
      if (now >= scheduledEnd) {
        relayWrite(false);
        lastOff = now;
        config.mode = MODE_AUTO;
        state = COOLDOWN;
        Serial.println("[SCHEDULE] Hoàn thành tưới, quay về AUTO");
      }
    }
    return;
  }

  // ===== AUTO MODE =====
  uint32_t maxOnMs = config.wateringDurationMin * 60UL * 1000UL;
  
  // Sử dụng giá trị đã lọc để quyết định (giảm nhiễu)
  float soilValue = soilHistoryFilled ? filteredSoil : soil;
  
  // Biến để kiểm tra có nên dừng tưới không (đặt ngoài switch để tránh lỗi compile)
  bool shouldStop = false;
  
  switch (state) {
    case IDLE:
      // Chỉ bật khi:
      // 1. Độ ẩm thấp hơn ngưỡng thấp TRỪ hysteresis (tránh dao động)
      // 2. Đã hết cooldown
      // 3. Đã tắt đủ lâu (minimum off time)
      if (soilValue < (config.soilThresholdLow - HYSTERESIS) && 
          (now - lastOff > COOLDOWN_MS) &&
          (now - lastOffTime > MIN_OFF_TIME_MS)) {
        relayWrite(true);
        pumpStart = now;
        lastOnTime = now;
        state = IRRIGATING;
        Serial.printf("[AUTO] Bắt đầu tưới (soil=%.1f%% < %d%%)\n", 
                      soilValue, config.soilThresholdLow);
      }
      break;

    case IRRIGATING:
      // Chỉ tắt khi:
      // 1. Độ ẩm cao hơn ngưỡng cao CỘNG hysteresis (tránh dao động)
      // 2. HOẶC đã bật quá lâu (timeout)
      // 3. VÀ đã bật đủ lâu (minimum on time)
      shouldStop = false;
      if (soilValue > (config.soilThresholdHigh + HYSTERESIS)) {
        shouldStop = true;
        Serial.printf("[AUTO] Dừng tưới: đủ ẩm (soil=%.1f%% > %d%%)\n", 
                      soilValue, config.soilThresholdHigh);
      }
      else if (now - pumpStart > maxOnMs) {
        shouldStop = true;
        Serial.printf("[AUTO] Dừng tưới: timeout %d phút\n", config.wateringDurationMin);
      }
      
      // Chỉ tắt nếu đã bật đủ lâu (tránh bật/tắt quá nhanh)
      if (shouldStop && (now - lastOnTime > MIN_ON_TIME_MS)) {
        relayWrite(false);
        lastOff = now;
        lastOffTime = now;
        state = COOLDOWN;
      }
      break;

    case COOLDOWN:
      if (now - lastOff > COOLDOWN_MS) {
        state = IDLE;
        Serial.println("[AUTO] Hết cooldown, về IDLE");
      }
      break;

    default:
      state = IDLE;
      break;
  }
}

// ================= SETUP =================
void setup() {
  Serial.begin(115200);
  delay(100);
  
  Serial.println("\n========================================");
  Serial.printf("   Node Sensor: %s\n", NODE_ID);
  Serial.println("   Dynamic Config + Adaptive Learning");
  Serial.println("========================================");

  // Tải cấu hình từ EEPROM
  loadConfig();
  
  // Tải thống kê từ EEPROM (không reset!)
  loadStats();

  // Khởi tạo Watchdog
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

  // Khởi tạo Relay
  pinMode(RELAY_PIN, OUTPUT);
  relayWrite(false);
  Serial.println("[RELAY] Khởi tạo: TẮT");

  // Khởi tạo LoRa
  SPI.begin(18, 19, 23, L_SS);
  LoRa.setPins(L_SS, L_RST, L_DIO0);

  if (!LoRa.begin(L_FREQ)) {
    Serial.println("[LORA] ❌ Khởi tạo thất bại!");
    while (1) {
      delay(1000);
      esp_task_wdt_reset();
    }
  }

  LoRa.setSpreadingFactor(L_SF);
  LoRa.setSignalBandwidth(L_BW);
  LoRa.setCodingRate4(L_CR4);
  LoRa.setSyncWord(L_SYNCWORD);
  LoRa.enableCrc();  // Bật CRC để phát hiện lỗi
  LoRa.setTxPower(17);  // Tăng công suất phát (0-20, mặc định 17)

  Serial.println("[LORA] ✅ Khởi tạo thành công");
  Serial.printf("[LORA] Freq: %.0f MHz, SF: %d, BW: %.0f kHz\n", 
                L_FREQ / 1E6, L_SF, L_BW / 1E3);

  // Seed random number generator for TX backoff (use micros for better entropy)
  randomSeed(esp_random() ^ micros());
  Serial.println("[LORA] Random seed initialized for TX backoff");

  // Khởi tạo biến thời gian
  lastOff = millis();
  lastOffTime = millis();
  lastOnTime = 0;
  lastSend = millis();
  lastDebug = millis();
  lastStatsSample = millis();
  lastStatsSave = millis();
  lastDiagnostics = millis();
  
  // Khởi tạo bộ lọc độ ẩm
  for (int i = 0; i < FILTER_SIZE; i++) {
    soilHistory[i] = 0.0f;
  }
  soilHistoryIndex = 0;
  soilHistoryFilled = false;
  filteredSoil = 0.0f;

  Serial.println("[SYSTEM] ✅ Sẵn sàng hoạt động");
  Serial.println("========================================\n");
}

// ================= MAIN LOOP =================
void loop() {
  uint32_t now = millis();

  esp_task_wdt_reset();

  currentSoil = readSoil();

  // Cập nhật thống kê
  updateStats(currentSoil, now);

  checkLoRaReceive();

  updateStateMachine(currentSoil, now);

  // ACK retry logic: resend if no ACK received within 2 send intervals (max 3 retries)
  // Retries occur at: T+30s, T+60s, T+90s (where T is original send time)
  if (lastSentCounter > 0 && lastPacketSentTime > 0) {
    uint32_t ackTimeout = 2 * SEND_INTERVAL;  // 2 send intervals = 30 seconds
    uint32_t timeSinceLastSend = now - lastPacketSentTime;
    uint32_t nextRetryTime = lastPacketSentTime + (retryCount + 1) * ackTimeout;
    
    // Retry if timeout reached and haven't exceeded max retries (prevent duplicate retries with lastRetryTime check)
    // Also respect TX backoff to prevent collisions
    if (retryCount < 3 && now >= nextRetryTime && (lastRetryTime == 0 || now > lastRetryTime) && now >= txBackoffUntil) {
      retryCount++;
      lastRetryTime = now;
      txRetryCount++;  // Increment diagnostics counter
      sendState(true);  // Resend last packet
      Serial.printf("[LORA] 🔄 Retry #%d (seq=%d, timeout=%lums)\n", retryCount, lastSentCounter, timeSinceLastSend);
    } else if (retryCount >= 3 && timeSinceLastSend >= (4 * ackTimeout)) {
      // Max retries exceeded after final timeout period
      Serial.println("[LORA] ACK timeout (max retries exceeded)");
      // Reset state to allow new packet attempts
      retryCount = 0;
      lastPacketSentTime = 0;
      lastRetryTime = 0;
    }
  }

  // Gửi trạng thái định kỳ (with backoff and state change detection)
  bool shouldSend = false;
  if (now - lastSend >= SEND_INTERVAL) {
    // Check TX backoff: don't send if we're in backoff period (prevents collisions)
    if (now >= txBackoffUntil) {
      // Check if state changed (prevents TX flooding with unchanged data)
      int16_t roundedSoil = (int16_t)(round(currentSoil * 10));
      bool stateChanged = (state != lastSentState) || 
                         (relayOn != lastSentRelay) || 
                         (config.mode != lastSentMode) || 
                         (roundedSoil != lastSentSoil) ||
                         (lastSentState == -1);  // Always send first time
      
      if (stateChanged) {
        shouldSend = true;
        lastCycleSkipped = false;  // Reset skip flag on state change
      } else if (!lastCycleSkipped) {
        // State unchanged: allow skipping one cycle (prevents flooding)
        lastCycleSkipped = true;
        lastSend = now;  // Update timestamp to check again next interval
      } else {
        // Already skipped once, send anyway to ensure periodic updates
        shouldSend = true;
        lastCycleSkipped = false;
      }
    }
  }
  
  if (shouldSend) {
    sendState(false);  // Send new packet (state values updated in sendState after successful send)
    lastSend = now;
  }

  // Periodic diagnostics: heap monitoring and link health metrics (every 60 seconds)
  if (now - lastDiagnostics >= DIAGNOSTICS_INTERVAL) {
    uint32_t freeHeap = ESP.getFreeHeap();
    uint32_t minFreeHeap = ESP.getMinFreeHeap();
    Serial.printf("[DIAG] Heap: free=%lu bytes, min_free=%lu bytes\n", freeHeap, minFreeHeap);
    Serial.printf("[DIAG] Link: ACKs=%lu, retries=%lu, parse_errors=%lu\n", 
                  ackSuccessCount, txRetryCount, rxParseErrorCount);
    lastDiagnostics = now;
  }

  // Debug output
  if (now - lastDebug >= 5000) {  // Mỗi 5 giây
    const char* stateStr[] = {"IDLE", "IRRIGATING", "COOLDOWN", "MANUAL", "FAULT"};
    const char* modeStr[] = {"AUTO", "MANUAL", "SCHEDULE"};
    Serial.printf("[%s] soil=%.1f%% (filtered=%.1f%%) | relay=%s | mode=%s | state=%s\n",
                  NODE_ID, currentSoil, filteredSoil, relayOn ? "ON" : "OFF",
                  modeStr[config.mode], stateStr[state]);
    Serial.printf("[STATS] cycles=%d | on_time=%ds | avg_soil=%.1f%% | samples=%d\n",
                  stats.pumpCycles, stats.totalOnSeconds, 
                  getAverageSoil(), stats.soilSamples);
    lastDebug = now;
  }
}
