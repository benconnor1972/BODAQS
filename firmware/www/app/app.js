import {ApiClient,Selection,compatible} from './client.js';
import {element,setNotice} from './dom.js';
import {settings} from './settings.js';
import {sensors,sensor} from './sensors.js';
import {files} from './files.js';
import {profiles} from './profiles.js';

const api=new ApiClient(),selection=new Selection();
const page=document.querySelector('#page'),messageHost=document.querySelector('#message'),connection=document.querySelector('#connection');
let state,view={},generation=0,dirty=false,busy=false,reloadRequired=false,connected=false,mounted=false;
let acceptedHash=location.hash||'#files';

function message(text,error=false) {setNotice(messageHost,text,error?'error':'success');}
function error(error) {message(error.message||String(error),true);}
function clean() {dirty=false;}
function lock() {
  page.setAttribute('aria-busy',String(busy));
  const mutable=view.mutationScope==='files'?(state?.files_mutable??state?.configuration_mutable):state?.configuration_mutable;
  const allowed=connected && mutable && !busy && !reloadRequired;
  for(const button of page.querySelectorAll('button[type=submit]')) {
    const buttonAllowed=button.dataset.mutationScope==='files'?connected && state?.files_mutable && !busy && !reloadRequired:allowed;
    button.disabled=!buttonAllowed || button.dataset.staticDisabled==='true';
  }
}
async function mutate(action,after,progress='Working…') {
  if(busy)return null;
  if(reloadRequired){message('Reload the page and check the result before making another change.',true);return null;}
  if(!connected){message('Reconnect to the logger before making changes.',true);return null;}
  busy=true;lock();setNotice(messageHost,progress,'busy');
  try {
    const result=await action();
    if(after)await after(result);
    message('Operation completed.');
    return result;
  } catch(problem) {
    error(problem);
    if(problem.uncertain || problem.status===409 || problem.data?.saved) {
      reloadRequired=true;
      messageHost.append(element('p','Reload the page and check the result before making another change.'));
    }
    return null;
  } finally {busy=false;lock();}
}
async function refreshState() {
  try {
    const current=await api.read('/api/ui/state');
    if(!compatible(current))throw new Error('This bundle is incompatible with the logger. Open Web UI assets to select a compatible bundle.');
    state=current;connected=true;
    document.querySelector('#name').textContent=`BODAQS data logger: ${state.logger_name}`;
    const mode=state.wifi_mode==='access_point'?'Access point':'Station';
    document.querySelector('#network').textContent=`Network: ${mode} / ${state.ssid||'not connected'}   IP: ${state.ip||'-'}${state.recording_profile?`   Profile: ${state.recording_profile.name}${state.application_pending?' (applying)':''}`:''}`;
    const notes=[];
    if(!state.storage_local)notes.push('SD access is unavailable or owned by USB.');
    if(!state.configuration_mutable)notes.push(state.configuration_blocker||'Configuration is locked. Exit upload mode or stop recording to edit.');
    if(state.configuration_warning)notes.push(state.configuration_warning);
    if(state.restart_required)notes.push("Restart required to apply the saved sensor configuration.");
    if(state.configuration_conflict)notes.push("Configuration conflict: assign distinct physical endpoints.");
    if(state.configuration_detail)notes.push(state.configuration_detail);
    for(const issue of state.issues??[])notes.push(`${issue.sensor_name??issue.sensor_index}: ${issue.code}`);
    if(state.issues_truncated)notes.push("Additional sensor issues are present.");
    if(state.application_pending)notes.push('Configuration application is pending.');
    if(state.application_error)notes.push(`Saved configuration was not fully applied: ${state.application_error}`);
    if(view.revision?.() && view.revision()!==state.configuration_revision)notes.push('Configuration changed since this page was loaded. Review current state before saving.');
    connection.className='notice alert-warn';connection.hidden=!notes.length;connection.setAttribute('role','status');
    connection.replaceChildren(...notes.map(note=>element('p',note)));view.onState?.(state);lock();return state;
  } catch(problem) {
    connected=false;setNotice(connection,problem.message,'error');lock();throw problem;
  }
}
async function render() {
  const token=++generation;
  try {
    if(!state)await refreshState();
    const hash=(location.hash||'#files').slice(1),[route,query='']=hash.split('?');
    const activePage=route==='profiles'?'profiles':route==='settings'?'settings':route==='sensors'||route.startsWith('sensor/')?'sensors':'files';
    for(const link of document.querySelectorAll('nav a[href^="#"]')) {
      if(link.getAttribute('href')===`#${activePage}`)link.setAttribute('aria-current','page');
      else link.removeAttribute('aria-current');
    }
    const ctx={api,state,selection,active:()=>generation===token,mutate,message,error,clean,refreshState,
      navigate:value=>{location.hash=value;},reload:async destination=>{
        clean();
        if(typeof destination==='string' && destination.startsWith('#')) {acceptedHash=destination;location.hash=destination;}
        await refreshState();return render();
      },
      watch:form=>form.addEventListener('input',()=>{dirty=true;}),
      mount:title=>{if(generation!==token)return element('div');page.replaceChildren(element('h2',title));return page;}};
    let rendered;
    if(route==='settings')rendered=await settings(ctx);
    else if(route==='profiles')rendered=await profiles(ctx,new URLSearchParams(query).get('id'));
    else if(route==='sensors')rendered=await sensors(ctx);
    else if(route.startsWith('sensor/'))rendered=await sensor(ctx,route.substring(7));
    else rendered=await files(ctx,new URLSearchParams(query).get('path')||'/');
    if(token===generation){view=rendered??{};mounted=true;lock();}
  } catch(problem){if(token===generation)error(problem);}
}
window.addEventListener('hashchange',()=>{
  if(location.hash===acceptedHash)return;
  if(busy || (dirty && !confirm('Leave this page and discard unsaved edits?'))) {location.hash=acceptedHash;return;}
  clean();acceptedHash=location.hash;render();
});
window.addEventListener('beforeunload',event=>{if(dirty||busy){event.preventDefault();event.returnValue='';}});
await render();
// Reads only, one request at a time. Reconnection never replays an operation or
// rebuilds a form containing unsaved edits.
async function poll() {try{if(!busy && !document.hidden){await refreshState();if(!mounted)await render();}}catch{}finally{setTimeout(poll,5000);}}
setTimeout(poll,5000);
