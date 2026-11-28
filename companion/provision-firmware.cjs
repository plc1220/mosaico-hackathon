// Generate a private, expiring demo build. No network requests are made.
const fs = require('node:fs');
const path = require('node:path');
const { randomUUID } = require('node:crypto');
const { RtcRole, RtcTokenBuilder } = require('agora-token');
const { AgoraClient, Agent, Area, DeepgramSTT, MiniMaxTTS, OpenAI } = require('agora-agents');

async function provision() {
  const appId = process.env.AGORA_APP_ID, certificate = process.env.AGORA_APP_CERTIFICATE;
  if (![appId, certificate].every(v => /^[a-f0-9]{32}$/i.test(v))) throw Error('Missing Agora setup');
  const channel = 'lumo-' + randomUUID(), ttl = 43200;
  const client = new AgoraClient({ area: Area.US, appId, appCertificate: certificate });
  const greeting = 'Hello, explorer! What did you notice today?';
  const agent = new Agent({client, greeting, instructions: 'You are Lumo, a friendly owl. Answer the child directly in one or two short sentences. Ask what they saw if you need a description.'})
    .withStt(new DeepgramSTT({model:'nova-3',language:'en'}))
    .withLlm(new OpenAI({model:'gpt-4o-mini',greetingMessage:greeting,maxHistory:12}))
    .withTts(new MiniMaxTTS({model:'speech_2_6_turbo',voiceId:'English_captivating_female1'}));
  const rtcToken = uid => RtcTokenBuilder.buildTokenWithUid(appId, certificate, channel, uid, RtcRole.PUBLISHER, ttl, ttl);
  // Intercept the SDK at its transport boundary to serialize the same managed voice profile.
  client.agents.start = async ({appid, ...body}) => {
    const fields = {app:appid, channel, child:rtcToken(1001), body:JSON.stringify(body),
      auth:'agora token='+RtcTokenBuilder.buildTokenWithRtm(appId,certificate,channel,'123456',RtcRole.PUBLISHER,ttl,ttl)};
    const expires = Math.floor(Date.now()/1000)+ttl;
    const header = Object.entries(fields).map(([k,v])=>'static const char lumo_'+k+'[] = '+JSON.stringify(v)+';').join('\n');
    const output = path.resolve(__dirname,'../build/lumo_demo.h');
    const temp = output+'.'+randomUUID();
    fs.writeFileSync(temp,header+'\n#define LUMO_EXPIRES '+expires+'LL\n',{mode:0o600});
    fs.renameSync(temp,output);
    console.log('Demo voice expires '+new Date(expires*1000).toISOString());
    return {agent_id:'offline'};
  };
  await agent.createSession({channel,name:channel,agentUid:'123456',remoteUids:['1001'],token:rtcToken(123456),idleTimeout:15}).start();
}
provision().catch(()=>{console.error('Could not prepare offline voice configuration');process.exitCode=1});
