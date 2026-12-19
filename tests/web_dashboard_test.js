const assert=require('node:assert/strict');
const fs=require('node:fs');
const vm=require('node:vm');
const src=fs.readFileSync('include/WebDashboardPage.h','utf8').split('<script>')[1].split('</script>')[0]
  .replace('setInterval(load,2000);load();','');
const nodes=new Map();
const element=id=>{
 if(!nodes.has(id))nodes.set(id,{value:'',checked:false,disabled:false,hidden:false,innerHTML:'',textContent:'',style:{},classList:{contains:()=>false,toggle:()=>{}},addEventListener:()=>{},getBoundingClientRect:()=>({width:700,left:0})});
 return nodes.get(id);
};
const now=Math.floor(Date.now()/3600000)*3600;
const data=[
 {t:now-7200,a:5,r:21,b:42,v:null,rl:null,burn:100,covered:3600,alo:4,ahi:6,rlo:20,rhi:22,blo:41,bhi:43},
 {t:now-3600,a:6,r:21,b:43,v:37,rl:30,burn:100,covered:3600,alo:5,ahi:7,rlo:20,rhi:22,blo:42,bhi:44,vlo:36,vhi:38,rllo:29,rlhi:31}
];
let extensions={sensors:false,mixer:false};
const status={version:'0.6.1',outside:5,room:21,boiler:42,flow:37,return:30,setpoint:40,simulationRunning:true,inputMode:1,pumpDemand:true,pumpReason:'Test',burnerSeconds:200,simulationSeconds:300,mixer:{mode:'Aus',direction:'STOPP',target:40,valid:true}};
const ctx=vm.createContext({document:{getElementById:element,activeElement:null},fetch:async url=>({ok:true,json:async()=>url==='/api/status'?{...status,extensions}:url.startsWith('/api/history/status')?{extensions,storage:'RAM',samples:2,burnerStarts:1,burnerSeconds:200,pumpSeconds:240,oilRate:2,estimatedLiters:.1,writeErrors:0}:data}),console});
vm.runInContext(src,ctx);
const sync=(sensors,mixer)=>{extensions={sensors,mixer};vm.runInContext(`syncExtensions(${JSON.stringify(extensions)})`,ctx);};
const render=()=>vm.runInContext("renderTemperatures({outside:5,room:21,boiler:42,flow:null,return:null},{setpoint:40})",ctx);
const cards=()=> (element('temperatureCards').innerHTML.match(/temperature-card"/g)||[]).length;
(async()=>{
 sync(false,false);render();
 assert.equal(cards(),4);
 assert.equal(element('mixerNav').hidden,true);
 assert.equal(element('extensionMixer').disabled,true);
 assert.equal(element('circuitFilterSettings').hidden,true);
 element('tempRange').value='8760';element('tempPan').value='1000';
 await vm.runInContext('annualLoad("temp",2)',ctx);
 assert.doesNotMatch(element('statsLegend').textContent,/Vorlauf/);
 assert.ok(!element('statsSvg').innerHTML.includes('#fc7294'));

 sync(true,false);render();
 assert.equal(cards(),6);
 assert.ok(element('temperatureCards').innerHTML.includes('—'));
 assert.equal(element('mixerNav').hidden,true);
 assert.equal(element('extensionMixer').disabled,false);
 assert.equal(element('circuitFilterSettings').hidden,false);
 assert.match(element('statsLegend').textContent,/Vorlauf/);
 assert.ok(element('statsSvg').innerHTML.includes('#fc7294'));
 assert.ok(!element('statsSvg').innerHTML.includes('NaN'));
 sync(true,true);
 assert.equal(element('mixerNav').hidden,false);
 sync(false,true); // invalid state is also sanitized client side
 assert.equal(element('extensionMixer').checked,false);
 assert.equal(element('mixerNav').hidden,true);
 assert.ok(!element('statsSvg').innerHTML.includes('#fc7294'));
 sync(true,false);
 element('tempRange').value='0';element('statsHours').value='24';
 await vm.runInContext('loadStats()',ctx);
 assert.match(element('statsLegend').textContent,/Rücklauf/);
 assert.ok(!element('statsSvg').innerHTML.includes('NaN'));
 assert.ok(!element('statsSummary').textContent.includes('nicht verfügbar'));
 sync(false,false);render();
 assert.equal(cards(),4);
 assert.doesNotMatch(element('statsLegend').textContent,/Rücklauf/);
 assert.ok(!element('statsSvg').innerHTML.includes('#fc7294'));
 // Full status-poll smoke test: no undefined function may abort the UI update.
 vm.runInContext('loadedProgram=true;loadSensors=async()=>{};loadRelayDiagnostics=async()=>{};drawHeatingCurve=()=>{};loadTank=async()=>{};',ctx);
 await vm.runInContext('load()',ctx);
 assert.match(element('pumpState').innerHTML,/Heizkreispumpenanforderung/);
 assert.doesNotMatch(element('state').textContent,/Verbindung fehlgeschlagen/);
 console.log('Dashboard: 3 configurations, hiding live/cards/charts, legacy data, status update OK');
})().catch(err=>{console.error(err);process.exitCode=1;});
