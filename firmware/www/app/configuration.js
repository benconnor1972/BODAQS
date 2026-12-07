import {element,button,field,section,form,details,setNotice} from './dom.js';
import {waitForProfileChange} from './client.js';

// Full replacements have a separate review step. Upload never activates them.
export function configurationTools(ctx,page,revision,{migration=false}={}) {
  const group=section(page,'Configuration file');
  const status=element('p',null,{hidden:'',role:'status'});group.append(status);
  const review=element('div');
  const requireIdle=()=>{if(!ctx.state.files_mutable)throw new Error('Stop recording and finish storage handback before changing configuration.');};
  async function show(proposal) {
    if(!ctx.active())return;
    review.replaceChildren(element('h3',proposal.kind==='migration'?'Review legacy migration':'Review imported configuration'));
    for(const line of (proposal.changes??'').split('\n').filter(Boolean))review.append(element('p',line));
    details(review,'Proposed profiles',proposal.profiles);
    details(review,'Selected profile sensor capture and calibration',proposal.sensors);
    review.append(element('p',`Logger: ${proposal.logger_name}. Selected profile ID: ${proposal.selected_profile}.`));
    const accept=form(review,async()=>{
      if(!confirm('Apply this exact reviewed configuration and its selected profile?'))return;
      await ctx.mutate(async()=>{
        requireIdle();
        const endpoint=proposal.kind==='migration'?'migration':'import';
        const result=await ctx.api.write(`/api/config/v2/${endpoint}/accept`,{
          schema:'bodaqs.config.accept.v2',acknowledge:true,proposal_revision:proposal.proposal_revision,source_revision:proposal.source_revision
        },revision,'POST');
        if(!result.applied)await waitForProfileChange(ctx.api,result.operation,{targetRevision:result.target_revision});
        return result;
      },()=>ctx.reload(),'Working\u2026');
    });
    accept.append(element('button','Accept reviewed configuration',{type:'submit','data-mutation-scope':'files'}));
    setNotice(status,'Proposal validated. Review it before accepting.');
  }
  if(migration)group.append(button('Review legacy migration',()=>ctx.mutate(async()=>{requireIdle();return ctx.api.read('/api/config/v2/migration');},show,'Working\u2026')));
  group.append(button('Reload configuration from SD',()=>ctx.mutate(async()=>{
    requireIdle();const result=await ctx.api.write('/api/config/v2/reload',{},revision,'POST');
    if(!result.applied)await waitForProfileChange(ctx.api,result.operation,{targetRevision:result.target_revision});return result;
  },()=>ctx.reload(),'Working\u2026')));
  if(ctx.state.configuration_warning)group.append(button('Restore recovered configuration',()=>ctx.mutate(async()=>{
    requireIdle();const proposal=await ctx.api.read('/api/config/v2/recovery');
    if(!confirm(`${proposal.message}\nVerified source: ${proposal.source_path}. Restore this exact copy?`))return null;
    const result=await ctx.api.write('/api/config/v2/recovery/accept',{
      schema:'bodaqs.config.recover.v2',acknowledge:true,source_revision:proposal.source_revision,canonical_revision:proposal.canonical_revision
    },revision,'POST');
    if(!result.applied)await waitForProfileChange(ctx.api,result.operation,{targetRevision:result.target_revision});return result;
  },result=>{if(result)return ctx.reload();},'Working\u2026')));
  group.append(button('Export full configuration',()=>{
    if(confirm('This export contains saved Wi-Fi credentials. Download the complete configuration?'))location.href='/api/config/v2/export?include_credentials=true';
  }));
  const upload=form(group,async()=>{
    const file=picker.files?.[0];
    if(!file){setNotice(status,'Choose a JSON configuration file.','error');return;}
    if(file.size>2*1024*1024){setNotice(status,'Configuration exceeds 2 MiB.','error');return;}
    await ctx.mutate(async()=>{requireIdle();return ctx.api.uploadConfiguration(file,revision);},show,'Working\u2026');
  });
  const picker=field(upload,'JSON configuration file','',{name:'configuration_file',type:'file'});picker.accept='.json,application/json';
  upload.append(element('button','Upload for review',{type:'submit','data-mutation-scope':'files'}));
  group.append(review);
}
