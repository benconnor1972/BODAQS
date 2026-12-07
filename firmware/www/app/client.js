export class ApiError extends Error {
  constructor(message, {status=0, uncertain=false, data=null}={}) {
    super(message); this.status=status; this.uncertain=uncertain; this.data=data;
  }
}

export class ApiClient {
  constructor(fetchImpl=globalThis.fetch.bind(globalThis)) { this.fetch=fetchImpl; }
  async request(path,{method='GET',data,revision,form,raw}={}) {
    const mutation=method!=='GET';
    const controller=new AbortController();
    const timeout=setTimeout(()=>controller.abort(),30000);
    const headers={};
    if(revision)headers['X-Config-Revision']=revision;
    if(data!==undefined || raw!==undefined)headers['Content-Type']='application/json';
    try {
      const response=await this.fetch(path,{method,headers,body:raw??form??(data===undefined?undefined:JSON.stringify(data)),cache:'no-store',signal:controller.signal});
      const text=await response.text();
      let body;
      try {body=text?JSON.parse(text):{};}
      catch {if(response.ok)throw new ApiError('Incomplete response; reload the page and check the result before retrying.',{status:response.status,uncertain:mutation});body={message:text};}
      if(!response.ok)throw new ApiError(body.message||body.error||`Request failed (${response.status})`,{status:response.status,data:body,uncertain:mutation && body.outcome_unknown===true});
      return body;
    } catch(error) {
      if(error instanceof ApiError)throw error;
      throw new ApiError(mutation?'Connection lost. The operation may have completed; reload the page and check the result before retrying.':'Logger unavailable. Displayed information may be stale.',{uncertain:mutation});
    } finally {clearTimeout(timeout);}
  }
  read(path) {return this.request(path);}
  uploadConfiguration(file,revision) {return this.request('/api/config/v2/import',{method:'POST',raw:file,revision});}
  write(path,data,revision,method='PUT') {
    if(path.startsWith('/api/ui/sensor?')) {
      data={...data,id:Number(new URLSearchParams(path.split('?')[1]).get('id'))};
      path='/api/ui/sensor';
    }
    return this.request(path,{method,data,revision});
  }
  form(path,form,revision) {return this.request(path,{method:'POST',form,revision});}
}

export function compatible(state) {
  return state.api_version===1 && state.config_api_version===2 &&
    ['config','sensors','files','orientation','recording_profiles'].every(name=>state.capabilities?.includes(name));
}

export async function waitForProfileChange(api,operation,{sleep=ms=>new Promise(resolve=>setTimeout(resolve,ms)),targetRevision}={}) {
  for(let attempt=0;attempt<240;attempt++) {
    let response;
    try {response=await api.read('/api/config/v2/profiles');}
    catch {throw new ApiError('Connection lost while applying configuration. Reconnect and reload to check the result.',{uncertain:true});}
    const change=response.change;
    if(!change || change.operation!==operation)throw new ApiError('Another configuration operation began. Reload to check the result.',{uncertain:true});
    if(change.state==='applied') {
      if(targetRevision && (change.revision!==targetRevision || response.configuration_revision!==targetRevision))
        throw new ApiError('Configuration changed before application was confirmed. Reload to check the result.',{uncertain:true});
      return response;
    }
    if(change.state==='rolled_back')throw new ApiError(change.message||'The change failed. Previous configuration restored.',{data:{restored:true}});
    if(change.state==='unresolved')throw new ApiError(change.message||'Configuration restoration could not be verified. Reload to check the result.',{uncertain:true});
    if(change.state!=='applying' && change.state!=='rolling_back')throw new ApiError('Configuration outcome is unavailable. Reload to check the result.',{uncertain:true});
    await sleep(500);
  }
  throw new ApiError('Configuration application has not completed. Reload to check the result before retrying.',{uncertain:true});
}

export async function changeProfile(api,change,revision) {
  const result=await api.write('/api/config/v2/profile',{schema:'bodaqs.config.profile_change.v2',...change},revision,'POST');
  if(!result.applied) {
    const confirmed=await waitForProfileChange(api,result.operation,{targetRevision:result.target_revision});
    return {...result,applied:true,configuration_revision:confirmed.configuration_revision};
  }
  return result;
}

export class Selection {
  constructor(directory='/') {this.directory=directory;this.selected=new Set();}
  get paths() {return [...this.selected];}
  set(path,selected) {
    if(selected && !this.selected.has(path) && this.selected.size>=40)throw new Error('Select at most 40 files.');
    if(selected)this.selected.add(path);else this.selected.delete(path);
  }
  move(directory,confirm) {
    if(directory===this.directory)return true;
    if(this.selected.size && !confirm('Changing directory clears the selected files. Continue?'))return false;
    this.directory=directory;this.selected.clear();return true;
  }
}
