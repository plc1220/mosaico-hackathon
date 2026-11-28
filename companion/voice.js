let client, mic, session, sdk, expiryTimer, joining=false;
const get=id=>document.getElementById(id);
async function endVoice(){
 clearTimeout(expiryTimer);
 if(mic){mic.stop();mic.close();mic=null}
 if(client){await client.leave().catch(()=>{});client=null}
 if(session){const id=session;session=null;await fetch('/voice/stop?id='+id,{method:'POST',keepalive:true}).catch(()=>{})}
 get('startVoice').hidden=false;get('endVoice').hidden=true;
}
get('startVoice').onclick=async()=>{
 if(joining)return;joining=true;get('startVoice').disabled=true;get('closePanel').disabled=true;
 try{
  get('voiceStatus').textContent='Connecting your microphone…';
  if(!sdk)sdk=new Promise((resolve,reject)=>{const script=document.createElement('script');script.src='/rtc.js';script.onload=resolve;script.onerror=()=>reject(Error('Could not load Agora RTC'));document.head.append(script)}).catch(e=>{sdk=null;throw e});
  await sdk;mic=await AgoraRTC.createMicrophoneAudioTrack();
  const res=await fetch('/voice/start',{method:'POST'}), info=await res.json();if(!res.ok)throw Error(info.error);
  session=info.id;
  expiryTimer=setTimeout(async()=>{await endVoice();get('voiceStatus').textContent='Voice ended.'},info.durationSeconds*1000);
  client=AgoraRTC.createClient({mode:'rtc',codec:'vp8'});
  client.on('user-published',async(user,kind)=>{if(kind==='audio'&&client){await client.subscribe(user,kind);user.audioTrack.play()}});
  await client.join(info.appId,info.channel,info.token,info.uid);
  await client.publish(mic);
  get('voiceStatus').textContent='Microphone on · speaking with Lumo';get('startVoice').hidden=true;get('endVoice').hidden=false;
 }catch(e){await endVoice();get('voiceStatus').textContent=e.message}
 finally{joining=false;get('startVoice').disabled=false;get('closePanel').disabled=false}
};
get('endVoice').onclick=async()=>{await endVoice();get('voiceStatus').textContent='Voice ended.'};
window.addEventListener('pagehide',()=>{if(session)navigator.sendBeacon('/voice/stop?id='+session)});
