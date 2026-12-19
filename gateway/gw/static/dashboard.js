'use strict';

const $ = id => document.getElementById(id);
const ST = { DS: 1, TDS: 2, UNCOMP: 8, DHT: 16, SIM: 64 };
const controls = document.querySelectorAll('aside button, #sceneLed');
const reducedMotion = matchMedia('(prefers-reduced-motion: reduce)');
const number = (v, places) => v == null ? '—' : v.toFixed(places).replace('.', ',');
let current = null;
let busy = false;
let revision = 0;

async function getJSON(url) {
  const response = await fetch(url, { cache: 'no-store', signal: AbortSignal.timeout(6000) });
  if (!response.ok) throw new Error(response.statusText);
  return response.json();
}

function link(id, connected) {
  const item = $(id);
  item.className = connected == null ? '' : connected ? 'on' : 'off';
  item.title = connected == null ? 'Chưa rõ trạng thái' : connected ? 'Đã kết nối' : 'Mất kết nối';
  item.setAttribute('aria-label', item.textContent + ' · ' + item.title);
}

function metric(id, value, places, detail, fault) {
  const card = $(id);
  card.classList.toggle('error', !!fault);
  card.querySelector('strong').textContent = fault ? 'Lỗi' : number(value, places);
  card.querySelector('small').textContent = detail;
}

function renderControls() {
  const ready = current?.links.serial && current.links.node_a && !current.stale;
  const led = ready ? current.led : null;
  for (const button of controls) button.disabled = busy || !ready;
  for (const id of ['sceneLed', 'swLed']) {
    $(id).disabled ||= led == null;
    if (led == null) $(id).removeAttribute('aria-pressed');
    else $(id).setAttribute('aria-pressed', String(!!led));
  }
  $('swLed').textContent = led == null ? 'Chưa rõ' : led ? 'Đang bật' : 'Đang tắt';
  document.querySelector('.garden').classList.toggle('lit', !!led);
  $('perTxt').textContent = ready && current.period_ms
    ? 'Hiện tại ' + current.period_ms / 1000 + ' giây' : '2–60 giây';
}

function stopTransmission() {
  $('station').classList.remove('sending');
}
$('packet').onanimationend = stopTransmission;

// Ưu tiên lựa chọn trong trang nếu người dùng muốn xem hiệu ứng trên máy đang giảm chuyển động.
let motionChoice = null;
try { motionChoice = localStorage.getItem('tank.motion'); } catch { /* Trình duyệt chặn lưu cục bộ. */ }
function updateMotion() {
  const enabled = motionChoice == null ? !reducedMotion.matches : motionChoice === 'on';
  if (!enabled) stopTransmission();
  $('station').classList.toggle('animated', enabled);
  $('motion').classList.toggle('playing', enabled);
  $('motion').textContent = enabled ? 'Tắt hiệu ứng' : 'Bật hiệu ứng';
}
$('motion').onclick = () => {
  motionChoice = $('station').classList.contains('animated') ? 'off' : 'on';
  updateMotion();
  try { localStorage.setItem('tank.motion', motionChoice); } catch { /* Chỉ áp dụng cho trang hiện tại. */ }
};
reducedMotion.addEventListener('change', updateMotion);
updateMotion();

function render(data) {
  const old = current;
  current = data;
  const sample = data?.latest || {};
  const flags = sample.status || 0;
  const stale = !data || data.stale || !data.links.serial || !data.links.node_a;
  link('gateway', !!data);
  link('node', data?.links.node_a);
  link('serial', data?.links.serial);
  link('cloudLink', data?.links.coreiot);
  document.body.classList.toggle('stale', stale);
  $('offline').hidden = !stale;
  $('offline').textContent = !data ? 'Mất kết nối Gateway' :
    !data.links.serial ? 'Mất kết nối USB Serial' : 'Chưa nhận được dữ liệu Node A';
  $('age').textContent = !data ? 'Không thể cập nhật' : data.age_s == null ? 'Chưa có mẫu' :
    (stale ? 'Dữ liệu cũ · ' : 'Cập nhật ') + Math.round(data.age_s) + ' giây trước';
  $('seq').textContent = sample.seq == null ? '' : 'Mẫu #' + sample.seq;
  $('version').textContent = data ? 'Gateway v' + data.gateway_version : '';
  metric('water', sample.water_temperature_c, 2, flags & ST.SIM ? 'MÔ PHỎNG · DS18B20 hỏng' : 'DS18B20', flags & ST.DS);
  $('water').classList.toggle('simulated', !!(flags & ST.SIM));
  const voltage = number(sample.tds_mv, 0) + ' mV';
  metric('tds', sample.tds_ppm, 0, voltage + (flags & ST.UNCOMP ? ' · Chưa bù nhiệt' : ''), flags & ST.TDS);
  metric('air', sample.air_temperature_c, 1, 'DHT20', flags & ST.DHT);
  metric('humidity', sample.air_humidity_pct, 1, 'DHT20', flags & ST.DHT);
  $('usb').classList.toggle('active', !!data?.links.serial);
  for (const [sensor, mask] of [['Water', ST.DS | ST.SIM], ['Tds', ST.TDS], ['Air', ST.DHT]]) {
    const invalid = !!(flags & mask);
    $('fault' + sensor).classList.toggle('visible', !stale && invalid);
    $('pulse' + sensor).classList.toggle('invalid', invalid);
  }
  // Chỉ minh họa lần nhận mẫu mới, kể cả khi CoreIOT đang mất mạng.
  if (stale || !$('station').classList.contains('animated')) {
    stopTransmission();
  } else if (sample.seq != null && sample.seq !== old?.latest?.seq) {
    $('station').classList.add('sending');
  }
  const br = data?.bridge;
  $('bridge').textContent = br
    ? `Firmware ${br.fw} · Kênh ${br.ch} · Nhận ${br.rx_ok} · Mất ${br.seq_gaps} · CRC lỗi ${br.rx_bad} · Gửi lỗi ${br.tx_fail}`
    : 'Chưa có thông tin từ ESP32.';
  renderControls();
  if (!busy && (stale || !old || old.stale || !old.links.serial)) {
    feedback(stale ? 'Điều khiển tạm ngưng khi mất kết nối.' : 'Sẵn sàng nhận lệnh.');
  }
}

async function poll() {
  // Một phản hồi lấy trước ACK có thể đến muộn và ghi đè LED vừa xác nhận.
  const start = revision;
  const data = await getJSON('/api/latest').catch(() => null);
  if (start === revision) render(data);
  setTimeout(poll, 2000);
}

function feedback(message, state = '') {
  $('feedback').textContent = message;
  $('feedback').className = state;
}

function describe(cmd, value) {
  const led = on => on ? 'bật' : 'tắt';
  switch (cmd) {
    case 'set_led': return 'LED đã ' + led(value);
    case 'set_period': return 'Chu kỳ ' + value / 1000 + ' giây';
    case 'set_tds_k': return 'Hệ số TDS ' + number(value, 3);
    case 'get_status': return 'Trạng thái 0x' + (value & 255).toString(16).padStart(2, '0') +
      ' · LED ' + led(value & 256);
  }
}

async function send(cmd, value) {
  if (busy) return;
  busy = true;
  renderControls();
  feedback('Đang chờ Node A xác nhận…');
  try {
    const response = await fetch('/api/command', {
      method: 'POST', headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({cmd, value}), signal: AbortSignal.timeout(10000)
    });
    const ack = await response.json();
    if (!response.ok || ack.result !== 'ok' || ack.value == null) {
      feedback('Lệnh chưa thành công · ' + (ack.result || response.status), 'error');
      return;
    }
    revision++;
    if (current && cmd === 'set_led') current.led = !!ack.value;
    if (current && cmd === 'set_period') current.period_ms = ack.value;
    const latency = ack.latency_ms == null ? '' : ' · ' + ack.latency_ms + ' ms';
    feedback(describe(cmd, ack.value) + latency, 'ok');
  } catch {
    feedback('Không nhận được phản hồi từ Gateway.', 'error');
  } finally {
    busy = false;
    renderControls();
    loadEvents();
  }
}
$('swLed').onclick = $('sceneLed').onclick = () => send('set_led', current.led ? 0 : 1);
$('ask').onclick = () => send('get_status', 0);
$('period').onsubmit = event => {
  event.preventDefault();
  send('set_period', Math.round($('inPer').valueAsNumber * 1000));
};
$('calibration').onsubmit = event => {
  event.preventDefault();
  send('set_tds_k', $('inK').valueAsNumber);
};

const series = {
  tds_ppm: ['TDS', 'ppm', '#117965'],
  water_temperature_c: ['Nhiệt độ nước', '°C', '#087eae'],
  air_temperature_c: ['Nhiệt độ không khí', '°C', '#b95613'],
  air_humidity_pct: ['Độ ẩm không khí', '%', '#7650bd'],
  tds_mv: ['Điện áp TDS', 'mV', '#49647f']
};
for (const [key, [label, unit]] of Object.entries(series)) {
  $('series').add(new Option(label + ' (' + unit + ')', key));
}
let minutes = 60;
let historyRequest = 0;
for (const [length, label] of [[15, '15 phút'], [60, '1 giờ'], [360, '6 giờ'], [1440, '24 giờ'], [10080, '7 ngày']]) {
  const button = document.createElement('button');
  button.textContent = label;
  button.setAttribute('aria-pressed', String(minutes === length));
  button.onclick = () => {
    minutes = length;
    for (const item of $('ranges').children) item.setAttribute('aria-pressed', String(item === button));
    loadHistory();
  };
  $('ranges').append(button);
}
$('series').onchange = loadHistory;
Chart.defaults.color = '#445d73';
Chart.defaults.borderColor = '#dce5e8';
const chart = new Chart($('chart'), {
  type: 'line',
  data: {datasets: [{data: [], borderWidth: 2, fill: true}]},
  options: {
    animation: false, maintainAspectRatio: false, parsing: false,
    interaction: {mode: 'nearest', axis: 'x', intersect: false},
    plugins: {
      legend: {display: false},
      tooltip: {callbacks: {
        title: items => new Date(items[0].parsed.x).toLocaleString('vi-VN'),
        label: item => item.parsed.y + ' ' + item.dataset.unit
      }}
    },
    scales: {
      x: {type: 'linear', bounds: 'data', ticks: {maxTicksLimit: 6, maxRotation: 0, callback: value => {
        const d = new Date(value);
        return minutes > 1440 ? d.toLocaleDateString('vi-VN', {day:'2-digit', month:'2-digit'}) : d.toTimeString().slice(0, 5);
      }}},
      y: {grace: '5%'}
    }
  }
});

async function loadHistory() {
  const request = ++historyRequest;
  const key = $('series').value;
  const [label, unit, color] = series[key];
  try {
    const {points, simulated} = await getJSON(`/api/history?key=${key}&minutes=${minutes}`);
    if (request !== historyRequest) return;
    const ys = points.map(p => p[1]);
    $('empty').textContent = ys.length ? '' : 'Chưa có số đo trong khoảng này.';
    $('stats').replaceChildren();
    if (!ys.length) return;
    Object.assign(chart.data.datasets[0], {
      data: points.map(([x, y]) => ({x, y})), unit,
      borderColor: color, backgroundColor: color + '24', pointRadius: ys.length < 15 ? 3 : 0
    });
    $('chart').setAttribute('aria-label', label + ' trong ' + minutes + ' phút gần nhất');
    chart.update();
    const mean = ys.reduce((sum, y) => sum + y, 0) / ys.length;
    const note = simulated ? ['Có ' + simulated + ' mẫu MÔ PHỎNG, không phải số đo'] : [];
    for (const text of [...note, ys.length + ' điểm', 'Thấp nhất ' + Math.min(...ys),
      'Cao nhất ' + Math.max(...ys), 'Trung bình ' + number(mean, 2) + ' ' + unit]) {
      const item = document.createElement('span');
      item.textContent = text;
      $('stats').append(item);
    }
  } catch {
    if (request !== historyRequest) return;
    $('empty').textContent = 'Không tải được lịch sử.';
    $('stats').replaceChildren();
  }
}

const kinds = {
  command: 'Điều khiển', serial: 'USB Serial', node_a: 'Node A',
  sensor: 'Cảm biến', gateway: 'Gateway', coreiot: 'CoreIOT'
};
async function loadEvents() {
  try {
    const rows = await getJSON('/api/events?limit=60');
    const fragment = document.createDocumentFragment();
    for (const {ts_ms, kind, detail} of rows) {
      const tr = document.createElement('tr');
      const date = new Date(ts_ms);
      tr.insertCell().append(date.toTimeString().slice(0, 8), document.createElement('br'),
        date.toLocaleDateString('vi-VN', {day:'2-digit', month:'2-digit'}));
      const title = document.createElement('b');
      title.textContent = kinds[kind] || kind;
      tr.insertCell().append(title, detail ?? '');
      fragment.append(tr);
    }
    $('events').replaceChildren(fragment);
    if (!rows.length) $('events').insertRow().insertCell().textContent = 'Chưa có sự kiện.';
  } catch {
    $('events').replaceChildren();
    $('events').insertRow().insertCell().textContent = 'Không tải được sự kiện.';
  }
}

function clock() { $('clock').textContent = new Date().toTimeString().slice(0, 8); }
clock();
poll();
loadHistory();
loadEvents();
setInterval(clock, 1000);
setInterval(loadHistory, 15000);
setInterval(loadEvents, 5000);
