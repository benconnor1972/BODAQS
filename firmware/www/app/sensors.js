import {element,button,field,read,section,details,form} from './dom.js';

export async function sensors(ctx) {
  const page=ctx.mount('Sensors');
  const table=element('table'),head=element('tr');
  for(const title of ['#','Name','Type','Input','State','Output','Actions'])head.append(element('th',title));
  const heading=element('thead'),body=element('tbody');heading.append(head);
  table.append(heading,body);const tableHost=element('div',null,{class:'table-scroll'});tableHost.append(table);page.append(tableHost);
  let revision=ctx.state.configuration_revision;
  const rows=[];
  for(let offset=0;offset<ctx.state.sensor_count;offset++) {
    const response=await ctx.api.read(`/api/v1/sensors?offset=${offset}&limit=1`);
    if(!ctx.active())return {};
    if(rows.length && response.configuration_revision!==revision)throw new Error('Sensor configuration changed during loading. Reload to review.');
    revision=response.configuration_revision;
    const sensor=response.sensors[0];if(!sensor)continue;rows.push(sensor);
    const row=element('tr');
    const output=sensor.type==='bmi270_imu_i2c'?'native streams':sensor.output_mode??'RAW';
    for(const text of [sensor.index,sensor.name,sensor.type_label,sensor.assignment_label??'Assignment unavailable',sensor.muted?'muted':'active',output])row.append(element('td',text));
    const actions=element('td',null,{class:'sensor-list-actions'});actions.append(element('a','Edit',{href:`#sensor/${sensor.index}`,class:'sensor-list-action'}),document.createTextNode(' '));
    actions.append(button(sensor.muted?'Unmute':'Mute',()=>ctx.mutate(()=>ctx.api.write(`/api/ui/sensor?id=${sensor.index}`,{muted:!sensor.muted},revision),()=>ctx.reload()),'sensor-list-action'),document.createTextNode(' '));
    actions.append(button('Delete',()=>{
      if(confirm(`Delete sensor ${sensor.name}?`))ctx.mutate(()=>ctx.api.write(`/api/v1/sensor?id=${sensor.index}`,undefined,revision,'DELETE'),()=>ctx.reload());
    },'sensor-list-action'));row.append(actions);body.append(row);
  }
  const editor=form(page,async()=>{
    const data={type:read(type),name:read(name),provider:read(provider),endpoint:read(endpoint)};
    await ctx.mutate(()=>ctx.api.write('/api/ui/sensors',data,revision,'POST'),()=>{ctx.clean();ctx.reload();});
  });
  const group=section(editor,'New sensor');
  const type=field(group,'Type',ctx.state.sensor_types[0]?.type,{choices:ctx.state.sensor_types.map(item=>[item.type,item.label])});
  const name=field(group,'Name','',{help:'Leave blank for an automatic name.'});
  const provider=field(group,'Provider','local',{help:'local or can:0, can:1, can:2, can:3.'});
  const endpoint=field(group,'Endpoint','',{help:'Use the hardware endpoint identifier. Leave blank only when the firmware permits a default.'});
  editor.append(element('button','Add sensor',{type:'submit'}));ctx.watch(editor);
  return {inspect:()=>ctx.api.read('/api/v1/sensors?offset=0&limit=1'),revision:()=>revision};
}

export async function sensor(ctx,index) {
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
  const status=element('p',null,{class:'notice'});page.append(status);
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
  const state=section(page,'Saved and effective state');
  state.append(element('p','Saved settings are desired configuration. Acquisition readiness and verified remote application are separate states.'));
  details(state,'Current configuration and remote application',saved);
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
      revision=result.configuration_revision;ctx.clean();status.textContent=result.runtime_rebuilt?'Saved and local runtime rebuilt. Inspect remote effective state separately.':'Saved. Inspect applied state and any restart requirement.';
      details(state,'Latest save result',result);
    });
  }
  return {inspect:()=>ctx.api.read(`/api/v1/sensor?id=${index}`),revision:()=>revision};
}
