#pragma once
#include <pgmspace.h>

// Responsive dark-themed Turkish Web Configuration & Measurement Dashboard
// Served from ESP32-C3 flash (PROGMEM) at http://192.168.4.1 (or LAN IP)
static const char WEB_INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="tr">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>NanoVNA-H4 AI Asistan (ESP32-C3)</title>
<style>
:root{--bg:#0f1116;--card:#181c24;--bd:#2c3240;--tx:#e8ecf2;--mu:#949eae;--ac:#ffd000;--ac2:#000;--ok:#2ee07f;--wn:#ff9e1b;--er:#ff5a5f}
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--tx);line-height:1.45;padding:12px;max-width:740px;margin:0 auto}
header{display:flex;align-items:center;justify-content:space-between;gap:10px;padding:12px 14px;background:var(--card);border:1px solid var(--bd);border-left:5px solid var(--ac);border-radius:8px;margin-bottom:12px}
.brand{display:flex;align-items:center;gap:10px}
.badge{background:var(--ac);color:var(--ac2);font-weight:800;padding:4px 8px;border-radius:4px;font-size:13px}
h1{font-size:16px;font-weight:700}
.sub{font-size:12px;color:var(--mu)}
.pill{font-size:11px;padding:4px 9px;border-radius:99px;border:1px solid var(--bd);background:#12151c;color:var(--mu);white-space:nowrap}
.pill.ok{border-color:var(--ok);color:var(--ok)}
.tabs{display:flex;gap:8px;margin-bottom:12px}
.tab{flex:1;padding:10px;background:var(--card);color:var(--mu);border:1px solid var(--bd);border-radius:8px;font-weight:700;cursor:pointer;font-size:13px}
.tab.active{background:var(--ac);color:var(--ac2);border-color:var(--ac)}
.panel{display:none}
.panel.active{display:block}
.card{background:var(--card);border:1px solid var(--bd);border-radius:8px;padding:14px;margin-bottom:12px}
.card h2{font-size:13px;letter-spacing:.4px;color:var(--ac);text-transform:uppercase;margin-bottom:10px;border-bottom:1px solid var(--bd);padding-bottom:6px}
label{display:block;font-size:12px;color:var(--mu);margin:9px 0 4px}
input,select,textarea{width:100%;padding:9px 10px;background:#10131a;color:var(--tx);border:1px solid var(--bd);border-radius:6px;font-size:14px;font-family:inherit}
input:focus,select:focus,textarea:focus{outline:none;border-color:var(--ac)}
textarea{min-height:92px;resize:vertical;font-size:13px}
.row{display:flex;gap:8px;align-items:center}
.row>*{flex:1}
.row .fit{flex:0 0 auto}
.presets{display:flex;flex-wrap:wrap;gap:6px;margin:8px 0 4px}
.pbtn{background:#232834;color:var(--tx);border:1px solid var(--bd);border-radius:6px;padding:6px 10px;font-size:12px;cursor:pointer}
.pbtn:hover{border-color:var(--ac);color:var(--ac)}
.btn{display:inline-block;padding:10px 14px;border-radius:6px;border:1px solid var(--bd);background:#232834;color:var(--tx);font-weight:700;font-size:13px;cursor:pointer;text-align:center}
.btn.primary{background:var(--ac);color:var(--ac2);border-color:var(--ac)}
.btn.ok{background:#184f32;border-color:var(--ok);color:#eafff3}
.btn.danger{background:#3a191c;border-color:var(--er);color:#ffd5d7}
.btn:disabled{opacity:.5;cursor:wait}
.actions{display:flex;flex-wrap:wrap;gap:8px;margin-top:12px}
.actions .btn{flex:1;min-width:130px}
.msg{margin-top:10px;padding:10px 12px;border-radius:6px;font-size:13px;display:none;white-space:pre-wrap}
.msg.show{display:block}
.msg.ok{background:#122d1f;border:1px solid var(--ok);color:#c7f9dc}
.msg.err{background:#311618;border:1px solid var(--er);color:#ffd0d2}
.msg.info{background:#1c2230;border:1px solid #455474;color:#d6e2ff}
.hint{font-size:11px;color:var(--mu);margin-top:3px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(130px,1fr));gap:8px;margin-bottom:10px}
.stat{background:#10131a;border:1px solid var(--bd);border-radius:6px;padding:8px 10px}
.stat .k{font-size:11px;color:var(--mu);text-transform:uppercase}
.stat .v{font-size:16px;font-weight:700;color:var(--tx);margin-top:2px}
.stat .v.good{color:var(--ok)}
.stat .v.warn{color:var(--wn)}
.svgbox{background:#0b0d12;border:1px solid var(--bd);border-radius:6px;padding:8px;margin-bottom:10px}
.report{background:#10131a;border:1px solid var(--bd);border-radius:6px;padding:12px;font-size:13.5px;white-space:pre-wrap;min-height:80px}
.report h3{color:var(--ac);font-size:13px;margin:10px 0 4px}
.report h3:first-child{margin-top:0}
.pbar{width:100%;height:10px;background:#10131a;border:1px solid var(--bd);border-radius:99px;overflow:hidden;margin-top:8px;display:none}
.pbar>div{height:100%;width:0;background:linear-gradient(90deg,#00e0ff,#2ee07f);transition:width .15s}
.hrow{display:flex;justify-content:space-between;align-items:center;gap:8px;padding:9px 10px;background:#10131a;border:1px solid var(--bd);border-radius:6px;margin-bottom:6px;font-size:13px}
.hrow .tag{font-size:11px;padding:2px 7px;border-radius:4px;background:#232834;color:var(--ac);font-weight:700}
footer{text-align:center;font-size:11px;color:var(--mu);margin:14px 0 6px}
</style>
</head>
<body>
<header>
  <div class="brand">
    <span class="badge">DT</span>
    <div>
      <h1>NanoVNA-H4 AI Asistan</h1>
      <div class="sub">ESP32-C3 Mini (ESP32-C3FH4) &middot; RF Sessiz UART Köprüsü</div>
    </div>
  </div>
  <span id="wifiBadge" class="pill">Yükleniyor...</span>
</header>

<div class="tabs">
  <button class="tab active" onclick="showTab('cfg',this)">Wi-Fi &amp; AI</button>
  <button class="tab" onclick="showTab('last',this)">Son Ölçüm</button>
  <button class="tab" onclick="showTab('hist',this)">Geçmiş &amp; Kıyasla</button>
</div>

<div id="tab-cfg" class="panel active">
  <div class="card">
    <h2>1. Wi-Fi Bağlantısı</h2>
    <label for="ssid">Wi-Fi Ağ Adı (2.4 GHz SSID)</label>
    <div class="row">
      <input id="ssid" type="text" placeholder="Ev veya telefon hotspot adı" autocomplete="off">
      <button type="button" class="btn fit" id="scanBtn" onclick="scanWifi()">Ağ Tara</button>
    </div>
    <select id="ssidList" style="display:none;margin-top:6px" onchange="pickSsid(this)"></select>

    <label for="pass">Wi-Fi Şifresi</label>
    <input id="pass" type="password" placeholder="Değiştirmek için yazın (kayıtlı ise boş bırakılabilir)" autocomplete="new-password">

    <div class="row">
      <div>
        <label for="txp">Wi-Fi TX Gücü (SuperMini)</label>
        <select id="txp">
          <option value="8">8.5 dBm (SuperMini Önerilen)</option>
          <option value="11">11 dBm (Dengeli)</option>
          <option value="15">15 dBm (Orta)</option>
          <option value="19">19.5 dBm (Maksimum)</option>
        </select>
      </div>
      <div>
        <label for="apMin">AP Oto-Kapanma (dk)</label>
        <select id="apMin">
          <option value="5">5 dakika</option>
          <option value="10">10 dakika</option>
          <option value="15">15 dakika</option>
          <option value="0">Süresiz (manuel kapat)</option>
        </select>
      </div>
    </div>
    <div class="hint">ESP32-C3 Mini seramik anteni için 8.5–11 dBm daha kararlı bağlantı ve düşük akım sağlar.</div>

    <label for="apPass">Web Panel AP Şifresi (İsteğe Bağlı)</label>
    <input id="apPass" type="password" placeholder="Boş = değiştirme, '-' = şifresiz yap (veya en az 8 karakter)">
  </div>

  <div class="card">
    <h2>2. Yapay Zeka Sağlayıcısı (API / Yerel / Webhook)</h2>
    <label for="prov">Sağlayıcı Türü</label>
    <select id="prov" onchange="onProviderChange()">
      <option value="gemini">Google Gemini API (Ücretsiz katman destekli)</option>
      <option value="openai">OpenAI Uyumlu API (OpenAI / Groq / OpenRouter / DeepSeek / Ollama v1)</option>
      <option value="ollama">Yerel Ollama (/api/chat - HTTP)</option>
      <option value="webhook">Özel Webhook (n8n / Make / Kendi Sunucum)</option>
    </select>

    <div class="presets">
      <button type="button" class="pbtn" onclick="preset('g25')">Gemini 2.5 Flash</button>
      <button type="button" class="pbtn" onclick="preset('g4c')">Gemini 4 Carbon</button>
      <button type="button" class="pbtn" onclick="preset('g4n')">Gemini 4 Neon</button>
      <button type="button" class="pbtn" onclick="preset('g4h')">Gemini 4 Hydrogen</button>
      <button type="button" class="pbtn" onclick="preset('g38')">Gemini 3.8 Flash</button>
      <button type="button" class="pbtn" onclick="preset('groq')">Groq Llama 3.3</button>
      <button type="button" class="pbtn" onclick="preset('openai')">OpenAI</button>
      <button type="button" class="pbtn" onclick="preset('openrouter')">OpenRouter</button>
      <button type="button" class="pbtn" onclick="preset('ollama')">Yerel Ollama</button>
      <button type="button" class="pbtn" onclick="preset('webhook')">n8n / Webhook</button>
    </div>

    <label for="model" id="modelLbl">Model Adı</label>
    <div class="row">
      <input id="model" type="text" placeholder="gemini-3.8-flash" list="modelHints">
      <button type="button" class="btn fit" id="fetchModBtn" onclick="fetchModels()">Modelleri Çek</button>
    </div>
    <datalist id="modelHints">
      <option value="gemini-4-carbon">Gemini 4 Carbon (En Güçlü)</option>
      <option value="gemini-4-neon">Gemini 4 Neon (Hızlı + Derin)</option>
      <option value="gemini-4-hydrogen">Gemini 4 Hydrogen (Ultra Hızlı)</option>
      <option value="gemini-3.8-flash">Gemini 3.8 Flash (Önerilen)</option>
      <option value="gemini-2.5-flash">Gemini 2.5 Flash (Klasik)</option>
      <option value="llama-3.3-70b-versatile">Groq Llama 3.3 70B</option>
      <option value="gpt-4o-mini">OpenAI GPT-4o-mini</option>
      <option value="qwen2.5:7b">Ollama Qwen 2.5 7B</option>
    </datalist>
    <select id="modelList" style="display:none;margin-top:6px" onchange="pickModel(this)"></select>
    <div class="hint">İstediğiniz yeni model kodunu elle yazabilir veya kayıtlı API/Ollama sunucusundan canlı liste çekebilirsiniz.</div>

    <label for="endpoint">API / Webhook URL</label>
    <input id="endpoint" type="text" placeholder="https://...">
    <div class="hint" id="epHint">Gemini için boş bırakılabilir (varsayılan Google endpoint kullanılır).</div>

    <label for="apikey">API Anahtarı / Bearer Token <span id="keyState" style="color:var(--ok)"></span></label>
    <input id="apikey" type="password" placeholder="Değiştirmek için yapıştırın (kayıtlı ise boş bırakın)" autocomplete="off">

    <div class="row">
      <div>
        <label for="maxTok">Maks. Yanıt Tokenı</label>
        <input id="maxTok" type="number" min="256" max="8192" step="64" value="4096">
      </div>
      <div>
        <label for="temp">Sıcaklık (0.0 – 1.0)</label>
        <input id="temp" type="number" min="0" max="1" step="0.1" value="0.3">
      </div>
    </div>

    <label for="prompt">RF Sistem Komutu (Türkçe Prompt)</label>
    <textarea id="prompt"></textarea>
    <div class="hint">Başlıkları #BAŞLIK şeklinde istemek NanoVNA-H4 ekranında sarı vurgulu bölümler oluşturur.</div>

    <div class="actions">
      <button type="button" class="btn primary" id="saveBtn" onclick="saveCfg()">Ayarları Kaydet</button>
      <button type="button" class="btn ok" id="testBtn" onclick="testAI()">Bağlantı &amp; AI Test Et</button>
    </div>
    <div class="actions">
      <button type="button" class="btn" onclick="sleepWifi()">Wi-Fi Kapat (RF Sessiz Mod)</button>
      <button type="button" class="btn danger" onclick="factoryReset()">Fabrika Ayarlarına Dön</button>
    </div>
    <div id="cfgMsg" class="msg"></div>
  </div>

  <div class="card">
    <h2>3. Kablosuz Yazılım Güncelleme (Web OTA)</h2>
    <div class="hint" style="margin-bottom:8px">ESP32-C3 kasayı açmadan doğrudan tarayıcıdan <code>.bin</code> dosyası ile güncellenebilir.</div>
    <div class="row">
      <input id="otaFile" type="file" accept=".bin">
      <button type="button" class="btn primary fit" id="otaBtn" onclick="uploadOta()">OTA Yükle</button>
    </div>
    <div id="otaBar" class="pbar"><div id="otaFill"></div></div>
    <div id="otaMsg" class="msg"></div>
  </div>
</div>

<div id="tab-last" class="panel">
  <div class="card">
    <h2>Son NanoVNA-H4 Ölçümü</h2>
    <div id="measGrid" class="grid"></div>
    <div id="svgBox" class="svgbox" style="display:none"></div>
    <div class="actions">
      <button type="button" class="btn primary" id="reBtn" onclick="reanalyze()">Tarayıcıdan Tekrar Yorumla</button>
      <button type="button" class="btn" onclick="loadLast()">Yenile</button>
      <button type="button" class="btn" onclick="copyReport()">Raporu Kopyala</button>
    </div>
    <div id="lastMsg" class="msg"></div>
  </div>
  <div class="card">
    <h2>Yapay Zeka Analizi</h2>
    <div id="reportBox" class="report">Henüz NanoVNA-H4 üzerinden ölçüm gelmedi.</div>
  </div>
</div>

<div id="tab-hist" class="panel">
  <div class="card">
    <h2>Öncesi / Sonrası SWR Kıyaslama</h2>
    <div class="row" style="margin-bottom:10px">
      <div>
        <label for="cmpA">Ölçüm A (Öncesi · Camgöbeği)</label>
        <select id="cmpA" onchange="renderCompare()"></select>
      </div>
      <div>
        <label for="cmpB">Ölçüm B (Sonrası · Turuncu)</label>
        <select id="cmpB" onchange="renderCompare()"></select>
      </div>
    </div>
    <div id="cmpGrid" class="grid"></div>
    <div id="cmpSvg" class="svgbox" style="display:none"></div>
    <div class="actions">
      <button type="button" class="btn" onclick="loadHistory()">Geçmişi Yenile</button>
      <button type="button" class="btn danger" onclick="clearHistory()">Geçmişi Temizle</button>
    </div>
    <div id="histMsg" class="msg"></div>
  </div>
  <div class="card">
    <h2>Kayıtlı Ölçüm Geçmişi (Son 15)</h2>
    <div id="histList">Henüz kayıtlı ölçüm yok.</div>
  </div>
</div>

<footer>NanoVNA-H4 DipStick-TR DT-2.0 PRO &middot; UART 115200 (GPIO20 RX / GPIO21 TX) &middot; Web OTA + LittleFS</footer>

<script>
const $=id=>document.getElementById(id);
let lastReportRaw='';
let histData=[];

function showTab(name,el){
  document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));
  document.querySelectorAll('.panel').forEach(p=>p.classList.remove('active'));
  el.classList.add('active');
  $('tab-'+name).classList.add('active');
  if(name==='last') loadLast();
  if(name==='hist') loadHistory();
}

function showMsg(id,text,cls){
  const e=$(id); e.textContent=text; e.className='msg show '+cls;
}

function onProviderChange(){
  const p=$('prov').value;
  $('modelLbl').textContent=(p==='webhook')?'Etiket / Profil Adı (İsteğe Bağlı)':'Model Adı';
  const hints={
    gemini:'Varsayılan: https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent',
    openai:'Örn: https://api.openai.com/v1/chat/completions veya https://api.groq.com/openai/v1/chat/completions',
    ollama:'Yerel ağınızdaki Ollama adresi. Örn: http://192.168.1.50:11434/api/chat (API anahtarı gerekmez)',
    webhook:'POST JSON alan herhangi bir n8n, Make veya özel HTTP(S) adresi. Yanıt: {"reply":"..."} veya düz metin.'
  };
  $('epHint').textContent=hints[p]||'';
}

function preset(kind){
  const gemEp='https://generativelanguage.googleapis.com/v1beta/models';
  if(kind==='g25'){
    $('prov').value='gemini'; $('model').value='gemini-2.5-flash'; $('endpoint').value=gemEp;
  }else if(kind==='g4c'){
    $('prov').value='gemini'; $('model').value='gemini-4-carbon'; $('endpoint').value=gemEp;
  }else if(kind==='g4n'){
    $('prov').value='gemini'; $('model').value='gemini-4-neon'; $('endpoint').value=gemEp;
  }else if(kind==='g4h'){
    $('prov').value='gemini'; $('model').value='gemini-4-hydrogen'; $('endpoint').value=gemEp;
  }else if(kind==='g38'){
    $('prov').value='gemini'; $('model').value='gemini-3.8-flash'; $('endpoint').value=gemEp;
  }else if(kind==='groq'){
    $('prov').value='openai'; $('model').value='llama-3.3-70b-versatile';
    $('endpoint').value='https://api.groq.com/openai/v1/chat/completions';
  }else if(kind==='openai'){
    $('prov').value='openai'; $('model').value='gpt-4o-mini';
    $('endpoint').value='https://api.openai.com/v1/chat/completions';
  }else if(kind==='openrouter'){
    $('prov').value='openai'; $('model').value='google/gemini-3.8-flash';
    $('endpoint').value='https://openrouter.ai/api/v1/chat/completions';
  }else if(kind==='ollama'){
    $('prov').value='ollama'; $('model').value='qwen2.5:7b';
    $('endpoint').value='http://192.168.1.100:11434/api/chat';
  }else if(kind==='webhook'){
    $('prov').value='webhook'; $('model').value='nanovna-hook';
    $('endpoint').value='https://your-n8n-host/webhook/nanovna-ai';
  }
  onProviderChange();
}

async function fetchModels(){
  const b=$('fetchModBtn'); b.disabled=true; b.textContent='Çekiliyor...';
  showMsg('cfgMsg','Sağlayıcıdan güncel model listesi alınıyor...','info');
  try{
    const r=await fetch('/api/models'); const d=await r.json();
    if(d.ok && Array.isArray(d.models) && d.models.length){
      const sel=$('modelList');
      sel.innerHTML='<option value="">-- Güncel modellerden seçin ('+d.models.length+') --</option>';
      d.models.forEach(m=>{
        const o=document.createElement('option');
        o.value=m; o.textContent=m;
        sel.appendChild(o);
      });
      sel.style.display='block';
      showMsg('cfgMsg',d.models.length+' adet güncel model listelendi.','ok');
    }else{
      showMsg('cfgMsg','Model listesi alınamadı: '+(d.err||'önce Wi-Fi ve API anahtarını kaydedin'),'err');
    }
  }catch(e){showMsg('cfgMsg','İstek hatası: '+e,'err');}
  b.disabled=false; b.textContent='Modelleri Çek';
}
function pickModel(sel){ if(sel.value) $('model').value=sel.value; }

async function loadConfig(){
  try{
    const r=await fetch('/api/config'); const d=await r.json();
    $('ssid').value=d.ssid||'';
    $('txp').value=String(d.txp||8);
    $('apMin').value=String(d.apMin!==undefined?d.apMin:10);
    $('prov').value=d.prov||'gemini';
    $('model').value=d.model||'gemini-3.8-flash';
    $('endpoint').value=d.endpoint||'';
    $('maxTok').value=d.maxTok||1024;
    $('temp').value=d.temp!==undefined?d.temp:0.3;
    $('prompt').value=d.prompt||'';
    $('keyState').textContent=d.hasKey?'(kayıtlı anahtar var)':'(henüz girilmedi)';
    $('keyState').style.color=d.hasKey?'var(--ok)':'var(--wn)';
    const wb=$('wifiBadge');
    if(d.staIp){wb.textContent='Wi-Fi: '+d.staIp;wb.className='pill ok';}
    else{wb.textContent='AP: '+d.apIp;wb.className='pill';}
    onProviderChange();
  }catch(e){showMsg('cfgMsg','Ayarlar okunamadı: '+e,'err');}
}

async function scanWifi(){
  const b=$('scanBtn'); b.disabled=true; b.textContent='Taranıyor...';
  try{
    const r=await fetch('/api/scan'); const list=await r.json();
    const sel=$('ssidList'); sel.innerHTML='<option value="">-- Bulunan ağlardan seçin --</option>';
    list.forEach(n=>{
      const o=document.createElement('option');
      o.value=n.ssid; o.textContent=`${n.ssid} (${n.rssi} dBm${n.enc?' 🔒':''})`;
      sel.appendChild(o);
    });
    sel.style.display='block';
    showMsg('cfgMsg',list.length+' adet 2.4 GHz Wi-Fi ağı bulundu.','info');
  }catch(e){showMsg('cfgMsg','Tarama hatası: '+e,'err');}
  b.disabled=false; b.textContent='Ağ Tara';
}
function pickSsid(sel){ if(sel.value) $('ssid').value=sel.value; }

async function saveCfg(){
  const b=$('saveBtn'); b.disabled=true;
  const payload={
    ssid:$('ssid').value.trim(),
    pass:$('pass').value,
    txp:parseInt($('txp').value,10),
    apMin:parseInt($('apMin').value,10),
    apPass:$('apPass').value,
    prov:$('prov').value,
    model:$('model').value.trim(),
    endpoint:$('endpoint').value.trim(),
    apikey:$('apikey').value.trim(),
    maxTok:parseInt($('maxTok').value,10)||1024,
    temp:parseFloat($('temp').value)||0.3,
    prompt:$('prompt').value.trim()
  };
  try{
    const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(payload)});
    const d=await r.json();
    if(d.ok){
      $('pass').value=''; $('apikey').value=''; $('apPass').value='';
      showMsg('cfgMsg','Ayarlar kalıcı belleğe (NVS) kaydedildi!'+(d.staIp?'\nYerel Wi-Fi IP: '+d.staIp:''),'ok');
      loadConfig();
    }else showMsg('cfgMsg','Kayıt hatası: '+(d.err||'bilinmeyen'),'err');
  }catch(e){showMsg('cfgMsg','Bağlantı hatası: '+e,'err');}
  b.disabled=false;
}

async function testAI(){
  const b=$('testBtn'); b.disabled=true; b.textContent='Test ediliyor...';
  showMsg('cfgMsg','Wi-Fi ve seçili AI sağlayıcısı test ediliyor (5–15 sn)...','info');
  try{
    const r=await fetch('/api/test',{method:'POST'}); const d=await r.json();
    if(d.ok) showMsg('cfgMsg','BAŞARILI ('+d.ms+' ms)\n\n'+d.reply,'ok');
    else showMsg('cfgMsg','TEST HATASI: '+(d.err||'bilinmeyen'),'err');
  }catch(e){showMsg('cfgMsg','İstek hatası: '+e,'err');}
  b.disabled=false; b.textContent='Bağlantı & AI Test Et';
}

async function sleepWifi(){
  if(!confirm('Wi-Fi kapatılıp RF sessiz moda geçilsin mi? Web panel bağlantısı kesilecektir.')) return;
  try{ await fetch('/api/sleep',{method:'POST'}); }catch(e){}
  showMsg('cfgMsg','Wi-Fi kapatıldı. NanoVNA-H4 artık RF parazitsiz ölçüm yapabilir.','ok');
}

async function factoryReset(){
  if(!confirm('Tüm Wi-Fi ve API ayarları silinsin mi?')) return;
  try{
    await fetch('/api/reset',{method:'POST'});
    showMsg('cfgMsg','Ayarlar sıfırlandı. Cihaz yeniden başlıyor...','info');
    setTimeout(loadConfig,2500);
  }catch(e){showMsg('cfgMsg','Hata: '+e,'err');}
}

function renderReport(txt){
  lastReportRaw=txt||'';
  const box=$('reportBox'); box.innerHTML='';
  if(!txt){box.textContent='Henüz yapay zeka yanıtı yok.';return;}
  txt.split('\n').forEach(line=>{
    if(line.startsWith('#')){
      const h=document.createElement('h3'); h.textContent=line.slice(1); box.appendChild(h);
    }else if(line.trim()){
      const p=document.createElement('p'); p.style.marginBottom='6px'; p.textContent=line; box.appendChild(p);
    }
  });
}

function renderSvg(m){
  const box=$('svgBox');
  if(!m.curve||m.curve.length<2){box.style.display='none';return;}
  const W=640,H=190,pl=40,pr=12,pt=16,pb=28,pw=W-pl-pr,ph=H-pt-pb;
  const clamp=v=>Math.max(1,Math.min(4,v));
  const yOf=v=>pt+ph-((clamp(v)-1)/3)*ph;
  const xOf=(i,n)=>pl+(i/(n-1))*pw;
  let bandRect='';
  if(m.f1>m.f0&&m.blo>=m.f0&&m.bhi<=m.f1&&m.bhi>m.blo){
    const bx1=pl+((m.blo-m.f0)/(m.f1-m.f0))*pw;
    const bx2=pl+((m.bhi-m.f0)/(m.f1-m.f0))*pw;
    bandRect=`<rect x="${bx1.toFixed(1)}" y="${pt}" width="${(bx2-bx1).toFixed(1)}" height="${ph}" fill="#ffd00018"/>`;
  }
  const pts=m.curve.map((v,i)=>`${xOf(i,m.curve.length).toFixed(1)},${yOf(v/100).toFixed(1)}`).join(' ');
  const y2=yOf(2).toFixed(1),y15=yOf(1.5).toFixed(1),y3=yOf(3).toFixed(1);
  box.innerHTML=`<svg viewBox="0 0 ${W} ${H}" style="width:100%;height:auto;display:block">
    ${bandRect}
    <line x1="${pl}" y1="${y3}" x2="${W-pr}" y2="${y3}" stroke="#2c3240" stroke-dasharray="3,3"/>
    <line x1="${pl}" y1="${y2}" x2="${W-pr}" y2="${y2}" stroke="#2ee07f88" stroke-dasharray="4,3"/>
    <line x1="${pl}" y1="${y15}" x2="${W-pr}" y2="${y15}" stroke="#2c3240" stroke-dasharray="2,4"/>
    <rect x="${pl}" y="${pt}" width="${pw}" height="${ph}" fill="none" stroke="#3c4456"/>
    <polyline fill="none" stroke="#ffd000" stroke-width="2.4" points="${pts}"/>
    <text x="6" y="${pt+6}" fill="#949eae" font-size="11">4.0</text>
    <text x="6" y="${Number(y2)+4}" fill="#2ee07f" font-size="11">2.0</text>
    <text x="6" y="${pt+ph}" fill="#949eae" font-size="11">1.0</text>
    <text x="${pl}" y="${H-6}" fill="#949eae" font-size="11">${(m.f0/1000).toFixed(3)} MHz</text>
    <text x="${W-pr}" y="${H-6}" text-anchor="end" fill="#949eae" font-size="11">${(m.f1/1000).toFixed(3)} MHz</text>
  </svg>`;
  box.style.display='block';
}

async function loadLast(){
  try{
    const r=await fetch('/api/last'); const d=await r.json();
    const g=$('measGrid'); g.innerHTML='';
    if(!d.hasData){
      $('svgBox').style.display='none';
      g.innerHTML='<div class="stat"><div class="k">Durum</div><div class="v">Ölçüm bekleniyor</div></div>';
      renderReport(d.reply||''); return;
    }
    const items=[];
    if(d.src==='ant'){
      items.push(['Bant / Mod', `${d.band} (${d.mode})`]);
      items.push(['Hedef SWR', Number(d.tswr).toFixed(2), d.tswr<=1.5?'good':d.tswr>2?'warn':'']);
      items.push(['En İyi SWR', `${Number(d.bswr).toFixed(2)} @ ${(d.fd/1000).toFixed(3)} MHz`, d.bswr<=1.5?'good':'']);
      items.push(['Empedans', `${Number(d.tr).toFixed(1)} ${d.tx>=0?'+':'-'} j${Math.abs(d.tx).toFixed(1)} Ω`]);
      items.push(['2:1 Genişlik', d.bw>0?`${d.bw} kHz`:'-']);
      items.push(['Kalibrasyon', `${d.cal} (${d.z0} Ω)`]);
    }else if(d.src==='tune'){
      items.push(['Canlı Frekans', `${(d.ft/1000).toFixed(3)} MHz`]);
      items.push(['SWR', Number(d.tswr).toFixed(2), d.tswr<=1.5?'good':d.tswr>2?'warn':'']);
      items.push(['Empedans', `${Number(d.tr).toFixed(1)} ${d.tx>=0?'+':'-'} j${Math.abs(d.tx).toFixed(1)} Ω`]);
      items.push(['En İyi SWR', Number(d.bswr).toFixed(2)]);
    }
    if(d.hasCab){
      items.push(['Koaks', `${d.cab} (${Number(d.clen).toFixed(1)} m)`]);
      items.push(['Uzak Uç', d.cst, d.cst==='SHORT'?'warn':'good']);
    }
    if(d.hasS21){
      items.push(['S21 İşaretçi', `${Number(d.s21MkDb).toFixed(1)} dB`, d.s21MkDb>-3?'good':'']);
      items.push(['S21 Max / Min', `${Number(d.s21MaxDb).toFixed(1)} / ${Number(d.s21MinDb).toFixed(1)} dB`]);
      items.push(['-3dB Genişlik', d.s21Bw>0?`${d.s21Bw} kHz`:'-']);
    }
    if(d.hasTdr){
      items.push(['TDR Tepe', `${Number(d.tdrDist).toFixed(2)} m`, 'warn']);
      items.push(['Yansıma', `${Number(d.tdrRefl).toFixed(0)}% (${d.tdrKind})`]);
    }
    if(d.hasMatch){
      const su=d.mType==='HP'?'pF':'nH', pu=d.mType==='HP'?'nH':'pF';
      items.push(['L-Ağı Tip', `${d.mType} (Q=${Number(d.mQ).toFixed(2)})`]);
      items.push(['Seri / Paralel', `${Number(d.mS).toFixed(1)} ${su} / ${Number(d.mP).toFixed(1)} ${pu}`, 'good']);
    }
    if(d.hasLc){
      if(d.lcKind==='XTAL'){
        items.push(['Kristal Fs / Fp', `${(d.lcU0/1000).toFixed(4)} / ${(d.lcU1/1000).toFixed(4)} MHz`, 'good']);
        items.push(['ESR / Q', `${Number(d.lcF0).toFixed(1)} Ω · Q=${Number(d.lcF2).toFixed(0)}`]);
      }else{
        const u=d.lcKind==='IND'?'nH':'pF';
        items.push([d.lcKind==='IND'?'Bobin (L)':'Kondansatör (C)', `${Number(d.lcF0).toFixed(1)} ${u}`, 'good']);
        items.push(['ESR / Q', `${Number(d.lcF1).toFixed(1)} Ω · Q=${Number(d.lcF3).toFixed(1)}`]);
      }
    }
    items.forEach(([k,v,c])=>{
      const el=document.createElement('div'); el.className='stat';
      const dk=document.createElement('div'); dk.className='k'; dk.textContent=k;
      const dv=document.createElement('div'); dv.className='v'+(c?' '+c:''); dv.textContent=v;
      el.appendChild(dk); el.appendChild(dv);
      g.appendChild(el);
    });
    renderSvg(d);
    renderReport(d.reply||'');
  }catch(e){showMsg('lastMsg','Veri okunamadı: '+e,'err');}
}

async function reanalyze(){
  const b=$('reBtn'); b.disabled=true; b.textContent='Analiz ediliyor...';
  showMsg('lastMsg','Son ölçüm tekrar yorumlanıyor...','info');
  try{
    const r=await fetch('/api/reanalyze',{method:'POST'}); const d=await r.json();
    if(d.ok){ renderReport(d.reply); showMsg('lastMsg','Güncel AI raporu alındı ('+d.ms+' ms).','ok'); }
    else showMsg('lastMsg','Hata: '+(d.err||'bilinmeyen'),'err');
  }catch(e){showMsg('lastMsg','İstek hatası: '+e,'err');}
  b.disabled=false; b.textContent='Tarayıcıdan Tekrar Yorumla';
}

function copyReport(){
  if(!lastReportRaw) return;
  navigator.clipboard.writeText(lastReportRaw).then(()=>showMsg('lastMsg','Rapor panoya kopyalandı.','ok'));
}

function uploadOta(){
  const fi=$('otaFile');
  if(!fi.files||!fi.files.length){ showMsg('otaMsg','Önce derlenmiş .bin dosyasını seçin.','err'); return; }
  if(!confirm('ESP32-C3 kablosuz güncellenecek ve yeniden başlayacak. Devam edilsin mi?')) return;
  const b=$('otaBtn'); b.disabled=true;
  $('otaBar').style.display='block'; $('otaFill').style.width='0%';
  showMsg('otaMsg','Yazılım yükleniyor, cihazı kapatmayın...','info');
  const fd=new FormData(); fd.append('firmware',fi.files[0]);
  const xhr=new XMLHttpRequest();
  xhr.open('POST','/api/ota',true);
  xhr.upload.onprogress=e=>{ if(e.lengthComputable) $('otaFill').style.width=Math.round(e.loaded*100/e.total)+'%'; };
  xhr.onload=()=>{
    b.disabled=false;
    try{
      const d=JSON.parse(xhr.responseText);
      if(d.ok){ $('otaFill').style.width='100%'; showMsg('otaMsg','OTA güncelleme başarılı! ESP32-C3 yeniden başlıyor (5 sn)...','ok'); }
      else showMsg('otaMsg','OTA hatası: '+(d.err||'bilinmeyen'),'err');
    }catch(e){ showMsg('otaMsg','Yanıt hatası: '+xhr.status,'err'); }
  };
  xhr.onerror=()=>{ b.disabled=false; showMsg('otaMsg','Ağ bağlantısı koptu.','err'); };
  xhr.send(fd);
}

async function loadHistory(){
  try{
    const r=await fetch('/api/history'); histData=await r.json();
    if(!Array.isArray(histData)) histData=[];
    const sa=$('cmpA'), sb=$('cmpB'), lst=$('histList');
    sa.innerHTML=''; sb.innerHTML=''; lst.innerHTML='';
    if(!histData.length){
      $('cmpGrid').innerHTML=''; $('cmpSvg').style.display='none';
      lst.textContent='Henüz kayıtlı ölçüm yok. NanoVNA-H4 üzerinden AI Analiz çalıştırın.';
      return;
    }
    const rev=[...histData].reverse();
    rev.forEach((h,idx)=>{
      const lbl=`#${h.id} ${h.band||h.src} · SWR ${Number(h.tswr||0).toFixed(2)} (${(h.fd/1000||0).toFixed(3)} MHz)`;
      const oa=document.createElement('option'); oa.value=idx; oa.textContent=lbl; sa.appendChild(oa);
      const ob=document.createElement('option'); ob.value=idx; ob.textContent=lbl; sb.appendChild(ob);
      const row=document.createElement('div'); row.className='hrow';
      row.innerHTML=`<div><span class="tag">#${h.id} ${(h.src||'').toUpperCase()}</span> <b>${h.band||'-'}</b> &middot; Hedef SWR ${Number(h.tswr||0).toFixed(2)} &middot; En İyi ${Number(h.bswr||0).toFixed(2)} @ ${(h.fd/1000||0).toFixed(3)} MHz${h.extra?'<div class="hint">'+h.extra+'</div>':''}</div>`;
      lst.appendChild(row);
    });
    if(rev.length>=2){ sa.value='1'; sb.value='0'; } else { sa.value='0'; sb.value='0'; }
    renderCompare();
  }catch(e){ showMsg('histMsg','Geçmiş okunamadı: '+e,'err'); }
}

function renderCompare(){
  const rev=[...histData].reverse();
  const a=rev[parseInt($('cmpA').value,10)], b=rev[parseInt($('cmpB').value,10)];
  const g=$('cmpGrid'), box=$('cmpSvg');
  if(!a||!b){ g.innerHTML=''; box.style.display='none'; return; }
  const dSwr=(b.tswr-a.tswr), dBest=(b.bswr-a.bswr), dDip=(b.fd-a.fd);
  const stats=[
    ['Hedef SWR (A → B)', `${a.tswr.toFixed(2)} → ${b.tswr.toFixed(2)} (${dSwr>=0?'+':''}${dSwr.toFixed(2)})`, dSwr<=0?'good':'warn'],
    ['En İyi SWR (A → B)', `${a.bswr.toFixed(2)} → ${b.bswr.toFixed(2)} (${dBest>=0?'+':''}${dBest.toFixed(2)})`, dBest<=0?'good':'warn'],
    ['Rezonans Kayması', `${dDip>=0?'+':''}${dDip} kHz`, ''],
  ];
  g.innerHTML='';
  stats.forEach(([k,v,c])=>{
    const el=document.createElement('div'); el.className='stat';
    el.innerHTML=`<div class="k">${k}</div><div class="v ${c}">${v}</div>`;
    g.appendChild(el);
  });
  const ca=a.curve||[], cb=b.curve||[];
  if(ca.length<2 && cb.length<2){ box.style.display='none'; return; }
  const W=640,H=200,pl=40,pr=12,pt=16,pb=28,pw=W-pl-pr,ph=H-pt-pb;
  const clamp=v=>Math.max(1,Math.min(4,v));
  const yOf=v=>pt+ph-((clamp(v)-1)/3)*ph;
  const toPts=arr=>arr.map((v,i)=>`${(pl+(i/(arr.length-1))*pw).toFixed(1)},${yOf(v/100).toFixed(1)}`).join(' ');
  const y2=yOf(2).toFixed(1);
  box.innerHTML=`<svg viewBox="0 0 ${W} ${H}" style="width:100%;height:auto;display:block">
    <line x1="${pl}" y1="${y2}" x2="${W-pr}" y2="${y2}" stroke="#2ee07f88" stroke-dasharray="4,3"/>
    <rect x="${pl}" y="${pt}" width="${pw}" height="${ph}" fill="none" stroke="#3c4456"/>
    ${ca.length>=2?`<polyline fill="none" stroke="#00e0ff" stroke-width="2.4" points="${toPts(ca)}"/>`:''}
    ${cb.length>=2?`<polyline fill="none" stroke="#ff9e1b" stroke-width="2.4" stroke-dasharray="6,3" points="${toPts(cb)}"/>`:''}
    <text x="6" y="${pt+6}" fill="#949eae" font-size="11">4.0</text>
    <text x="6" y="${Number(y2)+4}" fill="#2ee07f" font-size="11">2.0</text>
    <text x="6" y="${pt+ph}" fill="#949eae" font-size="11">1.0</text>
    <text x="${pl+6}" y="${pt+14}" fill="#00e0ff" font-size="11">━ A: #${a.id} ${a.band}</text>
    <text x="${pl+140}" y="${pt+14}" fill="#ff9e1b" font-size="11">┅ B: #${b.id} ${b.band}</text>
    <text x="${pl}" y="${H-6}" fill="#949eae" font-size="11">${((b.f0||a.f0)/1000).toFixed(3)} MHz</text>
    <text x="${W-pr}" y="${H-6}" text-anchor="end" fill="#949eae" font-size="11">${((b.f1||a.f1)/1000).toFixed(3)} MHz</text>
  </svg>`;
  box.style.display='block';
}

async function clearHistory(){
  if(!confirm('Tüm kayıtlı ölçüm geçmişi silinsin mi?')) return;
  try{
    await fetch('/api/history/clear',{method:'POST'});
    showMsg('histMsg','Ölçüm geçmişi temizlendi.','ok');
    loadHistory();
  }catch(e){ showMsg('histMsg','Hata: '+e,'err'); }
}

loadConfig();
</script>
</body>
</html>
)rawliteral";
