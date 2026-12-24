'use strict';
const $ = s => document.querySelector(s);
const content = $('#content');
const maxInputs = 8;
let cfg, status, page='overview', dirty=false, busy=false, polling=false, suspended=false;
const fnNames={spill_sang:'Spill / stopp lyd',spill_sang_fra_kort:'Spill fra kort-ID',qlc_input:'QLC+ OSC'};
const clone=x=>JSON.parse(JSON.stringify(x));

function el(tag,cls,text) {
  const x=document.createElement(tag);
  if(cls)x.className=cls;
  if(text!==undefined)x.textContent=text;
  return x;
}
function append(parent,...children){children.forEach(x=>parent.append(x));return parent;}
function btn(text,cls,fn){const b=el('button',cls,text);b.type='button';b.onclick=fn;return b;}
function announce(text,error=false){const n=$('#notice');n.hidden=!text;n.textContent=text||'';n.className=error?'error':'';}
function markDirty(){
  dirty=true;
  updateSavebar();
  document.querySelectorAll('.test').forEach(b=>b.disabled=true);
}
function updateSavebar(){
  $('#savebar').hidden=!dirty;
  $('#dirtytext').textContent=busy?'Lagrer …':'Ulagrede endringer';
  $('#discard').disabled=busy;
  $('#save').disabled=busy;
  content.inert=busy;
}
function field(label,control,hint){const w=el('label','field');append(w,el('span','',label),control);if(hint)w.append(el('small','',hint));return w;}
function input(label,val,change,opt={}){
  const x=el('input');
  x.type=opt.type||'text';x.value=val??'';
  if(opt.placeholder)x.placeholder=opt.placeholder;
  if(opt.min!==undefined)x.min=opt.min;
  if(opt.max!==undefined)x.max=opt.max;
  if(opt.step!==undefined)x.step=opt.step;
  if(opt.type==='password')x.autocomplete='new-password';
  if(opt.maxLength)x.maxLength=opt.maxLength;
  x.oninput=()=>{change(x.type==='number'? (x.value===''?null:Number(x.value)):x.value);markDirty();};
  return field(label,x,opt.hint);
}
function select(label,val,choices,change){
  const x=el('select');for(const [key,name] of choices){const o=el('option','',name);o.value=key;x.append(o);}
  x.value=String(val);
  x.onchange=()=>{markDirty();change(x.value);};
  return field(label,x);
}
function check(label,val,change){
  const w=el('label','check'),x=el('input');x.type='checkbox';x.checked=!!val;
  x.onchange=()=>{change(x.checked);markDirty();};return append(w,x,el('span','',label));
}
function grid(...x){return append(el('div','grid'),...x);}
function card(title,...x){return append(el('article','card'),el('h2','',title),...x);}
function heading(title,description,action){
  const h=el('div','pagehead'), left=append(el('div'),el('h1','',title),el('p','',description));
  h.append(left);if(action)h.append(action);return h;
}
async function api(path,data){
  const opt={cache:'no-store'};
  if(data!==undefined){opt.method='POST';opt.headers={'Content-Type':'application/json','X-ELink':'1'};opt.body=JSON.stringify(data);}
  const controller=new AbortController();
  opt.signal=controller.signal;
  const timeout=setTimeout(()=>controller.abort(),8000);
  try{
    const r=await fetch(path,opt);
    if(!r.ok){let e;try{e=(await r.json()).error;}catch{}throw Error(e||'HTTP '+r.status);}
    return await r.json();
  }finally{clearTimeout(timeout);}
}
async function load(){
  try{[cfg,status]=await Promise.all([api('/api/config'),api('/api/status')]);dirty=false;announce('');render();updateStatus();}
  catch(e){announce('Kunne ikke laste E-Link: '+e.message,true);append(content,btn('Prøv igjen','primary',()=>location.reload()));}
}
function updateStatus(){
  $('#dot').className='dot'+(status.connected?' online':'');
  $('#conn').textContent=status.connected?'Tilkoblet WiFi':status.ap?'Oppsettsnett':'WiFi frakoblet';
  $('#devname').textContent=status.name;$('#devchip').textContent=status.chip+' · v'+status.version;
  if(page==='overview'){
    const cards=$('#statuscards'), list=$('#livepins');
    if(cards){cards.replaceChildren();
      const vals=[
        ['WiFi',status.connected?status.ssid||'Tilkoblet':'Oppsettsmodus'],
        ['IP-adresse',status.ip||(status.ap?'192.168.4.1':'—')],
        ['EKS-server',status.serverIp?status.serverIp+':'+status.port:'Ikke konfigurert'],
        ['GPIO',String(status.inputs.length)+' innganger'],
        ['Signal',status.connected?status.rssi+' dBm':'—'],
        ['Oppetid',Math.floor(status.uptime/3600)+'t '+Math.floor(status.uptime%3600/60)+'m']
      ];
      for(const [k,v] of vals)cards.append(append(el('div','stat'),el('small','',k),el('strong','',v)));
    }
    if(list){list.replaceChildren();if(!status.inputs.length)list.append(el('p','muted','Ingen innganger konfigurert.'));
      for(const i of status.inputs)list.append(append(el('div','pinrow'+(i.down?' down':'')),el('span','tag','GPIO '+i.pin),el('strong','',i.name),el('span','state',i.down?'Trykket':'Sluppet')));
    }
  }
  const log=$('#log');if(log){const atBottom=log.scrollTop+log.clientHeight>=log.scrollHeight-25;log.textContent=status.log.join('\n')||'Ingen hendelser.';if(atBottom)log.scrollTop=log.scrollHeight;}
}
async function tick(){
  if(polling||suspended||busy||!cfg)return;
  polling=true;try{status=await api('/api/status');updateStatus();}
  catch{$('#dot').className='dot offline';$('#conn').textContent='Mistet kontakt';}
  finally{polling=false;}
}
function defaultCommand(type='spill_sang'){
  if(type==='spill_sang_fra_kort')return [type,['min_database.db','']];
  if(type==='qlc_input')return [type,['',255]];
  return ['spill_sang',['',true,1,false,'','']];
}
function editCommand(i,key,label,index){
  const w=el('div','command'), c=i[key]||(i[key]=defaultCommand());
  const p=c[1], preview=el('code','preview',JSON.stringify(c));
  const releasePreview=el('code','preview');
  const refreshPreview=()=>{preview.textContent=JSON.stringify(c);
    if(i.mode==='momentary'){const stop=clone(c);stop[1][1]=false;releasePreview.textContent=JSON.stringify(stop);}};
  const update=(idx,value)=>{p[idx]=value;refreshPreview();};
  refreshPreview();
  w.append(el('h3','',label));
  const momentary=i.mode==='momentary';
  if(!momentary)w.append(select('EKS-funksjon',c[0],Object.entries(fnNames),v=>{i[key]=defaultCommand(v);render();}));
  else w.append(el('p','muted','Spill lyd ved trykk, stopp samme lyd ved slipp.'));
  if(c[0]==='spill_sang'){
    w.append(input('Lydfil (uten .mp3)',p[0],v=>update(0,v),{hint:'Ved stopp: tomt filnavn stopper alle lydklipp, hvis EKS støtter det.'}));
    const volume=input('Volum (%)',Math.round(p[2]*100),v=>update(2,v===null?null:v/100),{type:'number',min:0,max:100});
    w.append(momentary?volume:grid(select('Handling',p[1]?'start':'stop',[['start','Start'],['stop','Stopp']],v=>update(1,v==='start')),volume));
    w.append(check('Pause Spotify',p[3],v=>update(3,v)));
    w.append(grid(input('QLC+ scene',p[4],v=>update(4,v),{placeholder:'Ingen scene'}),input('Broadcast',p[5],v=>update(5,v),{placeholder:'Ingen broadcast'})));
  }else if(c[0]==='spill_sang_fra_kort'){
    w.append(grid(input('Kort-ID',p[1],v=>update(1,v)),input('Database',p[0],v=>update(0,v),{hint:'Nyere EKS velger database selv.'})));
  }else{
    w.append(grid(input('OSC-adresse / input',p[0],v=>update(0,v),{placeholder:'/button1'}),input('Verdi (0–255)',p[1],v=>update(1,v),{type:'number',min:0,max:255})));
  }
  w.append(preview);
  if(momentary)w.append(el('h3','','Automatisk kommando ved slipp'),releasePreview);
  const makeTest=(label,event)=>{
    const b=btn(label,'secondary small test',async()=>{
      if(dirty)return;
      try{await api('/api/test',{index,event});announce('Testkommando lagt i kø. Se EKS-svar i loggen på oversiktssiden.');await tick();}
      catch(e){announce(e.message,true);}
    });b.disabled=dirty;return b;
  };
  const actions=append(el('div','actions'),makeTest(momentary?'Test start':'Test lagret kommando',key==='press'?'press':'hold'));
  if(momentary)actions.append(makeTest('Test stopp','release'));
  w.append(actions);return w;
}
function renderInputs(){
  const free=status.pins.filter(p=>!cfg.inputs.some(i=>i.pin===p));
  const add=btn('+ Legg til knapp','primary',()=>{
    const pin=free[0];if(pin===undefined)return;
    cfg.inputs.push({pin,name:'Knapp '+(cfg.inputs.length+1),mode:'press',debounce:35,hold:800,press:defaultCommand(),longPress:null});
    markDirty();render();
  });
  add.disabled=!free.length||cfg.inputs.length>=maxInputs;
  content.append(heading('Innganger','Koble en normalt åpen knapp mellom valgt GPIO og GND.',add));
  if(!cfg.inputs.length)content.append(append(el('div','empty'),el('p','','Ingen knapper ennå.'),btn('Legg til din første knapp','secondary',()=>add.click())));
  cfg.inputs.forEach((i,index)=>{
    const box=el('article','card');
    box.append(append(el('div','cardhead'),el('h2','','GPIO '+i.pin),btn('Fjern','danger small',()=>{cfg.inputs.splice(index,1);markDirty();render();})));
    const available=status.pins.filter(p=>p===i.pin||!cfg.inputs.some(x=>x.pin===p));
    box.append(grid(input('Navn',i.name,v=>i.name=v,{maxLength:48}),select('GPIO',i.pin,available.map(p=>[p,p===0&&status.chip==='ESP32'?'GPIO 0 (BOOT)':'GPIO '+p]),v=>{i.pin=Number(v);render();})));
    box.append(grid(select('Knappemodus',i.mode,[['press','Knapp · ved trykk'],['hold','Hold-knapp · langt trykk'],['both','Kort + langt trykk'],['momentary','Momentanknapp · trykk / slipp']],v=>{
      i.mode=v;
      if(v==='momentary'){if(!i.press||i.press[0]!=='spill_sang')i.press=defaultCommand();i.press[1][1]=true;i.longPress=null;}
      render();
    }),
      input('Debounce (ms)',i.debounce,v=>i.debounce=v,{type:'number',min:10,max:250,hint:'Filtrerer kontaktsprett.'})));
    if(i.mode==='hold'||i.mode==='both')box.append(input('Holdetid (ms)',i.hold,v=>i.hold=v,{type:'number',min:300,max:10000,hint:'Langt trykk sendes én gang når tiden nås.'}));
    if(i.mode!=='hold')box.append(editCommand(i,'press',i.mode==='both'?'Kort trykk (ved slipp)':'Ved trykk',index));
    if(i.mode==='hold'||i.mode==='both')box.append(editCommand(i,'longPress','Ved hold',index));
    if(i.pin===0&&status.chip==='ESP32')box.append(el('p','muted','BOOT: Ikke hold knappen inne ved omstart; da går ESP32 i programmeringsmodus.'));
    content.append(box);
  });
}
function renderNetwork(){
  content.append(heading('Nettverk','Velg WiFi og adressen til Elektra Kontoret System.'));
  content.append(card('WiFi',input('Nettverksnavn (SSID)',cfg.ssid,v=>cfg.ssid=v,{maxLength:32,hint:'Tomt navn: kun oppsettsnett.'}),
    input('Nytt WiFi-passord',cfg.wifiPassword??'',v=>{if(v==='')delete cfg.wifiPassword;else cfg.wifiPassword=v;},{type:'password',placeholder:cfg.hasWifiPassword?'Uendret – passord er lagret':'Ikke satt',maxLength:63,hint:'La feltet stå tomt for å beholde eksisterende passord.'}),
    btn('Fjern lagret WiFi-passord (åpent nett)','secondary small',()=>{cfg.wifiPassword='';markDirty();announce('Passord fjernes når du lagrer.');})));
  content.append(card('EKS Server',grid(input('IPv4-adresse',cfg.serverIp,v=>cfg.serverIp=v,{placeholder:'192.168.1.100',maxLength:15}),input('TCP-port',cfg.port,v=>cfg.port=v,{type:'number',min:1,max:65535})),
    el('p','','E-Link sender eksisterende EKS-kommandoer som JSON over TCP. Bruk et betrodd lokalnett.')));
}
function renderSystem(){
  content.append(heading('System','Enhetsidentitet og tilgang.'));
  content.append(card('Enhet',grid(input('Enhetsnavn',cfg.name,v=>cfg.name=v,{maxLength:48}),input('Vertsnavn (.local)',cfg.hostname,v=>cfg.hostname=v,{maxLength:32,hint:'Små bokstaver, tall og bindestrek.'})),
    el('p','','Firmware '+status.version+' · '+status.chip)));
  const access=card('Tilgang',check('Krev adminpassord',cfg.adminEnabled,v=>{cfg.adminEnabled=v;render();}));
  if(cfg.adminEnabled)access.append(input('Nytt adminpassord',cfg.adminPassword??'',v=>{if(v==='')delete cfg.adminPassword;else cfg.adminPassword=v;},{type:'password',maxLength:63,placeholder:cfg.hasAdminPassword?'Uendret – passord er lagret':'Velg passord',hint:'Minst 12 tegn. Brukernavn: admin. Tomt felt beholder eventuelt lagret passord.'}));
  access.append(el('p','',cfg.adminEnabled?'Innlogging kreves etter lagring. HTTP Basic er ikke kryptert.':'Ingen innlogging kreves. Alle på samme nettverk kan endre innstillingene.'));
  access.append(el('p','muted','Oppsettsnettets WiFi-passord: elink1234. Bruk et betrodd lokalnett, ikke internett.'));
  content.append(access);
  content.append(card('Vedlikehold',btn('Start enheten på nytt','secondary',async()=>{
    if(dirty&&!confirm('Ulagrede endringer går tapt. Fortsette?'))return;
    try{await api('/api/reboot',{});announce('Enheten starter på nytt. Last inn siden igjen om noen sekunder.');suspended=true;}
    catch(e){announce(e.message,true);}
  })));
}
function render(){
  if(!cfg||!status)return;
  content.replaceChildren();
  if(page==='overview'){
    content.append(heading(status.name,'Status og hendelser'));
    const stats=el('div','stats');stats.id='statuscards';content.append(stats);
    const pins=el('div','pinlist');pins.id='livepins';
    content.append(card('GPIO-status',pins));
    const log=el('pre','log');log.id='log';content.append(card('Hendelseslogg',log));
  }else if(page==='inputs')renderInputs();else if(page==='network')renderNetwork();else renderSystem();
  updateSavebar();updateStatus();
}
document.querySelectorAll('[data-page]').forEach(b=>b.onclick=()=>{
  page=b.dataset.page;document.querySelectorAll('[data-page]').forEach(x=>x.classList.toggle('active',x===b));
  announce('');render();
});
$('#discard').onclick=async()=>{if(!confirm('Forkaste alle ulagrede endringer?'))return;await load();};
$('#save').onclick=async()=>{
  if(busy)return;busy=true;updateSavebar();announce('');
  try{
    const payload=clone(cfg);
    // Disabled actions are stripped; never send accidental inactive commands.
    payload.inputs.forEach(i=>{if(i.mode==='hold')i.press=null;if(i.mode==='press'||i.mode==='momentary')i.longPress=null;if(i.mode==='momentary'&&i.press)i.press[1][1]=true;});
    delete payload.hasWifiPassword;delete payload.hasAdminPassword;
    if(!payload.adminEnabled)delete payload.adminPassword;
    const authChanged=payload.adminEnabled!==status.adminEnabled||!!payload.adminPassword;
    const reply=await api('/api/config',payload);
    dirty=false;
    if(reply.restart){
      suspended=true;
      announce('Lagret. E-Link starter på nytt. Koble til valgt WiFi og åpne http://'+reply.hostname+'.local eller finn IP-adressen i seriell monitor. Ved feil: koble til '+status.apName+' og åpne 192.168.4.1.');
    }else if(authChanged&&payload.adminEnabled){
      suspended=true;announce('Lagret. Last inn siden på nytt og logg inn som admin.');
    }else{await load();announce('Innstillingene er lagret på ESP-en.');}
  }catch(e){announce('Kunne ikke lagre: '+e.message,true);}
  finally{busy=false;updateSavebar();}
};
load();setInterval(tick,1500);
