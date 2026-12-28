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
for(const name of ['overview','inputs','targets','network','system']){
  const n=new Element('button');n.dataset.page=name;root.append(n);
}
function all(node,arr=[]){arr.push(node);for(const child of node.children)all(child,arr);return arr;}
function query(selector){
  const nodes=all(root);
  if(selector.startsWith('#'))return nodes.filter(x=>x.id===selector.slice(1));
  if(selector.startsWith('.'))return nodes.filter(x=>x.className.split(' ').includes(selector.slice(1)));
  if(selector==='[data-page]')return nodes.filter(x=>x.dataset.page);
  if(selector==='[data-target-state]')return nodes.filter(x=>x.dataset.targetState);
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
status={name:"ESP",version:"0.4.0",chip:"ESP32",connected:true,ssid:"test",ip:"192.168.1.2",rssi:-40,uptime:100,log:[],pins:[0,4],targets:[],inputs:[]};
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
