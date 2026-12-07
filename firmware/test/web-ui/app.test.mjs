import test from 'node:test';
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {createRequire} from 'node:module';
const require=createRequire(new URL('../../www/package.json',import.meta.url));
const {JSDOM}=require('jsdom');

test('the app has no state inspector and requires a page reload after an uncertain operation',async()=>{
  const html=await readFile(new URL('../../www/app/index.html',import.meta.url),'utf8');
  const dom=new JSDOM(html,{url:'http://logger.local/'});
  const saved={fetch:globalThis.fetch,setTimeout:globalThis.setTimeout};
  Object.assign(globalThis,{window:dom.window,document:dom.window.document,location:dom.window.location});
  let mutations=0;
  globalThis.fetch=async(path,options)=>{
    if(options.method!=='GET') {
      mutations++;
      return new Response(JSON.stringify({outcome_unknown:true,error:'response_unavailable'}),{status:503});
    }
    return new Response(JSON.stringify(path.startsWith('/api/ui/files')?
      {entries:[],total:0,next:-1,revision:'one'}:
      {api_version:1,config_api_version:2,capabilities:['config','sensors','files','orientation','recording_profiles'],configuration_mutable:true,storage_local:true,logger_name:'Bench',
        restart_required:true,configuration_conflict:true,issues:[{sensor_name:'Fork',code:'missing'},{sensor_name:'<img>',code:'offline'}]}));
  };
  // Suppress the background polling and request watchdog timers during import.
  globalThis.setTimeout=()=>0;
  try {
    await import('../../www/app/app.js');
    globalThis.setTimeout=saved.setTimeout;
    assert.equal(document.querySelector('nav a[href="/recovery"]').textContent,'Web UI assets');
    const warnings=[...document.querySelectorAll('#connection > p')].map(node=>node.textContent);
    assert.equal(warnings.length,4);
    assert.deepEqual(warnings.slice(-2),['Fork: missing','<img>: offline']);
    assert.equal(document.querySelector('#connection img'),null);
    assert.equal([...document.querySelectorAll('button')].some(node=>/Inspect current state/i.test(node.textContent)),false);
    const action=[...document.querySelectorAll('button')].find(node=>node.textContent==='Enter upload mode');
    action.click();await new Promise(resolve=>setImmediate(resolve));
    assert.match(document.querySelector('#message').textContent,/reload/i);
    assert.equal(document.querySelector('#message').classList.contains('alert-err'),true);
    action.click();await new Promise(resolve=>setImmediate(resolve));
    assert.equal(mutations,1);
    assert.equal([...document.querySelectorAll('button')].some(node=>/Inspect current state/i.test(node.textContent)),false);
  } finally {
    Object.assign(globalThis,saved);dom.window.close();
  }
});

test('saving shows progress then success, and active navigation follows the sensor editor',async()=>{
  const html=await readFile(new URL('../../www/app/index.html',import.meta.url),'utf8');
  const dom=new JSDOM(html,{url:'http://logger.local/#settings'});
  const saved={fetch:globalThis.fetch,setTimeout:globalThis.setTimeout};
  Object.assign(globalThis,{window:dom.window,document:dom.window.document,location:dom.window.location});
  let finishSave;
  const state={api_version:1,config_api_version:2,capabilities:['config','sensors','files','orientation','recording_profiles'],configuration_mutable:true,storage_local:true,
    logger_name:'Bench',configuration_revision:'one',sample_rates:[100],sensor_types:[{type:'analog_pot',label:'Pot'}]};
  globalThis.fetch=async(path,options)=>{
    if(options.method!=='GET')return new Promise(resolve=>{finishSave=()=>resolve(new Response(JSON.stringify({accepted:true,applied:true,configuration_revision:'two'})));});
    let data=state;
    if(path==='/api/config/v2/logger')data={configuration_revision:'one',config:{logger_name:'Bench',sample_rate_hz:100,log_level:-1,wifi_networks:Array.from({length:5},()=>({ssid:''}))}};
    else if(path.includes('sensor-types'))data={sensor_types:[{params:[]}]};
    else if(path.startsWith('/api/v1/sensor?'))data={configuration_revision:'one',sensor:{name:'Fork',type:'analog_pot',provider:'local',params:{}}};
    return new Response(JSON.stringify(data));
  };
  globalThis.setTimeout=()=>0;
  try {
    await import('../../www/app/app.js?style-feedback');globalThis.setTimeout=saved.setTimeout;
    assert.equal(document.querySelector('nav [aria-current=page]').getAttribute('href'),'#settings');
    assert.equal(document.querySelector('#message').hidden,true);
    assert.equal(document.querySelector('#connection').hidden,true);
    document.querySelector('form').dispatchEvent(new dom.window.Event('submit',{bubbles:true,cancelable:true}));
    await new Promise(resolve=>setImmediate(resolve));
    assert.match(document.querySelector('#message').textContent,/Saving/);
    assert.equal(document.querySelector('#message').classList.contains('alert-info'),true);
    assert.equal(document.querySelector('#page').getAttribute('aria-busy'),'true');
    finishSave();await new Promise(resolve=>setImmediate(resolve));
    assert.equal(document.querySelector('#message').classList.contains('alert-ok'),true);
    assert.equal(document.querySelector('#page').getAttribute('aria-busy'),'false');
    assert.equal(document.querySelector('.notice[role=status]:not([hidden])')!==null,true);
    dom.window.location.hash='#sensor/0';await new Promise(resolve=>setTimeout(resolve,20));
    assert.equal(document.querySelector('nav [aria-current=page]').getAttribute('href'),'#sensors');
    assert.equal(document.querySelectorAll('nav [aria-current=page]').length,1);
  } finally {Object.assign(globalThis,saved);dom.window.close();}
});
