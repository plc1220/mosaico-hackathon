// Physical board companion. Agora credentials are read only by this process.
const http = require('node:http');
const fs = require('node:fs');
const path = require('node:path');
const {streamBoard} = require('./iris.cjs');
const {randomUUID} = require('node:crypto');
const {RtcRole,RtcTokenBuilder} = require('agora-token');
const port=Number(process.env.EXPLORER_PORT || 4785);
const origin='http://127.0.0.1:'+port;
const fields=['AGORA_APP_ID','AGORA_APP_CERTIFICATE'];
const sessions=new Map();
const routes=new Map([['/','companion.html'],['/serial.js','serial.js'],['/voice.js','voice.js'],['/game.html','little-explorer.html'],['/rtc.js','node_modules/agora-rtc-sdk-ng/AgoraRTC_N-production.js']]);
const mime={'.html':'text/html; charset=utf-8','.js':'text/javascript','.mjs':'text/javascript','.wasm':'application/wasm','.bin':'application/octet-stream'};
function reply(res,code,obj){res.writeHead(code,{'Content-Type':'application/json','Cache-Control':'no-store'});res.end(JSON.stringify(obj))}
const {AgoraClient,Agent,Area,DeepgramSTT,OpenAI,MiniMaxTTS}=require('agora-agents');
const sessionLimit=Math.max(10,Math.min(540,Number(process.env.EXPLORER_VOICE_SECONDS)||540));
async function leave(id){
 const session=sessions.get(id);if(!session)return;
 await session.client.stopAgent(session.agent);
 clearTimeout(session.timer);sessions.delete(id);
}
http.createServer(async(req,res)=>{
 if(req.headers.host!==new URL(origin).host)return reply(res,403,{error:'Loopback only'});
 const url=new URL(req.url,origin);
 if(req.method==='GET'&&routes.has(url.pathname)){
  const filename=path.join(__dirname,routes.get(url.pathname));
  res.setHeader('Content-Type',mime[path.extname(filename)]);return fs.createReadStream(filename).on('error',()=>{res.statusCode=404;res.end()}).pipe(res);
 }
 if(req.method!=='POST'||req.headers.origin!==origin)return reply(res,403,{error:'Local app required'});
 if(url.pathname==='/board/events')return streamBoard(res);
 try{
  if(url.pathname==='/voice/start'){
   if(!fields.every(key=>process.env[key]))return reply(res,503,{error:'Lumo voice needs an Agora project. Configure the local server using the setup guide.'});
   const id=randomUUID(),channel='explorer-'+id,uid=1001,agentUid=1002;
   const token=u=>RtcTokenBuilder.buildTokenWithUid(process.env.AGORA_APP_ID,process.env.AGORA_APP_CERTIFICATE,channel,u,RtcRole.PUBLISHER,600,600);
   const client=new AgoraClient({area:Area.US,appId:process.env.AGORA_APP_ID,appCertificate:process.env.AGORA_APP_CERTIFICATE});
   const greeting='Hello, explorer! What did you notice today?';
   const agent=new Agent({client,instructions:'You are Lumo, a friendly owl helping a primary-school explorer. Answer the question directly in one or two short sentences. You cannot see their photo. Ask what they observed when needed.',greeting})
    .withStt(new DeepgramSTT({model:'nova-3',language:'en'}))
    .withLlm(new OpenAI({model:'gpt-4o-mini',greetingMessage:greeting,maxHistory:12}))
    .withTts(new MiniMaxTTS({model:'speech_2_6_turbo',voiceId:'English_captivating_female1'}));
   const agentId=await agent.createSession({channel,agentUid:String(agentUid),remoteUids:[String(uid)],idleTimeout:30,expiresIn:sessionLimit,debug:false}).start();
   sessions.set(id,{client,agent:agentId,timer:setTimeout(()=>leave(id).catch(()=>{}),sessionLimit*1000)});
   return reply(res,200,{id,durationSeconds:sessionLimit,appId:process.env.AGORA_APP_ID,channel,uid,token:token(uid)});
  }
  if(url.pathname==='/voice/stop'){await leave(url.searchParams.get('id'));return reply(res,200,{ok:true})}
  return reply(res,404,{error:'Unknown action'});
 }catch(e){return reply(res,502,{error:/^Agora /.test(e.message)?e.message:'Voice service unavailable'})}
}).listen(port,'127.0.0.1',()=>console.log('Little Explorer is running at '+origin));
