'use strict';
const $ = s => document.querySelector(s);
const content = $('#content');
const maxInputs = 8, maxTargets = 8, maxElinkTargets = 4;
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
        ['Mål',String(status.targets.length)+' konfigurert'],
        ['E-Link',status.targets.filter(t=>t.connected).length+' / '+status.targets.filter(t=>t.transport==='elink').length+' tilkoblet'],
        ['GPIO',String(status.inputs.length)+' innganger'],
        ['Signal',status.connected?status.rssi+' dBm':'—'],
        ['Oppetid',Math.floor(status.uptime/3600)+'t '+Math.floor(status.uptime%3600/60)+'m']
      ];
      for(const [k,v] of vals)cards.append(append(el('div','stat'),el('small','',k),el('strong','',v)));
    }
    if(list){list.replaceChildren();if(!status.inputs.length)list.append(el('p','muted','Ingen innganger konfigurert.'));
      for(const i of status.inputs)list.append(append(el('div','pinrow'+(i.down?' down':'')),el('span','tag','GPIO '+i.pin),el('strong','',i.name+' · '+i.targetCount+' mål'),el('span','state',i.down?'Trykket':'Sluppet')));
    }
  }
  const summary=$('#livetargets');
  if(summary){
    summary.replaceChildren();
    if(!status.targets.length)summary.append(el('p','muted','Ingen mål konfigurert.'));
    for(const t of status.targets){
      const row=el('div','targetrow');
      row.append(append(el('div','targetinfo'),el('strong','',t.name),
        el('small','muted',(t.transport==='elink'?'E-Link · ':'TCP · ')+(t.destination||'Ikke konfigurert'))),
        statusPill(t.state));
      summary.append(row);
    }
  }
  document.querySelectorAll('[data-target-state]').forEach(node=>{
    const saved=status.targets.find(t=>t.key===node.dataset.targetState);
    const edited=cfg.targets.find(t=>t.key===node.dataset.targetState);
    const same=saved&&edited&&saved.transport===edited.transport&&
      saved.destination===(edited.transport==='elink'?edited.peer:edited.ip?edited.ip+':'+edited.port:'');
    const state=same?saved.state:'unsaved';
    node.textContent=targetStateText(state);
    node.className='targetbadge '+state;
  });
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
      try{const r=await api('/api/test',{index,event});
        announce('Lagt i kø til '+r.accepted+' av '+r.total+' mål. Se individuelle svar i hendelsesloggen.',r.accepted!==r.total);await tick();}
      catch(e){announce(e.message,true);}
    });b.disabled=dirty||!i.targets.length;return b;
  };
  const actions=append(el('div','actions'),makeTest(momentary?'Test start':'Test lagret kommando',key==='press'?'press':'hold'));
  if(momentary)actions.append(makeTest('Test stopp','release'));
  w.append(actions);return w;
}
function renderInputs(){
  const free=status.pins.filter(p=>!cfg.inputs.some(i=>i.pin===p));
  const add=btn('+ Legg til knapp','primary',()=>{
    const pin=free[0];if(pin===undefined)return;
    cfg.inputs.push({pin,name:'Knapp '+(cfg.inputs.length+1),mode:'press',debounce:35,hold:800,press:defaultCommand(),longPress:null,targets:cfg.targets.length===1?[cfg.targets[0].key]:[]});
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
    const targetBox=el('div','targetpicker');
    const targetHead=append(el('div','targethead'),el('h3','','Mål'),btn('Administrer mål','secondary small',()=>go('targets')));
    targetBox.append(targetHead);
    if(!cfg.targets.length)targetBox.append(el('p','muted','Opprett et mål først.'));
    const selected=el('p','selection-summary');
    const refreshSelected=()=>{selected.textContent=i.targets.length?i.targets.length+' valgt · samme kommando til alle':'Ingen valgt · inngangen sender ingen kommando';};
    for(const t of cfg.targets){
      const line=el('label','targetchoice'),cb=el('input');cb.type='checkbox';cb.checked=i.targets.includes(t.key);
      cb.onchange=()=>{
        i.targets=cb.checked?[...i.targets,t.key]:i.targets.filter(key=>key!==t.key);
        markDirty();refreshSelected();
      };
      line.append(cb,append(el('div','targetinfo'),el('strong','',t.name),
        el('small','muted',(t.transport==='elink'?'E-Link · '+(t.peer||'Ingen ID'):'TCP · '+(t.ip?t.ip+':'+t.port:'Ingen IP')))));
      targetBox.append(line);
    }
    refreshSelected();targetBox.append(selected);box.append(targetBox);
    if(i.mode!=='hold')box.append(editCommand(i,'press',i.mode==='both'?'Kort trykk (ved slipp)':'Ved trykk',index));
    if(i.mode==='hold'||i.mode==='both')box.append(editCommand(i,'longPress','Ved hold',index));
    if(i.pin===0&&status.chip==='ESP32')box.append(el('p','muted','BOOT: Ikke hold knappen inne ved omstart; da går ESP32 i programmeringsmodus.'));
    content.append(box);
  });
}
function renderNetwork(){
  content.append(heading('Nettverk','Konfigurer WiFi og hvordan kommandoer sendes.'));
  content.append(card('WiFi',input('Nettverksnavn (SSID)',cfg.ssid,v=>cfg.ssid=v,{maxLength:32,hint:'Tomt navn: kun oppsettsnett.'}),
    input('Nytt WiFi-passord',cfg.wifiPassword??'',v=>{if(v==='')delete cfg.wifiPassword;else cfg.wifiPassword=v;},{type:'password',placeholder:cfg.hasWifiPassword?'Uendret – passord er lagret':'Ikke satt',maxLength:63,hint:'La feltet stå tomt for å beholde eksisterende passord.'}),
    btn('Fjern lagret WiFi-passord (åpent nett)','secondary small',()=>{cfg.wifiPassword='';markDirty();announce('Passord fjernes når du lagrer.');})));
  const identity=card('E-Link',
    input('Egen E-Link-ID',cfg.elinkId,v=>cfg.elinkId=v,{maxLength:128,hint:'Unik ID for denne ESP-en.'}),
    input('Søkeport (UDP)',cfg.searchPort,v=>cfg.searchPort=v,{type:'number',min:1,max:65535,hint:'Må være lik søkeporten på alle E-Link-enhetene du vil nå. ECS bruker normalt 25001.'}));
  const advanced=el('details','advanced');
  advanced.append(el('summary','','Avanserte innstillinger'),input('Lokal E-Link TCP-port',cfg.elinkPort,v=>cfg.elinkPort=v,{type:'number',min:1,max:65535,hint:'Standard 15000. ESP-ens egen lytteport.'}));
  identity.append(advanced,btn('Administrer mål','secondary',()=>go('targets')));
  content.append(identity);
}
function targetStateText(state){
  return ({connected:'Tilkoblet',searching:'Søker …',error:'Feil',waiting:'Venter på nett',ready:'TCP klar',unconfigured:'Mangler IP',unsaved:'Ikke lagret'})[state]||'Ukjent';
}
function statusPill(state){return el('span','targetbadge '+state,targetStateText(state));}
function newKey(){
  let key;
  do{key='t-'+Date.now().toString(36)+'-'+Math.random().toString(36).slice(2,7);}while(cfg.targets.some(t=>t.key===key));
  return key;
}
function renderTargets(){
  const add=btn('+ Legg til mål','primary',()=>{
    if(cfg.targets.length>=maxTargets)return;
    const useElink=cfg.targets.filter(t=>t.transport==='elink').length<maxElinkTargets;
    cfg.targets.push({key:newKey(),name:'Mål '+(cfg.targets.length+1),transport:useElink?'elink':'tcp',
      ...(useElink?{peer:'',hasToken:false}:{ip:'',port:12000})});
    markDirty();render();
  });
  add.disabled=cfg.targets.length>=maxTargets;
  content.append(heading('Mål','Opprett mottakere som kan velges på hver inngang.',add));
  content.append(el('p','muted',cfg.targets.length+' av '+maxTargets+' mål · '+cfg.targets.filter(t=>t.transport==='elink').length+' av '+maxElinkTargets+' E-Link'));
  if(!cfg.targets.length)content.append(append(el('div','empty'),el('p','','Ingen mål ennå.'),btn('Legg til mål','secondary',()=>add.click())));
  for(const t of cfg.targets){
    const box=el('article','card');
    const live=statusPill('unsaved');live.dataset.targetState=t.key;
    const used=cfg.inputs.filter(i=>i.targets.includes(t.key)).length;
    const remove=btn('Fjern','danger small',()=>{
      if(used&&!confirm('Fjerne '+t.name+' fra '+used+' inngang(er)?'))return;
      cfg.inputs.forEach(i=>i.targets=i.targets.filter(k=>k!==t.key));
      cfg.targets=cfg.targets.filter(x=>x.key!==t.key);
      markDirty();render();
    });
    box.append(append(el('div','cardhead'),append(el('div','targethead'),el('h2','',t.name),live),remove));
    box.append(grid(input('Navn',t.name,v=>t.name=v,{maxLength:48}),
      select('Tilkoblingstype',t.transport,[['elink','E-Link · ID'],['tcp','Vanlig TCP · IP']],v=>{
        t.transport=v;
        if(v==='elink'){t.peer='';t.hasToken=false;t.token='';delete t.ip;delete t.port;}
        else{t.ip='';t.port=12000;delete t.peer;delete t.token;delete t.hasToken;}
        render();
      })));
    if(t.transport==='elink'){
      box.append(input('Mottakerens E-Link-ID',t.peer,v=>{if(v!==t.peer){t.hasToken=false;t.token='';}t.peer=v;},{maxLength:128,placeholder:'EKS-Server',hint:'ID-en må være helt lik på mottakeren.'}));
      const auth=el('details','advanced');
      auth.append(el('summary','','Valgfritt token'),
        input('E-Link-token',t.token??'',v=>{if(v==='')delete t.token;else t.token=v;},{type:'password',maxLength:128,placeholder:t.hasToken?'Uendret – token er lagret':'Ikke satt',hint:'Må samsvare med mottakeren, hvis den krever token.'}),
        btn('Fjern token','secondary small',()=>{t.token='';t.hasToken=false;markDirty();render();}));
      box.append(auth);
    }else{
      box.append(grid(input('IPv4-adresse',t.ip,v=>t.ip=v,{maxLength:15,placeholder:'192.168.1.100'}),input('TCP-port',t.port,v=>t.port=v,{type:'number',min:1,max:65535})));
    }
    box.append(el('p','muted',used?('Brukes av '+used+' inngang(er)'):'Ikke tilordnet noen inngang.'));
    content.append(box);
  }
  content.append(btn('Til innganger','secondary',()=>go('inputs')));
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
    const targets=el('div','targetlist');targets.id='livetargets';content.append(card('Målstatus',targets));
    content.append(card('GPIO-status',pins));
    const log=el('pre','log');log.id='log';content.append(card('Hendelseslogg',log));
  }else if(page==='inputs')renderInputs();else if(page==='targets')renderTargets();else if(page==='network')renderNetwork();else renderSystem();
  updateSavebar();updateStatus();
}
function go(next){
  page=next;document.querySelectorAll('[data-page]').forEach(x=>x.classList.toggle('active',x.dataset.page===next));
  announce('');render();
}
document.querySelectorAll('[data-page]').forEach(b=>b.onclick=()=>go(b.dataset.page));
$('#discard').onclick=async()=>{if(!confirm('Forkaste alle ulagrede endringer?'))return;await load();};
$('#save').onclick=async()=>{
  if(busy)return;busy=true;updateSavebar();announce('');
  try{
    const payload=clone(cfg);
    // Disabled actions are stripped; never send accidental inactive commands.
    payload.inputs.forEach(i=>{if(i.mode==='hold')i.press=null;if(i.mode==='press'||i.mode==='momentary')i.longPress=null;if(i.mode==='momentary'&&i.press)i.press[1][1]=true;});
    delete payload.hasWifiPassword;delete payload.hasAdminPassword;payload.targets.forEach(t=>delete t.hasToken);
    if(!payload.adminEnabled)delete payload.adminPassword;
    const authChanged=payload.adminEnabled!==status.adminEnabled||!!payload.adminPassword;
    const reply=await api('/api/config',payload);
    dirty=false;
    if(reply.restart){
      suspended=true;
      announce('Lagret. Enheten starter på nytt. Vent noen sekunder og last inn siden på nytt. Hvis WiFi-adressen er endret, bruk http://'+reply.hostname+'.local eller oppsettsnett '+status.apName+'. Ved USB: last inn på nytt eller koble til igjen.');
    }else if(authChanged&&payload.adminEnabled){
      suspended=true;announce('Lagret. Last inn siden på nytt og logg inn som admin.');
    }else{await load();announce('Innstillingene er lagret på ESP-en.');}
  }catch(e){announce('Kunne ikke lagre: '+e.message,true);}
  finally{busy=false;updateSavebar();}
};
load();setInterval(tick,1500);
