"""Sinh coreiot/rulechain_import.json để nhập vào CoreIOT (Rule chains -> Add -> Import).

Viết bằng script thay vì kéo thả tay để logic nằm trong repo, đọc lại và giải thích được.
Luồng (REQ-C2):
  telemetry -> lưu -> đọc ngưỡng (server attribute) -> đánh giá -> Raise/Clear alarm -> RPC setStateLED
"""
import json
from pathlib import Path

ALARM = "Nước ngoài ngưỡng cấu hình"
OUT = Path(__file__).resolve().parent.parent / "coreiot" / "rulechain_import.json"

# Đánh giá MỘT mẫu. Bộ đếm mẫu liên tiếp nằm ở server attribute `over_count` vì script không nhớ được
# gì giữa hai message, và attribute còn giữ được khi CoreIOT khởi động lại.
EVALUATE = """\
var tds = msg['tds_ppm'];
var temp = msg['water_temperature_c'];
var tdsHigh = parseFloat(metadata['ss_tds_high_ppm']);
var tdsRecover = parseFloat(metadata['ss_tds_recover_ppm']);
var tempHigh = parseFloat(metadata['ss_water_temp_high_c']);
var tempRecover = parseFloat(metadata['ss_water_temp_recover_c']);
var hold = parseInt(metadata['ss_hold_samples']);
var prev = metadata['ss_over_count'] == null ? 0 : parseInt(metadata['ss_over_count']);

// Cảm biến lỗi thì trường đó không được gửi lên: không tính là vượt, cũng không đủ căn cứ để báo phục hồi.
var tdsOver = tds != null && tds >= tdsHigh;
var tempOver = temp != null && temp >= tempHigh;
var over = tdsOver || tempOver;
var recovered = tds != null && temp != null && tds <= tdsRecover && temp <= tempRecover;

// Mẫu gửi bù sau khi mất mạng là dữ liệu cũ: chỉ lưu, không được tạo/xóa alarm hay bật LED.
var now = new Date().getTime();
var stale = metadata['ts'] != null && now - parseLong(metadata['ts']) > 60000;

var count = prev;
var decision = 'NONE';
if (!stale) {
  // Chặn trên ở hold để không ghi attribute mãi khi nước vượt ngưỡng lâu.
  count = over ? (prev + 1 > hold ? hold : prev + 1) : 0;
  if (over && count >= hold) {
    decision = 'RAISE';
  } else if (recovered) {
    decision = 'CLEAR';
  }
}

var reason = '';
if (tdsOver) {
  reason = 'TDS ' + tds + ' ppm >= ' + tdsHigh;
}
if (tempOver) {
  reason = reason + (tdsOver ? '; ' : '') + 'Nhiệt độ nước ' + temp + ' °C >= ' + tempHigh;
}
metadata['over_count'] = '' + count;
metadata['decision'] = decision;
metadata['reason'] = reason;
return {msg: msg, metadata: metadata, msgType: msgType};
"""

ROUTE = """\
var next = [];
if (metadata['over_count'] != metadata['ss_over_count']) {
  next.push('Count changed');
}
if (metadata['decision'] == 'RAISE') {
  next.push('Raise');
}
if (metadata['decision'] == 'CLEAR') {
  next.push('Clear');
}
return next;
"""

COUNT_MSG = """\
var m = {over_count: parseInt(metadata['over_count'])};
return {msg: m, metadata: metadata, msgType: 'POST_ATTRIBUTES_REQUEST'};
"""

ALARM_DETAILS = """\
var d = {};
d.reason = metadata['reason'];
d.tds_ppm = msg['tds_ppm'];
d.water_temperature_c = msg['water_temperature_c'];
d.samples_in_a_row = metadata['over_count'];
return d;
"""

CLEAR_DETAILS = """\
var d = {};
d.reason = 'Đã về dưới ngưỡng phục hồi';
d.tds_ppm = msg['tds_ppm'];
d.water_temperature_c = msg['water_temperature_c'];
return d;
"""


def led_msg(on: bool) -> str:
    return (f"var m = {{method: 'setStateLED', params: {'true' if on else 'false'}}};\n"
            "return {msg: m, metadata: metadata, msgType: 'RPC_CALL_FROM_SERVER_TO_DEVICE'};\n")


def script(tbel: str, js_key="jsScript", tbel_key="tbelScript") -> dict:
    return {"scriptLang": "TBEL", js_key: "return msg;", tbel_key: tbel}


P = "org.thingsboard.rule.engine."
EVERY = {"type": "ON_EVERY_MESSAGE"}
LOG = "return 'msg=' + JSON.stringify(msg) + ' metadata=' + JSON.stringify(metadata);"
nodes, index = [], {}


def node(key, type_, name, x, y, conf, ver=0, desc=""):
    index[key] = len(nodes)
    nodes.append({"type": P + type_, "name": name, "debugSettings": None, "singletonMode": False,
                  "queueName": None, "configurationVersion": ver, "configuration": conf,
                  "additionalInfo": {"description": desc, "layoutX": x, "layoutY": y}})


node("switch", "filter.TbMsgTypeSwitchNode", "Message Type Switch", 260, 250, {"version": 0})
node("ts", "telemetry.TbMsgTimeseriesNode", "Save Timeseries", 660, 130,
     {"defaultTTL": 0, "useServerTs": False, "processingSettings": EVERY}, 1)
node("attr", "telemetry.TbMsgAttributesNode", "Save Client Attributes", 660, 250,
     {"processingSettings": EVERY, "scope": "CLIENT_SCOPE", "notifyDevice": False,
      "sendAttributesUpdatedNotification": False, "updateAttributesOnlyOnValueChange": True}, 3)
node("rpc_dash", "rpc.TbSendRPCRequestNode", "RPC từ dashboard", 660, 370, {"timeoutInSeconds": 60},
     desc="Chuyển lệnh của switch/nút trên dashboard xuống Gateway")
node("thr", "metadata.TbGetAttributesNode", "Đọc ngưỡng", 940, 130,
     {"tellFailureIfAbsent": False, "fetchTo": "METADATA", "clientAttributeNames": [], "sharedAttributeNames": [],
      "serverAttributeNames": ["tds_high_ppm", "tds_recover_ppm", "water_temp_high_c", "water_temp_recover_c",
                               "hold_samples", "over_count"],
      "latestTsKeyNames": [], "getLatestValueWithTs": False}, 1,
     "Ngưỡng là server attribute của tank-monitor, sửa được ngay trên dashboard")
node("eval", "transform.TbTransformMsgNode", "Đánh giá mẫu", 1220, 130, script(EVALUATE),
     desc="over / recovered / giữa hai ngưỡng (trễ), đếm số mẫu vượt liên tiếp")
node("route", "filter.TbJsSwitchNode", "Raise / Clear?", 1500, 130, script(ROUTE))
node("count", "transform.TbTransformMsgNode", "over_count -> attribute", 1840, 30, script(COUNT_MSG))
node("save_count", "telemetry.TbMsgAttributesNode", "Lưu over_count", 2120, 30,
     {"processingSettings": EVERY, "scope": "SERVER_SCOPE", "notifyDevice": False,
      "sendAttributesUpdatedNotification": False, "updateAttributesOnlyOnValueChange": True}, 3)
alarm_common = {"propagate": False, "propagateToOwner": False, "propagateToTenant": False}
node("create", "action.TbCreateAlarmNode", "Tạo alarm", 1840, 130,
     {"alarmType": ALARM, **script(ALARM_DETAILS, "alarmDetailsBuildJs", "alarmDetailsBuildTbel"),
      "severity": "MAJOR", **alarm_common, "useMessageAlarmData": False, "overwriteAlarmDetails": False,
      "dynamicSeverity": False, "relationTypes": []},
     desc="Alarm đang active thì ra nhánh Updated, không ra Created, nên LED và thông báo không lặp")
node("clear", "action.TbClearAlarmNode", "Xóa alarm", 1840, 230,
     {"alarmType": ALARM, **script(CLEAR_DETAILS, "alarmDetailsBuildJs", "alarmDetailsBuildTbel")},
     desc="Không có alarm active thì ra nhánh False, không làm gì")
node("led_on", "transform.TbTransformMsgNode", "LED ON", 2120, 130, script(led_msg(True)))
node("led_off", "transform.TbTransformMsgNode", "LED OFF", 2120, 230, script(led_msg(False)))
node("rpc_alarm", "rpc.TbSendRPCRequestNode", "RPC setStateLED", 2400, 180, {"timeoutInSeconds": 10},
     desc="Hành động tự động của alarm: CoreIOT -> Gateway -> Node B -> Node A")
node("log", "action.TbLogNode", "Log lỗi", 1840, 400, script(LOG))

links = [
    ("switch", "ts", "Post telemetry"), ("switch", "attr", "Post attributes"),
    ("switch", "rpc_dash", "RPC Request to Device"),
    ("ts", "thr", "Success"), ("thr", "eval", "Success"), ("eval", "route", "Success"),
    ("route", "count", "Count changed"), ("count", "save_count", "Success"),
    ("route", "create", "Raise"), ("route", "clear", "Clear"),
    ("create", "led_on", "Created"), ("clear", "led_off", "Cleared"),
    ("led_on", "rpc_alarm", "Success"), ("led_off", "rpc_alarm", "Success"),
    ("thr", "log", "Failure"), ("eval", "log", "Failure"), ("route", "log", "Failure"),
    ("create", "log", "Failure"), ("clear", "log", "Failure"), ("rpc_alarm", "log", "Failure"),
]
chain = {
    "ruleChain": {"additionalInfo": {"description": "Giám sát nước: ngưỡng có trễ, đếm mẫu liên tiếp, alarm và LED"},
                  "name": "Tank Monitor Rule Chain", "type": "CORE", "firstRuleNodeId": None, "root": False,
                  "debugMode": False, "configuration": None},
    "metadata": {"firstNodeIndex": 0, "nodes": nodes,
                 "connections": [{"fromIndex": index[a], "toIndex": index[b], "type": t} for a, b, t in links],
                 "ruleChainConnections": None},
}
OUT.parent.mkdir(exist_ok=True)
OUT.write_text(json.dumps(chain, ensure_ascii=False, indent=2), encoding="utf8")
print(OUT, len(nodes), "nodes", len(links), "links")
