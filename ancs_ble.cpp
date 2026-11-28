#include "ancs_ble.h"
#include <string.h>
#include <BLEAdvertising.h>
#include <BLEClient.h>
#include <BLEDevice.h>
#include <BLERemoteCharacteristic.h>
#include <BLERemoteService.h>
#include <BLESecurity.h>
#include <BLEServer.h>
#include <esp_gap_ble_api.h>

// ANCS service 7905F431-B5CE-4E99-A40F-4B1E122D00D0 as a 128-bit service
// solicitation AD structure (length 17, type 0x15), bytes little-endian.
// The 3.3.12 Arduino BLE API has no solicitation setter, so it is added raw.
static const uint8_t ANCS_SOLICITATION[18] = {
    17, 0x15,
    0xD0, 0x00, 0x2D, 0x12, 0x1E, 0x4B, 0x0F, 0xA4,
    0x99, 0x4E, 0xCE, 0xB5, 0x31, 0xF4, 0x05, 0x79};

#define ANCS_SERVICE_UUID             "7905F431-B5CE-4E99-A40F-4B1E122D00D0"
#define ANCS_NOTIFICATION_SOURCE_UUID "9FBF120D-6301-42D9-8C58-25E699A21DBD"
#define ANCS_CONTROL_POINT_UUID       "69D1D8F3-45E1-49A8-9821-9BBDFDAAD9D9"
#define ANCS_DATA_SOURCE_UUID         "22EAC6E9-24D6-4BB5-BE44-B36ACE7C7BFB"

// Set to 0 to test a connection without pairing.
#define ANCS_PAIRING_ENABLED 1

#define ANCS_MAX_ITEMS    32
#define ANCS_MAX_CATEGORY 16
#define ANCS_EVENT_ADDED    0
#define ANCS_EVENT_MODIFIED 1
#define ANCS_EVENT_REMOVED  2

struct AncsItem {
  bool used;
  uint32_t uid;
  uint8_t category;
  uint8_t flags;
  uint32_t addedMs;
  char app[24];
  char title[41];
  char date[16];
};

static bool advertising = false;
static bool linked = false;
static volatile uint32_t passkey = 0;
static volatile bool authenticated = false;
static volatile bool discoveryPending = false;
static BLEAddress peerAddress;
static BLEClient *ancsClient = nullptr;

static portMUX_TYPE itemsMux = portMUX_INITIALIZER_UNLOCKED;
static AncsItem items[ANCS_MAX_ITEMS];
static uint8_t categoryCounts[ANCS_MAX_CATEGORY];

#define ANCS_ATTR_APP         0
#define ANCS_ATTR_TITLE       1
#define ANCS_ATTR_DATE        5
#define ANCS_TITLE_MAX_LEN    40
#define ANCS_FETCH_ATTRS      3
#define ANCS_FETCH_MAX        8
#define ANCS_FETCH_TIMEOUT_MS 3000

static BLERemoteCharacteristic *controlPoint = nullptr;
static uint32_t fetchQueue[ANCS_MAX_ITEMS];
static int fetchCount = 0;
static int fetchesSent = 0;
static bool fetchPending = false;
static uint32_t fetchUid = 0;
static uint32_t fetchStartedMs = 0;
static int fetchAttrs = 0;
static size_t fetchOffset = 0;
static size_t respLen = 0;
static uint8_t respBuf[256];

static void clearItems() {
  portENTER_CRITICAL(&itemsMux);
  for (int i = 0; i < ANCS_MAX_ITEMS; i++) {
    items[i].used = false;
  }
  for (int i = 0; i < ANCS_MAX_CATEGORY; i++) {
    categoryCounts[i] = 0;
  }
  controlPoint = nullptr;
  authenticated = false;
  fetchCount = 0;
  fetchesSent = 0;
  fetchPending = false;
  respLen = 0;
  fetchOffset = 0;
  portEXIT_CRITICAL(&itemsMux);
}

static void applyEvent(uint8_t eventId, uint8_t flags, uint8_t category, uint8_t categoryCount, uint32_t uid) {
  portENTER_CRITICAL(&itemsMux);
  if (category < ANCS_MAX_CATEGORY) {
    categoryCounts[category] = categoryCount;
  }

  AncsItem *existing = nullptr;
  AncsItem *freeSlot = nullptr;
  for (int i = 0; i < ANCS_MAX_ITEMS; i++) {
    if (items[i].used && items[i].uid == uid) {
      existing = &items[i];
    } else if (!items[i].used && !freeSlot) {
      freeSlot = &items[i];
    }
  }

  if (eventId == ANCS_EVENT_REMOVED) {
    if (existing) {
      existing->used = false;
    }
  } else if (existing) {
    existing->category = category;
    existing->flags = flags;
  } else if (freeSlot) {
    freeSlot->used = true;
    freeSlot->uid = uid;
    freeSlot->category = category;
    freeSlot->flags = flags;
    freeSlot->addedMs = millis();
    freeSlot->app[0] = 0;
    freeSlot->title[0] = 0;
    freeSlot->date[0] = 0;
  }
  portEXIT_CRITICAL(&itemsMux);
}

static void copyText(char *dst, size_t cap, const uint8_t *src, size_t len) {
  size_t n = len < cap - 1 ? len : cap - 1;
  memcpy(dst, src, n);
  dst[n] = 0;
}

static void storeAttribute(uint32_t uid, uint8_t id, const uint8_t *value, size_t len) {
  portENTER_CRITICAL(&itemsMux);
  for (int i = 0; i < ANCS_MAX_ITEMS; i++) {
    if (items[i].used && items[i].uid == uid) {
      if (id == ANCS_ATTR_APP) {
        copyText(items[i].app, sizeof(items[i].app), value, len);
      } else if (id == ANCS_ATTR_TITLE) {
        copyText(items[i].title, sizeof(items[i].title), value, len);
      } else if (id == ANCS_ATTR_DATE) {
        copyText(items[i].date, sizeof(items[i].date), value, len);
      }
      break;
    }
  }
  portEXIT_CRITICAL(&itemsMux);
}

// Calls show their type. Other items show the last part of the app ID, except iMessage/SMS.
static void makeLabel(uint8_t category, const char *appId, char *out, size_t cap) {
  if (category == 1) {
    snprintf(out, cap, "Incoming");
    return;
  }
  if (category == 2) {
    snprintf(out, cap, "Missed call");
    return;
  }
  if (category == 3) {
    snprintf(out, cap, "Voicemail");
    return;
  }
  if (strcmp(appId, "com.apple.MobileSMS") == 0) {
    snprintf(out, cap, "Messages");
    return;
  }
  const char *last = strrchr(appId, '.');
  last = last ? last + 1 : appId;
  if (*last == 0) {
    snprintf(out, cap, "App");
    return;
  }
  size_t n = strlen(last) < cap - 1 ? strlen(last) : cap - 1;
  memcpy(out, last, n);
  out[n] = 0;
  if (out[0] >= 'a' && out[0] <= 'z') {
    out[0] -= 32;
  }
}

static void finishFetch() {
  char app[24] = "";
  char title[41] = "";
  char date[16] = "";
  uint8_t category = 0;
  portENTER_CRITICAL(&itemsMux);
  for (int i = 0; i < ANCS_MAX_ITEMS; i++) {
    if (items[i].used && items[i].uid == fetchUid) {
      category = items[i].category;
      memcpy(app, items[i].app, sizeof(app));
      memcpy(title, items[i].title, sizeof(title));
      memcpy(date, items[i].date, sizeof(date));
      break;
    }
  }
  fetchPending = false;
  respLen = 0;
  fetchOffset = 0;
  fetchAttrs = 0;
  portEXIT_CRITICAL(&itemsMux);
  char label[13];
  makeLabel(category, app, label, sizeof(label));
  // Serial.printf("ANCS: attrs uid=%lu label=%s app=%s title=%s date=%s\n", (unsigned long)fetchUid, label, app, title, date);
}

// Response: CommandID (0), NotificationUID (4), then per attribute: ID (1), Length (2, LE), Value
static void parseAttributeResponse() {
  if (!fetchPending || respLen < 5) {
    return;
  }
  if (fetchOffset == 0) {
    uint32_t uid = (uint32_t)respBuf[1] | ((uint32_t)respBuf[2] << 8) | ((uint32_t)respBuf[3] << 16) | ((uint32_t)respBuf[4] << 24);
    if (respBuf[0] != 0 || uid != fetchUid) {
      respLen = 0;
      return;
    }
    fetchOffset = 5;
  }
  while (fetchOffset + 3 <= respLen) {
    uint8_t id = respBuf[fetchOffset];
    size_t len = (size_t)respBuf[fetchOffset + 1] | ((size_t)respBuf[fetchOffset + 2] << 8);
    if (fetchOffset + 3 + len > respLen) {
      break;
    }
    storeAttribute(fetchUid, id, respBuf + fetchOffset + 3, len);
    fetchOffset += 3 + len;
    fetchAttrs++;
  }
  if (fetchAttrs >= ANCS_FETCH_ATTRS) {
    finishFetch();
  }
}

// Calls go to the front so they are fetched before other notifications
static void queueFetch(uint32_t uid, uint8_t category) {
  portENTER_CRITICAL(&itemsMux);
  for (int i = 0; i < fetchCount; i++) {
    if (fetchQueue[i] == uid) {
      portEXIT_CRITICAL(&itemsMux);
      return;
    }
  }
  if (fetchCount < ANCS_MAX_ITEMS) {
    int pos = (category >= 1 && category <= 3) ? 0 : fetchCount;
    memmove(&fetchQueue[pos + 1], &fetchQueue[pos], (fetchCount - pos) * sizeof(uint32_t));
    fetchQueue[pos] = uid;
    fetchCount++;
  }
  portEXIT_CRITICAL(&itemsMux);
}

static void dequeueFetch(uint32_t uid) {
  portENTER_CRITICAL(&itemsMux);
  for (int i = 0; i < fetchCount; i++) {
    if (fetchQueue[i] == uid) {
      fetchCount--;
      memmove(&fetchQueue[i], &fetchQueue[i + 1], (fetchCount - i) * sizeof(uint32_t));
      break;
    }
  }
  portEXIT_CRITICAL(&itemsMux);
}

static void sendNextFetch() {
  if (fetchPending || !controlPoint || fetchCount == 0 || fetchesSent >= ANCS_FETCH_MAX) {
    return;
  }
  portENTER_CRITICAL(&itemsMux);
  fetchUid = fetchQueue[0];
  fetchCount--;
  memmove(&fetchQueue[0], &fetchQueue[1], fetchCount * sizeof(uint32_t));
  portEXIT_CRITICAL(&itemsMux);

  // Get Notification Attributes: AppIdentifier, Title (max length), Date
  uint8_t request[10] = {
      0x00,
      (uint8_t)fetchUid, (uint8_t)(fetchUid >> 8), (uint8_t)(fetchUid >> 16), (uint8_t)(fetchUid >> 24),
      ANCS_ATTR_APP,
      ANCS_ATTR_TITLE, ANCS_TITLE_MAX_LEN, 0x00,
      ANCS_ATTR_DATE};
  respLen = 0;
  fetchOffset = 0;
  fetchAttrs = 0;
  fetchStartedMs = millis();
  fetchesSent++;
  fetchPending = true;
  if (!controlPoint->writeValue(request, sizeof(request), true)) {
    // Serial.println("ANCS: attrs write failed");
    finishFetch();
  }
}

class AncsSecurityCallbacks : public BLESecurityCallbacks {
  void onPassKeyNotify(uint32_t pass_key) {
    // Serial.printf("ANCS: passkey %06lu\n", (unsigned long)pass_key);
    passkey = pass_key;
  }

  void onAuthenticationComplete(esp_ble_auth_cmpl_t desc) {
    // Serial.printf("ANCS: authentication %s\n", desc.success ? "successful" : "failed");
    passkey = 0;
    if (desc.success && linked && !authenticated) {
      authenticated = true;
      discoveryPending = true;
    }
  }
};

class AncsServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *pServer) {
    // Serial.println("ANCS: connected");
    linked = true;
  }

  void onConnect(BLEServer *pServer, esp_ble_gatts_cb_param_t *param) {
    clearItems();
    peerAddress = BLEAddress(param->connect.remote_bda);
    discoveryPending = true;
  }

  void onDisconnect(BLEServer *pServer) {
    linked = false;
    passkey = 0;
    discoveryPending = false;
    clearItems();
    if (advertising) {
      BLEDevice::getAdvertising()->start();
    }
  }

  void onDisconnect(BLEServer *pServer, esp_ble_gatts_cb_param_t *param) {
    // Serial.printf("ANCS: disconnected, reason %d\n", param->disconnect.reason);
  }
};

static BLERemoteCharacteristic *findCharacteristic(BLERemoteService *service, const char *name, const char *uuid) {
  BLERemoteCharacteristic *characteristic = service->getCharacteristic(uuid);
  // Serial.printf("ANCS: %s %s\n", name, characteristic ? "found" : "NOT FOUND");
  return characteristic;
}

static void onNotificationSource(BLERemoteCharacteristic *characteristic, uint8_t *data, size_t length, bool isNotify) {
  if (length < 8) {
    return;
  }
  static const char *eventNames[] = {"added", "modified", "removed"};
  uint8_t eventId = data[0];
  uint8_t flags = data[1];
  uint8_t category = data[2];
  uint8_t categoryCount = data[3];
  uint32_t uid = (uint32_t)data[4] | ((uint32_t)data[5] << 8) | ((uint32_t)data[6] << 16) | ((uint32_t)data[7] << 24);
  applyEvent(eventId, flags, category, categoryCount, uid);
  if (eventId == ANCS_EVENT_ADDED) {
    queueFetch(uid, category);
  } else if (eventId == ANCS_EVENT_REMOVED) {
    dequeueFetch(uid);
  }
  // Serial.printf("ANCS: event %s uid=%lu category=%u count=%u flags=0x%02X\n", eventId < 3 ? eventNames[eventId] : "unknown", (unsigned long)uid, category, categoryCount, flags);
}

static void onDataSource(BLERemoteCharacteristic *characteristic, uint8_t *data, size_t length, bool isNotify) {
  if (fetchPending) {
    if (respLen + length <= sizeof(respBuf)) {
      memcpy(respBuf + respLen, data, length);
      respLen += length;
      parseAttributeResponse();
    } else {
      respLen = 0;
      fetchOffset = 0;
    }
  }
  // Serial.printf("ANCS: data source %u bytes\n", (unsigned)length);
}

static void discoverAncs() {
  if (!ancsClient) {
    ancsClient = BLEDevice::createClient();
  }
  if (ancsClient->isConnected()) {
    ancsClient->disconnect();
  }
  if (!ancsClient->connect(peerAddress, 0xFF, 5000)) {
    // Serial.println("ANCS: GATT client connect failed");
    return;
  }
  // Serial.println("ANCS: GATT client connected");

  BLERemoteService *service = ancsClient->getService(ANCS_SERVICE_UUID);
  if (!service) {
    // Serial.println("ANCS: service NOT FOUND");
    return;
  }
  // Serial.println("ANCS: service found");
  BLERemoteCharacteristic *notificationSource = findCharacteristic(service, "notification source", ANCS_NOTIFICATION_SOURCE_UUID);
  controlPoint = findCharacteristic(service, "control point", ANCS_CONTROL_POINT_UUID);
  BLERemoteCharacteristic *dataSource = findCharacteristic(service, "data source", ANCS_DATA_SOURCE_UUID);
  if (!notificationSource || !dataSource) {
    return;
  }

  notificationSource->registerForNotify(onNotificationSource, true);
  dataSource->registerForNotify(onDataSource, true);
  // Serial.println("ANCS: subscribed to notification source and data source");
}

bool ancsBleHasBond() {
#if ANCS_PAIRING_ENABLED
  return esp_ble_get_bond_device_num() > 0;
#else
  return true;
#endif
}

bool ancsBleStart(bool requireBond) {
  Serial.begin(115200);
  // Serial.println("ANCS: starting");
  BLEDevice::init(ANCS_DEVICE_NAME);

#if ANCS_PAIRING_ENABLED
  if (requireBond && esp_ble_get_bond_device_num() <= 0) {
    BLEDevice::deinit(false);
    return false;
  }
  BLESecurity *pSecurity = new BLESecurity();
  pSecurity->setPassKey(false);
  pSecurity->setCapability(ESP_IO_CAP_OUT);
  pSecurity->setAuthenticationMode(true, true, true);
  BLEDevice::setSecurityCallbacks(new AncsSecurityCallbacks());
#endif

  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(new AncsServerCallbacks());

  BLEAdvertisementData advData;
  advData.setFlags(0x06);
  advData.addData((char *)ANCS_SOLICITATION, sizeof(ANCS_SOLICITATION));

  BLEAdvertisementData scanData;
  scanData.setName(ANCS_DEVICE_NAME);

  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->setAdvertisementData(advData);
  adv->setScanResponseData(scanData);

  advertising = true;
  adv->start();
  return true;
}

void ancsBleStop() {
  advertising = false;
  linked = false;
  passkey = 0;
  discoveryPending = false;
  clearItems();
  BLEDevice::getAdvertising()->stop();
}

void ancsBleSleep() {
  advertising = false;
  linked = false;
  passkey = 0;
  discoveryPending = false;
  clearItems();
  ancsClient = nullptr;
  BLEDevice::deinit(false);
}

void ancsBleProcess() {
  if (discoveryPending) {
    discoveryPending = false;
    discoverAncs();
  }
  if (fetchPending && millis() - fetchStartedMs > ANCS_FETCH_TIMEOUT_MS) {
    // Serial.printf("ANCS: attrs timeout uid=%lu\n", (unsigned long)fetchUid);
    finishFetch();
  }
  sendNextFetch();
}

bool ancsBleConnected() { return linked; }

bool ancsBleBusy() {
  return controlPoint != nullptr && (fetchPending || (fetchCount > 0 && fetchesSent < ANCS_FETCH_MAX));
}

// Calls first, then newest first. Dates are yyyyMMddTHHmmss, so string order is time order.
int ancsBlePreview(AncsPreviewItem *out, int max) {
  bool picked[ANCS_MAX_ITEMS];
  for (int i = 0; i < ANCS_MAX_ITEMS; i++) {
    picked[i] = false;
  }
  int count = 0;
  portENTER_CRITICAL(&itemsMux);
  while (count < max) {
    int best = -1;
    for (int i = 0; i < ANCS_MAX_ITEMS; i++) {
      if (!items[i].used || picked[i] || strlen(items[i].date) < 13) {
        continue;
      }
      if (best < 0) {
        best = i;
        continue;
      }
      bool callI = items[i].category >= 1 && items[i].category <= 3;
      bool callBest = items[best].category >= 1 && items[best].category <= 3;
      if (callI != callBest) {
        if (callI) {
          best = i;
        }
      } else if (strcmp(items[i].date, items[best].date) > 0) {
        best = i;
      }
    }
    if (best < 0) {
      break;
    }
    picked[best] = true;
    makeLabel(items[best].category, items[best].app, out[count].label, sizeof(out[count].label));
    memcpy(out[count].title, items[best].title, sizeof(out[count].title));
    out[count].time[0] = items[best].date[9];
    out[count].time[1] = items[best].date[10];
    out[count].time[2] = ':';
    out[count].time[3] = items[best].date[11];
    out[count].time[4] = items[best].date[12];
    out[count].time[5] = 0;
    count++;
  }
  portEXIT_CRITICAL(&itemsMux);
  return count;
}

uint32_t ancsBlePasskey() { return passkey; }

void ancsBleCounts(AncsCounts &counts) {
  counts.calls = 0;
  counts.messages = 0;
  counts.alerts = 0;
  portENTER_CRITICAL(&itemsMux);
  for (int c = 0; c < ANCS_MAX_CATEGORY; c++) {
    if (c >= 1 && c <= 3) {
      counts.calls += categoryCounts[c];
    } else if (c == 4) {
      counts.messages += categoryCounts[c];
    } else {
      counts.alerts += categoryCounts[c];
    }
  }
  portEXIT_CRITICAL(&itemsMux);
}
