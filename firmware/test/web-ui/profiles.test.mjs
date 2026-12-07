import test from 'node:test';
import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {profiles} from '../../www/app/profiles.js';
const require=createRequire(new URL('../../www/package.json',import.meta.url));
const {JSDOM}=require('jsdom');

function setup(sensorSettings=false) {
  const dom=new JSDOM('<main></main>',{url:'http://logger.local/#profiles?id=trail'});
  globalThis.document=dom.window.document;
  const calls=[],navigation=[];
  const list={configuration_revision:'snapshot',selected_profile:'road',profiles:[{id:'road',name:'Road'},{id:'trail',name:'Trail'}]};
  const api={read:async path=>path==='/api/config/v2/profiles'?list:path==='/api/config/v2/capture-options'?{sensor_types:[{type:'analog_pot',modes:'native',rates_hz:'100,200',default_rate_hz:100}]}:path==='/api/config/v2/catalogue'?{configuration_revision:'snapshot',sensors:sensorSettings?[{id:'fork',name:'Fork',type:'analog_pot'}]:[]}:{profile:{id:'trail',name:'Trail',policy:'best_effort',sensors:sensorSettings?[{sensor_id:'fork',muted:false,capture:{rate_hz:100,mode:'native',opaque:{future:true},parameters:{untouched:3}}}]:[]}},
    write:async(path,data,revision,method)=>{calls.push({path,data,revision,method});return {accepted:true,applied:true,configuration_revision:'saved'};}};
  const ctx={api,state:{configuration_mutable:true,recording_profile:{id:'road',name:'Road'}},active:()=>true,
    mount:title=>{const node=document.querySelector('main');node.replaceChildren();return node;},
    watch:()=>{},clean:()=>{},reload:async()=>{},navigate:hash=>navigation.push(hash),message:()=>{},
    mutate:async(action,after)=>{const result=await action();await after?.(result);return result;}};
  return {dom,ctx,calls,navigation};
}

test('opening or selecting a profile does not activate it; activation uses its stable ID and displayed revision',async()=>{
  const {dom,ctx,calls,navigation}=setup();
  await profiles(ctx,'trail');
  assert.equal(calls.length,0);
  const picker=document.querySelector('[name=edit_profile]');
  picker.value='road';picker.dispatchEvent(new dom.window.Event('change'));
  assert.equal(calls.length,0);assert.equal(picker.value,'trail');
  assert.deepEqual(navigation,['#profiles?id=road']);
  document.querySelector('[data-profile-action=activate]').dispatchEvent(new dom.window.Event('submit',{cancelable:true,bubbles:true}));
  await new Promise(resolve=>setImmediate(resolve));
  assert.equal(calls.length,1);
  assert.deepEqual(calls[0],{path:'/api/config/v2/profile',data:{schema:'bodaqs.config.profile_change.v2',operation:'activate',profile_id:'trail'},revision:'snapshot',method:'POST'});
  dom.window.close();
});

test('cloning and policy editing target the viewed profile without activation',async()=>{
  const {dom,ctx,calls}=setup();await profiles(ctx,'trail');
  document.querySelector('[name=clone_name]').value='New trail';
  document.querySelector('[data-profile-action=clone]').dispatchEvent(new dom.window.Event('submit',{cancelable:true,bubbles:true}));
  await new Promise(resolve=>setImmediate(resolve));
  assert.deepEqual(calls[0].data,{schema:'bodaqs.config.profile_change.v2',operation:'clone',profile_id:'trail',name:'New trail'});
  document.querySelector('[name=recording_policy]').value='strict';
  document.querySelector('[data-profile-action=policy]').dispatchEvent(new dom.window.Event('submit',{cancelable:true,bubbles:true}));
  await new Promise(resolve=>setImmediate(resolve));
  assert.equal(calls[1].data.operation,'policy');assert.equal(calls[1].data.policy,'strict');
  assert.ok(calls.every(call=>call.data.operation!=='activate'));
  dom.window.close();
});

test('profile sensor editing preserves unknown capture settings and targets an inactive profile by stable ID',async()=>{
  const {dom,ctx,calls}=setup(true);await profiles(ctx,'trail');
  const editor=document.querySelector('form[data-sensor-id=fork]');
  editor.querySelector('[name=rate_hz]').value=200;
  editor.querySelector('[name=muted]').checked=true;
  editor.dispatchEvent(new dom.window.Event('submit',{cancelable:true,bubbles:true}));
  await new Promise(resolve=>setImmediate(resolve));
  assert.deepEqual(calls[0].data,{schema:'bodaqs.config.profile_change.v2',operation:'sensor',profile_id:'trail',sensor_id:'fork',muted:true,capture:{rate_hz:200,mode:'native',opaque:{future:true},parameters:{untouched:3}}});
  dom.window.close();
});


test('muting preserves a desired enum absent from current capture capabilities',async()=>{
  const {dom,ctx,calls}=setup(true);const originalRead=ctx.api.read;
  ctx.api.read=async path=>{
    const response=await originalRead(path);
    if(path==='/api/config/v2/capture-options')response.sensor_types[0].parameters=[{key:'slow_filter',type:'text',choices:'16x,8x,4x,2x',default:'2x'}];
    else if(path.startsWith('/api/config/v2/profile?'))response.profile.sensors[0].capture.parameters.slow_filter='32x';
    return response;
  };
  await profiles(ctx,'trail');const editor=document.querySelector('form[data-sensor-id=fork]');
  assert.equal(editor.querySelector('[name=slow_filter]').value,'32x');
  editor.querySelector('[name=muted]').checked=true;
  editor.dispatchEvent(new dom.window.Event('submit',{cancelable:true}));await new Promise(resolve=>setImmediate(resolve));
  assert.equal(calls[0].data.capture.parameters.slow_filter,'32x');dom.window.close();
});
