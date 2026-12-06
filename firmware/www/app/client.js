export class ApiError extends Error {
  constructor(message, {status=0, uncertain=false, data=null}={}) {
    super(message); this.status=status; this.uncertain=uncertain; this.data=data;
  }
}

export class ApiClient {
  constructor(fetchImpl=globalThis.fetch.bind(globalThis)) { this.fetch=fetchImpl; }
  async request(path,{method='GET',data,revision,form}={}) {
    const mutation=method!=='GET';
    const controller=new AbortController();
    const timeout=setTimeout(()=>controller.abort(),30000);
    const headers={};
    if(revision)headers['X-Config-Revision']=revision;
    if(data!==undefined)headers['Content-Type']='application/json';
    try {
      const response=await this.fetch(path,{method,headers,body:form??(data===undefined?undefined:JSON.stringify(data)),cache:'no-store',signal:controller.signal});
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
  return state.api_version===1 && ['config','sensors','files','orientation'].every(name=>state.capabilities?.includes(name));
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
