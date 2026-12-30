#pragma once
#include <Arduino.h>
static const char BIRDNET_PAGE[] PROGMEM=R"HTML(<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>BirdNET-Go screen results</title>
<style>body{margin:0;background:#0b1420;color:#e6eff8;font:16px system-ui}main{max-width:620px;margin:40px auto;padding:24px}section{background:#152335;border:1px solid #2a3f55;border-radius:18px;padding:24px}h1{font-size:26px}a{color:#77d9bd}label{display:block;margin:20px 0 6px}input{box-sizing:border-box;width:100%;padding:12px;border:1px solid #466078;border-radius:9px;background:#0b1420;color:inherit;font:inherit}button{background:#59d9b5;border:0;border-radius:9px;padding:12px 22px;font-weight:bold;margin-top:22px}small,p{color:#b3c5d9;line-height:1.6}#feedback{white-space:pre-wrap}</style>
<main><a href="/">Back to device controls</a><h1>BirdNET-Go screen results</h1>
<section><p>The ESP32 subscribes directly to new detection events from BirdNET-Go.</p>
<form id="form"><label for="server">BirdNET-Go address on your Windows PC</label>
<input id="server" placeholder="http://192.168.1.100:8080" maxlength="159" autocomplete="off">
<small>Use your PC's LAN IPv4 address, not localhost and not this ESP32's address. Leave empty to disable.</small>
<label for="source">Audio source URL (optional)</label><input id="source" maxlength="191" placeholder="rtsp://ESP32-IP:8554/audio1" autocomplete="off">
<small>Must exactly match the source URL in BirdNET-Go. Empty uses this board's current IP with /audio1.</small>
<br><button id="save">Save connection</button></form><p id="feedback" role="status">Loading...</p>
<p>Open TCP port 8080 for BirdNET-Go on your private Windows network if needed. BirdNET-Go must listen on the LAN, not just 127.0.0.1. The screen waits for the next new detection; it does not load historical records. An API requiring login is reported as an error.</p></section></main>
<script>
const server=document.getElementById('server'),source=document.getElementById('source'),feedback=document.getElementById('feedback');
async function load(){try{const r=await fetch('/api/matouch/events',{cache:'no-store'});const j=await r.json();if(!r.ok)throw Error(j.error||'Request failed');server.value=j.server;source.value=j.source;feedback.textContent='Event connection: '+j.status;}catch(e){feedback.textContent=e.message;}}
document.getElementById('form').onsubmit=async e=>{e.preventDefault();document.getElementById('save').disabled=true;try{const r=await fetch('/api/matouch/events',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded','X-ESP32MIC-CSRF':'1'},body:new URLSearchParams({server:server.value,source:source.value})});const j=await r.json();if(!r.ok||!j.ok)throw Error(j.error||'Save failed');feedback.textContent='Saved. The board will connect to the event stream. Reload this page to check connection status.';}catch(e){feedback.textContent=e.message;}finally{document.getElementById('save').disabled=false;}};load();
</script></html>)HTML";
