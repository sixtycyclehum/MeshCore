#include "Alerts.h"
#include "Web.h"
#include "AccessLog.h"
#include "Bots.h"
#include "Entities.h"
#include "Gateway.h"
#include "HomeAssistant.h"

#include <WiFi.h>
#include <ArduinoJson.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <AsyncElegantOTA.h>

#include "WebPage.h"

#define MAX_BODY  8192

static AsyncWebServer* web = nullptr;

typedef bool (*ApplyFn)(const char* body, size_t len, String& err);

static void collectBody(AsyncWebServerRequest* req, uint8_t* data, size_t len, size_t index, size_t total) {
  if (total > MAX_BODY) return;
  if (index == 0) {
    req->_tempObject = malloc(total + 1);   // freed by the request destructor
    if (!req->_tempObject) return;
    ((char*)req->_tempObject)[total] = 0;
  }
  if (req->_tempObject && index + len <= total) memcpy((char*)req->_tempObject + index, data, len);
}

static bool checkAuth(AsyncWebServerRequest* req) {
  const char* pw = gateway.adminPassword();
  if (!pw[0] || req->authenticate("admin", pw)) return true;
  req->requestAuthentication();
  return false;
}

static void sendError(AsyncWebServerRequest* req, int code, const char* msg) {
  JsonDocument r;
  r["ok"] = false;
  r["error"] = msg;
  String s;
  serializeJson(r, s);
  req->send(code, "application/json", s);
}

// For anything that changes something. Browsers resend the saved login with requests that other sites
// trigger, but those can't add this header, so a web page elsewhere can't unlock the door.
static bool checkPost(AsyncWebServerRequest* req) {
  if (!checkAuth(req)) return false;
  if (req->hasHeader("X-Gateway")) return true;
  sendError(req, 403, "missing X-Gateway header");
  return false;
}

static const char* bodyOf(AsyncWebServerRequest* req) {
  if (!req->_tempObject) sendError(req, 400, "empty or oversized request");
  return (const char*)req->_tempObject;
}

static void onApply(const char* path, ApplyFn fn, bool restart) {
  web->on(path, HTTP_POST,
    [fn, restart](AsyncWebServerRequest* req) {
      if (!checkPost(req)) return;
      const char* body = bodyOf(req);
      if (!body) return;
      String err;
      if (!fn(body, strlen(body), err)) { sendError(req, 400, err.c_str()); return; }
      req->send(200, "application/json", "{\"ok\":true}");
      if (restart) gateway.requestRestart(1500);
    },
    nullptr, collectBody);
}

static void onJson(const char* path, String (*fn)()) {
  web->on(path, HTTP_GET, [fn](AsyncWebServerRequest* req) {
    if (checkAuth(req)) req->send(200, "application/json", fn());
  });
}

// Note: "/api/x" also matches "/api/x/y", so a longer route would have to be registered first.
void webBegin() {
  web = new AsyncWebServer(80);

  web->on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!checkAuth(req)) return;
    // streamed straight from flash: a RAM copy of the page fails once the heap is fragmented
    req->send(200, "text/html", (const uint8_t*)WEB_PAGE_HTML, sizeof(WEB_PAGE_HTML) - 1);
  });

  onJson("/api/status",   []() { return gateway.statusJson(); });
  onJson("/api/config",   configJson);
  onJson("/api/mesh",     []() { return gateway.meshJson(); });
  onJson("/api/entities", []() { return entities.listJson(); });
  onJson("/api/bots",     botsJson);
  onJson("/api/people",   []() { return accessLog.peopleJson(); });
  onJson("/api/log",      []() { return accessLog.logJson(); });

  // look through Home Assistant: POST {"q":"tree","kind":"control|read|"}, then GET until it isn't busy
  onApply("/api/ha", [](const char* b, size_t, String& e) {
    JsonDocument d;
    if (deserializeJson(d, b)) { e = "bad JSON"; return false; }
    return ha.search(d["q"] | "", d["kind"] | "", e);
  }, false);
  onJson("/api/ha", []() { return ha.searchJson(); });

  web->on("/api/entity", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!checkAuth(req)) return;
    int i = req->hasParam("i") ? (int)req->getParam("i")->value().toInt() : -1;   // -1 = a blank one
    req->send(200, "application/json", entities.entityJson(i));
  });

  onApply("/api/config", configApply, true);
  onApply("/api/entity", [](const char* b, size_t n, String& e) { return entities.apply(b, n, e); }, false);
  onApply("/api/bot",    botApply, false);
  onApply("/api/order", [](const char* b, size_t n, String& e) {
    JsonDocument d;
    if (deserializeJson(d, b, n)) { e = "bad JSON"; return false; }
    return entities.setOrder(d["order"].as<JsonArrayConst>(), e);
  }, false);
  onApply("/api/alert-test", [](const char* b, size_t n, String& e) {
    JsonDocument d;
    if (deserializeJson(d, b, n)) { e = "bad JSON"; return false; }
    return alerts.test(d["i"] | -1, d["n"] | -1, e);
  }, false);
  onApply("/api/people", [](const char* b, size_t n, String& e) { return accessLog.peopleApply(b, n, e); }, false);

  web->on("/api/mesh", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      if (!checkPost(req)) return;
      const char* body = bodyOf(req);
      if (!body) return;
      String ids, err;
      if (gateway.applyMeshJson(body, strlen(body), ids, err)) req->send(200, "application/json", ids);
      else sendError(req, 400, err.c_str());
    },
    nullptr, collectBody);

  // console and test buttons: POST {"cmd":"..."} -> {"id":n}; GET /api/cli?id=n -> {"done":bool,"reply":"..."}
  web->on("/api/cli", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      if (!checkPost(req)) return;
      const char* body = bodyOf(req);
      if (!body) return;
      JsonDocument d;
      if (deserializeJson(d, body) || !d["cmd"].is<const char*>()) { sendError(req, 400, "need cmd"); return; }
      uint32_t id = gateway.enqueueCli(d["cmd"]);
      if (!id) { sendError(req, 503, "busy, try again"); return; }
      req->send(200, "application/json", String("{\"ok\":true,\"id\":") + String((int)id) + "}");
    },
    nullptr, collectBody);
  web->on("/api/cli", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!checkAuth(req)) return;
    if (!req->hasParam("id")) { sendError(req, 400, "need id"); return; }
    uint32_t id = (uint32_t)req->getParam("id")->value().toInt();
    bool done;
    String reply;
    if (!gateway.cliResult(id, done, reply)) { req->send(404, "application/json", "{\"done\":true,\"reply\":\"(expired)\"}"); return; }
    JsonDocument r;
    r["done"] = done;
    r["reply"] = reply;
    String s;
    serializeJson(r, s);
    req->send(200, "application/json", s);
  });

  // template preview: POST {"tmpl":"...","entities":mask} -> {"text":"...","len":n,"max":n}
  web->on("/api/preview", HTTP_POST,
    [](AsyncWebServerRequest* req) {
      if (!checkPost(req)) return;
      const char* body = bodyOf(req);
      if (!body) return;
      JsonDocument d;
      if (deserializeJson(d, body)) { sendError(req, 400, "bad JSON"); return; }
      char out[256];
      renderTemplate(d["tmpl"] | "", d["entities"] | 0u, out, sizeof(out));
      JsonDocument r;
      r["text"] = out;
      r["len"] = strlen(out);
      r["max"] = 150 - (int)strlen(gateway.nodeName()) - 2;   // channel messages carry "<node name>: "
      String s;
      serializeJson(r, s);
      req->send(200, "application/json", s);
    },
    nullptr, collectBody);

  web->on("/api/restart", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!checkPost(req)) return;
    req->send(200, "application/json", "{\"ok\":true}");
    gateway.requestRestart(1000);
  });

  AsyncElegantOTA.setID(gateway.nodeName());
  AsyncElegantOTA.begin(web, "admin", gateway.adminPassword());

  web->onNotFound([](AsyncWebServerRequest* req) { req->send(404, "text/plain", "Not found"); });
  web->begin();
}
