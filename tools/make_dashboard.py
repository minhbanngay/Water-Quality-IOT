"""Sinh coreiot/dashboard_import.json từ dashboard mẫu "Smart aquarium" của CoreIOT (REQ-C1).

Mẫu gốc: coreiot/template_smart_aquarium.json (Solution templates -> Smart aquarium -> Export).
Giữ bố cục và kiểu widget của mẫu; tùy biến: hình bể chứa, 4 số đo, switch LED, nút chu kỳ (RPC),
thẻ trạng thái, ô chỉnh ngưỡng, 4 biểu đồ có đường ngưỡng.
"""
import base64
import copy
import json
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent / "coreiot"
DEVICE_ID = "7ab728a0-f2f1-11f1-8f3c-9d5fb269b645"  # tank-monitor (id, không phải token)
ALIAS = "d2c0a5c4-1f0e-4c3b-9a61-7a6e6b0f0001"
ALIAS_NAME = "tank-monitor"

tpl = json.loads((ROOT / "template_smart_aquarium.json").read_text(encoding="utf8"))
src = tpl["configuration"]["widgets"]


def by_fqn(fqn, title=None):
    for w in src.values():
        if w["typeFullFqn"] == fqn and (title is None or w["config"]["title"] == title):
            return copy.deepcopy(w)
    raise KeyError(fqn)


def key(name, label, type_="timeseries", color="#2196f3", units=None, decimals=None, **extra):
    return {"name": name, "type": type_, "label": label, "color": color, "settings": {},
            "aggregationType": None, "units": units, "decimals": decimals, **extra}


def source(*keys):
    return [{"type": "entity", "entityAliasId": ALIAS, "dataKeys": list(keys)}]


TEMP = dict(name="water_temperature_c", label="Nhiệt độ nước", units="°C", decimals=1, icon="thermostat", color="#ef6c00")
TDS = dict(name="tds_ppm", label="TDS", units="ppm", decimals=0, icon="opacity", color="#00897b")
AIR = dict(name="air_temperature_c", label="Nhiệt độ không khí", units="°C", decimals=1, icon="device_thermostat", color="#5e35b1")
HUM = dict(name="air_humidity_pct", label="Độ ẩm không khí", units="%", decimals=1, icon="water_drop", color="#0288d1")
METRICS = [TEMP, TDS, AIR, HUM]

# 24 × 9 gần với tỷ lệ PNG 2073 × 759, hạn chế dải mờ của chế độ contain.
PICTURE_ROWS = 9
PICTURE = (ROOT / "tank-monitor-desk.png").read_bytes()

widgets, layout = {}, {}


def add(w, row, col, sx, sy):
    wid = str(uuid.uuid5(uuid.UUID(ALIAS), f"{row}-{col}"))  # id cố định để file sinh lại không đổi
    # Giữ ID theo lưới cũ, chỉ dịch vị trí các widget nằm dưới ảnh 7 hàng ban đầu.
    if row >= 7:
        row += PICTURE_ROWS - 7
    w.update(id=wid, row=row, col=col, sizeX=sx, sizeY=sy)
    widgets[wid] = w
    layout[wid] = {"sizeX": sx, "sizeY": sy, "row": row, "col": col}


# --- Hình bể chứa với 4 số đo đặt đúng vị trí cảm biến ---
w = by_fqn("system.coreiot_smart_home.picture_card")
w["config"]["datasources"] = source(*[key(m["name"], m["name"]) for m in METRICS])
pos = {"water_temperature_c": (22, 53), "tds_ppm": (51, 53), "air_temperature_c": (62, 93), "air_humidity_pct": (76, 93)}
w["config"]["settings"].update(
    image="data:image/png;base64," + base64.b64encode(PICTURE).decode(), fit="contain",
    title="Bể chứa nước", subtitle="DS18B20 · TDS · DHT20 → YoloUNO → ESP-NOW → Gateway → CoreIOT",
    # không đặt warnAbove: ngưỡng thật nằm ở server attribute, đặt thêm ở đây sẽ có hai nơi lệch nhau
    badges=[{"entity": "", "key": m["name"], "label": m["label"], "unit": m["units"], "decimals": m["decimals"],
             "icon": m["icon"], "x": pos[m["name"]][0], "y": pos[m["name"]][1],
             "warnBelow": None, "warnAbove": None, "color": m["color"]} for m in METRICS])
add(w, 0, 0, 24, PICTURE_ROWS)

# --- 4 thẻ số đo ---
for i, m in enumerate(METRICS):
    w = by_fqn("system.cards.value_card", "Water temperature")
    c = w["config"]
    c["datasources"] = source(key(m["name"], m["label"], color=m["color"], units=m["units"], decimals=m["decimals"]))
    c.update(title=m["label"], units=m["units"], decimals=m["decimals"])
    c["settings"].update(icon=m["icon"], iconColor={"type": "constant", "color": m["color"]})
    add(w, 7, 6 * i, 6, 3)

# --- Switch LED: gửi RPC, nhưng trạng thái đọc từ attribute led_state để tự đổi khi RuleChain bật LED ---
switch = json.loads((ROOT / "parts" / "led_switch.json").read_text(encoding="utf8"))
s = switch["config"]["settings"]
s["initialState"].update(action="GET_ATTRIBUTE", getAttribute={"scope": "CLIENT_SCOPE", "key": "led_state"},
                         dataToValue={"type": "FUNCTION", "compareToValue": True,
                                      "dataToValueFunction": "return data === true || data === 'true';"})
s.update(label="LED YoloUNO", showIcon=True)
switch["config"].update(targetDevice={"type": "entity", "entityAliasId": ALIAS}, title="LED YoloUNO", borderRadius="16px")
add(switch, 10, 6, 10, 2)

# --- Thẻ trạng thái ---
STATUS_FN = """\
var d = data[0] || {};
var yes = function(v) { return v === true || v === 'true'; };
var line = function(ok, name, text) {
  return '<div class="row"><span class="dot ' + (ok ? 'ok' : 'bad') + '"></span><span>' + name +
         '</span><b>' + text + '</b></div>';
};
var gw = yes(d.active), node = gw && yes(d.node_a_online), st = Number(d.sensor_status || 0), errs = [];
if (st & 65) errs.push('DS18B20');  // 64: nhiệt độ nước là giá trị mô phỏng
if (st & 2) errs.push('TDS');
if (st & 8) errs.push('TDS chưa bù nhiệt');
if (st & 16) errs.push('DHT20');
return line(gw, 'Gateway', gw ? 'Đang kết nối' : 'Mất kết nối') +
       line(node, 'Node A', node ? 'Đang gửi dữ liệu' : 'Mất kết nối') +
       line(node && !errs.length, 'Cảm biến', !node ? 'Không có dữ liệu' : errs.length ? 'Lỗi: ' + errs.join(', ') : 'Bình thường') +
       (node && (st & 64) ? line(false, 'Nhiệt độ nước', 'MÔ PHỎNG') : '') +
       line(node, 'Chu kỳ đo', d.sample_period_ms ? Number(d.sample_period_ms) / 1000 + ' giây' : '—');
"""
STATUS_CSS = """\
.row { display: flex; align-items: center; gap: 10px; padding: 9px 2px; font-size: 14px; border-bottom: 1px solid #eceff1; }
.row:last-child { border-bottom: 0; }
.row b { margin-left: auto; font-weight: 500; text-align: right; }
.dot { width: 10px; height: 10px; border-radius: 50%; flex: none; }
.ok { background: #2e7d32; } .bad { background: #c62828; }
"""
add({"typeFullFqn": "system.cards.markdown_card", "type": "latest", "config": {
    "datasources": source(key("active", "active", "attribute"), key("node_a_online", "node_a_online", "attribute"),
                          key("sample_period_ms", "sample_period_ms", "attribute"), key("sensor_status", "sensor_status")),
    "showTitle": True, "title": "Trạng thái", "backgroundColor": "#fff", "color": "rgba(0, 0, 0, 0.87)",
    "padding": "4px 14px", "settings": {"useMarkdownTextFunction": True, "markdownTextFunction": STATUS_FN,
                                        "applyDefaultMarkdownStyle": False, "markdownCss": STATUS_CSS},
    "dropShadow": True, "enableFullscreen": False, "borderRadius": "16px",
    "titleStyle": {"fontSize": "16px", "fontWeight": 500}, "pageSize": 1024}}, 10, 0, 6, 5)

# --- Chu kỳ đo: widget "scenes" của mẫu, đổi sang gửi RPC setSamplePeriod (Node A chấp nhận 2000..60000 ms) ---
w = by_fqn("system.coreiot_smart_home.scenes")
w["config"]["datasources"] = source(key("sample_period_ms", "sample_period_ms", "attribute"))
w["config"].update(title="Chu kỳ đo")
w["config"]["settings"].update(
    title="Chu kỳ đo", accent="#0288d1", activeKey="sample_period_ms", via="rpc", method="setSamplePeriod",
    key="sample_period_ms",
    scenes=[{"name": f"{sec} giây", "icon": icon, "value": str(sec * 1000), "color": col} for sec, icon, col in
            [(2, "speed", "#e53935"), (5, "timer", "#fb8c00"), (10, "schedule", "#0288d1"), (30, "hourglass_bottom", "#5e35b1")]])
add(w, 12, 6, 10, 3)


# --- Ngưỡng: server attribute mà RuleChain đọc ---
def threshold(name, label, lo, hi, kind="double", step=1):
    return key(name, label, "attribute", settings={
        "dataKeyType": "server", "dataKeyValueType": kind, "required": True, "isEditable": "editable",
        "step": step, "minValue": lo, "maxValue": hi, "dataKeyHidden": False,
        "requiredErrorMessage": "Không được để trống",
        "minValueErrorMessage": f"Tối thiểu {lo}", "maxValueErrorMessage": f"Tối đa {hi}"})


add({"typeFullFqn": "system.input_widgets.update_multiple_attributes", "type": "latest", "config": {
    "datasources": source(threshold("tds_high_ppm", "TDS cao (ppm)", 0, 2000), threshold("tds_recover_ppm", "TDS phục hồi (ppm)", 0, 2000),
                          threshold("hold_samples", "Số mẫu liên tiếp", 1, 20, "integer"),
                          threshold("water_temp_high_c", "Nhiệt độ nước cao (°C)", 0, 100, step=0.5),
                          threshold("water_temp_recover_c", "Nhiệt độ phục hồi (°C)", 0, 100, step=0.5)),
    "showTitle": True, "title": "Ngưỡng cảnh báo", "backgroundColor": "#fff", "color": "rgba(0, 0, 0, 0.87)",
    "padding": "4px 10px", "settings": {"widgetTitle": "", "showActionButtons": True, "updateAllValues": False,
                                        "saveButtonLabel": "Lưu", "resetButtonLabel": "Hoàn tác", "showResultMessage": True,
                                        "showGroupTitle": False, "groupTitle": "", "fieldsAlignment": "row",
                                        "fieldsInRow": 5, "rowGap": 5, "columnGap": 10},
    "dropShadow": True, "enableFullscreen": False, "borderRadius": "16px",
    "titleStyle": {"fontSize": "16px", "fontWeight": 500}, "pageSize": 1024}}, 15, 0, 16, 5)

# --- Bảng alarm ---
w = by_fqn("system.alarm_widgets.alarms_table")
w["config"]["alarmSource"]["entityAliasId"] = ALIAS
keep = {"createdTime": "Thời điểm", "type": "Loại", "severity": "Mức", "status": "Trạng thái"}
w["config"]["alarmSource"]["dataKeys"] = [dict(k, label=keep[k["name"]]) for k in w["config"]["alarmSource"]["dataKeys"] if k["name"] in keep]
w["config"]["title"] = w["config"]["settings"]["alarmsTitle"] = "Cảnh báo"
add(w, 10, 16, 8, 10)


# --- 4 biểu đồ; đường ngưỡng đọc từ chính server attribute nên đổi ngưỡng thì đường cũng đổi ---
def line(attr, label, color):
    return {"type": "entity", "entityAlias": ALIAS_NAME, "entityKey": attr, "entityKeyType": "attribute", "yAxisId": "default",
            "lineColor": color, "lineType": "dashed", "lineWidth": 1, "showLabel": True, "labelPosition": "insideEndTop",
            "startSymbol": "none", "endSymbol": "none", "labelColor": color}


limits = {"water_temperature_c": ("water_temp_high_c", "water_temp_recover_c"), "tds_ppm": ("tds_high_ppm", "tds_recover_ppm")}
for i, m in enumerate(METRICS):
    w = by_fqn("system.time_series_chart", "Water temperature (°C)")
    c = w["config"]
    c["datasources"] = source(key(m["name"], m["label"], color=m["color"], units=m["units"], decimals=m["decimals"]))
    c.update(title=f"{m['label']} ({m['units']})", units=m["units"], titleIcon=m["icon"])
    if m["name"] in limits:
        hi, lo = limits[m["name"]]
        c["settings"]["thresholds"] = [line(hi, "cao", "#c62828"), line(lo, "phục hồi", "#2e7d32")]
    add(w, 20 + 6 * (i // 2), 12 * (i % 2), 12, 6)

out = copy.deepcopy(tpl)
out.update(title="Tank Monitor", name="Tank Monitor")
conf = out["configuration"]
conf["description"] = "Giám sát nước bể chứa. Tùy biến từ template Smart aquarium của CoreIOT."
conf["widgets"] = widgets
conf["entityAliases"] = {ALIAS: {"id": ALIAS, "alias": ALIAS_NAME, "filter": {
    "type": "singleEntity", "singleEntity": {"entityType": "DEVICE", "id": DEVICE_ID}, "resolveMultiple": False}}}
conf["timewindow"] = {"selectedTab": 0, "realtime": {"realtimeType": 0, "interval": 10000, "timewindowMs": 1800000},
                      "aggregation": {"type": "AVG", "limit": 25000}}
state = conf["states"]["default"]
state["name"] = "Tank Monitor"
state["layouts"]["main"]["widgets"] = layout
p = ROOT / "dashboard_import.json"
p.write_text(json.dumps(out, ensure_ascii=False, indent=2), encoding="utf8")
print(p, len(widgets), "widgets")
