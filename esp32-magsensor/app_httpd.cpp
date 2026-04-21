#include <esp_http_server.h>
#include <esp_log.h>
#include <Arduino.h>

static const char* TAG = "httpd";

#define MAX_LINES    200
#define MAX_LINE_LEN 128

struct LineEntry {
  char text[MAX_LINE_LEN];
};

extern LineEntry lineBuffer[];
extern volatile int lineHead;
extern volatile int currentSensor;
extern volatile bool sensorRunning;
extern volatile bool sensorInited;
extern volatile float magX, magY, magZ, magHeading;
extern volatile bool magDataReady;
extern void saveSensorChoice(int sensor);
extern bool initSensor(int sensor);

static const char index_html[] = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>MagSensor Test</title>
<style>
*{margin:0;padding:0;box-sizing:border-box}
html,body{height:100%;background:#fff;color:#000;font-family:'Courier New',monospace;font-size:13px}
body{display:flex;flex-direction:column;padding:10px;gap:8px}

.ctrl-bar{display:flex;align-items:center;gap:10px;padding:6px 0;flex-wrap:wrap}
.ctrl-bar select{border:1px solid #999;padding:4px 8px;font-family:inherit;font-size:13px;outline:none}
.ctrl-bar button{border:1px solid #999;background:#eee;padding:4px 14px;cursor:pointer;font-size:13px}
.ctrl-bar button:hover{background:#ddd}
.ctrl-bar .status{font-size:12px;color:#666}

.data-panel{display:flex;flex-wrap:wrap;gap:8px;padding:8px 0}
.data-card{border:1px solid #ccc;padding:8px;text-align:center;min-width:200px;flex:1}
.data-card .label{font-size:11px;color:#666;margin-bottom:2px}
.data-card .value{font-size:28px;font-weight:bold;line-height:1.2}
.data-card .minmax{font-size:10px;color:#999;margin-top:4px}

.log-box{flex:1;overflow:hidden;white-space:pre-wrap;word-break:break-all;font-size:12px;line-height:1.5;background:#fafafa;padding:6px;min-height:0;border:1px solid #ddd}
</style>
</head>
<body>

<div class="ctrl-bar">
  <select id="sensorSel">
    <option value="0">BMM350</option>
    <option value="1">HMC5883L</option>
    <option value="2">MMC5603</option>
  </select>
  <button onclick="doStart()">Start</button>
  <button onclick="doStop()">Stop</button>
  <button onclick="resetMinMax()">Reset Min/Max</button>
  <span class="status" id="statusText">Stopped</span>
</div>

<div class="data-panel">
  <div class="data-card">
    <div class="label">X (uT)</div>
    <div class="value" id="valX">--</div>
    <div class="minmax" id="mmX">min -- / max --</div>
  </div>
  <div class="data-card">
    <div class="label">Y (uT)</div>
    <div class="value" id="valY">--</div>
    <div class="minmax" id="mmY">min -- / max --</div>
  </div>
  <div class="data-card">
    <div class="label">Z (uT)</div>
    <div class="value" id="valZ">--</div>
    <div class="minmax" id="mmZ">min -- / max --</div>
  </div>
  <div class="data-card">
    <div class="label">Heading</div>
    <div class="value" id="valH">--</div>
    <div class="minmax" id="mmH">min -- / max --</div>
  </div>
</div>

<div class="log-box" id="logBox"></div>

<script>
const logBox=document.getElementById('logBox');
const sensorSel=document.getElementById('sensorSel');
const statusText=document.getElementById('statusText');
const valX=document.getElementById('valX'),valY=document.getElementById('valY');
const valZ=document.getElementById('valZ'),valH=document.getElementById('valH');
const mmX=document.getElementById('mmX'),mmY=document.getElementById('mmY');
const mmZ=document.getElementById('mmZ'),mmH=document.getElementById('mmH');

let polling=false, pollTimer=null;
let stats={
  x:{min:Infinity,max:-Infinity},
  y:{min:Infinity,max:-Infinity},
  z:{min:Infinity,max:-Infinity},
  h:{min:Infinity,max:-Infinity}
};

function resetMinMax(){
  stats.x.min=Infinity;stats.x.max=-Infinity;
  stats.y.min=Infinity;stats.y.max=-Infinity;
  stats.z.min=Infinity;stats.z.max=-Infinity;
  stats.h.min=Infinity;stats.h.max=-Infinity;
  mmX.textContent='min -- / max --';
  mmY.textContent='min -- / max --';
  mmZ.textContent='min -- / max --';
  mmH.textContent='min -- / max --';
}

fetch('/status').then(r=>r.json()).then(d=>{
  sensorSel.value=d.sensor;
  if(d.running){
    polling=true;
    statusText.textContent='Running - '+sensorSel.options[sensorSel.selectedIndex].text;
    startPoll();
  }
}).catch(()=>{});

function doStart(){
  const sensor=sensorSel.value;
  resetMinMax();
  fetch('/start',{method:'POST',headers:{'Content-Type':'text/plain'},body:sensor})
    .then(r=>r.json())
    .then(d=>{
      if(d.ok){
        polling=true;
        statusText.textContent='Running - '+sensorSel.options[sensorSel.selectedIndex].text;
        startPoll();
      }else{
        appendLine('ERROR: '+d.msg);
      }
    }).catch(e=>appendLine('Fetch error: '+e));
}

function doStop(){
  fetch('/stop',{method:'POST'}).then(()=>{
    polling=false;
    statusText.textContent='Stopped';
    if(pollTimer){clearInterval(pollTimer);pollTimer=null;}
  }).catch(()=>{});
}

function startPoll(){
  if(pollTimer)return;
  pollTimer=setInterval(poll,30);
}

function appendLine(text){
  const span=document.createElement('span');
  span.textContent=text+'\n';
  logBox.appendChild(span);
  trimLog();
}
function trimLog(){
  while(logBox.scrollHeight>logBox.clientHeight&&logBox.childNodes.length>1){
    logBox.removeChild(logBox.firstChild);
  }
}

function updateVal(el,mmEl,st,v){
  el.textContent=v.toFixed(2);
  if(v<st.min)st.min=v;
  if(v>st.max)st.max=v;
  mmEl.textContent='min '+st.min.toFixed(2)+' / max '+st.max.toFixed(2);
}

async function poll(){
  if(!polling)return;
  try{
    const resp=await fetch('/poll');
    const data=await resp.json();
    if(data.d){
      updateVal(valX,mmX,stats.x,data.d[0]);
      updateVal(valY,mmY,stats.y,data.d[1]);
      updateVal(valZ,mmZ,stats.z,data.d[2]);
      updateVal(valH,mmH,stats.h,data.d[3]);
    }
    if(data.lines){
      for(const text of data.lines)appendLine(text);
    }
  }catch(e){}
}
</script>
</body>
</html>
)rawliteral";

static esp_err_t index_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, index_html, strlen(index_html));
}

static esp_err_t status_handler(httpd_req_t *req) {
  char json[64];
  snprintf(json, sizeof(json), "{\"sensor\":%d,\"running\":%s}", currentSensor, sensorRunning ? "true" : "false");
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, json, strlen(json));
}

static esp_err_t start_handler(httpd_req_t *req) {
  char body[16] = {0};
  int received = httpd_req_recv(req, body, sizeof(body) - 1);
  if (received <= 0) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "No sensor");
    return ESP_FAIL;
  }
  body[received] = '\0';

  int sensor = atoi(body);
  if (sensor < 0 || sensor > 2) sensor = 0;

  sensorRunning = false;
  magDataReady = false;
  delay(50);

  currentSensor = sensor;
  saveSensorChoice(sensor);

  if (!initSensor(sensor)) {
    char resp[64];
    snprintf(resp, sizeof(resp), "{\"ok\":false,\"msg\":\"Sensor init failed\"}");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, resp, strlen(resp));
  }

  sensorRunning = true;

  const char* resp = "{\"ok\":true}";
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, resp, strlen(resp));
}

static esp_err_t stop_handler(httpd_req_t *req) {
  sensorRunning = false;
  const char* resp = "{\"ok\":true}";
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, resp, strlen(resp));
}

static esp_err_t poll_handler(httpd_req_t *req) {
  int head = lineHead;
  float x = magX, y = magY, z = magZ, h = magHeading;
  bool hasData = magDataReady;

  size_t bufSize = 128 + head * 180;
  char* json = (char*)malloc(bufSize);
  if (!json) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  int pos = 0;
  pos += snprintf(json + pos, bufSize - pos, "{");

  // Sensor data array [x, y, z, heading]
  if (hasData) {
    pos += snprintf(json + pos, bufSize - pos, "\"d\":[%.2f,%.2f,%.2f,%.2f],", x, y, z, h);
  }

  // Log lines
  pos += snprintf(json + pos, bufSize - pos, "\"lines\":[");
  for (int i = 0; i < head; i++) {
    if (i > 0) json[pos++] = ',';
    json[pos++] = '"';
    const char* src = lineBuffer[i].text;
    while (*src && pos < (int)bufSize - 10) {
      if (*src == '"')       { json[pos++] = '\\'; json[pos++] = '"'; }
      else if (*src == '\\') { json[pos++] = '\\'; json[pos++] = '\\'; }
      else if (*src == '\n') { json[pos++] = '\\'; json[pos++] = 'n'; }
      else if (*src == '\r') { json[pos++] = '\\'; json[pos++] = 'r'; }
      else if ((uint8_t)*src >= 0x20) { json[pos++] = *src; }
      src++;
    }
    json[pos++] = '"';
  }
  pos += snprintf(json + pos, bufSize - pos, "]}");

  lineHead = 0;

  httpd_resp_set_type(req, "application/json");
  esp_err_t ret = httpd_resp_send(req, json, pos);
  free(json);
  return ret;
}

void startHttpServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 8;
  httpd_handle_t server = NULL;

  if (httpd_start(&server, &config) == ESP_OK) {
    httpd_uri_t index_uri  = { .uri = "/",      .method = HTTP_GET,  .handler = index_handler,  .user_ctx = NULL };
    httpd_uri_t status_uri = { .uri = "/status", .method = HTTP_GET,  .handler = status_handler, .user_ctx = NULL };
    httpd_uri_t poll_uri   = { .uri = "/poll",   .method = HTTP_GET,  .handler = poll_handler,   .user_ctx = NULL };
    httpd_uri_t start_uri  = { .uri = "/start",  .method = HTTP_POST, .handler = start_handler,  .user_ctx = NULL };
    httpd_uri_t stop_uri   = { .uri = "/stop",   .method = HTTP_POST, .handler = stop_handler,   .user_ctx = NULL };
    httpd_register_uri_handler(server, &index_uri);
    httpd_register_uri_handler(server, &status_uri);
    httpd_register_uri_handler(server, &poll_uri);
    httpd_register_uri_handler(server, &start_uri);
    httpd_register_uri_handler(server, &stop_uri);
    ESP_LOGI(TAG, "HTTP server started");
  }
}
