'use strict';
const node=id=>document.getElementById(id);
let state=null,accessKey='',working=false,testing=false,scanning=false,finished=false,networkEdited=false,polling=false;
let testRevision=0,testRequestPending=false;
const apEditor=window.createApPasswordEditor({saved:password=>{accessKey=password;node('ap_password').textContent=password;},locked:()=>working||testing});
try{const t=localStorage.getItem('theme');if(t==='dark'||t==='light')document.documentElement.dataset.theme=t;}catch(_){}
async function request(path,values){
 let response,result;
 try{response=await fetch(path,{method:values===undefined?'GET':'POST',cache:'no-store',headers:values===undefined?{}:{'Content-Type':'application/x-www-form-urlencoded;charset=UTF-8','X-ESP32MIC-CSRF':'1'},body:values===undefined?undefined:new URLSearchParams(values),signal:AbortSignal.timeout(8000)});
 result=await response.json();
 }catch(cause){const error=new Error('Connection interrupted. Rejoin the device Wi-Fi and try again.');error.transport=true;throw error;}
 if(!response.ok||!result.ok)throw new Error(result.error||'Request failed. Try again.');
 return result;
}
function message(id,text,error=false){node(id).textContent=text;node(id).classList.toggle('error',error);}
function controls(){
 if(!state)return;
 node('fallback').textContent=`Wi-Fi unavailable? Join ${state.ap_name} to open controls. Streaming resumes when Wi-Fi returns.`;
 node('choices').disabled=working;
 node('ssid').disabled=testing;node('password').disabled=testing;
 node('scan').disabled=scanning||testing;node('connect').disabled=testing||scanning;
 for(const button of node('networks').querySelectorAll('button')){
  button.disabled=working||testing||scanning;
  button.setAttribute('aria-pressed',String(button.dataset.ssid===node('ssid').value));
 }
 node('finish').disabled=testing||(networkEdited||(!state.ssid&&state.test_state!=='connected'));
 node('later').hidden=state.complete;
}
async function poll(){
 if(finished||polling||scanning)return;
 polling=true;
 const revision=testRevision,submitting=testRequestPending;
 try{
  const next=await request('/api/setup');
  // A response started before the current Connect request cannot describe it.
  if(revision!==testRevision||submitting||testRequestPending)return;
  const previousTest=state&&state.test_state;
  if(!state){
   state=next;
   node('board_name').textContent=next.board_name;
   node('microphone').value=String(next.mic_format??0);
   node('ssid').value=next.ssid;
   node('intro').textContent=next.complete?'MaTouch Wi-Fi configuration.':'Welcome. Set up your device.';
   node('finish').textContent=next.complete?'Save changes':'Finish setup';
   node('cancel').hidden=!next.complete;
   node('ap_name').textContent=next.ap_name;
   node('access_details').open=true;
   testing=['queued','connecting','connected'].includes(next.test_state);
   try{const access=await request('/api/setup/access',{});accessKey=access.password;node('ap_password').textContent=accessKey;apEditor.confirmed(accessKey);}catch(_){node('ap_password').textContent='Could not load. Reload before finishing.';}
   message('feedback','');
  }else state=next;
  if(testing||next.test_state==='error'&&previousTest!=='error'){
   if(next.test_state==='connected'){
    testing=false;networkEdited=false;node('password').value='';message('wifi_status','Connected. Finish setup to save this network.');
   }else if(next.test_state==='error'){
    testing=false;networkEdited=true;message('wifi_status',next.test_error==='trial_expired'?'Connection test expired. Test Wi-Fi again before saving.':'Could not connect. Check the network and password, then retry.',true);
   }else message('wifi_status','Connecting… If disconnected, rejoin the device Wi-Fi and reopen this page.');
  }
  controls();
 }catch(_){if(!state)message('feedback','Could not load settings. Retrying…',true);else if(testing)message('wifi_status',`Reconnecting… If needed, join ${state.ap_name} and open 192.168.4.1.`);}
 finally{polling=false;}
}
async function scan(){
 if(scanning||testing)return;
 scanning=true;controls();message('wifi_status','Searching for Wi-Fi…');
 try{
  // Never repeat POST after a lost acknowledgement: the scan may be running.
  const deadline=Date.now()+45000;
  try{await request('/api/setup/scan',{});}catch(e){if(!e.transport)throw e;}
  let result;
  while(Date.now()<deadline){
   await new Promise(r=>setTimeout(r,700));
   try{
    result=await request('/api/setup/scan');
    if(!result.scanning)break;
   }catch(e){
    if(!e.transport)throw e;
    message('wifi_status','Searching… waiting for the device Wi-Fi connection.');
   }
  }
  if(!result||result.scanning)throw new Error('Search timed out. Rejoin the device Wi-Fi and try again.');
  const list=node('networks');list.replaceChildren();
  const seen=new Set();
  for(const ap of result.aps||[]){
   if(!ap.ssid||seen.has(ap.ssid))continue;seen.add(ap.ssid);
   const button=document.createElement('button');button.type='button';button.className='network-choice';button.dataset.ssid=ap.ssid;
   const name=document.createElement('span');name.textContent=ap.ssid;
   const security=document.createElement('small');security.textContent=ap.secure?'Secured':'Open';button.append(name,security);
   button.onclick=()=>{
    if(node('ssid').value!==ap.ssid)node('password').value='';
    node('ssid').value=ap.ssid;networkEdited=true;controls();
    message('wifi_status',ap.secure?'Enter the password, then connect.':'Open network selected. Press Connect.');
    if(ap.secure)node('password').focus();
   };
   list.append(button);
  }
  list.hidden=!seen.size;
  message('wifi_status',seen.size?'Tap your Wi-Fi network below the name field.':'No networks found. Enter the name manually or try again.');
 }catch(e){message('wifi_status',e.message,true);}finally{scanning=false;controls();}
}
async function connect(){
 if(testing||scanning)return;
 const ssid=node('ssid').value,password=node('password').value;
 if(!ssid||new TextEncoder().encode(ssid).length>32){message('wifi_status','Enter a Wi-Fi name (up to 32 bytes).',true);return;}
 if(password.length&&password.length<8){message('wifi_status','Use at least 8 characters, or leave blank for an open network.',true);return;}
 ++testRevision;testRequestPending=true;testing=true;controls();message('wifi_status','Connecting…');
 try{await request('/api/setup/connect',{ssid,password});}catch(e){testing=false;message('wifi_status',e.message,true);controls();}
 finally{testRequestPending=false;}
}
async function finish(later=false){
 if(!state||working||testing||apEditor.busy())return;
 if(apEditor.dirty()){message('feedback','Save or cancel the device Wi-Fi password change first.',true);return;}
 if(!accessKey){message('feedback','Reload to get your direct Wi-Fi password before finishing.',true);return;}
 if(state.complete&&!networkEdited&&state.test_state!=='connected'){message('feedback','No settings changed.');return;}
 working=true;controls();message('feedback','Saving…');
 try{
  await request('/api/setup',{allow_offline:later?'1':'0'});
  finished=true;node('setup_form').hidden=true;node('done').hidden=false;
  node('done_note').textContent=state.complete?'Wi-Fi settings saved.':'Setup complete. Other settings are in the main UI.';
  node('done_access').textContent=`Direct access: ${state.ap_name} · Password: ${accessKey}. `+(!state.complete?'The setup network will now require this password. Reconnect if needed.':'');
  const link=node('open_controls');
  link.href=state.complete?'/':state.connected&&state.ip!=='0.0.0.0'?`http://${state.ip}/`:'/';
  if(!state.complete&&state.connected)node('done_note').textContent+=' To use the home-network address, reconnect your phone to that Wi-Fi.';
 }catch(e){message('feedback',e.message||'Could not confirm save. Reload to check settings.',true);}
 finally{working=false;controls();}
}

for(const id of ['ssid','password'])node(id).addEventListener('input',()=>{networkEdited=true;controls();});
node('show_password').onclick=()=>{const show=node('password').type==='password';node('password').type=show?'text':'password';node('show_password').textContent=show?'Hide':'Show';node('show_password').setAttribute('aria-pressed',String(show));};
node('copy_access').onclick=async()=>{
 const text=`${state.ap_name}\nPassword: ${accessKey}\nhttp://192.168.4.1`;
 try{
  if(!accessKey)throw Error();
  if(navigator.clipboard)await navigator.clipboard.writeText(text);
  else{
   const input=document.createElement('textarea');input.value=text;input.readOnly=true;input.style.position='fixed';input.style.opacity='0';document.body.append(input);input.select();input.setSelectionRange(0,text.length);
   const copied=document.execCommand('copy');input.remove();node('copy_access').focus();if(!copied)throw Error();
  }
  message('copy_status','Copied.');
 }catch(_){message('copy_status','Copy the network name and password shown above.');}
};
node('scan').onclick=scan;node('connect').onclick=connect;
node('setup_form').onsubmit=e=>{e.preventDefault();finish();};node('later').onclick=()=>finish(true);
poll().finally(()=>setInterval(poll,1500));

window.addEventListener('beforeunload',event=>{if(!finished&&networkEdited){event.preventDefault();event.returnValue='';}});
