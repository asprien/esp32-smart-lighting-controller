#ifdef ARDUINO
#include "WebPanel.h"
#include "ControlService.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <cstring>

#if defined(PROJECT_THREE_LAMP_TEST) || defined(PROJECT_FINAL_HARDWARE)
#include "ThreeLampPolicy.h"
#endif

#if __has_include("WifiSecrets.local.h")
#include "WifiSecrets.local.h"
#define HAS_LOCAL_WIFI_SECRETS 1
#else
#define HAS_LOCAL_WIFI_SECRETS 0
#endif

namespace {
WebServer server(80);
lighting::FirmwareController* controllerPtr = nullptr;
SemaphoreHandle_t controllerMutex = nullptr;
const bool* syncPtr = nullptr;
bool physicalEnabled = false;
bool (*physicalStatusCallback)() = nullptr;
void (*physicalTelemetryCallback)(lighting::PhysicalTelemetry&) = nullptr;
void (*commandCallback)(int, bool) = nullptr;

void sendError(int code, const char* error) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", String("{\"error\":\"") + error + "\"}");
}

void sendStatus() {
  char payload[2048];
  xSemaphoreTake(controllerMutex, portMAX_DELAY);
  lighting::ControlService service(*controllerPtr);
  const bool enabled = physicalStatusCallback ? physicalStatusCallback() : physicalEnabled;
#if defined(PROJECT_THREE_LAMP_TEST) || defined(PROJECT_FINAL_HARDWARE)
  const lighting::PhysicalGateLimit limit{three_lamp::kMinPhysicalDelayUs,
                                           three_lamp::maxIdealRmsPercent()};
#ifdef PROJECT_FINAL_HARDWARE
  lighting::PhysicalTelemetry telemetry{};
  if (physicalTelemetryCallback) physicalTelemetryCallback(telemetry);
  const bool ok = service.statusJson(payload, sizeof(payload), *syncPtr, enabled,
                                     &limit, &telemetry);
#else
  const bool ok = service.statusJson(payload, sizeof(payload), *syncPtr, enabled, &limit);
#endif
#else
  const bool ok = service.statusJson(payload, sizeof(payload), *syncPtr, enabled);
#endif
  xSemaphoreGive(controllerMutex);
  if (!ok) {
    sendError(500, "status_unavailable");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", payload);
}

bool parsePercent(const String& text, int& result) {
  if (text.length() < 1 || text.length() > 3) return false;
  int value = 0;
  for (unsigned i = 0; i < text.length(); ++i) {
    if (text[i] < '0' || text[i] > '9') return false;
    value = value * 10 + text[i] - '0';
  }
  if (value > 100) return false;
  result = value;
  return true;
}

void handleCommand() {
  const String uri = server.uri();
  if (!uri.startsWith("/api/channels/") || uri.length() != 15 || uri[14] < '1' || uri[14] > '3') {
    sendError(400, "invalid_channel");
    return;
  }
  if (!server.header("Content-Type").startsWith("application/x-www-form-urlencoded")) {
    sendError(415, "unsupported_media_type");
    return;
  }
  lighting::ChannelCommand command;
  unsigned fields = 0;
  for (int i = 0; i < server.args(); ++i) {
    const String name = server.argName(i);
    const String value = server.arg(i);
    unsigned bit = 0;
    if (name == "mode") {
      bit = 1;
      if (value == "off") command.mode = 0;
      else if (value == "manual") command.mode = 1;
      else if (value == "auto") command.mode = 2;
      else { sendError(400, "invalid_command"); return; }
    } else if (name == "manualPercent") {
      bit = 2;
      if (!parsePercent(value, command.manualPercent)) { sendError(400, "invalid_command"); return; }
    } else if (name == "targetPercent") {
      bit = 4;
      if (!parsePercent(value, command.targetPercent)) { sendError(400, "invalid_command"); return; }
    } else { sendError(400, "invalid_command"); return; }
    if (fields & bit) { sendError(400, "invalid_command"); return; }
    fields |= bit;
  }
  xSemaphoreTake(controllerMutex, portMAX_DELAY);
  lighting::ControlService service(*controllerPtr);
  const int channel = uri[14] - '0';
  const bool applied = service.apply(channel, command);
  if (applied && commandCallback) commandCallback(channel, command.mode == 0);
  xSemaphoreGive(controllerMutex);
  if (!applied) { sendError(400, "invalid_command"); return; }
  sendStatus();
}

void serveFile(const char* path, const char* type) {
  File file = LittleFS.open(path, "r");
  if (!file) { sendError(503, "assets_missing"); return; }
  server.sendHeader("Cache-Control", "no-store");
  server.streamFile(file, type);
  file.close();
}

void webTask(void*) {
  for (;;) {
    server.handleClient();
    vTaskDelay(pdMS_TO_TICKS(2));
  }
}
}  // namespace

bool startWebPanel(lighting::FirmwareController& controller, SemaphoreHandle_t mutex,
                   const bool* synchronizedFlag, bool gateEnabled,
                   void (*afterCommand)(int, bool), bool (*physicalGateStatus)(),
                   void (*physicalTelemetry)(lighting::PhysicalTelemetry&)) {
#if HAS_LOCAL_WIFI_SECRETS
  if (!mutex || !synchronizedFlag || WifiSecrets::kSsid[0] == '\0' ||
      strlen(WifiSecrets::kPassword) < 8 || strlen(WifiSecrets::kPassword) > 63) {
    Serial.println("Web AP disabled: invalid local Wi-Fi settings");
    return false;
  }
  if (!LittleFS.begin(false)) {
    Serial.println("Web AP disabled: LittleFS assets unavailable");
    return false;
  }
  controllerPtr = &controller;
  controllerMutex = mutex;
  syncPtr = synchronizedFlag;
  physicalEnabled = gateEnabled;
  physicalStatusCallback = physicalGateStatus;
  physicalTelemetryCallback = physicalTelemetry;
  commandCallback = afterCommand;
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  if (!WiFi.softAP(WifiSecrets::kSsid, WifiSecrets::kPassword, 1, 0, 4, false, WIFI_AUTH_WPA2_PSK)) {
    Serial.println("Web AP could not start");
    return false;
  }
  server.on("/", HTTP_GET, [] { serveFile("/index.html", "text/html"); });
  server.on("/style.css", HTTP_GET, [] { serveFile("/style.css", "text/css"); });
  server.on("/app.js", HTTP_GET, [] { serveFile("/app.js", "text/javascript"); });
  server.on("/api/status", HTTP_GET, sendStatus);
  const char* headers[] = {"Content-Type"};
  server.collectHeaders(headers, 1);
  server.onNotFound([] {
    if (server.method() == HTTP_POST) handleCommand();
    else sendError(404, "not_found");
  });
  server.begin();
  if (xTaskCreatePinnedToCore(webTask, "web-panel", 8192, nullptr, 1, nullptr, 0) != pdPASS) {
    server.stop();
    WiFi.softAPdisconnect(true);
    Serial.println("Web task could not start");
    return false;
  }
  Serial.print("Web panel: http://");
  Serial.println(WiFi.softAPIP());
  return true;
#else
  (void)controller; (void)mutex; (void)synchronizedFlag; (void)gateEnabled;
  (void)afterCommand; (void)physicalGateStatus; (void)physicalTelemetry;
  Serial.println("Web AP disabled: create include/WifiSecrets.local.h");
  return false;
#endif
}
#endif
