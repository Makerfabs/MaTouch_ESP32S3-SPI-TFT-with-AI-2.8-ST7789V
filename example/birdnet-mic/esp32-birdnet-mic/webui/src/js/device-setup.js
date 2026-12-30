
let deviceSetupState=null,directAccessLoaded=false,directAccessLoading=false;
document.getElementById('networksec').addEventListener('toggle',function(){
 if(this.open)loadDirectAccess();
});
function renderDeviceSetup(j){
 const s=j.setup;if(!s)return;deviceSetupState=s;
 const apStatus=s.ap_active?(!s.complete?'Active · Setup':s.connected?'Active · Backup access':'Active · Home Wi-Fi unavailable'):'Off · Available as backup';
 document.getElementById('home_wifi_status').textContent=s.connected?'Connected · '+s.ip:'Not connected';
 document.getElementById('home_wifi_network_row').hidden=!s.connected;
 document.getElementById('home_wifi_network').textContent=s.connected?(s.home_ssid||s.ssid):'';
 document.getElementById('device_wifi_status').textContent=apStatus;
 document.getElementById('direct_access_status').textContent=apStatus;
 document.getElementById('direct_access_name').textContent=s.ap_name;
 if(document.getElementById('networksec').open)loadDirectAccess();
 document.getElementById('device_setup_summary').textContent='MaTouch ESP32-S3 · Streaming';
 const status=document.getElementById('device_stream_status');
 status.textContent=s.connected?'Streaming':'Streaming: Waiting for Wi-Fi';status.className=s.connected?'':'warn';
}
async function loadDirectAccess(){
 if(!deviceSetupState||directAccessLoaded||directAccessLoading)return;
 directAccessLoading=true;
 const message=document.getElementById('direct_access_password');
 try{
  const response=await mutationFetch('/api/setup/access','');const result=await response.json();
  if(!response.ok||!result.ok)throw Error();
  message.textContent=result.password;directAccessLoaded=true;window.deviceApPassword?.confirmed(result.password);
 }catch(_){message.textContent='Could not load. Reopen Network to retry.';}
 finally{directAccessLoading=false;}
}

