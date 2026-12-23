#include <Arduino.h>
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WebSocketsClient.h>
#include <WiFi.h>

#include <memory>

#include "hvac_driver.h"

extern const uint8_t kRootCaBundleStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t kRootCaBundleEnd[] asm("_binary_x509_crt_bundle_end");

namespace {

constexpr int kUartRxPin = 4;
constexpr int kUartTxPin = 5;
constexpr int kStatusLedPin = 8;   // Active-low (keeps GPIO8 high at ESP32-C6 boot strap)
constexpr int kBootButtonPin = 9;  // Hold >5s for SoftAP re-provisioning / factory reset
constexpr uint32_t kPollIntervalMs = 2000;
constexpr uint32_t kWifiRetryIntervalMs = 15000;
constexpr uint32_t kCloudKeepaliveMs = 60000;
constexpr uint32_t kButtonResetHoldMs = 5000;

Preferences prefs;
WebServer httpServer(80);
DNSServer captiveDns;
WebSocketsClient cloudWs;

struct DeviceConfig {
    String wifi_ssid;
    String wifi_pass;
    String ap_pass;
    String device_id;
    String device_token;
    String driver = "mitsubishi_cn105";
    String mode = "both";  // "local", "cloud", "both"
    String cloud_host = "cloud.spirat.local";
    uint16_t cloud_port = 8080;
    bool cloud_tls = false;
};

DeviceConfig cfg;
std::unique_ptr<spirat::HvacDriver> driver;
bool apMode = false;
bool httpRunning = false;
bool networkServicesStarted = false;
uint32_t lastPollMs = 0;
uint32_t pollStep = 0;
uint32_t lastWifiRetryMs = 0;
uint32_t lastCloudPushMs = 0;
uint32_t buttonPressStartMs = 0;
String lastPushedState;

uint32_t toArduinoSerialMode(const spirat::SerialConfig& sc) {
    if (sc.parity == 'E' && sc.stop_bits == 2) return SERIAL_8E2;
    if (sc.parity == 'E') return SERIAL_8E1;
    if (sc.parity == 'O' && sc.stop_bits == 2) return SERIAL_8O2;
    if (sc.parity == 'O') return SERIAL_8O1;
    if (sc.stop_bits == 2) return SERIAL_8N2;
    return SERIAL_8N1;
}

String urlEncode(const String& s) {
    String out;
    out.reserve(s.length() * 2);
    const char* hex = "0123456789ABCDEF";
    for (size_t i = 0; i < s.length(); ++i) {
        uint8_t c = static_cast<uint8_t>(s[i]);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[(c >> 4) & 0x0F];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

bool requireJsonContentType() {
    String ct = httpServer.header("Content-Type");
    ct.toLowerCase();
    if (!ct.startsWith("application/json")) {
        httpServer.send(415, "application/json", "{\"error\":\"content_type_must_be_application_json\"}");
        return false;
    }
    return true;
}

bool isConfigAuthorized() {
    if (apMode) return true;
    if (cfg.device_token.isEmpty()) return false;
    String auth = httpServer.header("Authorization");
    return auth == ("Bearer " + cfg.device_token);
}

String stateToJson() {
    const auto& st = driver->state();
    JsonDocument doc;
    doc["device_id"] = cfg.device_id;
    doc["driver"] = driver->driverName();
    doc["connected"] = st.connected;
    doc["power"] = st.power;
    doc["mode"] = spirat::modeToString(st.mode);
    doc["target_temp_c"] = st.target_temp_c;
    doc["room_temp_c"] = st.room_temp_c;
    doc["fan"] = spirat::fanToString(st.fan);
    doc["vane"] = spirat::vaneToString(st.vane);
    String out;
    serializeJson(doc, out);
    return out;
}

bool applyCommandJson(const String& body) {
    JsonDocument doc;
    if (deserializeJson(doc, body) != DeserializationError::Ok || !doc.is<JsonObject>()) {
        return false;
    }
    spirat::HvacCommand cmd;
    bool anyField = false;

    if (!doc["power"].isNull()) {
        if (!doc["power"].is<bool>()) return false;
        cmd.has_power = true;
        cmd.power = doc["power"].as<bool>();
        anyField = true;
    }
    if (!doc["mode"].isNull()) {
        if (!doc["mode"].is<const char*>()) return false;
        if (!spirat::parseMode(doc["mode"].as<const char*>(), cmd.mode)) return false;
        cmd.has_mode = true;
        anyField = true;
    }
    if (!doc["target_temp_c"].isNull()) {
        if (!doc["target_temp_c"].is<float>() && !doc["target_temp_c"].is<int>()) return false;
        cmd.has_target_temp = true;
        cmd.target_temp_c = doc["target_temp_c"].as<float>();
        anyField = true;
    }
    if (!doc["fan"].isNull()) {
        if (!doc["fan"].is<const char*>()) return false;
        if (!spirat::parseFan(doc["fan"].as<const char*>(), cmd.fan)) return false;
        cmd.has_fan = true;
        anyField = true;
    }
    if (!doc["vane"].isNull()) {
        if (!doc["vane"].is<const char*>()) return false;
        if (!spirat::parseVane(doc["vane"].as<const char*>(), cmd.vane)) return false;
        cmd.has_vane = true;
        anyField = true;
    }
    if (!anyField) return false;
    return driver->applyCommand(cmd);
}

void pushCloudState(bool force = false) {
    if (cfg.mode == "local" || !cloudWs.isConnected()) return;
    String currentJson = stateToJson();
    uint32_t now = millis();
    if (!force && currentJson == lastPushedState && (now - lastCloudPushMs) < kCloudKeepaliveMs) {
        return;
    }
    lastPushedState = currentJson;
    lastCloudPushMs = now;

    JsonDocument envelope;
    envelope["type"] = "state";
    JsonDocument st;
    deserializeJson(st, currentJson);
    envelope["payload"] = st;
    String msg;
    serializeJson(envelope, msg);
    cloudWs.sendTXT(msg);
}

void loadConfig() {
    prefs.begin("spirat", false);
    cfg.wifi_ssid = prefs.getString("ssid", "");
    cfg.wifi_pass = prefs.getString("pass", "");
    cfg.driver = prefs.getString("driver", "mitsubishi_cn105");
    cfg.mode = prefs.getString("mode", "both");
    cfg.cloud_host = prefs.getString("cloud_host", "cloud.spirat.local");
    cfg.cloud_port = prefs.getUShort("cloud_port", 443);
    cfg.cloud_tls = prefs.getBool("cloud_tls", true);

    uint64_t mac = ESP.getEfuseMac();
    char defaultId[24];
    snprintf(defaultId, sizeof(defaultId), "spirat-%04x", static_cast<uint16_t>(mac & 0xFFFF));
    cfg.device_id = prefs.getString("device_id", defaultId);

    // Per-device unique WPA2 SoftAP password (EN 18031 / CRA: no universal default passwords)
    char defaultApPass[20];
    snprintf(defaultApPass, sizeof(defaultApPass), "sp-%04x%08x",
             static_cast<uint16_t>((mac >> 32) & 0xFFFF),
             static_cast<uint32_t>(mac & 0xFFFFFFFF));
    cfg.ap_pass = prefs.getString("ap_pass", defaultApPass);
    cfg.device_token = prefs.getString("token", "");
}

constexpr const char* kSetupPageHtml = R"HTML(<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Spirat Setup</title>
<style>
body{font-family:system-ui,sans-serif;background:#0f1419;color:#e8eef4;max-width:440px;margin:24px auto;padding:0 16px}
h1{letter-spacing:.06em;margin-bottom:4px} .sub{color:#8fa1b3;font-size:.85rem;margin-bottom:20px}
label{display:block;font-size:.85rem;color:#9fb2c5;margin:12px 0 4px}
input,select,button{width:100%;padding:11px;border-radius:10px;border:1px solid #2b3847;background:#19212a;color:#fff;font-size:1rem;box-sizing:border-box}
.chk{display:flex;align-items:center;gap:10px;margin-top:14px} .chk input{width:auto}
button{margin-top:20px;background:#4db6ac;color:#08201e;border:0;font-weight:700;cursor:pointer}
#msg{margin-top:12px;font-size:.9rem;color:#4db6ac}
</style></head><body>
<h1>SPIRAT</h1><div class="sub">Plug &amp; Play Climate Controller</div>
<form id="f">
<label>Device ID</label><input name="device_id" placeholder="Leave blank to keep current">
<label>Wi-Fi SSID</label><input name="ssid" required placeholder="HomeWiFi">
<label>Wi-Fi Password</label><input name="pass" type="password" placeholder="Leave blank to keep saved">
<label>HVAC Brand / Driver</label>
<select name="driver">
  <option value="mitsubishi_cn105">Mitsubishi Electric (CN105)</option>
  <option value="daikin_s21">Daikin (S21)</option>
  <option value="midea_uart">Midea / Olimpia / Comfee / Bosch / Baxi</option>
  <option value="demo">Demo / Bench Simulator</option>
</select>
<label>Operating Mode</label>
<select name="mode">
  <option value="both">Home Assistant (Local) + Spirat Cloud</option>
  <option value="local">Home Assistant Only (100% Local)</option>
  <option value="cloud">Spirat Cloud Only (No Local Server)</option>
</select>
<label>Cloud Host</label><input name="cloud_host" value="cloud.spirat.local">
<label>Cloud Port</label><input name="cloud_port" type="number" value="443">
<div class="chk"><input id="tls" name="cloud_tls" type="checkbox" checked><label for="tls" style="margin:0">Use TLS (WSS / HTTPS)</label></div>
<label>Device Token</label><input name="token" type="password" placeholder="Leave blank to keep saved">
<button type="submit">Save &amp; Reboot</button>
</form><div id="msg"></div>
<script>
document.getElementById('f').onsubmit = async (e) => {
  e.preventDefault();
  const fd = new FormData(e.target);
  const body = Object.fromEntries(fd.entries());
  body.cloud_port = Number(body.cloud_port || 443);
  body.cloud_tls = document.getElementById('tls').checked;
  const r = await fetch('/api/v1/config', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(body)});
  document.getElementById('msg').textContent = r.ok ? 'Saved! Rebooting...' : 'Error saving config';
};
</script></body></html>)HTML";

void setupHttpEndpoints() {
    const char* headerKeys[] = {"Content-Type", "Authorization"};
    httpServer.collectHeaders(headerKeys, 2);

    if (apMode) {
        httpServer.on("/", HTTP_GET, []() {
            httpServer.send(200, "text/html", kSetupPageHtml);
        });
        httpServer.onNotFound([]() {
            httpServer.sendHeader("Location", "http://192.168.4.1/", true);
            httpServer.send(302, "text/plain", "");
        });
    }

    httpServer.on("/api/v1/info", HTTP_GET, []() {
        JsonDocument doc;
        doc["device_id"] = cfg.device_id;
        doc["driver"] = driver->driverName();
        doc["mode"] = cfg.mode;
        doc["firmware"] = "0.1.1";
        JsonArray arr = doc["supported_drivers"].to<JsonArray>();
        size_t count = 0;
        const char* const* list = spirat::supportedDrivers(count);
        for (size_t i = 0; i < count; ++i) arr.add(list[i]);
        String out;
        serializeJson(doc, out);
        httpServer.send(200, "application/json", out);
    });

    httpServer.on("/api/v1/state", HTTP_GET, []() {
        httpServer.send(200, "application/json", stateToJson());
    });

    httpServer.on("/api/v1/command", HTTP_POST, []() {
        if (!requireJsonContentType()) return;
        if (!applyCommandJson(httpServer.arg("plain"))) {
            httpServer.send(400, "application/json", "{\"error\":\"invalid_command\"}");
            return;
        }
        pushCloudState(true);
        httpServer.send(200, "application/json", "{\"ok\":true}");
    });

    httpServer.on("/api/v1/config", HTTP_POST, []() {
        if (!requireJsonContentType()) return;
        if (!isConfigAuthorized()) {
            httpServer.send(401, "application/json", "{\"error\":\"unauthorized\"}");
            return;
        }
        JsonDocument doc;
        if (deserializeJson(doc, httpServer.arg("plain")) != DeserializationError::Ok) {
            httpServer.send(400, "application/json", "{\"error\":\"invalid_json\"}");
            return;
        }
        if (doc["device_id"].is<const char*>() && strlen(doc["device_id"].as<const char*>()) > 0) {
            prefs.putString("device_id", doc["device_id"].as<const char*>());
        }
        if (doc["ssid"].is<const char*>() && strlen(doc["ssid"].as<const char*>()) > 0) {
            prefs.putString("ssid", doc["ssid"].as<const char*>());
        }
        if (doc["pass"].is<const char*>() && strlen(doc["pass"].as<const char*>()) > 0) {
            prefs.putString("pass", doc["pass"].as<const char*>());
        }
        if (doc["driver"].is<const char*>()) {
            size_t count = 0;
            const char* const* list = spirat::supportedDrivers(count);
            bool valid = false;
            for (size_t i = 0; i < count; ++i) {
                if (strcmp(list[i], doc["driver"].as<const char*>()) == 0) valid = true;
            }
            if (!valid) {
                httpServer.send(400, "application/json", "{\"error\":\"unknown_driver\"}");
                return;
            }
            prefs.putString("driver", doc["driver"].as<const char*>());
        }
        if (doc["mode"].is<const char*>()) {
            const char* m = doc["mode"].as<const char*>();
            if (strcmp(m, "local") != 0 && strcmp(m, "cloud") != 0 && strcmp(m, "both") != 0) {
                httpServer.send(400, "application/json", "{\"error\":\"invalid_mode\"}");
                return;
            }
            prefs.putString("mode", m);
        }
        if (doc["cloud_host"].is<const char*>()) prefs.putString("cloud_host", doc["cloud_host"].as<const char*>());
        if (doc["cloud_port"].is<uint16_t>()) prefs.putUShort("cloud_port", doc["cloud_port"].as<uint16_t>());
        if (doc["cloud_tls"].is<bool>()) prefs.putBool("cloud_tls", doc["cloud_tls"].as<bool>());
        if (doc["token"].is<const char*>() && strlen(doc["token"].as<const char*>()) > 0) {
            prefs.putString("token", doc["token"].as<const char*>());
        }
        httpServer.send(200, "application/json", "{\"ok\":true,\"rebooting\":true}");
        delay(300);
        ESP.restart();
    });

    httpServer.begin();
    httpRunning = true;
}

void setupCloudClient() {
    if (cfg.mode == "local" || cfg.cloud_host.isEmpty()) return;
    String path = "/ws/device?id=" + urlEncode(cfg.device_id);
    String extraHeaders;
    if (!cfg.device_token.isEmpty()) {
        extraHeaders = "Authorization: Bearer " + cfg.device_token;
        cloudWs.setExtraHeaders(extraHeaders.c_str());
    }
    if (cfg.cloud_tls) {
        size_t bundleSize = static_cast<size_t>(kRootCaBundleEnd - kRootCaBundleStart);
        cloudWs.beginSslWithBundle(
            cfg.cloud_host.c_str(),
            cfg.cloud_port,
            path.c_str(),
            kRootCaBundleStart,
            bundleSize
        );
    } else {
        cloudWs.begin(cfg.cloud_host.c_str(), cfg.cloud_port, path.c_str());
    }
    cloudWs.onEvent([](WStype_t type, uint8_t* payload, size_t length) {
        if (type == WStype_CONNECTED) {
            pushCloudState(true);
        } else if (type == WStype_TEXT) {
            String msg(reinterpret_cast<char*>(payload), length);
            if (applyCommandJson(msg)) {
                pushCloudState(true);
            }
        }
    });
    cloudWs.setReconnectInterval(5000);
    cloudWs.enableHeartbeat(25000, 5000, 2);
}

void startProvisioningAp() {
    apMode = true;
    WiFi.mode(WIFI_AP);
    WiFi.softAP(cfg.device_id.c_str(), cfg.ap_pass.c_str());
    Serial.printf("Provisioning SoftAP SSID=%s (see device QR label for WPA2 key)\n", cfg.device_id.c_str());
    captiveDns.start(53, "*", WiFi.softAPIP());
    setupHttpEndpoints();
    digitalWrite(kStatusLedPin, LOW);  // Solid ON (active-low) in setup AP mode
}

void startStaServicesIfReady() {
    if (networkServicesStarted || WiFi.status() != WL_CONNECTED) return;
    networkServicesStarted = true;
    digitalWrite(kStatusLedPin, LOW);

    if (cfg.mode != "cloud") {
        if (MDNS.begin(cfg.device_id.c_str())) {
            MDNS.addService("spirat", "tcp", 80);
            MDNS.addServiceTxt("spirat", "tcp", "driver", driver->driverName());
        }
        setupHttpEndpoints();
    }
    setupCloudClient();
}

void checkFactoryResetButton() {
    if (digitalRead(kBootButtonPin) == LOW) {
        if (buttonPressStartMs == 0) {
            buttonPressStartMs = millis();
        } else if (millis() - buttonPressStartMs >= kButtonResetHoldMs) {
            prefs.putString("ssid", "");
            delay(100);
            ESP.restart();
        }
    } else {
        buttonPressStartMs = 0;
    }
}

}  // namespace

void setup() {
    // Explicitly keep Bluetooth/BLE radio disabled (Wi-Fi-only product: $0 Bluetooth SIG qualification needed)
    btStop();
    pinMode(kStatusLedPin, OUTPUT);
    digitalWrite(kStatusLedPin, HIGH);  // Active-low OFF
    pinMode(kBootButtonPin, INPUT_PULLUP);

    Serial.begin(115200);
    loadConfig();

    auto writer = [](const uint8_t* data, size_t len) {
        Serial1.write(data, len);
    };
    driver = spirat::createDriver(cfg.driver.c_str(), writer);
    if (!driver) {
        driver = spirat::createDriver("mitsubishi_cn105", writer);
    }

    auto sc = driver->serialConfig();
    Serial1.begin(sc.baud, toArduinoSerialMode(sc), kUartRxPin, kUartTxPin);

    if (cfg.wifi_ssid.isEmpty()) {
        startProvisioningAp();
    } else {
        // Stay in STA mode across household power outages so Spirat reconnects once the router boots
        WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(true);
        WiFi.begin(cfg.wifi_ssid.c_str(), cfg.wifi_pass.c_str());
        lastWifiRetryMs = millis();
    }

    driver->poll(0);
}

void loop() {
    checkFactoryResetButton();

    if (apMode) {
        captiveDns.processNextRequest();
    } else {
        startStaServicesIfReady();
        if (WiFi.status() != WL_CONNECTED && (millis() - lastWifiRetryMs) >= kWifiRetryIntervalMs) {
            lastWifiRetryMs = millis();
            WiFi.reconnect();
        }
    }

    if (httpRunning) {
        httpServer.handleClient();
    }
    if (!apMode && networkServicesStarted && cfg.mode != "local") {
        cloudWs.loop();
    }

    while (Serial1.available() > 0) {
        uint8_t b = static_cast<uint8_t>(Serial1.read());
        if (driver->feedByte(b)) {
            pushCloudState(false);
        }
    }

    uint32_t now = millis();
    if (now - lastPollMs >= kPollIntervalMs) {
        lastPollMs = now;
        driver->poll(++pollStep);
        pushCloudState(false);
    }
}
