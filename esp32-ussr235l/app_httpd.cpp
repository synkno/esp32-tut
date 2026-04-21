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
extern volatile int gpioState;
extern void radarSendAT(const char* cmd);

static const char index_html[] = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>USSR235L Radar</title>
<style>
*{margin:0;padding:0;box-sizing:border-box}
html,body{height:100%;background:#fff;color:#000;font-family:'Courier New',monospace;font-size:13px}
body{display:flex;flex-direction:column;padding:10px;gap:6px}

.gpio-bar{display:flex;align-items:center;gap:8px;padding:4px 0}
.gpio-dot{width:10px;height:10px;border-radius:50%}
.gpio-dot.on{background:#090}
.gpio-dot.off{background:#ccc}

.tabs{display:flex;gap:2px}
.tab{padding:4px 14px;cursor:pointer;background:#eee;font-size:13px}
.tab.active{background:#fff;font-weight:bold;text-decoration:underline}

.tab-content{display:none;flex:1;flex-direction:column;min-height:0}
.tab-content.active{display:flex}

.at-input-row{display:flex;gap:6px;padding:6px 0}
.at-input-row input{flex:1;border:1px solid #999;padding:4px 6px;font-family:inherit;font-size:13px;outline:none}
.at-input-row button{border:1px solid #999;background:#eee;padding:4px 12px;cursor:pointer;font-size:13px}

.log-box{flex:1;overflow-y:auto;white-space:pre-wrap;word-break:break-all;font-size:12px;line-height:1.5;background:#fafafa;padding:4px;min-height:0}
.log-box .cmd{color:#00c;font-weight:bold}
</style>
</head>
<body>

<div class="gpio-bar">
  <div class="gpio-dot off" id="gpioDot"></div>
  <span id="gpioText">GPIO: --</span>
</div>

<div class="tabs">
  <div class="tab active" onclick="switchTab(0)">AT Commands</div>
  <div class="tab" onclick="switchTab(1)">Detection Output</div>
</div>

<div class="tab-content active" id="tab0">
  <div class="at-input-row">
    <input type="text" id="atInput" placeholder="AT+XXXX" />
    <button onclick="sendAT()">Send</button>
  </div>
  <div class="log-box" id="atLog"></div>
</div>

<div class="tab-content" id="tab1">
  <div class="log-box" id="detectLog"></div>
</div>

<script>
const atLog=document.getElementById('atLog');
const detectLog=document.getElementById('detectLog');
const atInput=document.getElementById('atInput');
const gpioDot=document.getElementById('gpioDot');
const gpioText=document.getElementById('gpioText');
const tabs=document.querySelectorAll('.tab');
const contents=document.querySelectorAll('.tab-content');

function switchTab(i){
  tabs.forEach((t,idx)=>{t.className=idx===i?'tab active':'tab'});
  contents.forEach((c,idx)=>{c.className=idx===i?'tab-content active':'tab-content'});
}

function sendAT(){
  const cmd=atInput.value.trim();
  if(!cmd)return;
  appendLine(atLog,'>>> '+cmd,'cmd');
  fetch('/send',{method:'POST',headers:{'Content-Type':'text/plain'},body:cmd});
  atInput.focus();
}

atInput.addEventListener('keydown',function(e){if(e.key==='Enter')sendAT()});

function appendLine(container,text,cls){
  const span=document.createElement('span');
  if(cls)span.className=cls;
  span.textContent=text+'\n';
  container.appendChild(span);
  container.scrollTop=container.scrollHeight;
  while(container.childNodes.length>500)container.removeChild(container.firstChild);
}

function isCmdLine(text){
  const t=text.toUpperCase();
  return t==='STOP'||t==='RUN'||t.startsWith('AT+')||t.startsWith('AT ')||t==='OK'||t.startsWith('ERR');
}

async function poll(){
  try{
    const resp=await fetch('/poll');
    const data=await resp.json();

    gpioDot.className='gpio-dot '+(data.gpio?'on':'off');
    gpioText.textContent='GPIO: '+(data.gpio?'HIGH - PERSON DETECTED':'LOW - NO TARGET');

    if(data.lines){
      for(const text of data.lines){
        if(isCmdLine(text)){
          appendLine(atLog,text,'');
        }else{
          appendLine(detectLog,text,'');
        }
      }
    }
  }catch(e){}
}

setInterval(poll,30);
poll();
</script>
</body>
</html>
)rawliteral";

static esp_err_t index_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, index_html, strlen(index_html));
}

static esp_err_t poll_handler(httpd_req_t *req) {
  int head = lineHead;
  int gpio = gpioState;

  size_t bufSize = 64 + head * 180;
  if (bufSize < 128) bufSize = 128;
  char* json = (char*)malloc(bufSize);
  if (!json) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  int pos = snprintf(json, bufSize, "{\"gpio\":%d,\"lines\":[", gpio);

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

static esp_err_t send_handler(httpd_req_t *req) {
  char body[128] = {0};
  int received = httpd_req_recv(req, body, sizeof(body) - 1);
  if (received <= 0) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "No command");
    return ESP_FAIL;
  }
  body[received] = '\0';
  while (received > 0 && (body[received-1] == '\r' || body[received-1] == '\n' || body[received-1] == ' '))
    body[--received] = '\0';

  radarSendAT(body);

  httpd_resp_set_type(req, "text/plain");
  return httpd_resp_send(req, "OK", 2);
}

void startHttpServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  httpd_handle_t server = NULL;

  if (httpd_start(&server, &config) == ESP_OK) {
    httpd_uri_t index_uri = { .uri = "/",    .method = HTTP_GET,  .handler = index_handler, .user_ctx = NULL };
    httpd_uri_t poll_uri  = { .uri = "/poll", .method = HTTP_GET,  .handler = poll_handler,  .user_ctx = NULL };
    httpd_uri_t send_uri  = { .uri = "/send", .method = HTTP_POST, .handler = send_handler,  .user_ctx = NULL };
    httpd_register_uri_handler(server, &index_uri);
    httpd_register_uri_handler(server, &poll_uri);
    httpd_register_uri_handler(server, &send_uri);
    ESP_LOGI(TAG, "HTTP server started");
  }
}
