// Dependency-free DOM-model smoke test of real web/app.js, no browser required.
// This does not verify pixel rendering or real browser compatibility.
const fs=require('fs'), vm=require('vm'), assert=require('assert');
class Element {
  constructor(tag){this.tag=tag;this.children=[];this.dataset={};this.className='';this.textContent='';this.classList={toggle:()=>{}};}
  append(...items){this.children.push(...items);}
  replaceChildren(...items){this.children=items;}
  click(){if(this.onclick)this.onclick();}
}
const root=new Element('root');
for(const id of ['content','notice','savebar','dirtytext','discard','save','dot','conn','devname','devchip']){
  const n=new Element('div');n.id=id;root.append(n);
}
for(const name of ['overview','io','inputs','outputs','targets','connections','network','system']){
  const n=new Element('button');n.dataset.page=name;root.append(n);
}
function all(node,arr=[]){arr.push(node);for(const child of node.children)all(child,arr);return arr;}
function query(selector){
  const nodes=all(root);
  if(selector.startsWith('#'))return nodes.filter(x=>x.id===selector.slice(1));
  if(selector.startsWith('.'))return nodes.filter(x=>x.className.split(' ').includes(selector.slice(1)));
  if(selector==='[data-page]')return nodes.filter(x=>x.dataset.page);
  if(selector==='[data-target-state]')return nodes.filter(x=>x.dataset.targetState);
  if(selector==='[data-io-state]')return nodes.filter(x=>x.dataset.ioState);
  if(selector==='[data-output-state]')return nodes.filter(x=>x.dataset.outputState);
  return [];
}
const document={createElement:tag=>new Element(tag),querySelector:s=>query(s)[0]||null,querySelectorAll:query};
const context=vm.createContext({document,console,confirm:()=>true,setInterval:()=>{},Date,Math});
const source=fs.readFileSync('web/app.js','utf8').replace('load();setInterval(tick,1500);','');
vm.runInContext(source,context);
vm.runInContext(`
cfg={schema:2,name:"ESP",hostname:"esp",ssid:"test",elinkId:"ESP",searchPort:25001,elinkPort:15000,
targets:[{key:"a",name:"Lyd",transport:"elink",peer:"Sound",hasToken:true},{key:"b",name:"Lys",transport:"tcp",ip:"192.168.1.3",port:12000}],
inputs:[{name:"Knapp",pin:0,mode:"press",debounce:35,hold:800,press:["qlc_input",["/button1",255]],longPress:null,targets:["a"]}]};
status={name:"ESP",version:"0.4.0",chip:"ESP32",connected:true,ssid:"test",ip:"192.168.1.2",rssi:-40,uptime:100,log:[],pins:[0,4,25],outputPins:[2,25,26],outputs:[],targets:[],inputs:[]};
go("inputs");
`,context);
assert.equal(query('.targetchoice').length,2);
const second=query('.targetchoice')[1].children[0];
second.checked=true;second.onchange();
assert.equal(vm.runInContext('JSON.stringify(cfg.inputs[0].targets)',context),'["a","b"]');
vm.runInContext('go("targets")',context);
const add=all(root).find(x=>x.textContent==='+ Legg til mål');
add.click();
assert.equal(vm.runInContext('cfg.targets.length',context),3);
vm.runInContext('cfg.targets[2].name="Bar";cfg.targets[2].peer="Bar";go("inputs")',context);
const third=query('.targetchoice')[2].children[0];third.checked=true;third.onchange();
assert.equal(vm.runInContext('cfg.inputs[0].targets.length',context),3);
vm.runInContext('go("targets")',context);
// Delete second target. Confirm deletion removes stable references only.
const cards=query('.card');
const remove=all(cards[1],[]).find(x=>x.textContent==='Fjern');
remove.click();
assert.equal(vm.runInContext('cfg.targets.length',context),2);
assert.equal(vm.runInContext('cfg.inputs[0].targets.includes("b")',context),false);
assert.equal(vm.runInContext('cfg.inputs[0].targets.length',context),2);
vm.runInContext('go("network");go("overview");go("system");go("inputs")',context);
console.log('Web target model: add, assign, remove, navigate passed.');

// Card-ID must be selectable in momentary mode, with no database field.
const fieldControl=(label)=>all(root).find(x=>x.className==='field'&&x.children[0]?.textContent===label)?.children[1];
let mode=fieldControl('Knappemodus');mode.value='momentary';mode.onchange();
let fn=fieldControl('EKS-funksjon');assert(fn.children.some(x=>x.value==='spill_sang_fra_kort'));
fn.value='spill_sang_fra_kort';fn.onchange();
assert(!fieldControl('Database'));
let cardId=fieldControl('Kort-ID');cardId.value='000123';cardId.oninput();
assert.equal(vm.runInContext('JSON.stringify(cfg.inputs[0].press)',context),'["spill_sang_fra_kort",["000123",true]]');
assert.deepEqual(query('.preview').map(x=>x.textContent),['["spill_sang_fra_kort",["000123",true]]','["spill_sang_fra_kort",["000123",false]]']);
mode=fieldControl('Knappemodus');mode.value='press';mode.onchange();
assert.equal(vm.runInContext('JSON.stringify(cfg.inputs[0].press)',context),'["spill_sang_fra_kort",["000123"]]');
assert(!fieldControl('Database'));
console.log('Momentary card ID: selection, press/release preview, normal mode and no database field passed.');

// Output configuration and selection of remote output action.
vm.runInContext('go("outputs")',context);
all(root).find(x=>x.textContent==='+ Legg til utgang').click();
assert.equal(vm.runInContext('cfg.outputs[0].pin',context),25);
let oid=fieldControl('Utgangs-ID');oid.value='Takeover';oid.oninput();
assert(!fieldControl('Tillatte avsender-ID-er'));
assert(!fieldControl('Valgfritt mottakstoken'));
assert.equal(query('.output-config').length,1);
assert.equal(query('.io-config-name')[0].textContent,'Takeover');
let outputGpio=fieldControl('GPIO');
assert(outputGpio.children.some(x=>String(x.value)==='2'));
outputGpio.value='2';outputGpio.onchange();
assert.equal(vm.runInContext('cfg.outputs[0].pin',context),2);
assert(query('.pin-warning')[0].textContent.includes('LOW eller flytende'));
all(root).find(x=>x.textContent==='Mottakstoken i Nettverk').click();
assert.equal(vm.runInContext('page',context),'network');
let token=fieldControl('Valgfritt mottakstoken');token.value='valid-token-123456';token.oninput();
assert.equal(vm.runInContext('cfg.outputToken',context),'valid-token-123456');
assert.equal(token.type,'password');
all(root).find(x=>x.textContent==='Fjern token').click();
assert.equal(vm.runInContext('cfg.outputToken',context),'');
assert.equal(fieldControl('Valgfritt mottakstoken').placeholder,'Fjernes ved lagring');
vm.runInContext('cfg.hasOutputToken=true;delete cfg.outputToken;go("network")',context);
assert.equal(fieldControl('Valgfritt mottakstoken').placeholder,'Uendret – token er lagret');
assert.equal(fieldControl('Valgfritt mottakstoken').value,'');
assert.equal(vm.runInContext('cfg.outputs[0].sources',context),undefined);
vm.runInContext('go("inputs")',context);
mode=fieldControl('Knappemodus');mode.value='momentary';mode.onchange();
fn=fieldControl('EKS-funksjon');fn.value='set_output';fn.onchange();
let destination=fieldControl('Utgangs-ID hos mottaker');destination.value='Takeover';destination.oninput();
assert.deepEqual(query('.preview').map(x=>x.textContent),['["set_output",["Takeover",true]]','["set_output",["Takeover",false]]']);
console.log('Outputs UI: add, token-only access, momentary output previews passed.');

// I/O overview uses the same config and live status and never exposes secrets.
vm.runInContext(`
cfg.name="E-Link scene";
cfg.elinkId="ESP-SCENE";
cfg.hasOutputToken=true;
cfg.outputToken="private-token-987654";
cfg.targets=[
  {key:"lamp",name:"Lysmodul",transport:"elink",peer:"ESP-LYS",token:"private-target-token-123456"},
  {key:"sound",name:"Lydserver",transport:"tcp",ip:"192.168.1.30",port:12000}
];
cfg.inputs=[
  {pin:13,name:"Lys",mode:"momentary",press:["set_output",["lampe",true]],longPress:null,targets:["lamp","sound"]},
  {pin:0,name:"Musikk",mode:"both",hold:900,press:["spill_sang_fra_kort",["000123"]],longPress:["spill_sang",["sang",true,0.75,true,"Scene 1","melding"]],targets:["sound"]},
  {pin:4,name:"OSC",mode:"hold",hold:1400,press:["set_output",["SKAL-IKKE-VISES",true]],longPress:["qlc_input",["/button1",200]],targets:["lamp"]},
  {pin:14,name:"Uten mål",mode:"press",press:["spill_sang",["",false,1,false,"",""]],targets:[]}
];
cfg.outputs=[{id:"Relay",pin:25,activeLow:true},{id:"LED",pin:26,activeLow:false}];
status.elinkId=cfg.elinkId;status.inputs=cfg.inputs.map(i=>({pin:i.pin,name:i.name,down:i.pin===13,targetCount:i.targets.length}));
status.outputs=[{id:"Relay",pin:25,active:true},{id:"LED",pin:26,active:false}];
dirty=false;liveAvailable=true;
`,context);
const before=vm.runInContext('JSON.stringify(cfg)',context);
vm.runInContext('go("io")',context);
assert.equal(vm.runInContext('JSON.stringify(cfg)',context),before);
const textOnPage=()=>all(query('#content')[0]).map(n=>n.textContent).join('\n');
for(const expected of ['I/O-oversikt','Innganger (4)','Utganger (2)','Kort trykk','Langt trykk','Kjør kort: 000123','Spill lyd: sang','lampe på','lampe av','QLC+: /button1 → 200','Lysmodul','Lydserver','Ingen mål','Stopp lyd: alle','Relay','LED','Lokale innganger']){
  assert(textOnPage().includes(expected),expected);
}
for(const hidden of ['SKAL-IKKE-VISES','private-token-987654','private-target-token-123456','Volum 75 %','Pause Spotify','Scene:','Broadcast:','192.168.1.30','ESP-LYS','Aktiv LOW','Aktiv HIGH','Token kreves','ESP-SCENE','900 ms','1400 ms','Live-status oppdateres','Mottar set_output'])assert(!textOnPage().includes(hidden),hidden);
assert.equal(query('.io-row').length,8); // one header + one row for each pin in both lists
assert.equal(query('.io-list-header').length,2);
assert(query('#iofreshness')[0].hidden);
const badge=(kind,pin)=>query('[data-io-state]').find(x=>x.dataset.ioState===kind&&Number(x.dataset.ioPin)===pin);
assert.equal(badge('input',13).textContent,'Trykket');
assert.equal(badge('input',0).textContent,'Sluppet');
assert.equal(badge('output',25).textContent,'PÅ');
assert.equal(badge('output',26).textContent,'AV');
vm.runInContext('status.inputs[0].down=false;status.outputs[0].active=false;updateStatus()',context);
assert.equal(badge('input',13).textContent,'Sluppet');
assert.equal(badge('output',25).textContent,'AV');
vm.runInContext('liveAvailable=false;updateIoLive()',context);
assert(query('[data-io-state]').every(x=>x.textContent==='Ukjent'));
vm.runInContext('liveAvailable=true;dirty=true;go("io")',context);
assert(query('[data-io-state]').every(x=>x.textContent==='Ikke lagret'));
assert(textOnPage().includes('Viser ulagrede innstillinger'));
vm.runInContext('dirty=false;cfg.outputs=[];cfg.inputs=[];go("io")',context);
assert(textOnPage().includes('Ingen innganger konfigurert'));
assert(textOnPage().includes('Ingen utganger konfigurert'));
assert.equal(query('[data-io-state]').length,0);
vm.runInContext('go("overview")',context);
all(root).find(x=>x.textContent==='Vis I/O-oversikt').click();
assert.equal(vm.runInContext('page',context),'io');
all(root).find(x=>x.textContent==='Rediger innganger').click();
assert.equal(vm.runInContext('page',context),'inputs');
vm.runInContext('go("overview")',context);
const identityCard=query('.stat').find(x=>x.children[0].textContent==='E-Link-ID');
assert(identityCard);assert.equal(identityCard.children[1].textContent,'ESP-SCENE');
vm.runInContext('cfg.elinkId="PENDING";dirty=true;go("overview")',context);
assert.equal(query('.stat').find(x=>x.children[0].textContent==='E-Link-ID').children[1].textContent,'ESP-SCENE');
vm.runInContext('cfg.inputs=[{pin:0,name:"Knapp A",mode:"press",debounce:35,hold:800,press:defaultCommand(),targets:[]},{pin:4,name:"Knapp B",mode:"press",debounce:35,hold:800,press:defaultCommand(),targets:[]}];go("inputs")',context);
assert.equal(query('.input-config').length,2);
for(const group of query('.input-config')){
 assert(all(group).some(n=>n.className==='targetpicker'));
 assert(all(group).some(n=>n.className==='command'));
 const pinField=all(group).find(x=>x.className==='field'&&x.children[0]?.textContent==='GPIO').children[1];
 assert(!pinField.children.some(o=>String(o.value)==='2'));
}
let nameField=fieldControl('Navn');nameField.value='Nytt navn';nameField.oninput();
assert.equal(query('.io-config-name')[0].textContent,'Nytt navn');
vm.runInContext('cfg.outputs=[{pin:2,id:"LED",activeLow:false},{pin:25,id:"Relay",activeLow:true}];go("outputs")',context);
assert.equal(query('.output-config').length,2);
assert.equal(query('.pin-warning').filter(n=>n.textContent.includes('GPIO 2')).length,1);
for(const group of query('.output-config'))assert(all(group).some(n=>n.textContent==='Polaritet'));
console.log('GPIO2, overview identity, token relocation and card grouping passed.');
console.log('Compact I/O overview: all input modes, essential actions, multiple targets, one row per pin, suppressed details, live/pending/offline, empty config, navigation and secret redaction passed.');

// Live connections come from real API peer IDs, not from configured targets.
vm.runInContext(`
liveAvailable=true;dirty=false;status.connected=true;status.elinkRunning=true;
status.elinkConnections=["ESP-Input","<id & test>","ESP-Lamp"];
status.targets=[
 {key:"lamp",name:"Lys",transport:"elink",destination:"ESP-Lamp",connected:true,state:"connected"},
 {key:"absent",name:"Frakoblet E-Link",transport:"elink",destination:"ESP-Offline",connected:false,state:"searching"},
 {key:"tcp1",name:"EKS TCP",transport:"tcp",destination:"192.168.1.10:12000",connected:true,state:"connected",tcpPhase:"connected",tcpLastResult:"reply",tcpLastAgo:12},
 {key:"tcp2",name:"TCP på vent",transport:"tcp",destination:"192.168.1.20:12000",connected:false,state:"ready",tcpPhase:"idle",tcpLastResult:"connect_failed",tcpLastAgo:90},
 {key:"tcp3",name:"Mangler mottaker",transport:"tcp",destination:"",connected:false,state:"unconfigured",tcpPhase:"idle",tcpLastResult:"none"}
];
go("overview");
`,context);
assert.equal(query('#connectioncount')[0].textContent,'3 tilkoblet');
all(root).find(x=>x.textContent==='Vis forbindelser').click();
assert.equal(vm.runInContext('page',context),'connections');
const textIn=id=>all(query('#'+id)[0]).map(n=>n.textContent).join('\n');
assert.equal(query('#peerlist')[0].children.length,3);
assert(textIn('peerlist').includes('<id & test>')); // rendered as text, never markup
assert(textIn('peerlist').includes('ESP-Input'));
assert(textIn('peerlist').includes('Konfigurert mål: Lys'));
assert(textIn('peerlist').includes('Ikke konfigurert som mål'));
assert(!textIn('peerlist').includes('ESP-Offline'));
assert.equal(query('#tcpconnections')[0].children.length,3);
assert(textIn('tcpconnections').includes('Tilkoblet'));
assert(textIn('tcpconnections').includes('Klar til sending'));
assert(textIn('tcpconnections').includes('Tilkobling mislyktes · 1 min siden'));
assert(textIn('tcpconnections').includes('Gyldig JSON-svar mottatt · 12 s siden'));
assert(textIn('tcpconnections').includes('Mangler IP'));
assert.equal(query('#peerstats')[0].children.map(n=>n.children[1].textContent).join(','),'3,2,1');
vm.runInContext('status.elinkConnections=["ESP-Lamp"];status.targets[2].tcpPhase="connecting";status.targets[2].state="connecting";updateStatus()',context);
assert.equal(query('#peerlist')[0].children.length,1);
assert(textIn('tcpconnections').includes('Kobler til …'));
assert.equal(query('#peerstats')[0].children.map(n=>n.children[1].textContent).join(','),'1,0,0');
vm.runInContext('status.elinkConnections=[];status.targets[2].tcpPhase="idle";status.targets[2].state="ready";updateStatus()',context);
assert(textIn('peerlist').includes('Ingen E-Link-enheter er tilkoblet'));
assert(!textIn('tcpconnections').includes('Tilkoblet\n'));
vm.runInContext('liveAvailable=false;updateConnectionList()',context);
assert(textIn('peerlist').includes('ukjent'));
assert(textIn('tcpconnections').includes('ukjent'));
vm.runInContext('liveAvailable=true;delete status.elinkConnections;delete status.targets[2].tcpPhase;updateConnectionList()',context);
assert(textIn('peerlist').includes('Firmware rapporterer ikke'));
assert(textIn('tcpconnections').includes('Ukjent'));
console.log('Connections UI: inbound vs configured, real counts, TCP active/connecting/idle, history, disconnect and missing API passed.');

// Network modes and local target control, without requiring a live WiFi link.
vm.runInContext(`
cfg.wifiMode="auto";cfg.apSsid="";cfg.apAddress="192.168.4.1";cfg.hasApPassword=true;
cfg.ssid="STA-net";cfg.targets=[];cfg.inputs=[];cfg.outputs=[{id:"LED",pin:2,activeLow:false}];
status.wifiMode="auto";status.connected=false;status.ap=true;status.apName="E-Link-test";status.apIp="192.168.4.1";status.networkReady=true;
dirty=false;liveAvailable=true;cfg.hasOutputToken=false;delete cfg.outputToken;cfg.adminEnabled=false;go("network");
`,context);
assert.equal(fieldControl('Modus').children.length,4);
assert(fieldControl('Nettverksnavn (SSID)')&&fieldControl('AP-navn (SSID)'));
let networkMode=fieldControl('Modus');networkMode.value='ap';networkMode.onchange();
assert(!fieldControl('Nettverksnavn (SSID)'));assert(fieldControl('Nytt AP-passord'));
networkMode=fieldControl('Modus');networkMode.value='sta';networkMode.onchange();
assert(fieldControl('Nettverksnavn (SSID)'));assert(!fieldControl('AP-navn (SSID)'));
networkMode=fieldControl('Modus');networkMode.value='ap_sta';networkMode.onchange();
assert(fieldControl('Nettverksnavn (SSID)')&&fieldControl('AP-IP /24'));
let pass=fieldControl('Nytt AP-passord');pass.value='my-test-pass';pass.oninput();
assert.equal(vm.runInContext('cfg.apPassword',context),'my-test-pass');
pass.value='';pass.oninput();assert.equal(vm.runInContext('cfg.apPassword',context),undefined);
vm.runInContext('go("targets")',context);
all(root).find(x=>x.textContent==='+ Lokalt mål').click();
assert.equal(vm.runInContext('cfg.targets[0].transport',context),'local');
assert(all(root).find(x=>x.textContent==='+ Lokalt mål').disabled);
assert(!fieldControl('IPv4-adresse'));assert(!fieldControl('Mottakerens E-Link-ID'));
vm.runInContext('status.pins=[0,13];go("inputs")',context);
all(root).find(x=>x.textContent==='+ Legg til knapp').click();
assert.equal(vm.runInContext('cfg.inputs[0].press[0]',context),'set_output');
let localSelector=fieldControl('Lokal utgang');assert(localSelector.children.some(x=>x.value==='LED'));
localSelector.value='LED';localSelector.onchange();
mode=fieldControl('Knappemodus');mode.value='momentary';mode.onchange();
assert.deepEqual(query('.preview').map(x=>x.textContent),['["set_output",["LED",true]]','["set_output",["LED",false]]']);
vm.runInContext('go("io")',context);
assert(query('.io-destination').some(n=>n.textContent==='Lokal'));
assert(textOnPage().includes('LED (GPIO 2) på'));
assert(textOnPage().includes('LED (GPIO 2) av'));
const sourceList=all(query('.io-output-list')[0]).filter(n=>n.className==='io-destination');
assert.equal(sourceList.length,1);
assert(sourceList[0].textContent.endsWith('(GPIO 0)'));
vm.runInContext('dirty=false;status.usb=false;go("outputs")',context);
assert(query('.local-control').every(x=>!x.disabled));
vm.runInContext('cfg.hasOutputToken=true;refreshManualControls()',context);
assert(query('.local-control').every(x=>x.disabled));
vm.runInContext('status.usb=true;refreshManualControls()',context);
assert(query('.local-control').every(x=>!x.disabled));
vm.runInContext('dirty=true;markDirty()',context);
assert(query('.local-control').every(x=>x.disabled));
console.log('Network mode settings, local output target, momentary release, overview mapping and manual control authorization passed.');

// RFID: optional reader, reserved SPI pins, server-only target selection,
// last UID and compact overview. Existing pin configuration is not deleted.
vm.runInContext(`
cfg.rfid={enabled:false,legacyUid:true,targets:[]};
cfg.targets=[{key:"server",name:"Lydserver",transport:"elink",peer:"Server"},{key:"tcp",name:"TCP",transport:"tcp",ip:"192.168.1.2",port:12000},{key:"local",name:"Lokal",transport:"local"}];
cfg.inputs=[{name:"Knapp",pin:19,mode:"press",debounce:35,hold:800,press:["spill_sang_fra_kort",["1"]],targets:["server"]}];
cfg.outputs=[{id:"LED",pin:2,activeLow:false}];
status.pins=[0,13,18,19,22,23];status.outputPins=[2,13,18,19,22,23,25];
status.rfid={supported:true,enabled:false,state:"disabled",present:false,lastUid:"",lastCardId:"",incompatible:false};
dirty=false;liveAvailable=true;go("inputs");
`,context);
const readerCard=query('.rfid-config')[0];assert(readerCard);
const enable=all(readerCard).find(x=>x.tag==='input'&&x.type==='checkbox');enable.checked=true;enable.onchange();
assert(vm.runInContext('cfg.rfid.enabled',context));
assert(textOnPage().includes('Flytt GPIO 19'));
assert.equal(all(query('.rfid-config')[0]).filter(x=>x.className==='targetchoice').length,2);
const rfidTarget=all(query('.rfid-config')[0]).find(x=>x.className==='targetchoice').children[0];
rfidTarget.checked=true;rfidTarget.onchange();
assert.equal(vm.runInContext('JSON.stringify(cfg.rfid.targets)',context),'["server"]');
const inputPin=fieldControl('GPIO');assert(inputPin.children.some(o=>String(o.value)==='19'));assert(!inputPin.children.some(o=>String(o.value)==='18'));
inputPin.value='13';inputPin.onchange();
assert(!textOnPage().includes('Flytt GPIO 19'));
vm.runInContext('go("outputs")',context);
assert(!fieldControl('GPIO').children.some(o=>["18","19","22","23"].includes(String(o.value))));
vm.runInContext('dirty=false;status.rfid={supported:true,enabled:true,state:"ready",present:true,lastUid:"DEADBEEF",lastCardId:"DEADBEEF22",incompatible:false};go("inputs")',context);
assert.equal(query('#rfidlastcard')[0].textContent,'DEADBEEF22');
assert.equal(query('#rfidstate')[0].textContent,'Kort lest');
vm.runInContext('go("io")',context);
assert(textOnPage().includes('MFRC522')&&textOnPage().includes('Les kort-ID'));
assert.equal(query('#rfidiostate')[0].textContent,'Kort lest');
vm.runInContext('status.rfid.present=false;updateStatus()',context);
assert.equal(query('#rfidiostate')[0].textContent,'Klar');
vm.runInContext('go("targets")',context);
all(query('.card')[0]).find(n=>n.textContent==='Fjern').click();
assert.equal(vm.runInContext('cfg.rfid.targets.length',context),0);
console.log('RFID UI: opt-in, SPI pin conflicts, remote-only targets, readout, compact I/O and target deletion passed.');
