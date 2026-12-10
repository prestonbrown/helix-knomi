// SPDX-License-Identifier: GPL-3.0-or-later
#include "json_guard.h"
#include "web_settings.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "boot_guard.h"
#include "discovery.h"
#include "cJSON.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "net.h"
#include "settings.h"
#include "settings_store.h"
#include "setup_qr.h"
#include "updater.h"

namespace knomi::hw {

namespace {

constexpr const char* kTag = "web";
constexpr size_t kMaxBody = 1024;
constexpr uint16_t kMaxScanResults = 20;

struct JsonDeleter {
    void operator()(cJSON* j) const { cJSON_Delete(j); }
};
using Json = std::unique_ptr<cJSON, JsonDeleter>;

// ---- pages ----

const char kHead[] = R"HTML(<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>helix-knomi</title><style>
:root{--bg:#19191c;--card:#202023;--line:#36363c;--field:#27272b;--fg:#e8e8ec;--muted:#a3a3ab;
--accent:#3a7cc8;--accent-ink:#ffffff;--err:#d94848;--top:#1d1d20;--alt:#353539;--sel:#1e2c3d;--r:14px}
*{box-sizing:border-box}html{-webkit-text-size-adjust:100%}
body{margin:0;background:var(--bg);color:var(--fg);font:16px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
a{color:var(--accent)}
.top{border-bottom:1px solid var(--line);background:var(--top)}
.top .in{max-width:1040px;margin:0 auto;padding:12px max(16px,env(safe-area-inset-left));display:flex;align-items:center;gap:12px;flex-wrap:wrap}
.brand{display:flex;align-items:center;gap:10px;font-weight:650;font-size:1.05em;margin-right:auto}
.brand small{display:block;font-weight:400;color:var(--muted);font-size:.78em}
.tabs{display:flex;gap:4px}.tabs a{color:var(--muted);text-decoration:none;padding:7px 12px;border-radius:999px;font-size:.92em}
.tabs a.on{background:var(--field);color:var(--fg)}.tabs a:hover{color:var(--fg)}
.wrap{max-width:1040px;margin:0 auto;padding:18px max(16px,env(safe-area-inset-left)) 96px}
.wrap.narrow{max-width:560px}
.grid{display:grid;gap:16px;grid-template-columns:1fr}
@media(min-width:780px){.grid{grid-template-columns:1fr 1fr}.span{grid-column:1/-1}}
.card{background:var(--card);border:1px solid var(--line);border-radius:var(--r);padding:18px 18px 20px}
.card h2{margin:0 0 4px;font-size:.78em;letter-spacing:.09em;text-transform:uppercase;color:var(--muted);font-weight:600}
.card .lead{margin:0 0 12px;color:var(--muted);font-size:.92em}
h1{font-size:1.4em;margin:6px 0 16px}
label{display:block;margin:14px 0 6px;font-size:.9em;color:var(--muted)}
input,select,button{font:inherit;font-size:16px;width:100%;min-height:44px;padding:10px 12px;border-radius:10px;
border:1px solid var(--line);background:var(--field);color:inherit}
input:focus,select:focus{outline:2px solid var(--accent);outline-offset:1px;border-color:transparent}
input[type=range]{padding:0;min-height:32px;accent-color:var(--accent);background:none;border:0}
button{background:var(--accent);color:var(--accent-ink);border:0;font-weight:650;cursor:pointer;margin-top:14px}
button.alt{background:var(--alt);color:var(--fg)}button:disabled{opacity:.5;cursor:default}
button:focus-visible{outline:2px solid var(--fg);outline-offset:2px}
.row{display:flex;gap:10px}.row>*{flex:1;min-width:0}.row>.port{flex:0 0 7.5em}
.msg{min-height:1.4em;margin:10px 0 0;color:var(--muted);font-size:.92em}.err{color:var(--err)}
.chk{display:flex;align-items:center;gap:10px;margin:10px 0 0;color:var(--muted)}
.chk input{width:20px;min-height:20px;margin:0;accent-color:var(--accent)}
.pick{display:flex;justify-content:space-between;align-items:center;gap:10px;padding:11px 14px;border:1px solid var(--line);
border-radius:10px;margin:8px 0;cursor:pointer;background:var(--field)}
.pick:hover{border-color:var(--muted)}.pick small{color:var(--muted);font-size:.85em;white-space:nowrap}
.pick.sel{border-color:var(--accent);background:var(--sel)}
.list{max-height:320px;overflow:auto}
.val{float:right;color:var(--fg);font-variant-numeric:tabular-nums}
.hide{display:none}
.bar{height:8px;background:var(--field);border-radius:4px;overflow:hidden;margin:12px 0}
.bar>div{height:100%;width:0;background:var(--accent);transition:width .3s}
pre.notes{white-space:pre-wrap;background:var(--field);padding:10px 12px;border-radius:10px;max-height:12em;overflow:auto;font:inherit;font-size:.9em;margin:12px 0 0}
.kv{display:grid;grid-template-columns:auto 1fr;gap:6px 16px;margin:4px 0 0}.kv b{color:var(--muted);font-weight:500}
.savebar{position:fixed;left:0;right:0;bottom:0;background:var(--top);border-top:1px solid var(--line);
backdrop-filter:blur(6px);padding:10px max(16px,env(safe-area-inset-left)) max(10px,env(safe-area-inset-bottom))}
.savebar .in{max-width:1040px;margin:0 auto;display:flex;align-items:center;gap:14px}
.savebar button{margin:0;width:auto;padding:10px 28px}.savebar .msg{margin:0;flex:1}
.steps{display:flex;gap:8px;margin:0 0 14px;color:var(--muted);font-size:.9em}
.steps span{padding:4px 10px;border-radius:999px;background:var(--field)}.steps span.on{background:var(--accent);color:var(--accent-ink)}
</style><link rel=stylesheet href=/theme.css></head><body>
<div class=top><div class=in><div class=brand><svg width=30 height=30 viewBox="0 0 30 30" aria-hidden=true>
<circle cx=15 cy=15 r=11 fill=none style="stroke:var(--alt)" stroke-width=4 /><path d="M15 4a11 11 0 1 1-10.5 14.3" fill=none
style="stroke:var(--accent)" stroke-width=4 stroke-linecap=round /></svg><div>helix-knomi<small id=devname>&nbsp;</small></div></div>
<nav class=tabs><a href=/settings id=t-settings>Settings</a><a href=/setup id=t-setup>Setup</a><a href=/?status>Status</a><a href=/log>Log</a></nav></div></div>
)HTML";

// Shared by both pages: a tiny fetch helper and the printer picker.
const char kCommonJs[] = R"HTML(<script>
const $=id=>document.getElementById(id);
function api(path,body){return fetch(path,body===undefined?{}:{method:'POST',
headers:{'Content-Type':'application/json'},body:JSON.stringify(body)}).then(r=>r.json())}
function say(id,text,bad){const e=$(id);e.textContent=text;e.className='msg'+(bad?' err':'')}
// The phone's time zone as a POSIX TZ string (what the firmware's clock takes), worked out
// from the browser: the two UTC offsets of the year and the instants it switches between them.
// tests/test_posix_tz.py checks it against tzdata.
/*tz-begin*/
function posixTz(){const off=d=>-d.getTimezoneOffset(),y=new Date().getFullYear(),
jan=new Date(y,0,1),jul=new Date(y,6,1),std=Math.min(off(jan),off(jul)),dst=Math.max(off(jan),off(jul));
const nm=(d,fb)=>{try{const n=new Intl.DateTimeFormat('en-US',{timeZoneName:'short'}).formatToParts(d)
.find(p=>p.type=='timeZoneName').value;return /^[A-Za-z]{3,6}$/.test(n)?n:fb}catch(e){return fb}};
const hm=m=>{const a=Math.abs(m);return Math.floor(a/60)+(a%60?':'+String(a%60).padStart(2,'0'):'')};
const po=m=>(m>0?'-':'')+hm(m);
let tz=nm(off(jan)==std?jan:jul,'STD')+po(std);if(std==dst)return tz;
const edge=(a,b)=>{let lo=a.getTime(),hi=b.getTime();const o=off(a);
while(hi-lo>1000){const mid=Math.floor((lo+hi)/2);if(off(new Date(mid))==o)lo=mid;else hi=mid}return hi};
const t1=edge(jan,jul),t2=edge(jul,new Date(y+1,0,1));
const into=off(new Date(t1))==dst?t1:t2,outof=into==t1?t2:t1;
const rule=(t,before)=>{const w=new Date(Math.floor((t+before*60000)/60000)*60000);
const day=w.getUTCDate(),mon=w.getUTCMonth()+1,dim=new Date(Date.UTC(w.getUTCFullYear(),mon,0)).getUTCDate();
const min=w.getUTCHours()*60+w.getUTCMinutes();
return ',M'+mon+'.'+(day+7>dim?5:Math.ceil(day/7))+'.'+w.getUTCDay()+(min==120?'':'/'+hm(min))};
return tz+nm(off(jan)==dst?jan:jul,'DST')+(dst-std==60?'':po(dst))+rule(into,std)+rule(outof,dst)}
/*tz-end*/
// Marks the current tab and names the unit in the header.
function t(id){const e=$('t-'+id);if(e)e.className='on';api('/api/wifi/state').then(s=>{devname.textContent=s.ap_name+(s.ip?' \u00b7 '+s.ip:'')}).catch(()=>{})}
function esc(t){const d=document.createElement('div');d.textContent=t;return d.innerHTML}
function discover(){window.dpicked=0;say('dmsg','Looking for printers...');dpoll('?scan=1')}
function dpoll(q){if(window.dpicked&&!q)return;api('/api/discover'+(q||'')).then(d=>{if(window.dpicked&&!q)return;const a=d.printers;
const pct=d.total?Math.round(100*d.probed/d.total):0;
say('dmsg',d.scanning?'Looking for printers... '+pct+'%'+(a.length?' \u00b7 tap one to use it':''):
a.length?'Tap one to use it.':'None found. Enter the address below.');
// The configured printer is marked; the address is shown only when it adds to the name.
$('list').innerHTML=a.map((p,i)=>'<div class=pick onclick="pick('+i+')"><span>'+
esc(p.name)+'</span><small>'+(p.name==p.host?'':esc(p.host))+(p.port==7125?'':':'+p.port)+'</small></div>').join('');window.found=a;marksel();
window.derr=0;if(d.scanning)setTimeout(dpoll,1500)}).catch(()=>{if(++window.derr>5)
return say('dmsg','Search failed. Enter the address below.',1);setTimeout(()=>dpoll(q),2000)})}
// Marks the row for the printer in the host field (the configured one, or the one tapped).
function marksel(){const h=$('host').value;document.querySelectorAll('#list .pick').forEach((e,j)=>
e.classList.toggle('sel',!!(window.found&&window.found[j]&&window.found[j].host==h)))}
// A tap is the user's choice: stop the search and the polling, and mark the row.
function pick(i){const p=window.found[i];$('host').value=p.host;$('port').value=p.port;window.dpicked=1;
fetch('/api/discover?stop=1').catch(()=>{});marksel();
say('dmsg',p.name+' selected.')}
</script>
)HTML";

const char kSettingsBody[] = R"HTML(<main class=wrap><div class=grid>
<section class=card><h2>Printer</h2><p class=lead>The Moonraker this display follows.</p>
<div id=dmsg class=msg></div><div id=list class=list></div>
<button class=alt onclick=discover()>Search for printers</button>
<div class=row><div><label for=host>Moonraker host</label><input id=host autocapitalize=off autocomplete=off oninput=marksel()></div>
<div class=port><label for=port>Port</label><input id=port type=number min=1 max=65535 inputmode=numeric></div></div></section>
<section class=card><h2>Display</h2><p class=lead>How the round screen looks.</p>
<label for=face>Face</label><select id=face><option value=comet>Comet (progress ring)<option value=slosh>Slosh (liquid)</select>
<label for=colors>Colors</label><select id=colors><option value=helixscreen>Match HelixScreen's theme<option value=default>Built-in colors</select>
<label for=bright>Brightness <span class=val><span id=bv></span>%</span></label>
<input id=bright type=range min=5 max=100 oninput="bv.textContent=this.value"></section>
<section class=card><h2>Idle and clock</h2><p class=lead>What it shows while the printer rests.</p>
<label for=saver>Screensaver</label><select id=saver onchange=eyesrow()><option value=rotate>Rotate through all<option value=fireflies>Fireflies
<option value=starfield>Starfield<option value=analog>Analog clock<option value=orbits>Orbits<option value=eyes>Eyes</select>
<div id=eyesr><label for=eyes>Eyes look</label><select id=eyes><option value=nozzle>Nozzle<option value=layers>Layers
<option value=classic>Classic<option value=pixel>Pixel<option value=any>A different one each time</select></div>
<label for=hold>Keep the finished-print screen for (minutes)</label><input id=hold type=number min=1 max=720 inputmode=numeric>
<label for=tz>Time zone</label><input id=tz list=tzl autocapitalize=off autocomplete=off>
<datalist id=tzl><option>UTC0<option>EST5EDT,M3.2.0,M11.1.0<option>CST6CDT,M3.2.0,M11.1.0
<option>MST7MDT,M3.2.0,M11.1.0<option>PST8PDT,M3.2.0,M11.1.0<option>GMT0BST,M3.5.0/1,M10.5.0
<option>CET-1CEST,M3.5.0,M10.5.0/3<option>AEST-10AEDT,M10.1.0,M4.1.0/3</datalist>
<button class=alt type=button onclick="tz.value=posixTz();say('tzmsg','From this device. Save to keep it.')">Use this device's time zone</button>
<div id=tzmsg class=msg></div></section>
<section class=card><h2>Firmware</h2><p class=lead>Updates install only when you choose, never during a print.</p>
<div class=kv><b>Running</b><span id=uc>?</span><b>Latest</b><span id=ul>not checked</span></div>
<label for=chan>Update channel</label><select id=chan onchange=uchannel()><option value=stable>Stable<option value=beta>Beta</select>
<pre id=un class="notes hide"></pre>
<div id=ubar class="bar hide"><div id=ubf></div></div><div id=umsg class=msg></div>
<button id=ucheckb class=alt onclick=ucheck()>Check for updates</button>
<button id=uinstb class=hide onclick=uinstall()>Install</button></section>
</div></main>
<div class=savebar><div class=in><div id=smsg class=msg>Changes apply when you save.</div><button onclick=save()>Save</button></div></div>
<script>
function fill(s){host.value=s.mr_host;port.value=s.mr_port;face.value=s.face;colors.value=s.colors=='helixscreen'?'helixscreen':'default';
bright.value=s.brightness;bv.textContent=s.brightness;saver.value=s.saver;eyes.value=s.eyes_look;eyesrow();hold.value=s.done_hold_min;tz.value=s.tz;chan.value=s.channel;
window.cur=s;marksel();if(s.tz=='UTC0'&&posixTz()!='UTC0'){tz.value=posixTz();say('tzmsg','From this phone. Press Save to keep it.')}}
// The Eyes look matters only when the Eyes saver can show.
function eyesrow(){eyesr.className=saver.value=='eyes'||saver.value=='rotate'?'':'hide'}
// Sends only what changed here, so a value changed elsewhere since the page loaded (a swipe
// on the screen, say) is not put back.
function save(){say('smsg','Saving...');const all={mr_host:host.value,mr_port:+port.value,
face:face.value,colors:colors.value,brightness:+bright.value,saver:saver.value,eyes_look:eyes.value,
done_hold_min:+hold.value,tz:tz.value,channel:chan.value},ch={};
for(const k in all)if(!window.cur||all[k]!==window.cur[k])ch[k]=all[k];
api('/api/settings',ch).then(s=>{if(s.error)say('smsg',s.error,1);else{fill(s);say('smsg','Saved.')}})
.catch(e=>say('smsg','Failed: '+e,1))}
function urender(u){uc.textContent=u.current;ul.textContent=u.latest||'not checked';
const busy=['checking','downloading','verifying','installing'].indexOf(u.state)>=0;
un.textContent=u.notes||'';un.className='notes'+(u.available&&u.notes?'':' hide');
ubar.className='bar'+(u.state=='downloading'||u.state=='verifying'?'':' hide');ubf.style.width=u.progress+'%';
ucheckb.disabled=busy;uinstb.disabled=busy||u.printing;
uinstb.className=u.available?'':'hide';uinstb.textContent='Install '+u.latest;window.ustate=u.state;
let m=u.state=='error'?u.error:u.state=='idle'?(u.available?'Version '+u.latest+' is available.'+
(u.printing?' Waiting for the print to finish.':''):(u.latest?'Up to date.':'')):u.state=='installing'?
'Installing. The unit restarts in a moment.':u.state[0].toUpperCase()+u.state.slice(1)+'...';
say('umsg',m,u.state=='error');if(busy)setTimeout(uref,1000)}
function uref(){api('/api/update').then(u=>{urender(u);if(window.restarting)location.reload()})
.catch(()=>{if(window.restarting||window.ustate=='installing'){window.restarting=1;
say('umsg','Restarting...');setTimeout(uref,2000)}})}
function ucheck(){say('umsg','Checking...');api('/api/update/check',{}).then(u=>{if(u.error)say('umsg',u.error,1);else uref()})}
function uinstall(){if(!confirm('Install '+ul.textContent+' now? The unit restarts.'))return;
api('/api/update/install',{}).then(u=>{if(u.error)say('umsg',u.error,1);else{window.restarting=0;uref()}})}
function uchannel(){api('/api/settings',{channel:chan.value}).then(s=>{if(s.error)say('umsg',s.error,1);else ucheck()})}
t('settings');api('/api/settings').then(fill);discover();uref();
</script></body></html>
)HTML";

const char kSetupBody[] = R"HTML(<main class="wrap narrow"><h1>Set up your display</h1>
<div class=steps><span id=st1 class=on>1 &middot; WiFi</span><span id=st2>2 &middot; Printer</span></div>
<section id=s1 class=card><h2>WiFi</h2><p class=lead>Pick the network your printer is on.</p>
<div id=wmsg class=msg>Scanning...</div><div id=nets class=list></div>
<label for=ssid>Network name</label><input id=ssid autocapitalize=off autocomplete=off>
<label for=pass>Password</label><input id=pass type=password autocapitalize=off autocomplete=off>
<label class=chk><input type=checkbox onclick="pass.type=this.checked?'text':'password'">Show password</label>
<button onclick=join()>Connect</button></section>
<section id=s2 class="card hide" style="margin-top:16px"><h2>Printer</h2><p class=lead>Tap your printer, or type its address.</p>
<div id=dmsg class=msg></div><div id=list class=list></div>
<button class=alt onclick=discover()>Search again</button>
<div class=row><div><label for=host>Moonraker host</label><input id=host autocapitalize=off autocomplete=off oninput=marksel()></div>
<div class=port><label for=port>Port</label><input id=port type=number value=7125 inputmode=numeric></div></div>
<button onclick=finish()>Save and finish</button><div id=fmsg class=msg></div></section>
</main>
<script>
function scan(){say('wmsg','Scanning...');api('/api/wifi/scan').then(a=>{
say('wmsg',a.length?'Tap your network:':'No networks found.');
$('nets').innerHTML=a.map((n,i)=>'<div class=pick onclick="ssid.value=window.nets['+i+'].ssid;pass.focus()"><span>'+
esc(n.ssid)+'</span><small>'+(n.rssi>-60?'strong':n.rssi>-72?'good':'weak')+(n.secure?' &middot; secured':' &middot; open')+'</small></div>').join('');
window.nets=a}).catch(()=>say('wmsg','Scan failed. Type the name below.',1))}
function join(){if(!ssid.value)return say('wmsg','Enter the network name.',1);
say('wmsg','Connecting...');api('/api/wifi/join',{ssid:ssid.value,pass:pass.value}).then(r=>{
if(r.error)return say('wmsg',r.error,1);
if(r.restarting)return say('wmsg','Saved. The unit is restarting; reconnect your phone to your WiFi and open http://'+window.apname+'.local');
poll(0)})}
function poll(n){api('/api/wifi/state').then(s=>{
if(s.join=='ok'){say('wmsg','Connected ('+s.ip+').');step2();discover();return}
if(s.join=='failed'||n>25)return say('wmsg','Could not connect. Check the name and password.',1);
setTimeout(()=>poll(n+1),1000)}).catch(()=>{if(n>25)return say('wmsg','Lost the unit. Rejoin its access point and reload.',1);
setTimeout(()=>poll(n+1),1000)})}
function finish(){say('fmsg','Saving...');api('/api/settings',{mr_host:host.value,mr_port:+port.value,tz:posixTz()})
.then(s=>{if(s.error)return say('fmsg',s.error,1);return api('/api/restart',{}).then(()=>say('fmsg',
'Done. The unit is restarting. Reconnect your phone to your WiFi; settings are at http://'+
window.apname+'.local'))})}
function step2(){$('s2').classList.remove('hide');st1.className='';st2.className='on'}
t('setup');api('/api/wifi/state').then(s=>{window.apname=s.ap_name;if(s.join=='ok'&&s.ap){step2();discover()}});
scan();
</script></body></html>
)HTML";

esp_err_t send_page(httpd_req_t* r, const char* body) {
    httpd_resp_set_type(r, "text/html");
    httpd_resp_send_chunk(r, kHead, HTTPD_RESP_USE_STRLEN);
    httpd_resp_send_chunk(r, kCommonJs, HTTPD_RESP_USE_STRLEN);
    httpd_resp_send_chunk(r, body, HTTPD_RESP_USE_STRLEN);
    const esp_err_t e = httpd_resp_send_chunk(r, nullptr, 0);
    if (e == ESP_OK) boot_guard_note_page_served();
    return e;
}

esp_err_t get_settings_page(httpd_req_t* r) { return send_page(r, kSettingsBody); }
esp_err_t get_setup_page(httpd_req_t* r) { return send_page(r, kSetupBody); }

// ---- JSON helpers ----

esp_err_t send_json(httpd_req_t* r, const std::string& body, const char* status = nullptr) {
    httpd_resp_set_type(r, "application/json");
    if (status) httpd_resp_set_status(r, status);
    return httpd_resp_send(r, body.c_str(), body.size());
}

esp_err_t send_error(httpd_req_t* r, const std::string& msg) {
    Json o(cJSON_CreateObject());
    cJSON_AddStringToObject(o.get(), "error", msg.c_str());
    char* t = cJSON_PrintUnformatted(o.get());
    const std::string body = t ? t : "{}";
    cJSON_free(t);
    return send_json(r, body, "400 Bad Request");
}

std::string print(const Json& j) {
    char* t = cJSON_PrintUnformatted(j.get());
    std::string out = t ? t : "null";
    cJSON_free(t);
    return out;
}

// Reads the whole request body (at most kMaxBody bytes). False on timeout, error or overflow.
bool read_body(httpd_req_t* r, std::string* out) {
    if (r->content_len > kMaxBody) return false;
    out->assign(r->content_len, '\0');
    size_t got = 0;
    while (got < r->content_len) {
        const int n = net_recv(r, &(*out)[got], r->content_len - got);
        if (n <= 0) return false;
        got += static_cast<size_t>(n);
    }
    return true;
}

// ---- settings API ----

esp_err_t get_api_settings(httpd_req_t* r) { return send_json(r, to_json(settings_current())); }

esp_err_t post_api_settings(httpd_req_t* r) {
    std::string body;
    if (!read_body(r, &body)) return send_error(r, "request body missing or too large");
    std::string err;
    const bool saved = settings_update([&](Settings& s) { return apply_json(s, body.c_str(), &err); });
    if (!err.empty()) return send_error(r, err);
    if (!saved) return send_error(r, "could not store the settings");
    ESP_LOGI(kTag, "settings saved: %s", to_json(settings_current()).c_str());
    return send_json(r, to_json(settings_current()));
}

// ---- firmware update ----

esp_err_t get_api_update(httpd_req_t* r) {
    const UpdateStatus s = updater_status();
    Json o(cJSON_CreateObject());
    cJSON_AddStringToObject(o.get(), "current", s.current.c_str());
    cJSON_AddStringToObject(o.get(), "latest", s.latest.c_str());
    cJSON_AddBoolToObject(o.get(), "available", s.available);
    cJSON_AddStringToObject(o.get(), "notes", s.notes.c_str());
    cJSON_AddStringToObject(o.get(), "channel", s.channel.c_str());
    cJSON_AddStringToObject(o.get(), "state", s.state.c_str());
    cJSON_AddNumberToObject(o.get(), "progress", s.progress);
    cJSON_AddStringToObject(o.get(), "error", s.error.c_str());
    cJSON_AddBoolToObject(o.get(), "printing", s.printer_busy);
    return send_json(r, print(o));
}

esp_err_t post_api_update_check(httpd_req_t* r) {
    if (!updater_request_check()) return send_error(r, "an update is already in progress");
    return send_json(r, "{\"queued\":true}");
}

esp_err_t post_api_update_install(httpd_req_t* r) {
    const std::string why = updater_request_install();
    if (!why.empty()) return send_error(r, why);
    return send_json(r, "{\"queued\":true}");
}

// ---- discovery ----

// {"scanning","probed","total","printers":[{"name","host","hostname","port","source"}]}.
// `?scan=1` asks for a new scan; the page then polls until `scanning` is false. `?stop=1`
// ends a running scan (the user picked a printer).
esp_err_t get_api_discover(httpd_req_t* r) {
    char q[32] = {}, v[4] = {};
    if (httpd_req_get_url_query_str(r, q, sizeof q) == ESP_OK && httpd_query_key_value(q, "scan", v, sizeof v) == ESP_OK &&
        v[0] == '1')
        discovery_request();
    if (httpd_req_get_url_query_str(r, q, sizeof q) == ESP_OK && httpd_query_key_value(q, "stop", v, sizeof v) == ESP_OK &&
        v[0] == '1')
        discovery_cancel();
    const DiscoveryState st = discovery_state();
    Json o(cJSON_CreateObject());
    cJSON_AddBoolToObject(o.get(), "scanning", st.scanning);
    cJSON_AddNumberToObject(o.get(), "probed", st.probed);
    cJSON_AddNumberToObject(o.get(), "total", st.total);
    cJSON* arr = cJSON_AddArrayToObject(o.get(), "printers");
    for (const Printer& p : st.printers) {
        cJSON* e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "name", p.name.c_str());
        cJSON_AddStringToObject(e, "host", p.host.c_str());
        cJSON_AddStringToObject(e, "hostname", p.hostname.c_str());
        cJSON_AddNumberToObject(e, "port", p.port);
        cJSON_AddStringToObject(e, "source", p.source.c_str());
        cJSON_AddItemToArray(arr, e);
    }
    return send_json(r, print(o));
}

// ---- WiFi ----

esp_err_t get_api_wifi_scan(httpd_req_t* r) {
    Json arr(cJSON_CreateArray());
    if (esp_wifi_scan_start(nullptr, true) == ESP_OK) {
        uint16_t n = kMaxScanResults;
        std::vector<wifi_ap_record_t> aps(n);
        if (esp_wifi_scan_get_ap_records(&n, aps.data()) == ESP_OK) {
            aps.resize(n);
            std::sort(aps.begin(), aps.end(),
                      [](const wifi_ap_record_t& a, const wifi_ap_record_t& b) { return a.rssi > b.rssi; });
            std::vector<std::string> seen;
            for (const auto& ap : aps) {
                const std::string ssid(reinterpret_cast<const char*>(ap.ssid));
                if (ssid.empty() || std::find(seen.begin(), seen.end(), ssid) != seen.end()) continue;
                seen.push_back(ssid);
                cJSON* o = cJSON_CreateObject();
                cJSON_AddStringToObject(o, "ssid", ssid.c_str());
                cJSON_AddNumberToObject(o, "rssi", ap.rssi);
                cJSON_AddBoolToObject(o, "secure", ap.authmode != WIFI_AUTH_OPEN);
                cJSON_AddItemToArray(arr.get(), o);
            }
        }
    }
    return send_json(r, print(arr));
}

esp_err_t post_api_wifi_join(httpd_req_t* r) {
    std::string body;
    if (!read_body(r, &body)) return send_error(r, "request body missing or too large");
    Json j(json_depth_ok(body.c_str(), body.size()) ? cJSON_Parse(body.c_str()) : nullptr);
    const cJSON* ssid = j ? cJSON_GetObjectItemCaseSensitive(j.get(), "ssid") : nullptr;
    const cJSON* pass = j ? cJSON_GetObjectItemCaseSensitive(j.get(), "pass") : nullptr;
    if (!cJSON_IsString(ssid) || !ssid->valuestring[0] || strlen(ssid->valuestring) > 32)
        return send_error(r, "ssid must be 1 to 32 characters");
    if (pass && (!cJSON_IsString(pass) || strlen(pass->valuestring) > 64))
        return send_error(r, "password must be at most 64 characters");
    const bool restarting = net_join(ssid->valuestring, pass ? pass->valuestring : "");
    Json o(cJSON_CreateObject());
    cJSON_AddBoolToObject(o.get(), "restarting", restarting);
    return send_json(r, print(o));
}

esp_err_t get_api_wifi_state(httpd_req_t* r) {
    Json o(cJSON_CreateObject());
    cJSON_AddBoolToObject(o.get(), "ap", net_ap_mode());
    cJSON_AddStringToObject(o.get(), "ap_name", net_ap_name().c_str());
    cJSON_AddStringToObject(o.get(), "join", net_join_state().c_str());
    cJSON_AddStringToObject(o.get(), "ip", net_sta_ip().c_str());
    return send_json(r, print(o));
}

// Captive portal: while the setup AP is up, any path we do not serve goes to the setup page.
esp_err_t not_found(httpd_req_t* r, httpd_err_code_t) {
    if (!net_ap_mode()) return httpd_resp_send_err(r, HTTPD_404_NOT_FOUND, "not found");
    // Android counts a 3xx with a body as a captive portal; an empty or 204 answer is not one.
    static const std::string kSetupUrl = std::string("http://") + kSetupIp + "/setup";
    httpd_resp_set_status(r, "302 Found");
    httpd_resp_set_hdr(r, "Location", kSetupUrl.c_str());
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_type(r, "text/html");
    return httpd_resp_sendstr(r, "<a href=/setup>helix-knomi setup</a>");
}

}  // namespace

void web_settings_register(httpd_handle_t s) {
    const httpd_uri_t uris[] = {
        {"/settings", HTTP_GET, get_settings_page, nullptr},
        {"/setup", HTTP_GET, get_setup_page, nullptr},
        {"/api/settings", HTTP_GET, get_api_settings, nullptr},
        {"/api/settings", HTTP_POST, post_api_settings, nullptr},
        {"/api/discover", HTTP_GET, get_api_discover, nullptr},
        {"/api/wifi/scan", HTTP_GET, get_api_wifi_scan, nullptr},
        {"/api/wifi/join", HTTP_POST, post_api_wifi_join, nullptr},
        {"/api/wifi/state", HTTP_GET, get_api_wifi_state, nullptr},
        {"/api/update", HTTP_GET, get_api_update, nullptr},
        {"/api/update/check", HTTP_POST, post_api_update_check, nullptr},
        {"/api/update/install", HTTP_POST, post_api_update_install, nullptr},
    };
    for (const auto& u : uris) httpd_register_uri_handler(s, &u);
    httpd_register_err_handler(s, HTTPD_404_NOT_FOUND, not_found);
}

}  // namespace knomi::hw
