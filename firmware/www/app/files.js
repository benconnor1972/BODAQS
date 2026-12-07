import {element,button,read,details,form} from './dom.js';

export async function files(ctx,path='/') {
  if(!ctx.selection.move(path,globalThis.confirm)) {ctx.navigate(`files?path=${encodeURIComponent(ctx.selection.directory)}`);return {};}
  let listing,offset=0,revision,pageSelection;
  const page=ctx.mount('Files');
  page.append(element('p',path));
  const mode=element('p'),transfer=element('p'),sessionSummary=element('p'),modeActions=element('div',null,{class:'actions'});
  page.append(mode,transfer,sessionSummary,modeActions);
  const updateMode=state=>{
    mode.textContent=state.upload_mode?'Upload mode active: manual file changes are locked.':state.storage_local?'Local SD available.':'SD unavailable or owned by USB.';
    transfer.textContent=state.usb_enabled?`USB: ${state.usb_transfer_label}. Finish copying and eject on the computer before exiting upload mode.`:'';
    modeActions.replaceChildren();
    const action=(label,path)=>button(label,()=>ctx.mutate(()=>ctx.api.write(`/api/v1/upload-mode/${path}`,{},null,'POST'),()=>ctx.refreshState()));
    if(state.upload_mode) {
      modeActions.append(state.upload_exit_pending?action('Cancel exit','cancel-exit'):action('Exit upload mode','exit'));
      if(state.usb_state==='error')modeActions.append(action('Retry storage','retry-storage'));
    } else modeActions.append(action('Enter upload mode','enter'));
  };
  updateMode(ctx.state);
  if(path!=='/') {
    const parent=path.substring(0,path.lastIndexOf('/'))||'/';
    page.append(element('p')).append(element('a','Parent directory',{href:`#files?path=${encodeURIComponent(parent)}`}));
  }
  const actions=element('div',null,{class:'actions'}),selectionStatus=element('span');
  page.append(actions);
  const tableHost=element('div',null,{class:'table-scroll'});page.append(tableHost);
  const paging=element('div',null,{class:'actions'});page.append(paging);
  const selected=()=>ctx.selection.paths;
  const selectable=()=>listing.entries.filter(entry=>!entry.directory&&!entry.protected&&!entry.managed_configuration);
  const refreshSelection=()=>{
    selectionStatus.textContent=`${selected().length}/40 files selected`;
    const entries=selectable();
    const wholePage=entries.length>0 && entries.every(entry=>ctx.selection.selected.has(entry.path));
    pageSelection.checked=selected().length>0;
    pageSelection.indeterminate=pageSelection.checked && !wholePage;
    pageSelection.disabled=!entries.length && !selected().length;
    for(const row of tableHost.querySelectorAll('tbody tr')) {
      const checkbox=row.querySelector('input[type=checkbox]');
      if(checkbox){row.classList.toggle('selected',checkbox.checked);row.setAttribute('aria-selected',String(checkbox.checked));}
    }
  };
  actions.append(selectionStatus);
  actions.append(button('Download selected',async()=>{
    for(const path of selected()) {
      const link=element('a',null,{href:`/download?path=${encodeURIComponent(path)}`,download:path.split('/').pop()});
      page.append(link);link.click();link.remove();await new Promise(resolve=>setTimeout(resolve,900));
    }
    ctx.message('Selected downloads requested. Check browser download status.');
  }));
  actions.append(button('Delete selected',()=>{
    if(!selected().length || !confirm(`Delete ${selected().length} selected files?`))return;
    ctx.mutate(()=>ctx.api.write('/api/ui/files',{action:'delete',directory:path,revision,paths:selected()},null,'POST'),async result=>{
      for(const item of result.results)if(item.ok)ctx.selection.set(item.path,false);
      details(page,'Delete results',result);await load(0);
    });
  }));
  const uploadForm=form(page,async()=>{
    if(replace.checked && !confirm("Replace existing files with the selected uploads?"))return;
    for(const file of upload.files) {
      const body=new FormData();body.append('file',file);
      const result=await ctx.mutate(()=>ctx.api.form(`/api/ui/files/upload?path=${encodeURIComponent(path)}&replace=${replace.checked?1:0}`,body),()=>{});
      if(!result)break;
    }
    await load(0);
  });
  uploadForm.className='inline-form';
  uploadForm.append(element('button','Upload',{type:'submit'}));
  const filesLabel=element('label','Files'),upload=element('input',null,{type:'file',multiple:''});filesLabel.append(upload);uploadForm.append(filesLabel);
  const replaceLabel=element('label'),replace=element('input',null,{type:'checkbox'});
  replaceLabel.append(replace,document.createTextNode('Replace existing files'));uploadForm.append(replaceLabel);
  const folderForm=form(page,()=>{
    const name=read(folderName).trim();
    if(!name || name.includes('/') || name.includes('\\')){ctx.message('Enter one folder name.',true);return;}
    ctx.mutate(()=>ctx.api.write('/api/ui/files',{action:'mkdir',path:`${path==='/'?'':path}/${name}`},null,'POST'),()=>load(0));
  });
  folderForm.className='inline-form';folderForm.append(element('button','Create folder',{type:'submit'}));
  const folderLabel=element('label','Folder name'),folderName=element('input',null,{type:'text'});folderLabel.append(folderName);folderForm.append(folderLabel);
  function renderTable() {
    const table=element('table'),header=element('tr');
    const selectHeader=element('th');pageSelection=element('input',null,{type:'checkbox','aria-label':'Select page or clear selection',title:'Select this page / clear all selection'});
    pageSelection.addEventListener('change',event=>{
      try {
        if(event.currentTarget.checked) {
          const added=selectable().filter(entry=>!ctx.selection.selected.has(entry.path));
          if(selected().length+added.length>40)throw new Error('Select at most 40 files. Clear selection before selecting another full page.');
          for(const entry of added)ctx.selection.set(entry.path,true);
        } else ctx.selection.selected.clear();
      } catch(error){ctx.error(error);}finally{renderTable();}
    });
    selectHeader.append(pageSelection);header.append(selectHeader);
    for(const title of ['Name','Size','Actions'])header.append(element('th',title));
    const heading=element('thead'),body=element('tbody');heading.append(header);table.append(heading,body);
    for(const entry of listing.entries) {
      const row=element('tr'),choose=element('td');
      if(!entry.directory&&!entry.protected&&!entry.managed_configuration) {
        const input=element('input',null,{type:'checkbox','aria-label':`Select ${entry.name}`});input.checked=ctx.selection.selected.has(entry.path);
        input.addEventListener('change',()=>{try{ctx.selection.set(entry.path,input.checked);}catch(error){input.checked=false;ctx.error(error);}refreshSelection();});choose.append(input);
      }
      const name=element('td');
      if(entry.directory)name.append(element('span','📁 ',{'aria-hidden':'true'}),element('a',`${entry.name}/`,{href:`#files?path=${encodeURIComponent(entry.path)}`}));
      else name.textContent=entry.name;
      const operations=element('td');
      if(entry.protected)operations.append(element('a','Manage web UI assets',{href:'/recovery',class:'button-link'}));
      else if(entry.managed_configuration)operations.append(element('a','Manage configuration',{href:'#profiles',class:'button-link'}));
      else if(entry.directory)operations.append(button('Remove empty folder',()=>{
        if(confirm(`Remove empty folder ${entry.name}?`))ctx.mutate(()=>ctx.api.write('/api/ui/files',{action:'rmdir',path:entry.path},null,'POST'),()=>load(0));
      }));
      else operations.append(element('a','Download',{href:`/download?path=${encodeURIComponent(entry.path)}`,download:entry.name,class:'button-link'}));
      row.append(choose,name,element('td',entry.directory?'—':`${entry.size.toLocaleString()} B`),operations);body.append(row);
    }
    tableHost.replaceChildren(table);refreshSelection();
    paging.replaceChildren(button('First page',()=>load(0).catch(ctx.error)),element('span',`${offset+1}–${Math.min(offset+40,listing.total)} of ${listing.total}`));
    if(offset>0)paging.append(button('Previous',()=>load(Math.max(0,offset-40)).catch(ctx.error)));
    if(listing.next>=0)paging.append(button('Next',()=>load(listing.next).catch(ctx.error)));
  }
  async function load(nextOffset) {
    const response=await ctx.api.read(`/api/ui/files?path=${encodeURIComponent(path)}&offset=${nextOffset}${nextOffset&&revision?`&revision=${encodeURIComponent(revision)}`:''}`);
    if(!ctx.active())return;
    listing=response;offset=nextOffset;revision=response.revision;renderTable();
  }
  try {
    if(ctx.state.storage_local!==false)await load(0);
    const summary=await ctx.api.read('/api/ui/state?sessions=1');
    if(summary.sessions)sessionSummary.textContent=`Sessions: ${summary.sessions.complete} importable, ${summary.sessions.incomplete} incomplete, ${summary.sessions.archives_preparing} archives being prepared.`;
  } catch(problem){ctx.error(problem);}
  let storageAvailable=ctx.state.storage_local;
  return {mutationScope:'files',onState:state=>{updateMode(state);if(state.storage_local && storageAvailable===false)load(0).catch(ctx.error);storageAvailable=state.storage_local;}};
}
