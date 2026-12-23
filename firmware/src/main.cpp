#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WebSocketsClient.h>
#include <WiFi.h>

#include <memory>

#include "hvac_driver.h"

namespace {

constexpr int kUartRxPin = 4;
constexpr int kUartTxPin = 5;
constexpr uint32_t kPollIntervalMs = 2000;

Preferences prefs;
WebServer httpServer(80);
WebSocketsClient cloudWs;

struct DeviceConfig {
    String wifi_ssid;
    String wifi_pass;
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
uint32_t lastPollMs = 0;
uint32_t pollStep = 0;

uint32_t toArduinoSerialMode(const spirat::SerialConfig& sc) {
    if (sc.parity == 'E' && sc.stop_bits == 2) return SERIAL_8E2;
    if (sc.parity == 'E') return SERIAL_8E1;
    if (sc.parity == 'O' && sc.stop_bits == 2) return SERIAL_8O2;
    if (sc.parity == 'O') return SERIAL_8O1;
    if (sc.stop_bits == 2) return SERIAL_8N2;
    return SERIAL_8N1;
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
    if (deserializeJson(doc, body) != DeserializationError::Ok) {
        return false;
    }
    spirat::HvacCommand cmd;
    if (doc["power"].is<bool>()) {
        cmd.has_power = true;
        cmd.power = doc["power"].as<bool>();
    }
    if (doc["mode"].is<const char*>()) {
        spirat::HvacMode m;
        if (spirat::parseMode(doc["mode"].as<const char*>(), m)) {
            cmd.has_mode = true;
            cmd.mode = m;
        }
    }
    if (doc["target_temp_c"].is<float>() || doc["target_temp_c"].is<int>()) {
        cmd.has_target_temp = true;
        cmd.target_temp_c = doc["target_temp_c"].as<float>();
    }
    if (doc["fan"].is<const char*>()) {
        spirat::HvacFan f;
        if (spirat::parseFan(doc["fan"].as<const char*>(), f)) {
            cmd.has_fan = true;
            cmd.fan = f;
        }
    }
    if (doc["vane"].is<const char*>()) {
        spirat::HvacVane v;
        if (spirat::parseVane(doc["vane"].as<const char*>(), v)) {
            cmd.has_vane = true;
            cmd.vane = v;
        }
    }
    return driver->applyCommand(cmd);
}

void pushCloudState() {
    if (cfg.mode == "local" || !cloudWs.isConnected()) return;
    JsonDocument envelope;
    envelope["type"] = "state";
    JsonDocument st;
    deserializeJson(st, stateToJson());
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
    cfg.cloud_port = prefs.getUShort("cloud_port", 8080);
    cfg.cloud_tls = prefs.getBool("cloud_tls", false);

    uint64_t mac = ESP.getEfuseMac();
    char defaultId[24];
    snprintf(defaultId, sizeof(defaultId), "spirat-%04x", static_cast<uint16_t>(mac & 0xFFFF));
    cfg.device_id = prefs.getString("device_id", defaultId);
    cfg.device_token = prefs.getString("token", "dev-token");
}

constexpr const char* kSetupPageHtml = R"HTML(<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Spirat Setup</title>
<style>
body{font-family:system-ui,sans-serif;background:#0f1419;color:#e8eef4;max-width:440px;margin:24px auto;padding:0 16px}
h1{letter-spacing:.06em;margin-bottom:4px} .sub{color:#8fa1b3;font-size:.85rem;margin-bottom:20px}
label{display:block;font-size:.85rem;color:#9fb2c5;margin:12px 0 4px}
input,select,button{width:100%;padding:11px;border-radius:10px;border:1px solid #2b3847;background:#19212a;color:#fff;font-size:1rem;box-sizing:border-box}
button{margin-top:20px;background:#4db6ac;color:#08201e;border:0;font-weight:700;cursor:pointer}
#msg{margin-top:12px;font-size:.9rem;color:#4db6ac}
</style></head><body>
<h1>SPIRAT</h1><div class="sub">Plug &amp; Play Climate Controller</div>
<form id="f">
<label>Wi-Fi SSID</label><input name="ssid" required placeholder="HomeWiFi">
<label>Wi-Fi Password</label><input name="pass" type="password">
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
<label>Cloud Host (optional)</label><input name="cloud_host" value="cloud.spirat.local">
<label>Cloud Port</label><input name="cloud_port" type="number" value="8080">
<label>Device Token</label><input name="token" value="dev-token">
<button type="submit">Save &amp; Reboot</button>
</form><div id="msg"></div>
<script>
document.getElementById('f').onsubmit = async (e) => {
  e.preventDefault();
  const fd = new FormData(e.target);
  const body = Object.fromEntries(fd.entries());
  body.cloud_port = Number(body.cloud_port || 8080);
  const r = await fetch('/api/v1/config', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(body)});
  document.getElementById('msg').textContent = r.ok ? 'Saved! Rebooting...' : 'Error saving config';
};
</script></body></html>)HTML";

void setupHttpEndpoints() {
    httpServer.on("/", HTTP_GET, []() {
        httpServer.send(200, "text/html", kSetupPageHtml);
    });

    httpServer.on("/api/v1/info", HTTP_GET, []() {
        JsonDocument doc;
        doc["device_id"] = cfg.device_id;
        doc["driver"] = driver->driverName();
        doc["mode"] = cfg.mode;
        doc["firmware"] = "0.1.0";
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
        if (!applyCommandJson(httpServer.arg("plain"))) {
            httpServer.send(400, "application/json", "{\"error\":\"invalid_command\"}");
            return;
        }
        pushCloudState();
        httpServer.send(200, "application/json", "{\"ok\":true}");
    });

    httpServer.on("/api/v1/config", HTTP_POST, []() {
        JsonDocument doc;
        if (deserializeJson(doc, httpServer.arg("plain")) != DeserializationError::Ok) {
            httpServer.send(400, "application/json", "{\"error\":\"invalid_json\"}");
            return;
        }
        if (doc["ssid"].is<const char*>()) prefs.putString("ssid", doc["ssid"].as<const char*>());
        if (doc["pass"].is<const char*>()) prefs.putString("pass", doc["pass"].as<const char*>());
        if (doc["driver"].is<const char*>()) prefs.putString("driver", doc["driver"].as<const char*>());
        if (doc["mode"].is<const char*>()) prefs.putString("mode", doc["mode"].as<const char*>());
        if (doc["cloud_host"].is<const char*>()) prefs.putString("cloud_host", doc["cloud_host"].as<const char*>());
        if (doc["cloud_port"].is<uint16_t>()) prefs.putUShort("cloud_port", doc["cloud_port"].as<uint16_t>());
        if (doc["cloud_tls"].is<bool>()) prefs.putBool("cloud_tls", doc["cloud_tls"].as<bool>());
        if (doc["token"].is<const char*>()) prefs.putString("token", doc["token"].as<const char*>());
        httpServer.send(200, "application/json", "{\"ok\":true,\"rebooting\":true}");
        delay(300);
        ESP.restart();
    });

    httpServer.begin();
}

void setupCloudClient() {
    if (cfg.mode == "local" || cfg.cloud_host.isEmpty()) return;
    String path = "/ws/device?id=" + cfg.device_id + "&token=" + cfg.device_token;
    if (cfg.cloud_tls) {
        cloudWs.beginSSL(cfg.cloud_host.c_str(), cfg.cloud_port, path.c_str());
    } else {
        cloudWs.begin(cfg.cloud_host.c_str(), cfg.cloud_port, path.c_str());
    }
    cloudWs.onEvent([](WStype_t type, uint8_t* payload, size_t length) {
        if (type == WStype_CONNECTED) {
            pushCloudState();
        } else if (type == WStype_TEXT) {
            String msg(reinterpret_cast<char*>(payload), length);
            if (applyCommandJson(msg)) {
                pushCloudState();
            }
        }
    });
    cloudWs.setReconnectInterval(5000);
}

}  // namespace

void setup() {
    Serial.begin(115200);
    loadConfig();

    auto writer = [](const uint8_t* data, size_t len) {
        Serial1.write(data, len);
        Serial1.flush();
    };
    driver = spirat::createDriver(cfg.driver.c_str(), writer);
    if (!driver) {
        driver = spirat::createDriver("mitsubishi_cn105", writer);
    }

    auto sc = driver->serialConfig();
    Serial1.begin(sc.baud, toArduinoSerialMode(sc), kUartRxPin, kUartTxPin);

    if (cfg.wifi_ssid.isEmpty()) {
        apMode = true;
        WiFi.mode(WIFI_AP);
        WiFi.softAP(cfg.device_id.c_str());
    } else {
        WiFi.mode(WIFI_STA);
        WiFi.begin(cfg.wifi_ssid.c_str(), cfg.wifi_pass.c_str());
        uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
            delay(250);
        }
        if (WiFi.status() == WL_CONNECTED) {
            if (MDNS.begin(cfg.device_id.c_str())) {
                MDNS.addService("spirat", "tcp", 80);
                MDNS.addServiceTxt("spirat", "tcp", "driver", driver->driverName());
            }
            setupCloudClient();
        } else {
            apMode = true;
            WiFi.mode(WIFI_AP);
            WiFi.softAP(cfg.device_id.c_str());
        }
    }

    setupHttpEndpoints();
    driver->poll(0);
}

void loop() {
    httpServer.handleClient();
    if (!apMode && cfg.mode != "local") {
        cloudWs.loop();
    }

    while (Serial1.available() > 0) {
        uint8_t b = static_cast<uint8_t>(Serial1.read());
        if (driver->feedByte(b)) {
            pushCloudState();
        }
    }

    uint32_t now = millis();
    if (now - lastPollMs >= kPollIntervalMs) {
        lastPollMs = now;
        driver->poll(++pollStep);
    }
}
