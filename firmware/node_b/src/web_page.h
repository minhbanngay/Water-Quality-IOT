// Trang web Node B, nhúng trong flash (không cần SPIFFS, OTA không làm mất trang).
// Không tải thư viện ngoài: điện thoại chỉ cần cùng mạng LAN là xem được (REQ-B3).
// Bể nước là hình minh họa bằng CSS: KHÔNG có cảm biến mực nước, nên mực nước cố định;
// màu nước đổi theo TDS, nhiệt kế theo nhiệt độ nước.
#pragma once
#include <pgmspace.h>

static const char WEB_PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="vi"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Tank Bridge</title>
<style>
:root{--bg:#0b1220;--card:#131c2e;--line:#22304a;--txt:#e6edf7;--mut:#8a9bb5;--ok:#22c55e;--bad:#ef4444;--warn:#f59e0b;--acc:#38bdf8;--w1:#0e7490;--w2:#22d3ee}
*{box-sizing:border-box}body{margin:0;font-family:system-ui,Segoe UI,Roboto,sans-serif;background:radial-gradient(ellipse at top,#13203a,var(--bg) 60%);color:var(--txt);min-height:100vh}
header{display:flex;flex-wrap:wrap;gap:10px;align-items:center;justify-content:space-between;padding:16px 20px;border-bottom:1px solid var(--line)}
h1{font-size:18px;margin:0;letter-spacing:.3px}h1 small{color:var(--mut);font-weight:400;margin-left:6px}
.pills{display:flex;gap:8px;flex-wrap:wrap}.pill{padding:4px 10px;border-radius:999px;font-size:12px;border:1px solid var(--line);color:var(--mut)}
.pill.on{color:#bbf7d0;border-color:#166534;background:#052e16}.pill.off{color:#fecaca;border-color:#7f1d1d;background:#2a0a0a}
main{max-width:1050px;margin:auto;padding:18px;display:grid;gap:16px;grid-template-columns:300px 1fr}
@media(max-width:760px){main{grid-template-columns:minmax(0,1fr);padding:12px}}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:16px}
.card h2{font-size:13px;text-transform:uppercase;letter-spacing:1px;color:var(--mut);margin:0 0 12px}
/* --- bể nước giả 3D --- */
.scene{display:flex;justify-content:center;align-items:flex-end;gap:18px;height:270px}
.tank{position:relative;width:170px;height:240px}
.tank .body{position:absolute;top:18px;bottom:0;left:0;right:0;border:2px solid #5b7aa6;border-top:none;border-radius:0 0 85px 85px/0 0 22px 22px;overflow:hidden;
 background:linear-gradient(90deg,rgba(255,255,255,.05),rgba(255,255,255,.16) 25%,rgba(255,255,255,.03) 60%,rgba(255,255,255,.1))}
.tank .rim{position:absolute;top:0;left:0;width:100%;height:36px;border:2px solid #7c9cc9;border-radius:50%;background:rgba(255,255,255,.04);z-index:3}
.water{position:absolute;left:0;right:0;bottom:0;height:68%;background:linear-gradient(90deg,var(--w1),var(--w2) 35%,var(--w1));transition:background 1.2s}
.water::before{content:"";position:absolute;top:-16px;left:-2px;right:-2px;height:32px;border-radius:50%;background:var(--w2);opacity:.85;animation:wave 3s ease-in-out infinite}
@keyframes wave{50%{transform:scaleY(.8) translateY(2px)}}
.bub{position:absolute;bottom:6px;width:7px;height:7px;border-radius:50%;background:rgba(255,255,255,.55);animation:rise 4s linear infinite}
@keyframes rise{to{transform:translateY(-140px);opacity:0}}
.probe{position:absolute;top:8px;width:6px;height:170px;border-radius:3px;background:#94a3b8;z-index:4}
.probe::after{content:attr(data-l);position:absolute;top:-18px;left:-8px;font-size:10px;color:var(--mut)}
.thermo{position:relative;width:26px;height:220px}
.thermo .tube{position:absolute;left:8px;top:0;width:10px;height:190px;border-radius:6px;background:#1e293b;border:1px solid #334155;overflow:hidden}
.thermo .lvl{position:absolute;bottom:0;width:100%;background:linear-gradient(#fb923c,#ef4444);transition:height 1s}
.thermo .ball{position:absolute;left:1px;bottom:0;width:24px;height:24px;border-radius:50%;background:#ef4444;border:1px solid #7f1d1d}
.note{font-size:11px;color:var(--mut);text-align:center;margin-top:8px}
/* --- thẻ số đo --- */
.grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:10px}
.m{background:#0f1726;border:1px solid var(--line);border-radius:12px;padding:14px}
.m .k{font-size:12px;color:var(--mut)}.m .v{font-size:26px;font-weight:650;margin-top:4px}.m .u{font-size:14px;color:var(--mut);margin-left:4px}
.m .s{font-size:11px;color:var(--mut);margin-top:4px}
.stale .v{color:var(--mut)}
.row{display:flex;gap:10px;align-items:center;flex-wrap:wrap;margin-bottom:12px}
button{background:#1d4ed8;color:#fff;border:0;border-radius:9px;padding:9px 14px;font-size:14px;cursor:pointer}
button:disabled{opacity:.5;cursor:wait}button.ghost{background:#1e293b}
input{background:#0f1726;color:var(--txt);border:1px solid var(--line);border-radius:9px;padding:8px 10px;width:110px;font-size:14px}
.led{width:22px;height:22px;border-radius:50%;background:#334155;border:1px solid #475569;transition:.3s}
.led.on{background:#4ade80;box-shadow:0 0 14px 4px rgba(74,222,128,.6)}
table{width:100%;border-collapse:collapse;font-size:13px}td,th{padding:6px 4px;border-bottom:1px solid var(--line);text-align:left}th{color:var(--mut);font-weight:500}
.ok{color:var(--ok)}.bad{color:var(--bad)}.wait{color:var(--warn)}
.diag{font-size:12px;color:var(--mut);display:flex;flex-wrap:wrap;gap:6px 16px}.diag b{color:var(--txt);font-weight:500}
.full{grid-column:1/-1}
</style></head><body>
<header><h1>Tank Bridge <small>Node B · web local</small></h1>
<div class="pills"><span id="pA" class="pill">Node A</span><span id="pW" class="pill">Wi-Fi</span><span id="pM" class="pill">MQTT</span><span id="pH" class="pill">Trang</span></div></header>
<main>
<section class="card"><h2>Bể chứa</h2>
 <div class="scene">
  <div class="tank"><div class="rim"></div><div class="body"><div class="water" id="water">
   <span class="bub" style="left:30%"></span><span class="bub" style="left:55%;animation-delay:1.3s"></span><span class="bub" style="left:72%;animation-delay:2.6s"></span></div></div>
   <div class="probe" style="left:48px" data-l="TDS"></div><div class="probe" style="left:112px;background:#cbd5e1" data-l="DS18B20"></div></div>
  <div class="thermo"><div class="tube"><div class="lvl" id="tlvl" style="height:0"></div></div><div class="ball"></div></div>
 </div>
 <div class="note" id="wnote">Hình minh họa — không đo mực nước</div>
</section>
<section class="card"><h2>Số đo · cập nhật mỗi 2 s</h2>
 <div class="grid" id="grid">
  <div class="m"><div class="k">Nhiệt độ nước</div><div class="v"><span id="wt">—</span><span class="u">°C</span></div><div class="s" id="wts">DS18B20</div></div>
  <div class="m"><div class="k">TDS</div><div class="v"><span id="tds">—</span><span class="u">ppm</span></div><div class="s" id="tdss">—</div></div>
  <div class="m"><div class="k">Nhiệt độ không khí</div><div class="v"><span id="at">—</span><span class="u">°C</span></div><div class="s" id="src">—</div></div>
  <div class="m"><div class="k">Độ ẩm không khí</div><div class="v"><span id="rh">—</span><span class="u">%</span></div><div class="s" id="age">—</div></div>
 </div>
</section>
<section class="card"><h2>Điều khiển · kết quả theo ACK</h2>
 <div class="row"><div class="led" id="led"></div><span id="ledt">LED: —</span><button id="bLed">Bật/Tắt LED</button></div>
 <div class="row"><span>Chu kỳ đo</span><input id="per" type="number" min="2" max="60" step="1"><span>s</span><button id="bPer">Đặt</button><span class="s" id="perNow"></span></div>
 <div class="row"><span>Hệ số TDS k</span><input id="k" type="number" step="0.01" min="0.1" max="5" placeholder="1.00"><button class="ghost" id="bK">Đặt</button><button class="ghost" id="bSt">Hỏi trạng thái</button></div>
</section>
<section class="card"><h2>Lệnh gần đây</h2><table><thead><tr><th>Lệnh</th><th>cmd_id</th><th>Kết quả</th><th>ms</th></tr></thead><tbody id="log"></tbody></table></section>
<section class="card full"><h2>Chẩn đoán</h2><div class="diag" id="diag">—</div><div class="diag" id="flags" style="margin-top:8px"></div></section>
</main>
<script>
const $=i=>document.getElementById(i), sleep=ms=>new Promise(r=>setTimeout(r,ms));
const BITS={0:'DS18B20 lỗi',1:'TDS lỗi',3:'TDS chưa bù nhiệt',4:'DHT20 lỗi',6:'Nhiệt độ nước là MÔ PHỎNG (DS18B20 hỏng)'}; // bit 2, 5 (SHT40 cũ) bỏ trống
let busy=false, cur={};
const f=(v,n)=>v==null?'—':Number(v).toFixed(n);
function pill(id,on,txt){const e=$(id);e.className='pill '+(on?'on':'off');e.textContent=txt+(on?' ✓':' ✗')}
function setLed(v){$('led').className='led'+(v?' on':'');$('ledt').textContent='LED: '+(v?'bật':'tắt')}
function waterColor(ppm){ // TDS cao -> nước ngả vàng đục
 const t=ppm==null?0:Math.min(ppm/800,1), mix=(a,b)=>a.map((x,i)=>Math.round(x+(b[i]-x)*t));
 const c1=mix([14,116,144],[133,100,20]), c2=mix([34,211,238],[214,180,70]);
 $('water').style.setProperty('--w1','rgb('+c1+')');$('water').style.setProperty('--w2','rgb('+c2+')')}
function render(d){
 cur=d;pill('pA',d.node_a_online,'Node A');pill('pW',d.wifi,'Wi-Fi');pill('pM',d.mqtt,'MQTT');
 $('diag').innerHTML=`<span>fw <b>${d.fw}</b></span><span>OTA <b>${d.ota_state}${d.ota_state=='DOWNLOADING'?' '+d.ota_pct+'%':''}</b></span><span>kênh <b>${d.ch}</b></span><span>RSSI <b>${d.wifi?d.rssi+' dBm':'—'}</b></span><span>gói nhận <b>${d.rx_ok}</b></span><span>gói mất (seq) <b>${d.seq_gaps}</b></span>`+
  (d.has_data?`<span>seq <b>${d.seq}</b></span><span>Node A chạy <b>${Math.round(d.up/1000)} s</b></span><span>status <b>0x${d.status.toString(16).padStart(2,'0')}</b></span><span>tds_mv <b>${d.tds_mv}</b></span>`:'');
 if(!d.has_data){$('age').textContent='chưa nhận gói nào';return}
 $('grid').classList.toggle('stale',!d.node_a_online);
 $('wt').textContent=f(d.water_temperature_c,2);$('tds').textContent=f(d.tds_ppm,0);
 $('wts').innerHTML=d.status&64?'<b class="bad">MÔ PHỎNG</b> · DS18B20 hỏng':'DS18B20';
 $('at').textContent=f(d.air_temperature_c,1);$('rh').textContent=f(d.air_humidity_pct,1);
 $('src').textContent=d.air_temperature_c==null?'DHT20 lỗi':'DHT20';
 $('tdss').textContent=d.tds_ppm==null?'lỗi cảm biến':(d.tds_ppm<300?'nước sạch':d.tds_ppm<600?'chấp nhận được':'cao');
 $('age').textContent='dữ liệu cách đây '+(d.age/1000).toFixed(1)+' s';
 $('perNow').textContent='hiện tại '+(d.period_ms/1000)+' s';
 if(document.activeElement!==$('per')&&!$('per').value)$('per').placeholder=d.period_ms/1000;
 setLed(d.led);waterColor(d.tds_ppm);
 const wt=d.water_temperature_c;$('tlvl').style.height=(wt==null?0:Math.max(0,Math.min(100,wt/50*100)))+'%';
 $('flags').innerHTML=Object.entries(BITS).filter(([i])=>d.status&(1<<i)).map(([,s])=>`<span class="wait">⚠ ${s}</span>`).join('')||'<span class="ok">Cảm biến bình thường</span>'}
async function poll(){try{const r=await fetch('/api/data',{cache:'no-store'});render(await r.json());pill('pH',1,'Kết nối')}catch(e){pill('pH',0,'Kết nối')}}
async function send(cmd,value,label){
 if(busy)return;busy=true;document.querySelectorAll('button').forEach(b=>b.disabled=true);
 const tr=document.createElement('tr');tr.innerHTML=`<td>${label}</td><td>…</td><td class="wait">đang gửi</td><td></td>`;$('log').prepend(tr);
 while($('log').children.length>8)$('log').lastChild.remove();
 const t0=performance.now();let a={result:'timeout'};
 try{const r=await fetch('/api/cmd',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({cmd,value})});
  const j=await r.json();
  if(!r.ok)a={result:j.error||'http_'+r.status};
  else{tr.children[1].textContent=j.cmd_id;tr.children[2].textContent='chờ ACK';
   for(let i=0;i<20;i++){const x=await (await fetch('/api/ack?id='+j.cmd_id,{cache:'no-store'})).json();if(x.done){a=x;break}await sleep(150)}}
 }catch(e){a={result:'lỗi mạng'}}
 const ms=Math.round(performance.now()-t0),ok=a.result==='ok';
 tr.children[2].className=ok?'ok':'bad';tr.children[2].textContent=ok?('ok → '+fmtVal(cmd,a.value)):a.result;tr.children[3].textContent=ms;
 if(ok&&cmd==='set_led')setLed(a.value); // chỉ đổi giao diện khi Node A xác nhận
 busy=false;document.querySelectorAll('button').forEach(b=>b.disabled=false)}
function fmtVal(cmd,v){if(cmd==='set_period')return v/1000+' s';if(cmd==='set_led')return v?'bật':'tắt';if(cmd==='set_tds_k')return Number(v).toFixed(3);
 if(cmd==='get_status')return 'status 0x'+(v&255).toString(16)+', LED '+((v>>8)&1);return v}
$('bLed').onclick=()=>send('set_led',cur.led?0:1,cur.led?'Tắt LED':'Bật LED');
$('bPer').onclick=()=>{const s=parseFloat($('per').value);if(!(s>=2&&s<=60)){alert('Chu kỳ 2–60 s');return}send('set_period',Math.round(s*1000),'Chu kỳ '+s+' s');$('per').value=''};
$('bK').onclick=()=>{const k=parseFloat($('k').value);if(!(k>0)){alert('Nhập hệ số k > 0');return}send('set_tds_k',k,'k = '+k)};
$('bSt').onclick=()=>send('get_status',0,'Hỏi trạng thái');
poll();setInterval(poll,2000);
</script></body></html>)HTML";
