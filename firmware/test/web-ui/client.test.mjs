import test from 'node:test';
import assert from 'node:assert/strict';
import {ApiClient, Selection, compatible} from '../../www/app/client.js';

test('stale writes carry the displayed revision and surface conflict without replay', async () => {
  const calls=[];
  const api=new ApiClient(async (url,options)=>{
    calls.push({url,options});
    return new Response(JSON.stringify({error:'stale_configuration',message:'Reload and review'}),{status:409});
  });
  await assert.rejects(api.write('/api/v1/config',{logger_name:'Ride'},'displayed-snapshot'), error=>error.status===409 && !error.uncertain);
  assert.equal(calls.length,1);
  assert.equal(calls[0].options.headers['X-Config-Revision'],'displayed-snapshot');
});

test('lost mutation response is uncertain and is never replayed', async () => {
  let calls=0;
  const api=new ApiClient(async()=>{calls++;throw new TypeError('connection closed');});
  await assert.rejects(api.write('/api/ui/files',{action:'delete',paths:['/ride.bdq']},null,'POST'),error=>error.uncertain===true);
  assert.equal(calls,1);
});

test('a committed operation with an unavailable response reports an uncertain outcome',async()=>{
  const api=new ApiClient(async()=>new Response(JSON.stringify({error:'response_unavailable',outcome_unknown:true}),{status:503}));
  await assert.rejects(api.write('/api/ui/config',{logger_name:'Saved'},'revision'),error=>error.uncertain===true);
});

test('bounded sensor writes carry the target in the JSON body',async()=>{
  let call;
  const api=new ApiClient(async(path,options)=>{call={path,options};return new Response('{}');});
  await api.write('/api/ui/sensor?id=3',{muted:true},'revision');
  assert.equal(call.path,'/api/ui/sensor');
  assert.deepEqual(JSON.parse(call.options.body),{muted:true,id:3});
});

test('selection spans pages, caps at forty, and respects refused directory change', () => {
  const selection=new Selection('/rides');
  for(let i=0;i<40;i++)selection.set(`/rides/${i}.bdq`,true);
  assert.throws(()=>selection.set('/rides/forty-first.bdq',true),/40/);
  assert.equal(selection.paths.length,40);
  assert.equal(selection.move('/other',()=>false),false);
  assert.equal(selection.directory,'/rides');
  assert.equal(selection.paths.length,40);
  assert.equal(selection.move('/other',()=>true),true);
  assert.deepEqual(selection.paths,[]);
});

test('compatible UI requires every advertised capability and supported API version',()=>{
  assert.equal(compatible({api_version:1,capabilities:['config','sensors','files','orientation']}),true);
  assert.equal(compatible({api_version:2,capabilities:['config','sensors','files','orientation']}),false);
  assert.equal(compatible({api_version:1,capabilities:['config','sensors']}),false);
});
