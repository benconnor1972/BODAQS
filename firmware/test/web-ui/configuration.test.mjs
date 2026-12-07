import test from 'node:test';
import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {configurationTools} from '../../www/app/configuration.js';
const require=createRequire(new URL('../../www/package.json',import.meta.url));
const {JSDOM}=require('jsdom');
const proposal={kind:'import',proposal_revision:'proposal',source_revision:'original',selected_profile:'trail',logger_name:'Logger',profiles:[{id:'trail',name:'Trail'}],sensors:[{id:'fork',name:'Fork',capture_rate_hz:200}],changes:'Shared settings change.\nApply Trail.'};
function setup() {
 const dom=new JSDOM('<main></main>',{url:'http://logger.local/#profiles'});globalThis.document=dom.window.document;
 const calls=[];let dirty=true,reloads=0;
 const ctx={state:{files_mutable:true},active:()=>true,clean:()=>{dirty=false;},reload:()=>{++reloads;},
  api:{uploadConfiguration:async(file,revision)=>{calls.push(['upload',file.name,revision]);return proposal;},
   read:async path=>({...proposal,kind:'migration'}),write:async(path,data,revision,method)=>{calls.push(['accept',path,data,revision,method]);return {accepted:true,applied:true};}},
  mutate:async(action,after)=>{const result=await action();await after?.(result);return result;}};
 configurationTools(ctx,document.querySelector('main'),'base',{migration:true});
 return {dom,ctx,calls,dirty:()=>dirty,reloads:()=>reloads};
}
const settle=()=>new Promise(resolve=>setImmediate(resolve));
test('upload reviews without accepting or clearing unrelated unsaved profile edits',async()=>{
 const {dom,calls,dirty}=setup();const picker=document.querySelector('input[type=file]');
 Object.defineProperty(picker,'files',{value:[{name:'profiles.json',size:100}]});
 picker.form.dispatchEvent(new dom.window.Event('submit',{cancelable:true}));await settle();
 assert.deepEqual(calls,[['upload','profiles.json','base']]);assert.equal(dirty(),true);
 assert.match(document.body.textContent,/Accept reviewed configuration/);assert.match(document.body.textContent,/capture_rate_hz/);
 assert.equal(document.querySelector('input[type=file]').files[0].name,'profiles.json');dom.window.close();
});
test('acceptance is separately confirmed and pins proposal and source revisions',async()=>{
 const {dom,calls,reloads}=setup();document.querySelector('button').click();await settle();
 const accept=[...document.querySelectorAll('button')].find(button=>button.textContent==='Accept reviewed configuration');
 globalThis.confirm=()=>false;accept.form.dispatchEvent(new dom.window.Event('submit',{cancelable:true}));await settle();assert.equal(calls.length,0);
 globalThis.confirm=()=>true;accept.form.dispatchEvent(new dom.window.Event('submit',{cancelable:true}));await settle();
 assert.deepEqual(calls[0],['accept','/api/config/v2/migration/accept',{schema:'bodaqs.config.accept.v2',acknowledge:true,proposal_revision:'proposal',source_revision:'original'},'base','POST']);
 assert.equal(reloads(),1);dom.window.close();
});
