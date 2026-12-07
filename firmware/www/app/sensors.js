import {element,button,field,read,section,form,setNotice} from './dom.js';
import {changeProfile} from './client.js';

export async function sensors(ctx) {
  const page=ctx.mount('Sensors');
  const activeProfile=ctx.state.recording_profile?.id;
  if(activeProfile)page.append(element('a','Edit active profile recording settings',{href:`#profiles?id=${encodeURIComponent(activeProfile)}`,class:'button-link'}));
  const table=element('table'),head=element('tr');
  for(const title of ['#','Name','Type','Input','State','Actions'])head.append(element('th',title));
  const heading=element('thead'),body=element('tbody');heading.append(head);
  table.append(heading,body);const tableHost=element('div',null,{class:'table-scroll'});tableHost.append(table);page.append(tableHost);
  let revision=ctx.state.configuration_revision;
  const rows=[];
  for(let offset=0;offset<ctx.state.sensor_count;offset++) {
    const response=await ctx.api.read(`/api/v1/sensors?offset=${offset}&limit=1`);
    if(!ctx.active())return {};
    if((rows.length || activeProfile) && response.configuration_revision!==revision)throw new Error('Sensor configuration changed during loading. Reload to review.');
    revision=response.configuration_revision;
    const sensor=response.sensors[0];if(!sensor)continue;rows.push(sensor);
    const row=element('tr');
    for(const text of [sensor.index,sensor.name,sensor.type_label,sensor.assignment_label??'Assignment unavailable',sensor.muted?'muted':'active'])row.append(element('td',text));
    const actions=element('td',null,{class:'sensor-list-actions'});actions.append(element('a','Edit',{href:`#sensor/${encodeURIComponent(sensor.sensor_id??sensor.index)}`,class:'button-link'}),document.createTextNode(' '));
    actions.append(button(sensor.muted?'Unmute':'Mute',()=>ctx.mutate(()=>activeProfile?changeProfile(ctx.api,{operation:'sensor',profile_id:activeProfile,sensor_id:sensor.sensor_id,muted:!sensor.muted},revision):ctx.api.write(`/api/ui/sensor?id=${sensor.index}`,{muted:!sensor.muted},revision),()=>ctx.reload())),document.createTextNode(' '));
    actions.append(button('Delete',()=>{
      if(confirm(`Delete shared sensor ${sensor.name} and its recording settings from ALL profiles?`))ctx.mutate(()=>activeProfile?changeProfile(ctx.api,{operation:'remove_installation',sensor_id:sensor.sensor_id,confirm_all_profiles:true},revision):ctx.api.write(`/api/v1/sensor?id=${sensor.index}`,undefined,revision,'DELETE'),()=>ctx.reload());
    }));row.append(actions);body.append(row);
  }
  const editor=form(page,async()=>{
    const data={type:read(type),name:read(name),provider:read(provider),endpoint:read(endpoint)};
    await ctx.mutate(()=>activeProfile?changeProfile(ctx.api,{operation:'add_installation',installation:{type:data.type,name:data.name,parameters:{provider:data.provider,endpoint:data.endpoint}}},revision):ctx.api.write('/api/ui/sensors',data,revision,'POST'),()=>{ctx.clean();ctx.reload();});
  });
  const group=section(editor,'New sensor');
  const type=field(group,'Type',ctx.state.sensor_types[0]?.type,{choices:ctx.state.sensor_types.map(item=>[item.type,item.label])});
  const name=field(group,'Name','',{help:activeProfile?'Shared sensor name, up to 15 bytes. New sensors start muted in every profile.':'Leave blank for an automatic name.'});
  const provider=field(group,'Provider','local',{help:'local or can:0, can:1, can:2, can:3.'});
  const endpoint=field(group,'Endpoint','',{help:'Use the hardware endpoint identifier. Leave blank only when the firmware permits a default.'});
  editor.append(element('button','Add sensor',{type:'submit'}));ctx.watch(editor);
  return {revision:()=>revision};
}

export async function sensor(ctx,index) {
  if(ctx.state.recording_profile?.id)return installation(ctx,index);
  return legacySensor(ctx,index);
}

async function installation(ctx,id) {
  const catalogue=await ctx.api.read('/api/config/v2/catalogue');
  const saved=catalogue.sensors.find(sensor=>sensor.id===id);
  if(!saved)throw new Error('That shared sensor is unavailable. Reload the sensor list.');
  const schema=await ctx.api.read(`/api/v1/sensor-types?type=${encodeURIComponent(saved.type)}`);
  if(schema.configuration_revision && schema.configuration_revision!==catalogue.configuration_revision)throw new Error('Configuration changed during loading. Reload to review.');
  if(!ctx.active())return {};
  const page=ctx.mount(`Sensor: ${saved.name}`);
  let revision=catalogue.configuration_revision;
  page.append(element('a','Back to sensors',{href:'#sensors'}));
  page.append(element('p','Connection, role and calibration apply to every profile.'));
  page.append(element('a','Recording settings for the active profile',{href:`#profiles?id=${encodeURIComponent(ctx.state.recording_profile.id)}`,class:'button-link'}));
  const editor=form(page,save),basic=section(editor,'Shared installation');
  const name=field(basic,'Name',saved.name,{name:'sensor_name'});
  basic.append(element('p',`Type: ${saved.type}`));
  const parameters=section(editor,'Connection and installation parameters'),controls={};
  for(const definition of schema.sensor_types[0]?.params??[]) {
    if(definition.scope==='capture' || ['profile','rate_hz','sample_rate_hz','capture_rate_hz','capture_mode','output_mode','async_rate_hz','update_rate_hz','fifo_poll_hz','fifo_poll_rate_hz','max_output_rate_hz'].includes(definition.key))continue;
    const options={name:definition.key,help:definition.help,min:definition.min,max:definition.max};
    if(definition.choices)options.choices=definition.choices.split(',');
    else if(definition.type==='bool')options.type='checkbox';
    else if(definition.type==='int'||definition.type==='float'){options.type='number';options.step=definition.type==='int'?'1':'any';}
    controls[definition.key]=field(parameters,definition.key.replaceAll('_',' '),saved.parameters?.[definition.key]??definition.default,options);
  }
  const calibrationGroup=section(editor,'Shared calibration');
  const calibration=saved.calibration??{};
  const calibrationControls={};
  for(const [key,label,options] of [
    ['enabled','Use calibration',{type:'checkbox'}],['mode','Mode',{choices:['none','zero','range']}],
    ['r0_raw','Zero anchor (counts)',{type:'number',step:'any'}],['r1_raw','Range anchor (counts)',{type:'number',step:'any'}],
    ['capture_avg_ms','Capture average (ms)',{type:'number',min:0,max:65535}],['capture_n','Capture samples',{type:'number',min:0,max:65535}]
  ])calibrationControls[key]=field(calibrationGroup,label,calibration[key]??(key==='mode'?'none':key==='enabled'?false:0),{name:key,...options});
  editor.append(element('button','Save shared sensor' ,{type:'submit'}));ctx.watch(editor);
  const status=element('p',null,{class:'notice',role:'status',hidden:''});page.append(status);
  if(['bmi270_imu_i2c','lsm6dso32x_imu'].includes(saved.type))profileOrientation(ctx,page,saved,()=>revision);
  async function save() {
    const values=Object.fromEntries(Object.entries(controls).map(([key,input])=>[key,read(input)]));
    await ctx.mutate(()=>changeProfile(ctx.api,{operation:'installation',sensor_id:id,installation:{name:read(name),parameters:values,calibration:{...calibration,...Object.fromEntries(Object.entries(calibrationControls).map(([key,input])=>[key,read(input)]))}}},revision),result=>{
      revision=result.configuration_revision;ctx.clean();setNotice(status,'Saved shared sensor settings.');
    },'Saving\u2026');
  }
  return {revision:()=>revision};
}

async function legacySensor(ctx,index) {
  const response=await ctx.api.read(`/api/v1/sensor?id=${encodeURIComponent(index)}`);
  const saved=response.sensor;
  const schema=await ctx.api.read(`/api/v1/sensor-types?type=${encodeURIComponent(saved.type)}`);
  if(!ctx.active())return {};
  const page=ctx.mount(`Sensor: ${saved.name}`);
  let revision=response.configuration_revision;
  page.append(element('a','Back to sensors',{href:'#sensors'}));
  const editor=form(page,save),basic=section(editor,'Sensor');
  const name=field(basic,'Name',saved.name);
  const type=field(basic,'Type',saved.type,{choices:ctx.state.sensor_types.map(item=>[item.type,item.label]),help:'Apply type separately to obtain its parameter fields.'});
  basic.append(button('Apply type',()=>ctx.mutate(()=>ctx.api.write(`/api/ui/sensor?id=${index}`,{type:read(type)},revision),()=>{ctx.clean();ctx.reload();})));
  const provider=field(basic,'Provider',saved.provider),endpoint=field(basic,'Endpoint',saved.endpoint);
  const muted=field(basic,'Muted',saved.muted,{type:'checkbox'});
  const parameters=section(editor,'Parameters'),controls={};
  for(const definition of schema.sensor_types[0]?.params??[]) {
    if(['provider','endpoint'].includes(definition.key))continue;
    const options={name:definition.key,help:definition.help,min:definition.min,max:definition.max};
    if(definition.choices)options.choices=definition.choices.split(',');
    else if(definition.type==='bool')options.type='checkbox';
    else if(definition.type==='int'||definition.type==='float'){options.type='number';options.step=definition.type==='int'?'1':'any';}
    controls[definition.key]=field(parameters,definition.key.replaceAll('_',' '),saved.params?.[definition.key]??definition.default,options);
  }
  editor.append(element('button','Save sensor',{type:'submit'}));ctx.watch(editor);
  const status=element('p',null,{class:'notice',role:'status',hidden:''});page.append(status);
  if(saved.migration) {
    const group=section(page,'Legacy remote IMU migration');
    group.append(element('p',saved.message));
    const replacement=field(group,'Replacement type','',{choices:[['','Choose replacement'],['lsm6dso32x_imu','LSM6DSO32X IMU (CAN)']]});
    const profile=field(group,'Profile','',{choices:[['','Choose profile'],...(ctx.state.imu_profiles??[])]});
    group.append(button('Migrate saved assignment',()=>{
      if(!read(replacement)||!read(profile)){ctx.message('Choose the replacement and profile explicitly.',true);return;}
      ctx.mutate(()=>ctx.api.write(`/api/ui/sensor?id=${index}`,{migration:{type:read(replacement),profile:read(profile)}},revision),()=>{ctx.clean();ctx.reload();});
    }));
  }
  if(saved.type==='bmi270_imu_i2c' || saved.type==='lsm6dso32x_imu' || saved.type.includes('bmi270')) {
    const orientation=section(page,'Installation orientation');
    orientation.append(element('p','Save mounting plane and normal direction first. Keep the bicycle level and still during capture.'));
    const output=element('pre','Not inspected');orientation.append(output);
    const remote=saved.type==='lsm6dso32x_imu';
    const inspect=async()=>{const result=remote?await ctx.api.read('/api/imu/orientation'):await ctx.api.read(`/api/v1/sensor?id=${index}`);output.textContent=JSON.stringify(result,null,2);return result;};
    const perform=action=>{
      const data=new URLSearchParams({id:index,action,expected_sensor_name:saved.name});
      if(action==='cancel')data.set('operation',orientation.dataset.operation||'0');
      ctx.mutate(()=>ctx.api.form(remote?'/api/imu/orientation':'/api/ui/orientation',data,revision),result=>{
        orientation.dataset.operation=result.operation??'';revision=result.configuration_revision??revision;
        output.textContent=JSON.stringify(result,null,2);
      });
    };
    orientation.append(button('Capture orientation',()=>perform('capture')),button('Inspect capture',()=>inspect().then(result=>{orientation.dataset.operation=result.operation??'';}).catch(ctx.error)));
    if(remote)orientation.append(button('Cancel capture',()=>perform('cancel')),button('Clear orientation',()=>{if(confirm('Clear accepted installation orientation?'))perform('clear');}));
  }
  async function save() {
    const data={name:read(name),provider:read(provider),endpoint:read(endpoint),muted:read(muted),params:Object.fromEntries(Object.entries(controls).map(([key,input])=>[key,read(input)]))};
    await ctx.mutate(()=>ctx.api.write(`/api/ui/sensor?id=${index}`,data,revision),result=>{
      revision=result.configuration_revision;ctx.clean();setNotice(status,result.runtime_rebuilt?'Saved and local runtime rebuilt.':'Saved. Check any restart warning above.');
    },'Saving…');
  }
  return {revision:()=>revision};
}


// Existing capture-and-save controls use stable installation targets and the
// active profile context; preparation never changes its persistent mute.
function profileOrientation(ctx,page,sensor,getRevision) {
  const group=section(page,'Installation orientation');
  group.append(element('p','Save mounting plane and normal direction first. Keep the bicycle level and still during capture. Capture saves accepted orientation for every profile. Reload this page after capture before editing installation fields.'));
  const output=element('pre','No capture requested');group.append(output);
  const remote=sensor.type==='lsm6dso32x_imu';
  let operation=0,running=false,cancelling=false,pending=false,operationRevision='';
  const update=result=>{
    // Status is observational. It must never advance the revision attached to
    // the installation form, whose displayed fields have not been reloaded.
    output.textContent=JSON.stringify(result,null,2);
    return result;
  };
  const write=action=>ctx.api.write('/api/config/v2/orientation',{schema:'bodaqs.config.orientation_change.v2',sensor_id:sensor.id,action,operation},operationRevision||getRevision(),'POST');
  const refresh=async()=>update(await ctx.api.read('/api/config/v2/orientation'));
  const cancel=button('Cancel capture',async()=>{
    if(!running || cancelling)return;
    cancelling=true;cancel.disabled=true;
    try {update(await write('cancel'));}catch(error){ctx.error(error);}
  });cancel.disabled=true;
  async function awaitResult() {
    for(let attempt=0;attempt<80 && ctx.active();++attempt) {
      await new Promise(resolve=>setTimeout(resolve,500));
      const result=await refresh();
      if(result.sensor_id!==sensor.id || (operation && result.operation!==operation))throw new Error('Calibration target or operation changed. Reload before continuing.');
      if(!result.busy && !result.cleanup_pending) {
        pending=false;
        if(!result.saved)throw new Error(result.message||'Orientation capture did not save. Reload before continuing.');
        return result;
      }
    }
    const error=new Error('Capture outcome is unknown. Refresh its status before another mutation.');error.uncertain=true;throw error;
  }
  group.append(button('Capture and save orientation',()=>ctx.mutate(async()=>{
    running=true;cancelling=false;pending=false;operation=0;operationRevision=getRevision();cancel.disabled=false;
    try {
      if(remote) {
        update(await write('prepare'));pending=true;
        let ready=false;
        for(let attempt=0;attempt<24 && ctx.active() && !cancelling;++attempt) {
          const result=await refresh();if(result.sensor_id!==sensor.id)throw new Error('Calibration target changed. Reload before continuing.');
          if(result.ready){ready=true;break;}
          await new Promise(resolve=>setTimeout(resolve,500));
        }
        if(cancelling)return await awaitResult();
        if(!ready)throw new Error('CAN calibration preparation did not complete. Refresh status and check the node.');
      }
      const accepted=update(await write('capture'));operation=accepted.operation??0;pending=!!(accepted.busy||accepted.cleanup_pending);
      return accepted.busy||accepted.cleanup_pending?await awaitResult():accepted;
    } catch(error) {if(pending)error.uncertain=true;throw error;}
    finally {running=false;cancel.disabled=true;}
  },result=>{update(result);},'Capturing orientation\u2026')),
  button('Refresh capture status',()=>refresh().catch(ctx.error)));
  if(remote)group.append(cancel,
    button('Clear orientation',()=>{if(confirm('Clear accepted installation orientation?'))ctx.mutate(()=>{operationRevision=getRevision();return write('clear');},update);}));
}
