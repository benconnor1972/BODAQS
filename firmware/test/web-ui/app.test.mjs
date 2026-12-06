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
      {api_version:1,capabilities:['config','sensors','files','orientation'],configuration_mutable:true,storage_local:true,logger_name:'Bench',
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
    action.click();await new Promise(resolve=>setImmediate(resolve));
    assert.equal(mutations,1);
    assert.equal([...document.querySelectorAll('button')].some(node=>/Inspect current state/i.test(node.textContent)),false);
  } finally {
    Object.assign(globalThis,saved);dom.window.close();
  }
});
