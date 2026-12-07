export function element(tag,text,attributes={}) {
  const node=document.createElement(tag);
  if(text!==undefined && text!==null)node.textContent=text;
  for(const [name,value] of Object.entries(attributes)) {
    if(name==='class')node.className=value;
    else if(name.startsWith('on'))node.addEventListener(name.slice(2),value);
    else node.setAttribute(name,value);
  }
  return node;
}
export function button(text,action,className='') {return element('button',text,{type:'button',class:className,onclick:action});}
export function setNotice(node,text,tone='success') {
  const kind={success:'ok',warning:'warn',error:'err',busy:'info'}[tone];
  node.className=`notice alert-${kind}`;node.textContent=text;node.hidden=!text;
  node.setAttribute('role',tone==='error'?'alert':'status');
}
export function field(parent,label,value,{name=label,type='text',choices,help,min,max,step}={}) {
  const row=element('label',null,{class:'field'});
  row.append(element('span',label));
  let control;
  if(choices) {
    control=element('select');
    for(const item of choices) {
      const [key,title]=Array.isArray(item)?item:[item,item];
      control.append(element('option',String(title),{value:key}));
    }
    const saved=String(value??'');
    if(saved!=='' && ![...control.options].some(option=>option.value===saved))control.append(element('option',`${saved} (saved value)`,{value:saved}));
    control.value=saved;
  } else {
    const token=String(value??'').toLowerCase();
    const booleanKnown=['true','false','1','0','yes','no','on','off',''].includes(token);
    const numericKnown=value==='' || value===undefined || (Number.isFinite(Number(value)) && (min===undefined || Number(value)>=Number(min)) && (max===undefined || Number(value)<=Number(max)));
    const effectiveType=(type==='checkbox' && !booleanKnown) || (type==='number' && !numericKnown)?'text':type;
    control=element('input',null,{type:effectiveType});
    if(effectiveType==='checkbox')control.checked=['true','1','yes','on'].includes(token);
    else control.value=effectiveType==='number' && value!=='' && value!==undefined && Number.isFinite(Number(value))?Number(value):(value??'');
  }
  control.name=name;
  for(const [key,item] of Object.entries({min,max,step}))if(item!==undefined)control.setAttribute(key,item);
  row.append(control);if(help)row.append(element('small',help));parent.append(row);return control;
}
export function read(control) {
  if(control.type==='checkbox')return control.checked;
  if(control.type==='number')return control.value===''?'':Number(control.value);
  return control.value;
}
export function section(parent,title) {const node=element('fieldset');node.append(element('legend',title));parent.append(node);return node;}
export function details(parent,title,value) {const node=element('details');node.append(element('summary',title),element('pre',JSON.stringify(value,null,2)));parent.append(node);return node;}
export function form(parent,onSubmit) {
  const node=element('form');node.addEventListener('submit',event=>{event.preventDefault();onSubmit();});parent.append(node);return node;
}
