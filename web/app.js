'use strict';
const $ = s => document.querySelector(s);
const content = $('#content');
const maxInputs = 8, maxOutputs = 8, maxTargets = 8, maxElinkTargets = 4;
let cfg, status, page='overview', dirty=false, busy=false, polling=false, suspended=false, liveAvailable=false, manualOutputBusy=false;
const fnNames={spill_sang:'Spill / stopp lyd',spill_sang_fra_kort:'Spill fra kort-ID',qlc_input:'QLC+ OSC',set_output:'Styr utgang'};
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
  content.inert=busy;refreshManualControls();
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
  try{[cfg,status]=await Promise.all([api('/api/config'),api('/api/status')]);dirty=false;liveAvailable=true;announce('');render();updateStatus();}
  catch(e){announce('Kunne ikke laste E-Link: '+e.message,true);append(content,btn('Prøv igjen','primary',()=>location.reload()));}
}
const wifiModeLabels={auto:'Automatisk',sta:'STA',ap:'AP',ap_sta:'AP + STA'};
function targetEndpoint(t){
  if(t.transport==='local')return 'Lokal';
  if(t.transport==='elink')return t.peer||'';
  return t.ip?t.ip+':'+t.port:'';
}
function targetDescription(t){
  if(t.transport==='local')return 'Lokal · denne ESP-en';
  return (t.transport==='elink'?'E-Link · ':'TCP · ')+(targetEndpoint(t)||'Ikke konfigurert');
}
function hasLocalTarget(i){return (i.targets||[]).some(key=>cfg.targets.some(t=>t.key===key&&t.transport==='local'));}
function manualAllowed(){return !!cfg && (!!status?.usb || !!cfg.adminEnabled || !cfg.hasOutputToken);}
function refreshManualControls(){
  document.querySelectorAll('.local-control').forEach(b=>b.disabled=dirty||!liveAvailable||suspended||busy||manualOutputBusy||!manualAllowed());
}
async function manualOutput(id,active){
  if(dirty||!liveAvailable||suspended||busy||manualOutputBusy||!manualAllowed())return;
  manualOutputBusy=true;refreshManualControls();
  try{await api('/api/output',{id,active});announce(id+(active?' er aktivert.':' er deaktivert.'));await tick();}
  catch(e){announce(e.message,true);}
  finally{manualOutputBusy=false;refreshManualControls();}
}
function updateStatus(){
  $('#dot').className=!liveAvailable?'dot offline':'dot'+((status.connected||status.ap)?' online':'');
  $('#conn').textContent=!liveAvailable?'Mistet kontakt':status.connected&&status.ap?'STA + AP aktivt':status.connected?'Tilkoblet WiFi':status.ap?'AP aktivt':'WiFi frakoblet';
  $('#devname').textContent=status.name;$('#devchip').textContent=status.chip+' · v'+status.version;
  if(page==='overview'){
    const cards=$('#statuscards'), list=$('#livepins');
    if(cards){cards.replaceChildren();
      const vals=[
        ['E-Link-ID',status.elinkId||cfg.elinkId||'—'],
        ['Nettverksmodus',wifiModeLabels[status.wifiMode||cfg.wifiMode||'auto']],
        ['WiFi',status.connected?status.ssid||'Tilkoblet':status.ap?status.apName||'AP aktivt':'Frakoblet'],
        ['IP-adresse',status.ip||(status.ap?status.apIp||'192.168.4.1':'—')],
        ...(status.ap&&status.connected?[['AP-IP',status.apIp||'—']]:[]),
        ...(status.ap?[['AP-klienter',String(status.apClients??0)]]:[]),
        ['Mål',String(status.targets.length)+' konfigurert'],
        ['E-Link-forbindelser',connectionCountText()],
        ['GPIO',status.inputs.length+' inn / '+(status.outputs||[]).length+' ut'],
        ['Signal',status.connected?status.rssi+' dBm':'—'],
        ['Oppetid',Math.floor(status.uptime/3600)+'t '+Math.floor(status.uptime%3600/60)+'m']
      ];
      for(const [k,v] of vals){
        const value=el('strong','',v);
        if(k==='E-Link-forbindelser')value.id='connectioncount';
        cards.append(append(el('div','stat'),el('small','',k),value));
      }
    }
    if(list){list.replaceChildren();if(!status.inputs.length&&!(status.outputs||[]).length)list.append(el('p','muted','Ingen GPIO konfigurert.'));
      for(const i of status.inputs)list.append(append(el('div','pinrow'+(i.down?' down':'')),el('span','tag','GPIO '+i.pin),el('strong','',i.name+' · '+i.targetCount+' mål'),el('span','state',i.down?'Trykket':'Sluppet')));
      for(const o of status.outputs||[])list.append(append(el('div','pinrow'+(o.active?' down':'')),el('span','tag','GPIO '+o.pin),el('strong','',o.id),el('span','state',o.active?'PÅ':'AV')));
    }
  }
  const summary=$('#livetargets');
  if(summary){
    summary.replaceChildren();
    if(!status.targets.length)summary.append(el('p','muted','Ingen mål konfigurert.'));
    for(const t of status.targets){
      const row=el('div','targetrow');
      row.append(append(el('div','targetinfo'),el('strong','',t.name),
        el('small','muted',t.transport==='local'?'Lokal · denne ESP-en':(t.transport==='elink'?'E-Link · ':'TCP · ')+(t.destination||'Ikke konfigurert'))),
        statusPill(t.state));
      summary.append(row);
    }
  }
  document.querySelectorAll('[data-target-state]').forEach(node=>{
    const saved=status.targets.find(t=>t.key===node.dataset.targetState);
    const edited=cfg.targets.find(t=>t.key===node.dataset.targetState);
    const same=saved&&edited&&saved.transport===edited.transport&&
      saved.destination===targetEndpoint(edited);
    const state=same?saved.state:'unsaved';
    node.textContent=targetStateText(state);
    node.className='targetbadge '+state;
  });
  document.querySelectorAll('[data-output-state]').forEach(node=>{
    const saved=(status.outputs||[]).find(o=>o.id===node.dataset.outputState);
    const edited=(cfg.outputs||[]).find(o=>o.id===node.dataset.outputState);
    node.textContent=!liveAvailable?'Ukjent':saved&&edited&&saved.pin===edited.pin?(saved.active?'PÅ':'AV'):'Ikke lagret';
    node.className='targetbadge '+(saved&&edited&&saved.pin===edited.pin&&saved.active?'connected':'waiting');
  });
  refreshManualControls();updateRfidLive();
  if(page==='io')updateIoLive();
  if(page==='connections')updateConnectionList();
  const log=$('#log');if(log){const atBottom=log.scrollTop+log.clientHeight>=log.scrollHeight-25;log.textContent=status.log.join('\n')||'Ingen hendelser.';if(atBottom)log.scrollTop=log.scrollHeight;}
}
async function tick(){
  if(polling||suspended||busy||!cfg)return;
  polling=true;try{status=await api('/api/status');liveAvailable=true;updateStatus();}
  catch{
    liveAvailable=false;$('#dot').className='dot offline';$('#conn').textContent='Mistet kontakt';refreshManualControls();
    updateRfidLive();
    if(page==='io')updateIoLive();
    if(page==='connections')updateConnectionList();
    const count=$('#connectioncount');if(count)count.textContent=connectionCountText();
  }
  finally{polling=false;}
}
function defaultCommand(type='spill_sang',momentary=false){
  if(type==='spill_sang_fra_kort')return [type,momentary?['',true]:['']];
  if(type==='set_output')return [type,['',true]];
  if(type==='qlc_input')return [type,['',255]];
  return ['spill_sang',['',true,1,false,'','']];
}
function normalizeCardCommand(command,momentary){
  if(!command||command[0]!=='spill_sang_fra_kort')return command;
  const args=command[1];
  const id=args.length===2&&typeof args[1]==='string'?args[1]:args[0];
  return ['spill_sang_fra_kort',momentary?[id,true]:[id]];
}
function editCommand(i,key,label,index){
  if(i[key]?.[0]==='spill_sang_fra_kort')i[key]=normalizeCardCommand(i[key],i.mode==='momentary');
  const local=hasLocalTarget(i);
  const w=el('div','command'), c=i[key]||(i[key]=defaultCommand(local?'set_output':'spill_sang',i.mode==='momentary'));
  const p=c[1], preview=el('code','preview',JSON.stringify(c));
  const releasePreview=el('code','preview');
  const refreshPreview=()=>{preview.textContent=JSON.stringify(c);
    if(i.mode==='momentary'){const stop=clone(c);stop[1][1]=false;releasePreview.textContent=JSON.stringify(stop);}};
  const update=(idx,value)=>{p[idx]=value;refreshPreview();};
  refreshPreview();
  w.append(el('h3','',label));
  const momentary=i.mode==='momentary';
  const choices=Object.entries(fnNames).filter(([name])=>(!momentary||name!=='qlc_input')&&(!local||name==='set_output'||name===c[0]));
  w.append(select(local?'Lokal funksjon':'EKS-funksjon',c[0],choices,v=>{i[key]=defaultCommand(v,momentary);render();}));
  if(local&&c[0]!=='set_output')w.append(el('p','pin-warning','Velg Styr utgang når lokalt mål er valgt.'));
  if(momentary)w.append(el('p','muted','Start ved trykk, stopp ved slipp.'));
  if(c[0]==='spill_sang'){
    w.append(input('Lydfil (uten .mp3)',p[0],v=>update(0,v),{hint:'Ved stopp: tomt filnavn stopper alle lydklipp, hvis EKS støtter det.'}));
    const volume=input('Volum (%)',Math.round(p[2]*100),v=>update(2,v===null?null:v/100),{type:'number',min:0,max:100});
    w.append(momentary?volume:grid(select('Handling',p[1]?'start':'stop',[['start','Start'],['stop','Stopp']],v=>update(1,v==='start')),volume));
    w.append(check('Pause Spotify',p[3],v=>update(3,v)));
    w.append(grid(input('QLC+ scene',p[4],v=>update(4,v),{placeholder:'Ingen scene'}),input('Broadcast',p[5],v=>update(5,v),{placeholder:'Ingen broadcast'})));
  }else if(c[0]==='spill_sang_fra_kort'){
    w.append(input('Kort-ID',p[0],v=>update(0,v),{maxLength:128,hint:momentary?'Kortets start/stopp-verdi overstyres av knappens tilstand.':'Bruker kortets lagrede handling på serveren.'}));
  }else if(c[0]==='set_output'){
    if(local){
      const ids=(cfg.outputs||[]).map(o=>[o.id,o.id+' · GPIO '+o.pin]);
      if(p[0]&&!ids.some(([id])=>id===p[0]))ids.unshift([p[0],p[0]+' (finnes ikke lokalt)']);
      w.append(select('Lokal utgang',p[0],[['','Velg utgang'],...ids],v=>update(0,v)));
      if(!ids.length)w.append(btn('Opprett utgang','secondary small',()=>go('outputs')));
      if(i.targets.length>1)w.append(el('small','muted','Eksterne E-Link-mål får samme utgangs-ID.'));
    }else w.append(input('Utgangs-ID hos mottaker',p[0],v=>update(0,v),{maxLength:24,placeholder:'lampe',hint:'Samme ID som under Utganger på mottakeren. Krever E-Link eller lokalt mål.'}));
    if(!momentary)w.append(select('Tilstand',String(p[1]),[['true','Aktiver (true)'],['false','Deaktiver (false)']],v=>update(1,v==='true')));
  }else{
    w.append(grid(input('OSC-adresse / input',p[0],v=>update(0,v),{placeholder:'/button1'}),input('Verdi (0–255)',p[1],v=>update(1,v),{type:'number',min:0,max:255})));
  }
  w.append(preview);
  if(momentary)w.append(el('h3','','Automatisk kommando ved slipp'),releasePreview);
  const makeTest=(label,event)=>{
    const b=btn(label,'secondary small test',async()=>{
      if(dirty)return;
      try{const r=await api('/api/test',{index,event});
        announce((hasLocalTarget(i)?'Kommando akseptert av ':'Lagt i kø til ')+r.accepted+' av '+r.total+' mål. Se hendelsesloggen.',r.accepted!==r.total);await tick();}
      catch(e){announce(e.message,true);}
    });b.disabled=dirty||!i.targets.length;return b;
  };
  const actions=append(el('div','actions'),makeTest(momentary?'Test start':'Test lagret kommando',key==='press'?'press':'hold'));
  if(momentary)actions.append(makeTest('Test stopp','release'));
  w.append(actions);return w;
}
const rfidPins=[5,18,19,22,23];
function rfidPinAvailable(pin){return !cfg.rfid?.enabled||!rfidPins.includes(pin);}
function updateRfidLive(){
  const state=status?.rfid;
  let label='Ukjent',cls='waiting';
  if(dirty){label='Ikke lagret';cls='unsaved';}
  else if(liveAvailable&&state){
    if(state.state==='ready'){label=state.present?'Kort lest':'Klar';cls=state.present?'connected':'inactive';}
    else if(state.state==='disabled'){label='Av';cls='inactive';}
    else if(state.state==='error'){label='Feil';cls='error';}
    else label='Søker leser';
  }
  for(const id of ['#rfidstate','#rfidiostate']){
    const node=$(id);if(node){node.textContent=label;node.className='targetbadge '+cls;}
  }
  const last=$('#rfidlastcard');if(last)last.textContent=liveAvailable&&state?(state.lastCardId||state.lastUid||'—'):'—';
  const warning=$('#rfidwarning');if(warning){
    warning.hidden=!(liveAvailable&&state?.incompatible);
    warning.textContent='Dette kortet har 7 eller 10 byte UID. Velg vanlig UID-format for å sende det.';
  }
}
function renderRfid(){
  if(!status.rfid?.supported)return;
  cfg.rfid??={enabled:false,legacyUid:true,targets:[]};
  const r=cfg.rfid;
  const box=el('article','card io-config-card rfid-config');
  const state=el('span','targetbadge waiting');state.id='rfidstate';
  box.append(append(el('div','cardhead io-config-head'),el('h2','','RFID · MFRC522'),state),
    check('Aktiver RFID-leser',r.enabled,v=>{r.enabled=v;markDirty();render();}));
  if(r.enabled){
    const conflicts=[...cfg.inputs,...(cfg.outputs||[])].filter(i=>rfidPins.includes(i.pin));
    if(conflicts.length)box.append(el('p','pin-warning','Flytt '+conflicts.map(i=>'GPIO '+i.pin).join(', ')+' før du lagrer. Disse pinnene er reservert for RFID.'));
    box.append(select('Kort-ID-format',r.legacyUid?'legacy':'uid',[
      ['legacy','MicroPython · UID + BCC (4-byte kort)'],['uid','Vanlig UID (4, 7 eller 10 byte)']],v=>r.legacyUid=v==='legacy'));
    const last=el('code','rfid-id','—');last.id='rfidlastcard';
    const warning=el('p','pin-warning');warning.id='rfidwarning';warning.hidden=true;
    box.append(append(el('div','rfid-readout'),el('small','muted','Sist lest kort-ID'),last),warning);
    const targets=append(el('div','targetpicker'),append(el('div','targethead'),el('h3','','Mål'),btn('Administrer mål','secondary small',()=>go('targets'))));
    const remote=cfg.targets.filter(t=>t.transport!=='local');
    if(!remote.length)targets.append(el('p','muted','Ingen eksterne mål. Kort-ID vises uten sending.'));
    for(const t of remote){
      const line=el('label','targetchoice'),cb=el('input');cb.type='checkbox';cb.checked=r.targets.includes(t.key);
      cb.onchange=()=>{r.targets=cb.checked?[...r.targets,t.key]:r.targets.filter(k=>k!==t.key);markDirty();};
      line.append(cb,append(el('div','targetinfo'),el('strong','',t.name),el('small','muted',targetDescription(t))));
      targets.append(line);
    }
    box.append(targets,el('p','muted','Sender kort-ID én gang per avlesning; bruker kortets lagrede handling hos mottakeren. Uten valgt mål leses ID-en bare lokalt.'));
    const wiring=el('details','advanced');
    wiring.append(el('summary','','Tilkobling'),el('p','','SCK → GPIO 18 · MOSI → 23 · MISO → 19 · SDA/SS → 5 · RST → 22 · 3,3 V · GND. IRQ brukes ikke.'));
    box.append(wiring);
  }
  content.append(box);
}
function renderInputs(){
  const free=status.pins.filter(p=>rfidPinAvailable(p)&&!cfg.inputs.some(i=>i.pin===p)&&!(cfg.outputs||[]).some(o=>o.pin===p));
  const add=btn('+ Legg til knapp','primary',()=>{
    const pin=free[0];if(pin===undefined)return;
    cfg.inputs.push({pin,name:'Knapp '+(cfg.inputs.length+1),mode:'press',debounce:35,hold:800,press:defaultCommand(cfg.targets.length===1&&cfg.targets[0].transport==='local'?'set_output':'spill_sang'),longPress:null,targets:cfg.targets.length===1?[cfg.targets[0].key]:[]});
    markDirty();render();
  });
  add.disabled=!free.length||cfg.inputs.length>=maxInputs;
  content.append(heading('Innganger','Knapper og RFID-leser.',add));
  renderRfid();
  if(!cfg.inputs.length)content.append(append(el('div','empty'),el('p','','Ingen knapper ennå.'),btn('Legg til din første knapp','secondary',()=>add.click())));
  cfg.inputs.forEach((i,index)=>{
    const box=el('article','card io-config-card input-config');
    const title=el('h2','io-config-name',i.name||'Uten navn');
    box.append(append(el('div','cardhead io-config-head'),
      append(el('div','io-config-title'),el('span','tag','GPIO '+i.pin),title),
      btn('Fjern','danger small',()=>{cfg.inputs.splice(index,1);markDirty();render();})));
    const available=status.pins.filter(p=>p===i.pin||(rfidPinAvailable(p)&&!cfg.inputs.some(x=>x.pin===p)&&!(cfg.outputs||[]).some(o=>o.pin===p)));
    box.append(grid(input('Navn',i.name,v=>{i.name=v;title.textContent=v||'Uten navn';},{maxLength:48}),select('GPIO',i.pin,available.map(p=>[p,p===0&&status.chip==='ESP32'?'GPIO 0 (BOOT)':'GPIO '+p]),v=>{i.pin=Number(v);render();})));
    box.append(grid(select('Knappemodus',i.mode,[['press','Knapp · ved trykk'],['hold','Hold-knapp · langt trykk'],['both','Kort + langt trykk'],['momentary','Momentanknapp · trykk / slipp']],v=>{
      i.mode=v;
      if(v==='momentary'){
        if(i.press?.[0]==='spill_sang_fra_kort')i.press=normalizeCardCommand(i.press,true);
        else {if(!i.press||!['spill_sang','set_output'].includes(i.press[0]))i.press=defaultCommand();i.press[1][1]=true;}
        i.longPress=null;
      }else if(i.press?.[0]==='spill_sang_fra_kort')i.press=normalizeCardCommand(i.press,false);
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
        markDirty();if(t.transport==='local')render();else refreshSelected();
      };
      line.append(cb,append(el('div','targetinfo'),el('strong','',t.name),
        el('small','muted',targetDescription(t))));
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
  const mode=cfg.wifiMode||'auto';
  content.append(card('Nettverksmodus',select('Modus',mode,[['sta','STA · eksisterende WiFi'],['ap','AP · eget nettverk'],['ap_sta','AP + STA · begge'],['auto','Automatisk · AP ved frakobling']],v=>{cfg.wifiMode=v;render();}),
    el('p','muted',({sta:'Kun tilkobling til eksisterende WiFi. Ved feil i innstillingene kan du konfigurere via USB.',ap:'Eget permanent WiFi-nett. Andre ESP-er kan koble seg til dette.',ap_sta:'Eget nett samtidig med eksisterende WiFi. To separate subnett; ingen automatisk ruting mellom dem.',auto:'AP er aktivt når det eksisterende WiFi-nettet er utilgjengelig, og lukkes ved tilkobling.'})[mode])));
  if(mode!=='ap')content.append(card('WiFi (STA)',input('Nettverksnavn (SSID)',cfg.ssid,v=>cfg.ssid=v,{maxLength:32,hint:mode==='auto'?'Tomt navn: bruk bare AP.':'Navn på nettverket du vil koble til.'}),
    input('Nytt WiFi-passord',cfg.wifiPassword??'',v=>{if(v==='')delete cfg.wifiPassword;else cfg.wifiPassword=v;},{type:'password',placeholder:cfg.hasWifiPassword?'Uendret – passord er lagret':'Ikke satt',maxLength:63,hint:'La feltet stå tomt for å beholde eksisterende passord.'}),
    btn('Fjern lagret WiFi-passord (åpent nett)','secondary small',()=>{cfg.wifiPassword='';markDirty();announce('Passord fjernes når du lagrer.');})));
  if(mode!=='sta')content.append(card('Eget WiFi-nett (AP)',
    input('AP-navn (SSID)',cfg.apSsid??'',v=>cfg.apSsid=v,{maxLength:32,placeholder:'Automatisk enhetsnavn',hint:'Tomt navn bruker E-Link-navn basert på enhetens MAC.'}),
    input('Nytt AP-passord',cfg.apPassword??'',v=>{if(v==='')delete cfg.apPassword;else cfg.apPassword=v;},{type:'password',maxLength:63,placeholder:'Uendret – passord er lagret',hint:'8–63 tegn. Fabrikkstandard elink1234. Tomt felt beholder passordet.'}),
    input('AP-IP /24',cfg.apAddress||'192.168.4.1',v=>cfg.apAddress=v,{maxLength:15,hint:'Velg privat IPv4-adresse. Ved subnettkonflikt kan faktisk IP justeres automatisk.'}),
    el('p','muted',status.ap?'Aktivt AP: '+status.apName+' · '+(status.apIp||'—'):'AP er ikke aktivt nå.')));
  const identity=card('E-Link',
    input('Egen E-Link-ID',cfg.elinkId,v=>cfg.elinkId=v,{maxLength:128,hint:'Unik ID for denne ESP-en.'}),
    input('Søkeport (UDP)',cfg.searchPort,v=>cfg.searchPort=v,{type:'number',min:1,max:65535,hint:'Må være lik søkeporten på alle E-Link-enhetene du vil nå. ECS bruker normalt 25001.'}));
  const advanced=el('details','advanced');
  advanced.append(el('summary','','Avanserte innstillinger'),input('Lokal E-Link TCP-port',cfg.elinkPort,v=>cfg.elinkPort=v,{type:'number',min:1,max:65535,hint:'Standard 15000. ESP-ens egen lytteport.'}));
  identity.append(advanced,btn('Administrer mål','secondary',()=>go('targets')));
  content.append(identity);
  const tokenPlaceholder=cfg.outputToken===''?'Fjernes ved lagring':cfg.hasOutputToken?'Uendret – token er lagret':'Ikke satt';
  content.append(card('Mottak av E-Link-kommandoer',
    input('Valgfritt mottakstoken',cfg.outputToken??'',v=>{if(v==='')delete cfg.outputToken;else cfg.outputToken=v;},
      {type:'password',maxLength:128,placeholder:tokenPlaceholder,hint:'Samme token må legges inn på senderens E-Link-mål. Minst 16 tegn. La feltet stå tomt for å beholde lagret token.'}),
    btn('Fjern token','secondary small',()=>{cfg.outputToken='';markDirty();render();}),
    el('p','muted','Med token kreves riktig token fra alle avsendere. Uten token kan tilkoblede E-Link-enheter styre utgangene. E-Link er ikke kryptert; bruk et betrodd lokalnett.')));
}
function targetStateText(state){
  return ({connected:'Tilkoblet',searching:'Søker …',error:'Feil',waiting:'Venter på nett',ready:'Klar til sending',connecting:'Kobler til …',unconfigured:'Mangler IP',local:'Lokal · klar',unsaved:'Ikke lagret'})[state]||'Ukjent';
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
  const addLocal=btn('+ Lokalt mål','secondary',()=>{
    if(cfg.targets.length>=maxTargets||cfg.targets.some(t=>t.transport==='local'))return;
    cfg.targets.push({key:newKey(),name:'Denne ESP-en',transport:'local'});markDirty();render();
  });
  addLocal.disabled=cfg.targets.length>=maxTargets||cfg.targets.some(t=>t.transport==='local');
  content.append(heading('Mål','Opprett lokale og eksterne mottakere som kan velges på hver inngang.',append(el('div','actions'),add,addLocal)));
  content.append(el('p','muted',cfg.targets.length+' av '+maxTargets+' mål · '+cfg.targets.filter(t=>t.transport==='elink').length+' av '+maxElinkTargets+' E-Link'));
  if(!cfg.targets.length)content.append(append(el('div','empty'),el('p','','Ingen mål ennå.'),btn('Legg til mål','secondary',()=>add.click())));
  for(const t of cfg.targets){
    const box=el('article','card');
    const live=statusPill('unsaved');live.dataset.targetState=t.key;
    const used=cfg.inputs.filter(i=>i.targets.includes(t.key)).length+(cfg.rfid?.targets.includes(t.key)?1:0);
    const remove=btn('Fjern','danger small',()=>{
      if(used&&!confirm('Fjerne '+t.name+' fra '+used+' inngang(er)?'))return;
      cfg.inputs.forEach(i=>i.targets=i.targets.filter(k=>k!==t.key));
      if(cfg.rfid)cfg.rfid.targets=cfg.rfid.targets.filter(k=>k!==t.key);
      cfg.targets=cfg.targets.filter(x=>x.key!==t.key);
      markDirty();render();
    });
    box.append(append(el('div','cardhead'),append(el('div','targethead'),el('h2','',t.name),live),remove));
    box.append(grid(input('Navn',t.name,v=>t.name=v,{maxLength:48}),
      select('Tilkoblingstype',t.transport,[['elink','E-Link · ID'],['tcp','Vanlig TCP · IP'],...(!cfg.targets.some(x=>x!==t&&x.transport==='local')?[['local','Lokal · denne ESP-en']]:[])],v=>{
        t.transport=v;
        if(v==='elink'){t.peer='';t.hasToken=false;t.token='';delete t.ip;delete t.port;}
        else if(v==='tcp'){t.ip='';t.port=12000;delete t.peer;delete t.token;delete t.hasToken;}
        else{delete t.ip;delete t.port;delete t.peer;delete t.token;delete t.hasToken;if(cfg.rfid)cfg.rfid.targets=cfg.rfid.targets.filter(k=>k!==t.key);}
        render();
      })));
    if(t.transport==='elink'){
      box.append(input('Mottakerens E-Link-ID',t.peer,v=>{if(v!==t.peer){t.hasToken=false;t.token='';}t.peer=v;},{maxLength:128,placeholder:'EKS-Server',hint:'ID-en må være helt lik på mottakeren.'}));
      const auth=el('details','advanced');
      auth.append(el('summary','','Valgfritt token'),
        input('E-Link-token',t.token??'',v=>{if(v==='')delete t.token;else t.token=v;},{type:'password',maxLength:128,placeholder:t.hasToken?'Uendret – token er lagret':'Ikke satt',hint:'Må samsvare med mottakeren, hvis den krever token.'}),
        btn('Fjern token','secondary small',()=>{t.token='';t.hasToken=false;markDirty();render();}));
      box.append(auth);
    }else if(t.transport==='local'){
      box.append(el('p','muted','Styr utganger på denne ESP-en uten nettverk eller mottakstoken.'),btn('Konfigurer utganger','secondary small',()=>go('outputs')));
    }else{
      box.append(grid(input('IPv4-adresse',t.ip,v=>t.ip=v,{maxLength:15,placeholder:'192.168.1.100'}),input('TCP-port',t.port,v=>t.port=v,{type:'number',min:1,max:65535})));
    }
    box.append(el('p','muted',used?('Brukes av '+used+' inngang(er)'):'Ikke tilordnet noen inngang.'));
    content.append(box);
  }
  content.append(btn('Til innganger','secondary',()=>go('inputs')));
}

function renderOutputs(){
  cfg.outputs??=[];
  const free=(status.outputPins||[]).filter(p=>rfidPinAvailable(p)&&!cfg.inputs.some(i=>i.pin===p)&&!cfg.outputs.some(o=>o.pin===p));
  const add=btn('+ Legg til utgang','primary',()=>{
    if(!free.length||cfg.outputs.length>=maxOutputs)return;
    let n=1;while(cfg.outputs.some(o=>o.id==='utgang-'+n))n++;
    const pin=free.find(p=>status.chip!=='ESP32'||p!==2)??free[0];
    cfg.outputs.push({id:'utgang-'+n,pin,activeLow:false});markDirty();render();
  });
  add.disabled=!free.length||cfg.outputs.length>=maxOutputs;
  content.append(heading('Utganger','Styr utgangene lokalt eller via E-Link. Utgangene er av ved oppstart; fjernstyrte utganger slås av når den aktiverende forbindelsen brytes.',add));
  content.append(append(el('div','output-access-note'),el('span','muted','Mottakstoken gjelder eksterne E-Link-kommandoer. Lokal manuell styring bruker admininnloggingen.'),btn('Mottakstoken i Nettverk','secondary small',()=>go('network'))));
  if(!manualAllowed()&&cfg.outputs.length)content.append(el('p','pin-warning','Med mottakstoken må adminpassord være aktivt for manuell nettstyring. Fysiske knapper og USB fungerer fortsatt lokalt.'));
  if(!cfg.outputs.length)content.append(el('p','muted','Ingen utganger konfigurert.'));
  cfg.outputs.forEach((o,index)=>{
    const box=el('article','card io-config-card output-config');
    const title=el('h2','io-config-name',o.id||'Mangler utgangs-ID');
    const state=el('span','targetbadge');state.dataset.outputState=o.id;
    box.append(append(el('div','cardhead io-config-head'),
      append(el('div','io-config-title'),el('span','tag','GPIO '+o.pin),title,state),
      btn('Fjern','danger small',()=>{cfg.outputs.splice(index,1);markDirty();render();})));
    const available=(status.outputPins||[]).filter(p=>p===o.pin||(rfidPinAvailable(p)&&!cfg.outputs.some(x=>x.pin===p)&&!cfg.inputs.some(i=>i.pin===p)));
    box.append(grid(input('Utgangs-ID',o.id,v=>{o.id=v;title.textContent=v||'Mangler utgangs-ID';state.dataset.outputState=v;state.textContent='Ikke lagret';state.className='targetbadge unsaved';},{maxLength:24,hint:'A–Z, a–z, 0–9, bindestrek og understrek.'}),
      select('GPIO',o.pin,available.map(p=>[p,p===2&&status.chip==='ESP32'?'GPIO 2 (ofte innebygd LED)':'GPIO '+p]),v=>{o.pin=Number(v);render();})),
      select('Polaritet',o.activeLow?'low':'high',[['high','Aktiv HIGH (true = HIGH)'],['low','Aktiv LOW (true = LOW)']],v=>o.activeLow=v==='low'));
    if(o.pin===2&&status.chip==='ESP32')box.append(el('p','pin-warning','GPIO 2 er en oppstartspin. Ved flashing må den være LOW eller flytende; unngå ekstern krets som trekker den HIGH ved omstart i programmeringsmodus.'));
    box.append(append(el('div','actions'),
      btn('Slå på','primary small local-control test',()=>manualOutput(o.id,true)),
      btn('Slå av','secondary small local-control test',()=>manualOutput(o.id,false))));
    content.append(box);
  });
}
function renderSystem(){
  content.append(heading('System','Enhetsidentitet og tilgang.'));
  content.append(card('Enhet',grid(input('Enhetsnavn',cfg.name,v=>cfg.name=v,{maxLength:48}),input('Vertsnavn (.local)',cfg.hostname,v=>cfg.hostname=v,{maxLength:32,hint:'Små bokstaver, tall og bindestrek.'})),
    el('p','','Firmware '+status.version+' · '+status.chip)));
  const access=card('Tilgang',check('Krev adminpassord',cfg.adminEnabled,v=>{cfg.adminEnabled=v;render();}));
  if(cfg.adminEnabled)access.append(input('Nytt adminpassord',cfg.adminPassword??'',v=>{if(v==='')delete cfg.adminPassword;else cfg.adminPassword=v;},{type:'password',maxLength:63,placeholder:cfg.hasAdminPassword?'Uendret – passord er lagret':'Velg passord',hint:'Minst 12 tegn. Brukernavn: admin. Tomt felt beholder eventuelt lagret passord.'}));
  access.append(el('p','',cfg.adminEnabled?'Innlogging kreves etter lagring. HTTP Basic er ikke kryptert.':'Ingen innlogging kreves. Alle på samme nettverk kan endre innstillingene.'));
  access.append(el('p','muted','AP-passord endres under Nettverk. Bruk adminpassord dersom andre har tilgang til nettverket.'));
  content.append(access);
  content.append(card('Vedlikehold',btn('Start enheten på nytt','secondary',async()=>{
    if(dirty&&!confirm('Ulagrede endringer går tapt. Fortsette?'))return;
    try{await api('/api/reboot',{});announce('Enheten starter på nytt. Last inn siden igjen om noen sekunder.');suspended=true;}
    catch(e){announce(e.message,true);}
  })));
}

// Read-only overview of this device's configured I/O. Build from cfg (including
// unsaved edits), and read pin states only from the last successful status poll.
// One short action label; detailed parameters belong in the editor.
function describeIoCommand(command,local){
  if(!Array.isArray(command)||!Array.isArray(command[1]))return 'Ingen handling';
  const [fn,a]=command;
  const name=(value,fallback)=>String(value??'').trim()||fallback;
  switch(fn){
    case 'spill_sang':
      return (a[1]===true?'Spill lyd: ':a[1]===false?'Stopp lyd: ':'Lyd: ')+name(a[0],a[1]===false?'alle':'Mangler lydfil');
    case 'spill_sang_fra_kort': {
      const legacy=a.length===2&&typeof a[1]==='string';
      return (a[1]===true?'Start kort: ':a[1]===false?'Stopp kort: ':'Kjør kort: ')+name(legacy?a[1]:a[0],'Mangler kort-ID');
    }
    case 'set_output': {
      const o=local?(cfg.outputs||[]).find(o=>o.id===a[0]):null;
      return name(a[0],'Mangler utgangs-ID')+(o?' (GPIO '+o.pin+')':'')+
        (a[1]===true?' på':a[1]===false?' av':' · ukjent tilstand');
    }
    case 'qlc_input':
      return 'QLC+: '+name(a[0],'Mangler adresse')+' → '+(a[1]??'—');
    default:return 'Ukjent handling';
  }
}
function ioEvents(i){
  const holdLabel='Langt trykk';
  if(i.mode==='hold')return [[holdLabel,i.longPress]];
  if(i.mode==='both')return [['Kort trykk',i.press],[holdLabel,i.longPress]];
  if(i.mode==='momentary'){
    if(!['spill_sang','spill_sang_fra_kort','set_output'].includes(i.press?.[0])||!Array.isArray(i.press?.[1]))
      return [['Trykk',null],['Slipp',null]];
    const start=clone(i.press);
    if(start[0]==='spill_sang_fra_kort')start[1]=normalizeCardCommand(start,true)[1];
    start[1][1]=true;
    const stop=clone(start);stop[1][1]=false;
    return [['Trykk',start],['Slipp',stop]];
  }
  return [['Trykk',i.press]];
}
function ioStatusPill(kind,pin,id){
  const pill=el('span','targetbadge waiting','Ukjent');
  pill.dataset.ioState=kind;
  pill.dataset.ioPin=String(pin);
  if(kind==='output')pill.dataset.ioId=id;
  return pill;
}
function updateIoLive(){
  document.querySelectorAll('[data-io-state]').forEach(node=>{
    let state='waiting',label='Ukjent';
    if(dirty){state='unsaved';label='Ikke lagret';}
    else if(liveAvailable){
      const input=node.dataset.ioState==='input';
      const pin=Number(node.dataset.ioPin);
      const saved=input?(status.inputs||[]).find(i=>i.pin===pin):
        (status.outputs||[]).find(o=>o.pin===pin&&o.id===node.dataset.ioId);
      if(saved){
        const active=input?saved.down:saved.active;
        if(typeof active==='boolean'){
          label=input?(active?'Trykket':'Sluppet'):(active?'PÅ':'AV');
          state=active?'connected':'inactive';
        }
      }else{state='unsaved';label='Ikke lagret';}
    }
    node.textContent=label;
    node.className='targetbadge '+state;
  });
  const freshness=$('#iofreshness');
  if(freshness){
    freshness.textContent=dirty?'Viser ulagrede innstillinger':liveAvailable?'':'Mistet kontakt – status ukjent';
    freshness.hidden=!freshness.textContent;
  }
}
function renderIoOverview(){
  const inputs=[...(cfg.inputs||[])].sort((a,b)=>a.pin-b.pin);
  const outputs=[...(cfg.outputs||[])].sort((a,b)=>a.pin-b.pin);
  content.append(append(el('div','pagehead'),el('h1','','I/O-oversikt')));
  const freshness=el('p','muted io-freshness');freshness.id='iofreshness';freshness.hidden=true;content.append(freshness);
  const section=(label,count,dest)=>append(el('div','io-sectionhead'),
    el('h2','',label+' ('+count+')'),btn('Rediger '+label.toLowerCase(),'secondary small',()=>go(dest)));
  const identity=(name,pin)=>append(el('div','io-identity'),el('strong','',name),el('small','io-pin','GPIO '+pin));
  const listHeader=(...labels)=>append(el('div','io-row io-list-header'),...labels.map(label=>el('span','',label)));
  const targetsFor=i=>(i.targets||[]).map(key=>(cfg.targets||[]).find(t=>t.key===key));
  const targetName=t=>!t?'Ukjent mål':t.transport==='local'?'Lokal':t.name||targetEndpoint(t)||'Uten navn';
  const localInputs=new Map(outputs.map(o=>[o.id,[]]));
  const showRfid=!!cfg.rfid?.enabled;
  content.append(section('Innganger',inputs.length+(showRfid?1:0),'inputs'));
  if(!inputs.length&&!showRfid)content.append(el('div','empty','Ingen innganger konfigurert.'));
  else{
    const list=el('div','io-list io-input-list');
    list.append(listHeader('Inngang','Handling','Mål','Status'));
    for(const i of inputs){
      const destinations=targetsFor(i), local=destinations.some(t=>t?.transport==='local');
      const events=ioEvents(i);
      const actions=el('div','io-actions');
      for(const [trigger,command] of events){
        const action=el('div','io-action');
        if(i.mode!=='press')action.append(el('small','io-trigger',trigger));
        action.append(el('span','',describeIoCommand(command,local)));
        actions.append(action);
        if(local&&command?.[0]==='set_output'&&Array.isArray(command[1])){
          const refs=localInputs.get(command[1][0]);
          if(refs&&!refs.includes(i))refs.push(i);
        }
      }
      const names=append(el('div','io-destinations'),el('small','io-mobile-label','Mål'));
      if(!destinations.length)names.append(el('span','muted','Ingen mål'));
      else for(const t of destinations)names.append(el('span','io-destination',targetName(t)));
      list.append(append(el('div','io-row'),identity(i.name||'Uten navn',i.pin),actions,names,ioStatusPill('input',i.pin)));
    }
    if(showRfid){
      const state=el('span','targetbadge waiting');state.id='rfidiostate';
      const names=append(el('div','io-destinations'),el('small','io-mobile-label','Mål'));
      const destinations=targetsFor(cfg.rfid);
      if(!destinations.length)names.append(el('span','muted','Ingen mål'));
      else for(const t of destinations)names.append(el('span','io-destination',targetName(t)));
      list.append(append(el('div','io-row'),append(el('div','io-identity'),el('strong','','RFID'),el('small','io-pin','MFRC522')),
        el('div','io-actions','Les kort-ID'),names,state));
    }
    content.append(list);
  }
  content.append(section('Utganger',outputs.length,'outputs'));
  if(!outputs.length)content.append(el('div','empty','Ingen utganger konfigurert.'));
  else{
    const list=el('div','io-list io-output-list');
    list.append(listHeader('Utgang','Lokale innganger','Status'));
    for(const o of outputs){
      const refs=localInputs.get(o.id)||[];
      const sources=append(el('div','io-destinations'),el('small','io-mobile-label','Lokale innganger'));
      if(!refs.length)sources.append(el('span','muted','Ingen'));
      else for(const i of refs)sources.append(el('span','io-destination',(i.name||'Uten navn')+' (GPIO '+i.pin+')'));
      list.append(append(el('div','io-row'),identity(o.id||'Mangler utgangs-ID',o.pin),sources,ioStatusPill('output',o.pin,o.id)));
    }
    content.append(list);
  }
}


// The active TCP sessions are reported by the library, not inferred from
// the configured targets. Classify using the SAVED target list.
function connectedPeers(){
  if(!liveAvailable||!Array.isArray(status.elinkConnections))return null;
  return [...new Set(status.elinkConnections.filter(id=>typeof id==='string'&&id.length))];
}
function connectionCountText(){
  const peers=connectedPeers();
  return peers===null?'Ukjent':peers.length+' tilkoblet';
}
function lastTcpResult(target){
  const text=({reply:'Gyldig JSON-svar mottatt',connect_failed:'Tilkobling mislyktes',no_reply:'Mangler gyldig svar',incomplete:'Ufullstendig sending',expired:'Kommando utløpt',no_wifi:'WiFi frakoblet'})[target.tcpLastResult];
  if(!text)return target.tcpLastResult==='none'?'Ingen sending siden oppstart eller lagring.':'Ingen status tilgjengelig.';
  const age=target.tcpLastAgo;
  if(!Number.isFinite(age))return 'Sist: '+text;
  const elapsed=age<60?age+' s':age<3600?Math.floor(age/60)+' min':Math.floor(age/3600)+' t';
  return 'Sist: '+text+' · '+elapsed+' siden';
}
function renderConnections(){
  content.append(heading('Forbindelser','Tilkoblede E-Link-enheter og vanlige TCP-mål med live-status.'));
  const counts=el('div','stats');counts.id='peerstats';content.append(counts);
  const list=el('div','peer-list');list.id='peerlist';
  content.append(card('E-Link-enheter',list));
  const tcp=el('div','peer-list');tcp.id='tcpconnections';
  content.append(card('Vanlig TCP',el('p','muted','TCP kobler til ved sending og lukker forbindelsen etterpå. Klar til sending betyr ikke at mottakeren er tilkoblet.'),tcp));
}
function updateConnectionList(){
  const counts=$('#peerstats'),list=$('#peerlist'),tcp=$('#tcpconnections');
  if(!counts||!list||!tcp)return;
  counts.replaceChildren();list.replaceChildren();tcp.replaceChildren();
  if(!liveAvailable){
    tcp.append(el('p','muted','Mistet kontakt med ESP-en. TCP-status er ukjent.'));
  }else{
    const targets=(status.targets||[]).filter(t=>t.transport==='tcp');
    if(!targets.length)tcp.append(el('div','empty','Ingen vanlige TCP-mål konfigurert.'));
    for(const t of targets){
      const info=append(el('div','targetinfo'),el('strong','peer-id',t.name),el('small','muted',t.destination||'Mangler IP'),el('small','muted',lastTcpResult(t)));
      const state=t.tcpPhase==='connected'?'connected':t.tcpPhase==='connecting'?'connecting':t.state==='unconfigured'?'unconfigured':t.state==='waiting'?'waiting':t.tcpPhase==='idle'?'ready':'unsaved';
      const pill=state==='connected'?el('span','targetbadge peer-online','Tilkoblet'):state==='unsaved'?el('span','targetbadge waiting','Ukjent'):statusPill(state);
      tcp.append(append(el('div','peer-entry'),info,pill));
    }
  }
  const peers=connectedPeers();
  if(peers===null){
    list.append(el('p','muted',liveAvailable?'Firmware rapporterer ikke tilkoblede E-Link-enheter.':'Mistet kontakt med ESP-en. Tilkoblingsstatus er ukjent.'));
    return;
  }
  const targetForId=id=>(status.targets||[]).find(t=>t.transport==='elink'&&t.destination===id);
  const targetCount=peers.filter(id=>targetForId(id)).length;
  const tcpActive=(status.targets||[]).filter(t=>t.transport==='tcp'&&t.tcpPhase==='connected').length;
  for(const [label,value] of [['Aktive E-Link',peers.length],['Herav andre enheter',peers.length-targetCount],['Aktive TCP',tcpActive]])
    counts.append(append(el('div','stat'),el('small','',label),el('strong','',String(value))));
  if(!peers.length){
    let message='Ingen E-Link-enheter er tilkoblet akkurat nå.';
    if(!status.elinkRunning){
      if(!(status.networkReady??(status.connected||status.ap)))message='E-Link er ikke aktivt. Vent på nettverk eller AP.';
      else if(status.elinkError)message='E-Link kunne ikke startes: '+status.elinkError;
      else message='E-Link er ikke aktivt ennå. Kontroller nettverk og oppsett av E-Link-mål eller utganger.';
    }
    list.append(el('div','empty',message));return;
  }
  for(const id of peers.sort((a,b)=>a.localeCompare(b))){
    const target=targetForId(id);
    const info=append(el('div','targetinfo'),el('strong','peer-id',id),
      el('small','muted',target?'Konfigurert mål: '+target.name:'Ikke konfigurert som mål'));
    const connection=append(el('div','peer-entry'),info,
      el('span','targetbadge peer-online','Tilkoblet'));
    list.append(connection);
  }
}

function render(){
  if(!cfg||!status)return;
  content.replaceChildren();
  if(page==='overview'){
    content.append(heading(status.name,'Status og hendelser'));
    const stats=el('div','stats');stats.id='statuscards';content.append(stats);
    const pins=el('div','pinlist');pins.id='livepins';
    const targets=el('div','targetlist');targets.id='livetargets';content.append(card('Målstatus',targets,append(el('div','actions'),btn('Vis forbindelser','secondary small',()=>go('connections')))));
    content.append(card('GPIO-status',pins,append(el('div','actions'),btn('Vis I/O-oversikt','secondary small',()=>go('io')))));
    const log=el('pre','log');log.id='log';content.append(card('Hendelseslogg',log));
  }else if(page==='connections')renderConnections();else if(page==='io')renderIoOverview();else if(page==='inputs')renderInputs();else if(page==='outputs')renderOutputs();else if(page==='targets')renderTargets();else if(page==='network')renderNetwork();else renderSystem();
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
    payload.inputs.forEach(i=>{if(i.mode==='hold')i.press=null;if(i.mode==='press'||i.mode==='momentary')i.longPress=null;if(i.press?.[0]==='spill_sang_fra_kort')i.press=normalizeCardCommand(i.press,i.mode==='momentary');if(i.longPress?.[0]==='spill_sang_fra_kort')i.longPress=normalizeCardCommand(i.longPress,false);if(i.mode==='momentary'&&i.press)i.press[1][1]=true;});
    // Remove any old per-output source fields from migrated configs.
    (payload.outputs||[]).forEach(o=>delete o.sources);
    delete payload.hasOutputToken;delete payload.hasWifiPassword;delete payload.hasAdminPassword;delete payload.hasApPassword;payload.targets.forEach(t=>delete t.hasToken);
    if(!payload.adminEnabled)delete payload.adminPassword;
    const authChanged=payload.adminEnabled!==status.adminEnabled||!!payload.adminPassword;
    const reply=await api('/api/config',payload);
    dirty=false;
    if(reply.restart){
      suspended=true;
      const apHint=reply.wifiMode==='sta'?' STA har ikke reserve-AP; bruk USB ved behov.':' AP: '+(reply.apName||status.apName)+' / '+(reply.apAddress||'192.168.4.1')+' (kan justeres ved subnettkonflikt).';
      announce('Lagret. Enheten starter på nytt. Koble til igjen via http://'+reply.hostname+'.local eller USB.'+apHint);
    }else if(authChanged&&payload.adminEnabled){
      suspended=true;announce('Lagret. Last inn siden på nytt og logg inn som admin.');
    }else{await load();announce('Innstillingene er lagret på ESP-en.');}
  }catch(e){announce('Kunne ikke lagre: '+e.message,true);}
  finally{busy=false;updateSavebar();}
};
load();setInterval(tick,1500);
