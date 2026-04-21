#include <esp_http_server.h>
#include <esp_log.h>

static const char* TAG = "httpd";

extern float mlxTo[];
extern int mlxCols;
extern int mlxRows;
extern int mlxPixels;

static const char index_html[] = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>MLX Thermal</title>
<style>
* { margin: 0; padding: 0; box-sizing: border-box; }
body { background: #1a1a2e; color: #eee; font-family: monospace; display: flex; justify-content: center; padding: 16px; }
.container { display: flex; flex-direction: column; align-items: center; width: 100%; max-width: 320px; }
canvas#thermal { cursor: crosshair; image-rendering: pixelated; border: 2px solid #444; width: 100%; }
.info { margin-top: 8px; font-size: 16px; color: #0f0; text-align: center; }
.stats { margin-top: 4px; font-size: 13px; color: #aaa; text-align: center; }
.legend { margin-top: 10px; width: 100%; }
canvas#legend { border: 1px solid #444; width: 100%; height: 20px; }
.legend-labels { display: flex; justify-content: space-between; font-size: 11px; margin-top: 2px; }
</style>
</head>
<body>
<div class="container">
  <canvas id="thermal"></canvas>
  <div class="info" id="info">Click on image to see temperature</div>
  <div class="stats" id="stats"></div>
  <div class="legend">
    <canvas id="legend"></canvas>
    <div class="legend-labels" id="legend-labels"></div>
  </div>
</div>
<script>
let COLS = 16, ROWS = 12;
const canvas = document.getElementById('thermal');
const ctx = canvas.getContext('2d');
const legendCanvas = document.getElementById('legend');
const legendCtx = legendCanvas.getContext('2d');
const infoEl = document.getElementById('info');
const statsEl = document.getElementById('stats');
const labelsEl = document.getElementById('legend-labels');

let tempData = null;
let minT = 20, maxT = 40;
let selCol = -1, selRow = -1;

function tempToColor(t, lo, hi) {
  let ratio = (t - lo) / (hi - lo);
  ratio = Math.max(0, Math.min(1, ratio));
  let r, g, b;
  if (ratio < 0.25) {
    let s = ratio / 0.25;
    r = 0; g = 0; b = Math.round(80 + 175 * s);
  } else if (ratio < 0.5) {
    let s = (ratio - 0.25) / 0.25;
    r = Math.round(255 * s); g = 0; b = 255;
  } else if (ratio < 0.75) {
    let s = (ratio - 0.5) / 0.25;
    r = 255; g = Math.round(255 * s); b = Math.round(255 * (1 - s));
  } else {
    let s = (ratio - 0.75) / 0.25;
    r = 255; g = 255; b = Math.round(255 * s);
  }
  return [r, g, b];
}

function drawLegend() {
  const w = legendCanvas.width, h = legendCanvas.height;
  const img = legendCtx.createImageData(w, h);
  for (let x = 0; x < w; x++) {
    let t = minT + (x / (w - 1)) * (maxT - minT);
    let [r, g, b] = tempToColor(t, minT, maxT);
    for (let y = 0; y < h; y++) {
      let i = (y * w + x) * 4;
      img.data[i] = r; img.data[i+1] = g; img.data[i+2] = b; img.data[i+3] = 255;
    }
  }
  legendCtx.putImageData(img, 0, 0);
  labelsEl.innerHTML = '';
  for (let i = 0; i <= 4; i++) {
    let t = minT + (i / 4) * (maxT - minT);
    let lbl = document.createElement('span');
    lbl.textContent = t.toFixed(1) + String.fromCharCode(176) + 'C';
    labelsEl.appendChild(lbl);
  }
}

function render() {
  if (!tempData) return;
  const pw = canvas.width / COLS, ph = canvas.height / ROWS;
  for (let r = 0; r < ROWS; r++) {
    for (let c = 0; c < COLS; c++) {
      let t = tempData[r * COLS + c];
      let [cr, cg, cb] = tempToColor(t, minT, maxT);
      ctx.fillStyle = 'rgb(' + cr + ',' + cg + ',' + cb + ')';
      ctx.fillRect(c * pw, r * ph, pw, ph);
    }
  }
  if (selCol >= 0 && selRow >= 0) {
    ctx.strokeStyle = '#fff';
    ctx.lineWidth = 2;
    ctx.strokeRect(selCol * pw + 1, selRow * ph + 1, pw - 2, ph - 2);
    let t = tempData[selRow * COLS + selCol];
    infoEl.textContent = '[' + selCol + ',' + selRow + '] ' + t.toFixed(2) + ' ' + String.fromCharCode(176) + 'C';
  }
}

canvas.addEventListener('click', function(e) {
  if (!tempData) return;
  const rect = canvas.getBoundingClientRect();
  const col = Math.floor((e.clientX - rect.left) / (canvas.width / COLS));
  const row = Math.floor((e.clientY - rect.top) / (canvas.height / ROWS));
  if (col >= 0 && col < COLS && row >= 0 && row < ROWS) {
    selCol = col; selRow = row;
    let t = tempData[row * COLS + col];
    infoEl.textContent = '[' + col + ',' + row + '] ' + t.toFixed(2) + ' ' + String.fromCharCode(176) + 'C';
  }
});

async function fetchData() {
  try {
    const resp = await fetch('/data');
    const buf = await resp.arrayBuffer();
    tempData = new Float32Array(buf);
    let lo = Infinity, hi = -Infinity;
    for (let i = 0; i < tempData.length; i++) {
      if (tempData[i] < lo) lo = tempData[i];
      if (tempData[i] > hi) hi = tempData[i];
    }
    minT = Math.floor(lo);
    maxT = Math.ceil(hi);
    if (maxT - minT < 2) { minT -= 1; maxT += 1; }
    statsEl.textContent = 'Min: ' + lo.toFixed(1) + String.fromCharCode(176) + 'C  Max: ' + hi.toFixed(1) + String.fromCharCode(176) + 'C  Range: ' + (hi - lo).toFixed(1) + String.fromCharCode(176) + 'C';
    render();
    drawLegend();
  } catch(e) {
    statsEl.textContent = 'Connection error';
  }
}

async function init() {
  try {
    const resp = await fetch('/info');
    const j = await resp.json();
    COLS = j.cols; ROWS = j.rows;
  } catch(e) {}
  let w = Math.min(320, document.querySelector('.container').clientWidth);
  canvas.width = w; canvas.height = Math.round(w * ROWS / COLS);
  legendCanvas.width = w; legendCanvas.height = 20;
  fetchData();
  setInterval(fetchData, 100);
}
init();
</script>
</body>
</html>
)rawliteral";

static esp_err_t index_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, index_html, strlen(index_html));
}

static esp_err_t info_handler(httpd_req_t *req) {
  char buf[64];
  snprintf(buf, sizeof(buf), "{\"cols\":%d,\"rows\":%d,\"pixels\":%d}", mlxCols, mlxRows, mlxPixels);
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t data_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "application/octet-stream");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, (const char*)mlxTo, mlxPixels * sizeof(float));
}

void startHttpServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  httpd_handle_t server = NULL;

  if (httpd_start(&server, &config) == ESP_OK) {
    httpd_uri_t index_uri = { .uri = "/", .method = HTTP_GET, .handler = index_handler, .user_ctx = NULL };
    httpd_register_uri_handler(server, &index_uri);

    httpd_uri_t info_uri = { .uri = "/info", .method = HTTP_GET, .handler = info_handler, .user_ctx = NULL };
    httpd_register_uri_handler(server, &info_uri);

    httpd_uri_t data_uri = { .uri = "/data", .method = HTTP_GET, .handler = data_handler, .user_ctx = NULL };
    httpd_register_uri_handler(server, &data_uri);

    ESP_LOGI(TAG, "HTTP server started");
  } else {
    ESP_LOGE(TAG, "Failed to start HTTP server");
  }
}
