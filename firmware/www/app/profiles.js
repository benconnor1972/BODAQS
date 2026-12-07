import {element,field,read,section,form,setNotice} from './dom.js';
import {changeProfile} from './client.js';
import {configurationTools} from './configuration.js';

export async function profiles(ctx,requestedId) {
  const list=await ctx.api.read('/api/config/v2/profiles');
  if(!ctx.active())return {};
  const selectedId=requestedId||list.selected_profile;
  const selected=list.profiles.find(profile=>profile.id===selectedId);
  if(requestedId && !selected)throw new Error('That profile is unavailable. Reload the profile list.');
  const saved=selected && ctx.state.configuration_mutable?
    (await ctx.api.read(`/api/config/v2/profile?id=${encodeURIComponent(selectedId)}`)).profile:null;
  if(!ctx.active())return {};
  const page=ctx.mount('Recording profiles');
  let revision=list.configuration_revision;
  configurationTools(ctx,page,revision,{migration:list.migration_required});
  const dirtyForms=new Set();
  const watch=editor=>{ctx.watch(editor);editor.addEventListener('input',()=>dirtyForms.add(editor));};
  if(!selected) {
    const notice=element('p');setNotice(notice,'Review configuration migration or import a complete configuration before editing profiles.','warning');page.append(notice);
    page.append(element('a','General settings',{href:'#settings'}));
    return {revision:()=>revision};
  }
  const selection=section(page,'Profile selection');
  const active=list.profiles.find(profile=>profile.id===list.selected_profile);
  const activeLabel=element('p',`Active profile: ${active?.name??list.selected_profile}`);selection.append(activeLabel);
  const picker=field(selection,'Edit profile',selectedId,{name:'edit_profile',choices:list.profiles.map(profile=>[profile.id,profile.name])});
  picker.addEventListener('change',()=>{
    const target=picker.value;picker.value=selectedId;
    ctx.navigate(`#profiles?id=${encodeURIComponent(target)}`);
  });
  const activate=form(selection,()=>perform({operation:'activate',profile_id:selectedId},activate));
  activate.dataset.profileAction='activate';
  const activateButton=element('button',`Activate ${selected.name}`,{type:'submit'});
  const markActive=id=>{
    activateButton.dataset.staticDisabled=String(id===selectedId);
    activateButton.disabled=id===selectedId || !ctx.state.configuration_mutable;
  };
  markActive(list.selected_profile);activate.append(activateButton);
  selection.append(element('p','Selecting a profile here opens its settings. Activate applies it to the logger.'));
  if(!saved) {
    const notice=element('p');setNotice(notice,'Stop recording and finish any capture or upload operation to edit profile settings.','warning');page.append(notice);
    return {revision:()=>revision,onState:state=>{activeLabel.textContent=`Active profile: ${state.recording_profile?.name??active?.name??''}`;markActive(state.recording_profile?.id);}};
  }
  const nameForm=form(page,()=>perform({operation:'rename',profile_id:selectedId,name:read(name)},nameForm));
  nameForm.dataset.profileAction='rename';
  const naming=section(nameForm,'Profile name');
  const name=field(naming,'Name',saved.name,{name:'profile_name'});
  nameForm.append(element('button','Save name',{type:'submit'}));watch(nameForm);
  const policyForm=form(page,()=>perform({operation:'policy',profile_id:selectedId,policy:read(policy)},policyForm));
  policyForm.dataset.profileAction='policy';
  const recording=section(policyForm,'Recording policy');
  const policy=field(recording,'Policy',saved.policy??'best_effort',{name:'recording_policy',choices:[['best_effort','Best effort'],['strict','Strict']]});
  recording.append(element('p','Best effort records available enabled sensors. Strict requires every enabled sensor.'));
  policyForm.append(element('button','Save policy',{type:'submit'}));watch(policyForm);
  const catalogue=await ctx.api.read('/api/config/v2/catalogue');
  if(catalogue.configuration_revision!==revision)throw new Error('Configuration changed during loading. Reload to review.');
  if(!ctx.active())return {};
  const options=await ctx.api.read('/api/config/v2/capture-options');
  const captureSettings=section(page,'Sensor recording settings');
  captureSettings.append(element('p','Mute and capture settings belong to this profile. Connections and calibration are shared across all profiles.'));
  for(const installation of catalogue.sensors) {
    const entry=saved.sensors?.find(sensor=>sensor.sensor_id===installation.id);
    const capture={...(entry?.capture??{})};
    const capability=options.sensor_types.find(type=>type.type===installation.type);
    const modeChoices=(capability?.modes??'').split(',').filter(Boolean);
    const rateChoices=(capability?.rates_hz??'').split(',').filter(Boolean);
    const editor=form(captureSettings,()=>{
      const updated={...capture,parameters:{...(capture.parameters??{})}};
      for(const [key,input] of Object.entries(parameterControls))updated.parameters[key]=read(input);
      if(!rate || read(rate)==='')delete updated.rate_hz;else updated.rate_hz=Number(read(rate));
      if(read(mode)==='')delete updated.mode;else updated.mode=read(mode);
      return perform({operation:'sensor',profile_id:selectedId,sensor_id:installation.id,muted:read(muted),capture:updated},editor);
    });
    editor.dataset.sensorId=installation.id;
    const group=section(editor,installation.name);
    const muted=field(group,'Muted',entry?.muted??true,{name:'muted',type:'checkbox'});
    // Unsupported desired values remain visible and saved verbatim until the
    // operator chooses a supported value. No polling/display controls appear.
    const modes=[['','Sensor default'],...modeChoices.map(value=>[value,value])];
    if(capture.mode && !modeChoices.includes(capture.mode))modes.push([capture.mode,`${capture.mode} (unsupported on this logger)`]);
    const mode=field(group,'Capture mode',capture.mode??'',{name:'capture_mode',choices:modes});
    let rate=null;
    if(rateChoices.length || capture.rate_hz!==undefined) {
      const choices=[['',`Sensor default (${capability?.default_rate_hz??'unknown'} Hz)`],...rateChoices.map(value=>[value,`${value} Hz`])];
      if(capture.rate_hz!==undefined && !rateChoices.includes(String(capture.rate_hz)))choices.push([String(capture.rate_hz),`${capture.rate_hz} Hz (saved value)`]);
      rate=field(group,'Recorded rate',capture.rate_hz??'',{name:'rate_hz',choices});
    }
    const parameterControls={};
    for(const definition of capability?.parameters??[]) {
      const options={name:definition.key,help:definition.help,min:definition.min,max:definition.max};
      if(definition.choices)options.choices=definition.choices.split(',');
      else if(definition.type==='bool')options.type='checkbox';
      else if(definition.type==='int'||definition.type==='float') {options.type='number';options.step=definition.type==='int'?'1':'any';}
      parameterControls[definition.key]=field(group,definition.key.replaceAll('_',' '),capture.parameters?.[definition.key]??definition.default,options);
    }
    group.append(element('a','Shared connection and calibration' ,{href:`#sensor/${encodeURIComponent(installation.id)}`,class:'button-link'}));
    editor.append(element('button',`Save ${installation.name}`,{type:'submit'}));watch(editor);
  }
  const cloneForm=form(page,()=>perform({operation:'clone',profile_id:selectedId,name:read(cloneName)},cloneForm));
  cloneForm.dataset.profileAction='clone';
  const cloning=section(cloneForm,'Clone profile');
  const cloneName=field(cloning,'New name','',{name:'clone_name'});
  cloning.append(element('p','Copies saved recording settings. Sensor connections and calibration remain shared.'));
  const cloneButton=element('button','Clone profile',{type:'submit'});cloneButton.dataset.staticDisabled=String(list.profiles.length>=8);cloneForm.append(cloneButton);watch(cloneForm);
  const createForm=form(page,()=>perform({operation:'create',name:read(newName)},createForm));
  createForm.dataset.profileAction='create';
  const creating=section(createForm,'New blank profile');
  const newName=field(creating,'Name','',{name:'new_name'});
  creating.append(element('p','New profiles start with all sensors muted and best-effort recording.'));
  const createButton=element('button','Create profile',{type:'submit'});createButton.dataset.staticDisabled=String(list.profiles.length>=8);createForm.append(createButton);watch(createForm);
  const deleting=form(page,()=>{
    if(confirm(`Delete profile ${selected.name}?`))return perform({operation:'delete',profile_id:selectedId},deleting);
  });
  deleting.dataset.profileAction='delete';
  const remove=element('button','Delete profile',{type:'submit'});
  remove.dataset.staticDisabled=String(list.profiles.length<=1 || selectedId===list.selected_profile);
  remove.disabled=remove.dataset.staticDisabled==='true';deleting.append(remove);
  async function perform(change,editor) {
    if([...dirtyForms].some(form=>form!==editor) && !confirm('Discard unsaved changes in the other profile fields? This operation uses saved settings.'))return null;
    const progress=change.operation==='activate'?'Working…':change.operation==='rename'||change.operation==='policy'?'Saving…':'Working…';
    return ctx.mutate(()=>changeProfile(ctx.api,change,revision),async result=>{
      revision=result.configuration_revision;dirtyForms.clear();ctx.clean();
      await ctx.reload(change.operation==='delete'?'#profiles':result.created_profile_id?`#profiles?id=${encodeURIComponent(result.created_profile_id)}`:undefined);
    },progress);
  }
  return {revision:()=>revision,onState:state=>{
    activeLabel.textContent=`Active profile: ${state.recording_profile?.name??active?.name??''}`;
    markActive(state.recording_profile?.id);
  }};
}
