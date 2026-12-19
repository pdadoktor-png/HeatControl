const assert=require('node:assert/strict');
const fs=require('node:fs');
const vm=require('node:vm');
const src=fs.readFileSync('include/WebDashboardPage.h','utf8').split('<script>')[1].split('</script>')[0]
  .replace('setInterval(load,2000);load();','');
const nodes=new Map();
const element=id=>{
 if(!nodes.has(id))nodes.set(id,{value:'',innerHTML:'',textContent:'',addEventListener:()=>{},getBoundingClientRect:()=>({width:700,left:0})});
 return nodes.get(id);
};
const now=Math.floor(Date.now()/3600000)*3600;
const data=[
 {t:now-7200,a:5,r:21,b:42,v:null,rl:null,burn:100,covered:3600,alo:4,ahi:6,rlo:20,rhi:22,blo:41,bhi:43},
 {t:now-3600,a:6,r:21,b:43,v:37,rl:30,burn:100,covered:3600,alo:5,ahi:7,rlo:20,rhi:22,blo:42,bhi:44,vlo:36,vhi:38,rllo:29,rlhi:31}
];
const ctx=vm.createContext({document:{getElementById:element,activeElement:null},fetch:async url=>({ok:true,json:async()=>url.startsWith('/api/history/status')?{storage:'RAM',samples:2,burnerStarts:1,burnerSeconds:200,pumpSeconds:240,oilRate:2,estimatedLiters:.1,writeErrors:0}:data}),console});
vm.runInContext(src,ctx);
(async()=>{
 vm.runInContext("renderTemperatures({outside:5,room:21,boiler:42,flow:null,return:null},{setpoint:40})",ctx);
 assert.equal((element('temperatureCards').innerHTML.match(/temperature-card"/g)||[]).length,6);
 assert.ok(element('temperatureCards').innerHTML.includes('—'));
 element('tempRange').value='8760';element('tempPan').value='1000';
 await vm.runInContext('annualLoad("temp",2)',ctx);
 assert.match(element('statsLegend').textContent,/Vorlauf/);
 assert.ok(!element('statsSvg').innerHTML.includes('NaN'));
 assert.ok(element('statsSvg').innerHTML.includes('#fc7294'));
 element('tempRange').value='0';element('statsHours').value='24';
 await vm.runInContext('loadStats()',ctx);
 assert.match(element('statsLegend').textContent,/Rücklauf/);
 assert.ok(!element('statsSvg').innerHTML.includes('NaN'));
 assert.ok(!element('statsSummary').textContent.includes('nicht verfügbar'));
 console.log('Dashboard: Karten, fehlende Werte, Legacy- und neue Jahresdaten sowie Kurzzeitdiagramm OK');
})().catch(err=>{console.error(err);process.exitCode=1;});
