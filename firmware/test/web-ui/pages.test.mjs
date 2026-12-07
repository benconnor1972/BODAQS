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

test('settings retains the displayed revision and omits the retired recording format control',async()=>{
  const writes=[];
  let config={logger_name:'Original',sample_rate_hz:100,log_format:'bodaqs_multi_stream_binary',log_level:-1,
    wifi_networks:Array.from({length:5},()=>({ssid:'',min_rssi:-127,ip:'0.0.0.0',gateway:'0.0.0.0',subnet:'0.0.0.0',dns1:'0.0.0.0'}))};
  const api={read:async()=>({config,configuration_revision:'original-revision'}),
    write:async(path,data,revision)=>{writes.push({path,data,revision});return {accepted:true,applied:true,configuration_revision:'saved-revision'};}};
  const {ctx,dom,dirty}=context(api,{sample_rates:[100,200],log_formats:['bodaqs_multi_stream_binary']});
  const view=await settings(ctx);
  assert.equal(document.querySelector('.notice').hidden,true);
  assert.equal(document.querySelector('[name=log_format]'),null);
  assert.equal(view.inspect,undefined);
  const name=document.querySelector('[name=logger_name]');name.value='Unsaved';name.dispatchEvent(new dom.window.Event('input',{bubbles:true}));
  assert.equal(dirty(),true);
  config={...config,logger_name:'Changed elsewhere'};
  assert.equal(name.value,'Unsaved');
  document.querySelector('form').dispatchEvent(new dom.window.Event('submit',{bubbles:true,cancelable:true}));
  await new Promise(resolve=>setImmediate(resolve));
  assert.equal(writes[0].revision,'original-revision');
  assert.equal(writes[0].data.logger.logger_name,'Unsaved');
  assert.equal('log_format' in writes[0].data.logger,false);
  assert.equal('wifi_ap_password' in writes[0].data.logger,false);
  assert.deepEqual(writes[0].data.logger.wifi_networks,[]);
  assert.equal(document.querySelector('[name=sample_rate_hz],[name=recording_best_effort]'),null);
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

test('sensor list preserves local assignments, omits output and uses matching action buttons',async()=>{
  const assignments=['AIN2','I2C1 [0x68]','UART1','GPIO34','CAN node 2 / On-node IMU'];
  const api={read:async path=>{
    const index=Number(new URL(path,'http://logger.local').searchParams.get('offset'));
    return {configuration_revision:'one',sensors:[{index,name:`Sensor ${index}`,type:'analog_pot',type_label:'Pot',provider:index===4?'can:2':'local',endpoint:index===4?'imu':'',assignment_label:assignments[index],output_mode:'RAW',muted:false}]};
  }};
  const {ctx,dom}=context(api,{sensor_count:5,configuration_revision:'one',sensor_types:[]});
  await sensors(ctx);
  assert.deepEqual([...document.querySelectorAll('th')].map(node=>node.textContent),['#','Name','Type','Input','State','Actions']);
  const rows=[...document.querySelectorAll('tbody tr')];
  assert.deepEqual(rows.map(row=>row.cells[3].textContent),assignments);
  for(const row of rows) {
    const actions=[...row.cells[5].querySelectorAll('a,button')];
    assert.deepEqual(actions.map(node=>node.textContent),['Edit','Mute','Delete']);
    assert.ok(actions[0].classList.contains('button-link'));
    assert.ok(actions.slice(1).every(node=>node.tagName==='BUTTON' && !node.classList.contains('sensor-list-action')));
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
  let checkbox=document.querySelector('tbody input');checkbox.checked=true;checkbox.dispatchEvent(new dom.window.Event('change'));
  assert.equal(document.querySelector('a[href="/recovery"]').textContent,'Manage web UI assets');
  assert.equal([...document.querySelectorAll('table button')].some(item=>item.textContent==='Remove empty folder'),false);
  [...document.querySelectorAll('button')].find(item=>item.textContent==='Next').click();
  await new Promise(resolve=>setImmediate(resolve));
  checkbox=document.querySelector('tbody input');checkbox.checked=true;checkbox.dispatchEvent(new dom.window.Event('change'));
  assert.deepEqual(ctx.selection.paths,['/first.bdq','/last.bdq']);
  dom.window.close();
});

test('files uses a header selection checkbox, compact forms, folder icons and consistent actions',async()=>{
  const entries=[{name:'ride.bdq',path:'/ride.bdq',size:12},
    {name:'rides',path:'/rides',directory:true}, {name:'www',path:'/www',directory:true,protected:true}];
  const api={read:async()=>({entries,total:3,next:-1,revision:'one'})};
  const {ctx,dom}=context(api,{storage_local:true});await files(ctx,'/');
  const toggle=document.querySelector('thead input[type=checkbox]');assert.ok(toggle);
  toggle.checked=true;toggle.dispatchEvent(new dom.window.Event('change'));
  assert.deepEqual(ctx.selection.paths,['/ride.bdq']);assert.equal(document.querySelector('tbody input').checked,true);
  assert.equal(document.querySelector('tbody tr').classList.contains('selected'),true);
  assert.equal(document.querySelector('tbody tr').getAttribute('aria-selected'),'true');
  toggle.checked=false;toggle.dispatchEvent(new dom.window.Event('change'));assert.deepEqual(ctx.selection.paths,[]);
  assert.equal(document.querySelector('tbody tr').classList.contains('selected'),false);
  const labels=[...document.querySelectorAll('button')].map(node=>node.textContent);
  assert.equal(labels.includes('Select page'),false);assert.equal(labels.includes('Clear selection'),false);
  assert.equal(labels.includes('Download ZIP'),false);assert.equal(document.querySelector('iframe'),null);
  const rows=document.querySelectorAll('tbody tr');
  assert.ok(rows[0].querySelector('a[download]').classList.contains('button-link'));
  assert.match(rows[1].cells[1].textContent,/📁.*rides/);
  assert.equal(rows[2].querySelector('a[href="/recovery"]').textContent,'Manage web UI assets');
  assert.ok(rows[2].querySelector('a[href="/recovery"]').classList.contains('button-link'));
  assert.equal(rows[2].querySelector('button'),null);
  const upload=document.querySelector('input[type=file]').closest('form');
  assert.ok(upload.classList.contains('inline-form'));assert.equal(upload.firstElementChild.textContent,'Upload');
  assert.equal(upload.querySelector('small,fieldset'),null);assert.equal(upload.querySelector('input[type=file]').multiple,true);
  const folder=[...document.querySelectorAll('form')].find(node=>node.textContent.includes('Create folder'));
  assert.ok(folder.classList.contains('inline-form'));assert.equal(folder.firstElementChild.textContent,'Create folder');
  assert.equal(folder.querySelector('fieldset'),null);dom.window.close();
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

test('header selection rejects an over-cap page atomically and clears selections from other pages',async()=>{
  const entries=[{name:'next.bdq',path:'/next.bdq',size:1}];
  const api={read:async()=>({entries,total:1,next:-1,revision:'one'})};
  const {ctx,dom}=context(api,{storage_local:true});const errors=[];ctx.error=error=>errors.push(error.message);
  for(let index=0;index<40;index++)ctx.selection.set(`/previous-${index}.bdq`,true);
  await files(ctx,'/');let toggle=document.querySelector('thead input');assert.equal(toggle.indeterminate,true);
  toggle.checked=true;toggle.dispatchEvent(new dom.window.Event('change'));
  assert.equal(ctx.selection.paths.length,40);assert.equal(ctx.selection.selected.has('/next.bdq'),false);assert.match(errors[0],/40/);
  toggle=document.querySelector('thead input');toggle.click();
  assert.deepEqual(ctx.selection.paths,[]);dom.window.close();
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

test('sensor editor omits saved/effective state before and after saving',async()=>{
  const api={read:async path=>path.includes('sensor-types')?{sensor_types:[{params:[]}]}:
    {configuration_revision:'one',sensor:{name:'Fork',type:'analog_pot',provider:'local',params:{}}},
    write:async()=>({configuration_revision:'two',runtime_rebuilt:true})};
  const {ctx,dom}=context(api,{sensor_types:[{type:'analog_pot',label:'Analog Pot'}]});
  const view=await sensor(ctx,0);
  assert.equal(document.querySelector('.notice').hidden,true);
  assert.equal([...document.querySelectorAll('legend')].some(node=>node.textContent==='Saved and effective state'),false);
  assert.equal(document.querySelector('details'),null);
  document.querySelector('form').dispatchEvent(new dom.window.Event('submit',{bubbles:true,cancelable:true}));
  await new Promise(resolve=>setImmediate(resolve));
  assert.equal(view.revision(),'two');assert.equal(document.querySelector('details'),null);
  assert.equal(document.querySelector('.notice').hidden,false);
  assert.equal(document.querySelector('.notice').classList.contains('alert-ok'),true);
  assert.match(document.querySelector('.notice').textContent,/Saved/);dom.window.close();
});

test('sensor actions reject a changed first response before targeting a cached active profile',async()=>{
  const api={read:async()=>({configuration_revision:'new-revision',sensors:[{index:0,sensor_id:'fork',name:'Fork',muted:false}]})};
  const {ctx,dom}=context(api,{recording_profile:{id:'old-profile'},configuration_revision:'old-revision',sensor_count:1,sensor_types:[]});
  await assert.rejects(sensors(ctx),/changed during loading/);
  assert.equal(document.querySelectorAll('tbody tr').length,0);
  dom.window.close();
});

test('adding a shared sensor requests server identity and works without secure-context browser APIs',async()=>{
  const writes=[];
  const api={read:async()=>({configuration_revision:'one',sensors:[]}),write:async(path,data,revision)=>{writes.push({path,data,revision});return {accepted:true,applied:true,configuration_revision:'two'};}};
  const {ctx,dom}=context(api,{recording_profile:{id:'road'},configuration_revision:'one',sensor_count:0,sensor_types:[{type:'analog_pot',label:'Pot'}]});
  await sensors(ctx);
  document.querySelector('[name=Name]').value='Fork';
  document.querySelector('form').dispatchEvent(new dom.window.Event('submit',{cancelable:true,bubbles:true}));
  await new Promise(resolve=>setImmediate(resolve));
  assert.equal(writes[0].data.operation,'add_installation');
  assert.equal(writes[0].data.installation.name,'Fork');
  assert.equal('sensor_id' in writes[0].data,false);
  dom.window.close();
});


test('orientation status cannot authorize stale installation fields',async()=>{
  const writes=[];
  const api={read:async path=>path==='/api/config/v2/catalogue'?{configuration_revision:'displayed-A',sensors:[{id:'frame',name:'Displayed name',type:'bmi270_imu_i2c',parameters:{}}]}:
    path.includes('sensor-types')?{sensor_types:[{params:[]}]}:{configuration_revision:'other-client-B',sensor_id:'frame',phase:'saved'},
    write:async(path,data,revision)=>{writes.push({path,data,revision});return {accepted:true,applied:true,configuration_revision:'saved-C'};}};
  const {ctx,dom}=context(api,{recording_profile:{id:'road'}});const view=await sensor(ctx,'frame');
  [...document.querySelectorAll('button')].find(button=>button.textContent==='Refresh capture status').click();
  await new Promise(resolve=>setImmediate(resolve));
  assert.equal(view.revision(),'displayed-A');assert.equal(document.querySelector('[name=sensor_name]').value,'Displayed name');
  document.querySelector('form').dispatchEvent(new dom.window.Event('submit',{bubbles:true,cancelable:true}));
  await new Promise(resolve=>setImmediate(resolve));assert.equal(writes[0].revision,'displayed-A');dom.window.close();
});

test('remote orientation remains pending through capture and cleanup without replaying mutation',async()=>{
  let finishStatus,completed=false,captures=0;
  const final=new Promise(resolve=>{finishStatus=resolve;});
  const api={read:async path=>path==='/api/config/v2/catalogue'?{configuration_revision:'A',sensors:[{id:'frame',name:'Frame',type:'lsm6dso32x_imu',parameters:{}}]}:
    path.includes('sensor-types')?{sensor_types:[{params:[]}]}:captures?final:{sensor_id:'frame',ready:true,configuration_revision:'A'},
    write:async(path,data,revision)=>{assert.equal(revision,'A');if(data.action==='capture')captures++;return {sensor_id:'frame',operation:captures?7:0,busy:true,configuration_revision:'A'};}};
  const {ctx,dom}=context(api,{recording_profile:{id:'road'}});
  ctx.mutate=async(action,after)=>{const result=await action();await after?.(result);completed=true;return result;};
  const view=await sensor(ctx,'frame');[...document.querySelectorAll('button')].find(button=>button.textContent==='Capture and save orientation').click();
  await new Promise(resolve=>setImmediate(resolve));assert.equal(captures,1);assert.equal(completed,false);
  assert.equal([...document.querySelectorAll('button')].find(button=>button.textContent==='Cancel capture').disabled,false);
  finishStatus({sensor_id:'frame',operation:7,busy:false,cleanup_pending:false,saved:true,phase:'saved',configuration_revision:'B'});
  await new Promise(resolve=>setTimeout(resolve,550));assert.equal(completed,true);assert.equal(captures,1);assert.equal(view.revision(),'A');dom.window.close();
});


test('lost calibration observation after acceptance is uncertain and never replays capture',async()=>{
  let captures=0,failure;
  const api={read:async path=>{
    if(path==='/api/config/v2/catalogue')return {configuration_revision:'A',sensors:[{id:'frame',name:'Frame',type:'lsm6dso32x_imu',parameters:{}}]};
    if(path.includes('sensor-types'))return {sensor_types:[{params:[]}]};
    if(!captures)return {sensor_id:'frame',ready:true,configuration_revision:'A'};
    throw new Error('Connection lost');
  },write:async(path,data)=>{if(data.action==='capture')captures++;return {sensor_id:'frame',operation:captures?7:0,busy:true,configuration_revision:'A'};}};
  const {ctx,dom}=context(api,{recording_profile:{id:'road'}});
  ctx.mutate=async(action)=>{try{return await action();}catch(error){failure=error;}};
  await sensor(ctx,'frame');[...document.querySelectorAll('button')].find(button=>button.textContent==='Capture and save orientation').click();
  await new Promise(resolve=>setTimeout(resolve,550));assert.equal(captures,1);assert.equal(failure?.uncertain,true);dom.window.close();
});
