import test from 'node:test';
import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {settings} from '../../www/app/settings.js';
import {sensors,sensor} from '../../www/app/sensors.js';
import {files} from '../../www/app/files.js';
import {Selection} from '../../www/app/client.js';
const require=createRequire(new URL('../../www/package.json',import.meta.url));
const {JSDOM}=require('jsdom');

function context(api,state) {
  const dom=new JSDOM('<main></main>',{url:'http://logger.local/'});
  globalThis.document=dom.window.document;
  let dirty=false,submitted;
  const ctx={api,state,selection:new Selection(),active:()=>true,
    mount:title=>{const page=document.querySelector('main');page.replaceChildren();return page;},
    watch:form=>form.addEventListener('input',()=>{dirty=true;}),clean:()=>{dirty=false;},
    mutate:async(action,after)=>{submitted=await action();await after?.(submitted);return submitted;},
    reload:async()=>{},message:()=>{},error:error=>{throw error;}};
  return {ctx,dom,dirty:()=>dirty,submitted:()=>submitted};
}

test('settings preserves user edits while conflict inspection reads current configuration',async()=>{
  const writes=[];
  let config={logger_name:'Original',sample_rate_hz:100,log_format:'bodaqs_multi_stream_binary',log_level:-1,
    wifi_networks:Array.from({length:5},()=>({ssid:'',min_rssi:-127,ip:'0.0.0.0',gateway:'0.0.0.0',subnet:'0.0.0.0',dns1:'0.0.0.0'}))};
  const api={read:async()=>({config,configuration_revision:'original-revision'}),
    write:async(path,data,revision)=>{writes.push({path,data,revision});return {configuration_revision:'saved-revision'};}};
  const {ctx,dom,dirty}=context(api,{sample_rates:[100,200],log_formats:['bodaqs_multi_stream_binary']});
  const view=await settings(ctx);
  const name=document.querySelector('[name=logger_name]');name.value='Unsaved';name.dispatchEvent(new dom.window.Event('input',{bubbles:true}));
  assert.equal(dirty(),true);
  config={...config,logger_name:'Changed elsewhere'};
  assert.equal((await view.inspect()).config.logger_name,'Changed elsewhere');
  assert.equal(name.value,'Unsaved');
  document.querySelector('form').dispatchEvent(new dom.window.Event('submit',{bubbles:true,cancelable:true}));
  await new Promise(resolve=>setImmediate(resolve));
  assert.equal(writes[0].revision,'original-revision');
  assert.equal(writes[0].data.logger_name,'Unsaved');
  assert.equal('wifi_ap_password' in writes[0].data,false);
  assert.equal('password' in writes[0].data.wifi_networks[0],false);
  assert.equal(view.revision(),'saved-revision');dom.window.close();
});

test('sensor list loads one sensor per response and detects changing revisions',async()=>{
  const requests=[];
  const api={read:async path=>{requests.push(path);const second=path.includes('offset=1');return {
    configuration_revision:second?'new':'old',sensors:[{index:0,name:'Fork',type_label:'Pot',provider:'local',muted:false}]};}};
  const {ctx,dom}=context(api,{sensor_count:2,configuration_revision:'old',sensor_types:[]});
  await assert.rejects(sensors(ctx),/changed during loading/);
  assert.deepEqual(requests,['/api/v1/sensors?offset=0&limit=1','/api/v1/sensors?offset=1&limit=1']);
  dom.window.close();
});

test('sensor names render as text rather than executable markup',async()=>{
  const api={read:async()=>({configuration_revision:'one',sensors:[{index:0,name:'<script>alert(1)</script>',type_label:'Pot',provider:'local',muted:false}]})};
  const {ctx,dom}=context(api,{sensor_count:1,configuration_revision:'one',sensor_types:[{type:'analog_pot',label:'Pot'}]});
  await sensors(ctx);
  assert.equal(document.querySelectorAll('script').length,0);
  assert.match(document.querySelectorAll('td')[1].textContent,/<script>/);
  dom.window.close();
});

test('sensor list preserves local assignments, output columns and matching action appearance',async()=>{
  const assignments=['AIN2','I2C1 [0x68]','UART1','GPIO34','CAN node 2 / On-node IMU'];
  const api={read:async path=>{
    const index=Number(new URL(path,'http://logger.local').searchParams.get('offset'));
    return {configuration_revision:'one',sensors:[{index,name:`Sensor ${index}`,type:'analog_pot',type_label:'Pot',provider:index===4?'can:2':'local',endpoint:index===4?'imu':'',assignment_label:assignments[index],output_mode:'RAW',muted:false}]};
  }};
  const {ctx,dom}=context(api,{sensor_count:5,configuration_revision:'one',sensor_types:[]});
  await sensors(ctx);
  assert.deepEqual([...document.querySelectorAll('th')].map(node=>node.textContent),['#','Name','Type','Input','State','Output','Actions']);
  const rows=[...document.querySelectorAll('tbody tr')];
  assert.deepEqual(rows.map(row=>row.cells[3].textContent),assignments);
  assert.equal(rows[0].cells[5].textContent,'RAW');
  for(const row of rows) {
    const actions=[...row.cells[6].querySelectorAll('a,button')];
    assert.deepEqual(actions.map(node=>node.textContent),['Edit','Mute','Delete']);
    assert.ok(actions.every(node=>node.classList.contains('sensor-list-action')));
  }
  dom.window.close();
});

test('file selection survives paging and bundle rows have no mutation action',async()=>{
  const api={read:async path=>{
    const next=path.includes('offset=40');
    const entries=next?[{name:'last.bdq',path:'/last.bdq',directory:false,size:1}]:[
      {name:'first.bdq',path:'/first.bdq',directory:false,size:1},
      {name:'www',path:'/www',directory:true,protected:true,size:0}];
    return {entries,total:41,next:next?-1:40,revision:'directory-snapshot'};
  }};
  const {ctx,dom}=context(api,{storage_local:true});
  await files(ctx,'/');
  let checkbox=document.querySelector('table input');checkbox.checked=true;checkbox.dispatchEvent(new dom.window.Event('change'));
  assert.match(document.querySelector('table').textContent,/Managed through recovery/);
  assert.equal([...document.querySelectorAll('table button')].some(item=>item.textContent==='Remove empty folder'),false);
  [...document.querySelectorAll('button')].find(item=>item.textContent==='Next').click();
  await new Promise(resolve=>setImmediate(resolve));
  checkbox=document.querySelector('table input');checkbox.checked=true;checkbox.dispatchEvent(new dom.window.Event('change'));
  assert.deepEqual(ctx.selection.paths,['/first.bdq','/last.bdq']);
  dom.window.close();
});

test('upload recovery controls remain available while USB owns the card',async()=>{
  const writes=[];
  const api={read:async()=>({}),write:async(...args)=>{writes.push(args);return {};}};
  const {ctx,dom}=context(api,{storage_local:false,upload_mode:true,upload_exit_pending:true,usb_state:'error'});
  ctx.refreshState=async()=>{};
  await files(ctx,'/');
  const controls=[...document.querySelectorAll('button')];
  controls.find(item=>item.textContent==='Cancel exit').click();
  await new Promise(resolve=>setImmediate(resolve));
  controls.find(item=>item.textContent==='Retry storage').click();
  await new Promise(resolve=>setImmediate(resolve));
  assert.deepEqual(writes.map(args=>args[0]),['/api/v1/upload-mode/cancel-exit','/api/v1/upload-mode/retry-storage']);
  dom.window.close();
});

test('local BMI270 mounting fields are rendered from firmware metadata',async()=>{
  const api={read:async path=>path.includes('sensor-types')?{sensor_types:[{params:[
    {key:'orient_plane',type:'enum',choices:'xy,yz,xz',default:'xz'},
    {key:'orient_normal_sign',type:'enum',choices:'1,-1',default:'1'}]}]}:
    {configuration_revision:'mounting',sensor:{index:0,name:'Frame',type:'bmi270_imu_i2c',provider:'local',params:{orient_plane:'xy',orient_normal_sign:-1}}}};
  const {ctx,dom}=context(api,{sensor_types:[{type:'bmi270_imu_i2c',label:'BMI270'}]});
  await sensor(ctx,0);
  assert.equal(document.querySelector('[name=orient_plane]').value,'xy');
  assert.equal(document.querySelector('[name=orient_normal_sign]').value,'-1');
  dom.window.close();
});
