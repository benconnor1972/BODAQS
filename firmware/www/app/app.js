import {ApiClient,Selection,compatible} from './client.js';
import {element,button,details} from './dom.js';
import {settings} from './settings.js';
import {sensors,sensor} from './sensors.js';
import {files} from './files.js';

const api=new ApiClient(),selection=new Selection();
const page=document.querySelector('#page'),messageHost=document.querySelector('#message'),connection=document.querySelector('#connection');
let state,view={},generation=0,dirty=false,busy=false,uncertain=false,connected=false,mounted=false;
let acceptedHash=location.hash||'#files';

function message(text,error=false) {messageHost.replaceChildren(element('p',text));messageHost.classList.toggle('error',error);}
function error(error) {message(error.message||String(error),true);}
function clean() {dirty=false;}
function lock() {
  const allowed=connected && state?.configuration_mutable && !busy && !uncertain;
  for(const button of page.querySelectorAll('button[type=submit]'))button.disabled=!allowed;
}
async function inspect() {
  try {
    await refreshState();
    const result=await view.inspect?.();
    if(result)details(messageHost,'Current logger state — compare with your unsaved edits',result);
    uncertain=false;lock();
    messageHost.append(element('p','Current state inspected. Review before choosing another action.'));
  } catch(problem){error(problem);}
}
async function mutate(action,after) {
  if(busy){message('An operation is already in progress.');return null;}
  if(uncertain){messageHost.append(button('Inspect current state',inspect));return null;}
  if(!connected){message('Reconnect and inspect the logger before making changes.',true);return null;}
  busy=true;lock();
  try {
    const result=await action();
    message('Operation completed.');
    if(after)await after(result);
    return result;
  } catch(problem) {
    error(problem);
    if(problem.uncertain) {uncertain=true;messageHost.append(button('Inspect current state',inspect));}
    else if(problem.status===409 || problem.data?.saved) {
      messageHost.append(button('Inspect current state',inspect));
      if(problem.data)details(messageHost,'Logger response',problem.data);
    }
    return null;
  } finally {busy=false;lock();}
}
async function refreshState() {
  try {
    const current=await api.read('/api/ui/state');
    if(!compatible(current))throw new Error('This bundle is incompatible with the logger. Open UI recovery to select a compatible bundle.');
    state=current;connected=true;
    document.querySelector('#name').textContent=`BODAQS data logger: ${state.logger_name}`;
    const mode=state.wifi_mode==='access_point'?'Access point':'Station';
    document.querySelector('#network').textContent=`Network: ${mode} / ${state.ssid||'not connected'}   IP: ${state.ip||'-'}`;
    const notes=[];
    if(!state.storage_local)notes.push('SD access is unavailable or owned by USB.');
    if(!state.configuration_mutable)notes.push(state.configuration_blocker||'Configuration is locked. Exit upload mode or stop recording to edit.');
    if(state.restart_required)notes.push("Restart required to apply the saved sensor configuration.");
    if(state.configuration_conflict)notes.push("Configuration conflict: assign distinct physical endpoints.");
    if(state.configuration_detail)notes.push(state.configuration_detail);
    for(const issue of state.issues??[])notes.push(`${issue.sensor_name??issue.sensor_index}: ${issue.code}`);
    if(state.issues_truncated)notes.push("Additional sensor issues are present.");
    if(state.application_pending)notes.push('Configuration application is pending.');
    if(state.application_error)notes.push(`Saved configuration was not fully applied: ${state.application_error}`);
    if(view.revision?.() && view.revision()!==state.configuration_revision)notes.push('Configuration changed since this page was loaded. Review current state before saving.');
    connection.textContent=notes.join(' ');connection.classList.remove('error');view.onState?.(state);lock();return state;
  } catch(problem) {
    connected=false;connection.textContent=problem.message;connection.classList.add('error');lock();throw problem;
  }
}
async function render() {
  const token=++generation;
  try {
    if(!state)await refreshState();
    const hash=(location.hash||'#files').slice(1),[route,query='']=hash.split('?');
    const ctx={api,state,selection,active:()=>generation===token,mutate,message,error,clean,refreshState,
      navigate:value=>{location.hash=value;},reload:async()=>{clean();await refreshState();return render();},
      watch:form=>form.addEventListener('input',()=>{dirty=true;}),
      mount:title=>{if(generation!==token)return element('div');page.replaceChildren(element('h2',title));return page;}};
    let rendered;
    if(route==='settings')rendered=await settings(ctx);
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
document.querySelector('nav').append(button('Inspect current state',inspect));
await render();
// Reads only, one request at a time. Reconnection never replays an operation or
// rebuilds a form containing unsaved edits.
async function poll() {try{if(!busy && !document.hidden){await refreshState();if(!mounted)await render();}}catch{}finally{setTimeout(poll,5000);}}
setTimeout(poll,5000);
