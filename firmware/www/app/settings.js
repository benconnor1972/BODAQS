import {element,button,field,read,section,details,form} from './dom.js';

export async function settings(ctx) {
  const response=await ctx.api.read('/api/v1/config');
  if(!ctx.active())return {};
  const page=ctx.mount('General settings');
  const config=response.config;
  let revision=response.configuration_revision;
  const controls={};
  const editor=form(page,save);
  const general=section(editor,'Logger and recording');
  const add=(parent,key,label,options={})=>controls[key]=field(parent,label,config[key],{name:key,...options});
  add(general,'logger_name','Logger name');
  add(general,'sample_rate_hz','Sample rate (Hz)',{choices:ctx.state.sample_rates});
  add(general,'log_format','Recording format',{choices:ctx.state.log_formats});
  add(general,'recording_best_effort','Allow best-effort recording membership',{type:'checkbox',help:'Strict membership is the default. Best effort permits explicit exclusions.'});
  add(general,'timestamp_mode','Timestamp format',{choices:['human','fast']});
  add(general,'omit_metadata','Omit metadata',{type:'checkbox'});
  add(general,'startup_log_to_sd','Capture startup log on next boot',{type:'checkbox'});
  add(general,'can_master_mode','CAN master mode',{choices:['off','auto','required']});
  const time=section(editor,'Time, power and display');
  for(const [key,label] of [['tz','Timezone'],['ntp_servers','NTP servers'],['time_check_url','Time check URL']])add(time,key,label);
  add(time,'auto_sleep_idle_ms','Sleep after idle (ms)',{type:'number',min:0,max:4294967295,help:'0 disables automatic sleep.'});
  add(time,'wifi_idle_timeout_ms','Wi-Fi idle timeout (ms)',{type:'number',min:0,max:4294967295,help:'0 disables the timeout.'});
  add(time,'oled_logging_policy','OLED while recording',{choices:['auto','freeze','prefer_active']});
  add(time,'debounce_ms','Button debounce (ms)',{type:'number',min:0,max:65535});
  add(time,'log_level','Log level',{choices:[[-1,'Build default'],[0,'None'],[1,'Error'],[2,'Warning'],[3,'Info'],[4,'Debug'],[5,'Trace']]});
  const wifi=section(editor,'Wi-Fi');
  add(wifi,'wifi_mode','Mode',{choices:[['station','Join saved network'],['access_point','Logger access point']]});
  add(wifi,'wifi_enabled_default','Enable Wi-Fi at startup',{type:'checkbox'});
  add(wifi,'wifi_auto_time_on_rtc_invalid','Enable Wi-Fi for invalid RTC',{type:'checkbox'});
  add(wifi,'wifi_ap_ssid','Access point SSID');
  controls.wifi_ap_password=field(wifi,'New access point password','',{type:'password',help:'Leave blank to retain the saved password.'});
  const networks=config.wifi_networks.map((network,index)=>{
    const group=section(editor,`Saved network ${index+1} (priority order)`);
    const result={};
    for(const [key,label] of [['ssid','SSID'],['min_rssi','Minimum RSSI (-127 = unset)'],['bssid','BSSID'],['ip','IP address'],['gateway','Gateway'],['subnet','Subnet'],['dns1','DNS']])
      result[key]=field(group,label,network[key],{name:`network_${index}_${key}`,type:key==='min_rssi'?'number':'text'});
    result.password=field(group,'New password','',{type:'password',help:network.password_set?'A password is saved. Leave blank to retain it.':'No saved password.'});
    result.clear_password=field(group,'Clear saved password',false,{type:'checkbox'});
    result.hidden=field(group,'Hidden network',network.hidden,{type:'checkbox'});
    result.static_ip=field(group,'Use static IP',network.static_ip,{type:'checkbox'});
    return result;
  });
  editor.append(element('button','Save settings',{type:'submit'}));
  ctx.watch(editor);
  const status=element('p',null,{class:'notice'});page.append(status);
  const migration=config.production_migration;
  if(migration?.pending) {
    details(page,'Review required configuration migration',migration.changes);
    page.append(button('Accept reviewed migration',()=>{
      if(confirm('Accept these exact migration changes? The original configuration is retained.'))
        ctx.mutate(()=>ctx.api.write('/api/ui/config/migration',{acknowledge:true,revision:migration.revision},revision,'POST'),()=>ctx.reload());
    }));
  }
  async function save() {
    const data=Object.fromEntries(Object.entries(controls).map(([key,control])=>[key,read(control)]));
    data.sample_rate_hz=Number(data.sample_rate_hz);data.log_level=Number(data.log_level);
    if(!data.wifi_ap_password)delete data.wifi_ap_password;
    data.wifi_networks=networks.map(group=>{
      const values=Object.fromEntries(Object.entries(group).map(([key,control])=>[key,read(control)]));
      if(!values.password)delete values.password;
      return values;
    });
    await ctx.mutate(()=>ctx.api.write('/api/ui/config',data,revision),result=>{
      revision=result.configuration_revision;ctx.clean();
      status.textContent='Settings saved. Startup capture takes effect on the next boot; network changes may require reconnecting or restarting Wi-Fi.';
    });
  }
  return {inspect:()=>ctx.api.read('/api/v1/config'),revision:()=>revision};
}
