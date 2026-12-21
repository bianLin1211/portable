"use strict";
const $ = id => document.getElementById(id);
const W = 320, H = 240;
const labels = {
  sum_current:["Σ Current","当前和值"], sum_respond:["Σ Respond","响应和值"], sum_alive:["Σ Alive","活动总量"],
  sum_central:["Σ Central","中央区和值"], sum_peripheral:["Σ Peripheral","周边区和值"],
  f1x_ratio:["F1X Ratio","F1X 比值"], f1x_delta:["F1X Δ","当前差分"], mean_current:["Mean Current","平均当前值"],
  mean_respond:["Mean Respond","平均响应值"], f5x:["F5X","紧张焦虑频谱量"], high_to_low_ratio:["High / Low","高低频比值"],
  f6:["F6","ProcDT 周期量"], f7:["F7","ProcDT 周期量"], f8:["F8","ProcDT 周期量"], f9:["F9","ProcDT 周期量"],
  heart_rate_bpm:["Heart Rate","心率估计"], central_vectors:["Central Vectors","中央向量数"], peripheral_vectors:["Peripheral Vectors","周边向量数"],
  respond_lanes:["Respond Lanes","响应通道"], evaluated_lanes:["Evaluated Lanes","已评估通道"]
};
const stage = {queued:"排队中",processing:"解码并计算中",streaming:"实时分析中",finishing:"正在封存结果",done:"已完成",error:"失败"};
// The experimental F1X variants were removed. Requests use only the retained default stream.
function f1xRequest(){return {f1x_mode:"default"};}
function fmt(v){if(v===null||v===undefined||Number.isNaN(v))return "未就绪";const a=Math.abs(v);return a!==0&&(a<0.001||a>=100000)?Number(v).toExponential(3):Number(v).toFixed(a<1?4:3)}
function selectTab(which){
  for(const name of ["upload","live"]){ $("tab-"+name).setAttribute("aria-selected",String(name===which)); $("panel-"+name).classList.toggle("hidden",name!==which); }
}
$("tab-upload").onclick=()=>selectTab("upload"); $("tab-live").onclick=()=>selectTab("live");
async function api(url, options){const res=await fetch(url,options);let data;try{data=await res.json()}catch{throw new Error(`服务器返回非 JSON（HTTP ${res.status}）`)}if(!res.ok)throw new Error(data.error||`HTTP ${res.status}`);return data}
function showJob(job){
  $("job-card").classList.remove("hidden"); $("job-title").textContent=job.name||job.id;
  const state=$("job-state"); state.textContent=stage[job.status]||job.status; state.className="state "+job.status;
  $("job-error").classList.toggle("hidden",job.status!=="error"); $("job-error").textContent=job.error||"";
  $("job-progress").textContent=job.status==="error"?"任务未生成可用产物。":job.status==="processing"?`已送入 ${job.frames_submitted||0} 帧解码数据 · 驱动可能仍在计算，完成后显示实际分析帧数、频域就绪与 ProcDT 周期数。`:`已分析 ${job.frames_analyzed||0} 帧 · 频谱列就绪 ${job.spectrum_ready_frames||0} 帧 · ProcDT 发布 ${job.period_published_frames||0} 帧`;
  const box=$("metrics"); box.replaceChildren();
  const wanted=["f1x_ratio","mean_current","mean_respond","f5x","high_to_low_ratio","f6","f7","f8","f9"];
  for(const key of wanted){const m=job.summary&&job.summary[key];if(!m)continue;const el=document.createElement("div");el.className="metric";const small=document.createElement("small");small.textContent=(labels[key]||[key,key])[0]+" · "+(labels[key]||["",""])[1];const strong=document.createElement("strong");const lastMissing=m.last===null||m.last===undefined||Number.isNaN(m.last);strong.textContent=m.unavailable?"未就绪":lastMissing?"末帧未发布":fmt(m.last);const span=document.createElement("span");span.textContent=m.unavailable?"已接收帧尚无有效发布":lastMissing?`末帧不可用 · 已发布 ${m.valid}/${job.frames_analyzed} 帧 · 范围 ${fmt(m.min)} – ${fmt(m.max)}`:`范围 ${fmt(m.min)} – ${fmt(m.max)}`;el.append(small,strong,span);box.append(el)}
  const normalized=job.normalized_f6_candidate;
  if(job.status==="done"&&normalized&&normalized.status==="available"){
    for(const key of ["M","S","Vi"]){
      const m=normalized.F6&&normalized.F6[key];if(!m)continue;
      const el=document.createElement("div");el.className="metric";
      const small=document.createElement("small");small.textContent=`规范化 F6.${key} · 自有上游候选`;
      const strong=document.createElement("strong");strong.textContent=fmt(m.value);
      const span=document.createElement("span");span.textContent=`位型 ${m.binary32_bits} · 最近 ${normalized.selected_tail_binary32_bits.length} 个正变化样本 · 非原厂上游等价`;
      el.append(small,strong,span);box.append(el);
    }
  }
  const timed=job.timed_f6f9_candidates;
  if(job.status==="done"&&timed&&timed.status==="available"&&timed.groups){
    for(const group of ["M","M1","M2"]){
      const m=timed.groups[group]&&timed.groups[group].F9&&timed.groups[group].F9.M;if(!m)continue;
      const el=document.createElement("div");el.className="metric";
      const small=document.createElement("small");small.textContent=`分窗 F9.M ${group} · 上限 1.0 · 自有上游候选`;
      const strong=document.createElement("strong");strong.textContent=fmt(m.value);
      const span=document.createElement("span");span.textContent=`位型 ${m.binary32_bits} · ${timed.groups[group].F9.selected_samples} 个自有发布样本 · 非原厂等价`;
      el.append(small,strong,span);box.append(el);
    }
  }
  const paired=job.report_groups_candidate;
  if(job.status==="done"&&paired&&paired.status==="available"&&paired.groups){
    for(const group of ["M","M1","M2"]){
      const entry=paired.groups[group];if(!entry)continue;
      for(const symbol of ["F6","F9"]){
        for(const key of ["M","S","Vi"]){
          const m=entry[symbol]&&entry[symbol][key];if(!m)continue;
          const el=document.createElement("div");el.className="metric";
          const small=document.createElement("small");small.textContent=`三组 ${symbol}.${key} ${group} · 自有配对候选`;
          const strong=document.createElement("strong");strong.textContent=fmt(m.value);
          const span=document.createElement("span");span.textContent=`位型 ${m.binary32_bits} · ${entry.selection.count} 对自有发布样本 · 非原厂 XML 等价`;
          el.append(small,strong,span);box.append(el);
        }
      }
    }
  }
  const has=job.status==="done"; $("artifacts").classList.toggle("hidden",!has);
  if(has){const art=job.artifacts||[];const links=$("downloads");links.replaceChildren();for(const a of art){if(a.name==="preview.png")continue;const el=document.createElement("a");el.href=`/api/jobs/${job.id}/artifacts/${a.name}?t=${Date.now()}`;el.target="_blank";el.rel="noopener";el.textContent=`${a.name} · ${a.bytes.toLocaleString()} B`;el.title=a.sha256;links.append(el)}
    const stamp=Date.now(); const p=$("preview-figure"),preview=art.some(a=>a.name==="preview.png");p.classList.toggle("hidden",!preview);if(preview)$("preview-img").src=`/api/jobs/${job.id}/artifacts/preview.png?t=${stamp}`;
    $("job-note").textContent=`任务 ${job.id} · F1X 默认路径；便携统计不是原厂 M.xml / histH.xml。`;}
  else if(job.status==="live-upload-note"){$("job-note").textContent="";}
}
async function refreshHistory(){
  const list=$("history-list"), note=$("history-note");
  try{
    const data=await api("/api/jobs?limit=12"), jobs=data.jobs||[];
    list.replaceChildren(); note.textContent=jobs.length?`最近 ${jobs.length} 条 · 结果已保存在本机，重启服务后仍可回看`:"暂无已保存任务 · 完成一次分析后会出现在这里";
    for(const item of jobs){
      const button=document.createElement("button"); button.type="button"; button.className="history-item";
      const name=document.createElement("strong"); name.textContent=(item.mode==="live"?"实时 · ":"上传 · ")+(item.name||item.id);
      const detail=document.createElement("span"); detail.textContent=`${stage[item.status]||item.status} · ${item.frames_analyzed||0} 帧 · ${(item.created_at||"").replace("T"," ").replace("Z"," UTC")}`;
      const badge=document.createElement("small"); badge.textContent=item.id;
      button.append(name,detail,badge);
      button.onclick=async()=>{try{const job=await api(`/api/jobs/${item.id}`);showJob(job);if(job.status!=="done"&&job.status!=="error")poll(job.id);$("job-card").scrollIntoView({behavior:"smooth",block:"start"})}catch(err){note.textContent="读取历史失败："+err.message}};
      list.append(button);
    }
  }catch(err){note.textContent="历史记录不可用："+err.message;list.replaceChildren()}
}
async function poll(id){
  try{const job=await api(`/api/jobs/${id}`);showJob(job);if(job.status!=="done"&&job.status!=="error")setTimeout(()=>poll(id),400);else refreshHistory()}catch(err){$("job-card").classList.remove("hidden");$("job-state").textContent="失败";$("job-state").className="state error";$("job-error").classList.remove("hidden");$("job-error").textContent=err.message}
}
$("upload-form").onsubmit=async event=>{
  event.preventDefault();const file=$("video").files[0];if(!file)return;if(file.size>256*1024*1024){alert("文件超过 256 MiB 上限");return}
  $("upload-btn").disabled=true;$("upload-btn").textContent="正在上传…";
  try{const tuning=f1xRequest(),fd=new FormData();fd.append("video",file,file.name);for(const [key,value] of Object.entries(tuning))fd.append(key,String(value));const job=await api("/api/upload",{method:"POST",body:fd});showJob(job);poll(job.id)}
  catch(err){$("job-card").classList.remove("hidden");$("job-state").textContent="上传失败";$("job-state").className="state error";$("job-error").classList.remove("hidden");$("job-error").textContent=err.message}
  finally{$("upload-btn").disabled=false;$("upload-btn").innerHTML="开始离线分析 <span>→</span>"}
};
let stream=null,liveId=null,running=false,sending=null,lastSent=-1,frameCount=0,started=0;
let sourceMode=null,replayUrl=null,frameWake=null,replayRawFirst=null,replaySkipped=0,replayEndTimer=null;
let cameraRawFirst=null,cameraRawSkipped=0;
async function sendLiveFrame(t,bgr){
  const buffer=new ArrayBuffer(8+bgr.length);new Float64Array(buffer,0,1)[0]=t;new Uint8Array(buffer,8).set(bgr);
  const res=await fetch(`/api/live/${liveId}/frame`,{method:"POST",headers:{"Content-Type":"application/octet-stream","X-Elapsed-Seconds":String(t)},body:buffer});
  if(!res.ok){let e;try{e=(await res.json()).error}catch{e="实时帧拒绝"}throw new Error(e)}
  lastSent=t;frameCount++;if(frameCount%3===0){const s=await api(`/api/jobs/${liveId}`);showJob(s)}
}
function awaitPresentedFrame(video){
  if(video.ended)return Promise.resolve(null);
  return new Promise(resolve=>{
    let settled=false;
    const finish=meta=>{if(settled)return;settled=true;if(frameWake===finish)frameWake=null;resolve(meta)};
    frameWake=finish;
    video.requestVideoFrameCallback((_now,meta)=>finish(meta));
  });
}
async function startLive(){
  if(running)return;if(!navigator.mediaDevices||!navigator.mediaDevices.getUserMedia){alert("此浏览器不支持摄像头采集。请用 localhost 或 HTTPS，并允许摄像头。");return}
  $("live-start").disabled=true;$("replay-start").disabled=true;
  try{
    stream=await navigator.mediaDevices.getUserMedia({video:{width:{ideal:640},height:{ideal:480}},audio:false});
    const video=$("camera");video.srcObject=stream;video.classList.add("streaming");await video.play();
    let hasFrameClock=typeof video.requestVideoFrameCallback==="function";
    let pending=hasFrameClock?awaitPresentedFrame(video):null,rawField=null,clock="browser_arrival";
    if(hasFrameClock){
      const first=await pending;pending=null;
      if(first&&Number.isFinite(first.captureTime)){rawField="captureTime";clock="browser_capture_time";pending=Promise.resolve(first)}
      else if(first&&Number.isFinite(first.mediaTime)){rawField="mediaTime";clock="media_presentation_time";pending=Promise.resolve(first)}
      else{hasFrameClock=false}
    }
    const job=await api("/api/live/start",{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify({width:W,height:H,fps:Number($("live-fps").value),name:"browser-camera-portable",clock,...f1xRequest()})});
    liveId=job.id;sourceMode="camera";running=true;lastSent=-1;frameCount=0;cameraRawFirst=null;cameraRawSkipped=0;started=performance.now();$("live-stop").disabled=false;showJob(job);
    const fps=Number($("live-fps").value),ctx=$("capture-canvas").getContext("2d",{willReadFrequently:true});
    while(running&&liveId&&sourceMode==="camera"){
      const a=performance.now();let t=0;
      if(hasFrameClock){
        const meta=await pending;pending=null;
        if(!running||sourceMode!=="camera")break;
        if(!meta)break;
        // Register the next presentation before converting or sending pixels.
        pending=awaitPresentedFrame(video);
        const raw=meta[rawField];
        if(!Number.isFinite(raw))throw new Error(`浏览器没有提供有限的视频帧 ${rawField} 时间`);
        if(cameraRawFirst===null)cameraRawFirst=raw;
        // captureTime is a DOMHighResTimeStamp in milliseconds; mediaTime is already in seconds.
        t=(raw-cameraRawFirst)*(rawField==="captureTime"?0.001:1);
        if(!Number.isFinite(t)||t<0)throw new Error(`视频帧 ${rawField} 不是有限且不回退的时序`);
        if(t<=lastSent){cameraRawSkipped++;continue}
      }else{
        t=Math.max(0.000001,(performance.now()-started)/1000);if(t<=lastSent)t=lastSent+0.000001;
      }
      ctx.drawImage(video,0,0,W,H);const rgba=ctx.getImageData(0,0,W,H).data,bgr=new Uint8Array(W*H*3);
      for(let i=0,j=0;i<rgba.length;i+=4){bgr[j++]=rgba[i+2];bgr[j++]=rgba[i+1];bgr[j++]=rgba[i]}
      sending=sendLiveFrame(t,bgr);await sending;sending=null;
      if(!hasFrameClock){
        const left=Math.max(0,1000/fps-(performance.now()-a));
        if(left>0)await new Promise(resolve=>setTimeout(resolve,left));
      }
    }
  }catch(err){running=false;if(frameWake)frameWake(null);if(liveId){try{await api(`/api/live/${liveId}/stop`,{method:"POST",body:""})}catch{}}await stopMedia();liveId=null;sourceMode=null;$("live-start").disabled=false;$("replay-start").disabled=false;alert("实时分析："+err.message)}
}
async function stopMedia(){
  const v=$("camera");
  v.classList.remove("streaming");
  if(stream){for(const track of stream.getTracks())track.stop();stream=null;v.srcObject=null}
  if(replayEndTimer!==null){clearTimeout(replayEndTimer);replayEndTimer=null}
  if(replayUrl){v.onended=null;v.pause();v.removeAttribute("src");v.load();URL.revokeObjectURL(replayUrl);replayUrl=null;replayRawFirst=null}
}
async function stopLive(){
  if(!running)return;running=false;if(frameWake)frameWake(null);$("live-stop").disabled=true;$("live-start").disabled=true;$("replay-start").disabled=true;
  try{if(sending)await sending}catch(err){}
  try{const job=await api(`/api/live/${liveId}/stop`,{method:"POST",body:""});showJob(job);refreshHistory()}catch(err){alert("停止实时分析："+err.message)}
  await stopMedia();liveId=null;sourceMode=null;$("live-start").disabled=false;$("replay-start").disabled=false;
}
async function startReplay(){
  if(running)return;
  const file=$("live-video-file").files[0];if(!file){alert("请先选择一个浏览器可解码的视频文件");return}
  if(file.size>256*1024*1024){alert("文件超过 256 MiB 上限");return}
  const video=$("camera");
  if(typeof video.requestVideoFrameCallback!=="function"){alert("此浏览器不支持逐帧呈现时间回调 requestVideoFrameCallback");return}
  $("live-start").disabled=true;$("replay-start").disabled=true;
  try{
    if(stream)await stopMedia();
    replayUrl=URL.createObjectURL(file);video.srcObject=null;video.defaultPlaybackRate=0.5;video.src=replayUrl;video.muted=true;video.playsInline=true;video.loop=false;
    await new Promise((resolve,reject)=>{
      const cleanup=()=>{video.removeEventListener("loadedmetadata",ok);video.removeEventListener("error",bad)};
      const ok=()=>{cleanup();resolve()};
      const bad=()=>{cleanup();reject(new Error("浏览器无法解码此视频（格式不受支持或文件损坏）"))};
      video.addEventListener("loadedmetadata",ok);video.addEventListener("error",bad);video.load();
    });
    video.playbackRate=0.5;
    if(!(video.duration>0)||!Number.isFinite(video.duration)||video.videoWidth<1||video.videoHeight<1)throw new Error("视频没有可回放的有限时长或画面尺寸");
    const job=await api("/api/live/start",{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify({width:W,height:H,fps:Number($("live-fps").value),name:`本地视频回放 · ${file.name}`,clock:"media_presentation_time",...f1xRequest()})});
    liveId=job.id;sourceMode="replay";running=true;lastSent=-1;frameCount=0;replayRawFirst=null;replaySkipped=0;started=performance.now();$("live-stop").disabled=false;showJob(job);
    video.onended=()=>{if(replayEndTimer===null)replayEndTimer=setTimeout(()=>{replayEndTimer=null;if(frameWake)frameWake(null)},250)};
    const ctx=$("capture-canvas").getContext("2d",{willReadFrequently:true});
    let pending=awaitPresentedFrame(video);
    await video.play();
    while(running&&liveId&&sourceMode==="replay"){
      const meta=await pending;pending=null;
      if(!running||sourceMode!=="replay")break;
      if(!meta){await stopLive();break}
      // Enqueue the successor before pixel conversion/upload so a final short
      // presentation callback is not lost while this frame is being sent.
      pending=awaitPresentedFrame(video);
      const mediaTime=meta.mediaTime;if(!Number.isFinite(mediaTime))throw new Error("浏览器没有提供有限的媒体呈现时间");
      if(replayRawFirst===null)replayRawFirst=mediaTime;
      const t=mediaTime-replayRawFirst;
      ctx.drawImage(video,0,0,W,H);const rgba=ctx.getImageData(0,0,W,H).data,bgr=new Uint8Array(W*H*3);
      for(let i=0,j=0;i<rgba.length;i+=4){bgr[j++]=rgba[i+2];bgr[j++]=rgba[i+1];bgr[j++]=rgba[i]}
      if(t<=lastSent){replaySkipped++;continue}
      sending=sendLiveFrame(t,bgr);await sending;sending=null;
    }
  }catch(err){
    running=false;if(frameWake)frameWake(null);
    if(liveId){try{await api(`/api/live/${liveId}/stop`,{method:"POST",body:""})}catch{}}
    await stopMedia();liveId=null;sourceMode=null;$("live-start").disabled=false;$("replay-start").disabled=false;alert("视频回放实时分析："+err.message);
  }
}
$("live-start").onclick=startLive;$("replay-start").onclick=startReplay;$("live-stop").onclick=stopLive;
window.addEventListener("pagehide",()=>{if(liveId&&running&&navigator.sendBeacon){navigator.sendBeacon(`/api/live/${liveId}/stop`,new Blob([]))}});
(async()=>{refreshHistory();try{const h=await api("/api/health"),box=$("health");box.textContent=h.engine_present?"● 本地流引擎已就绪 · 部分覆盖":"● 引擎待构建：请先构建 vibra_live_metrics";box.classList.add(h.engine_present?"ok":"bad");if(!h.engine_present){$("live-start").disabled=true;$("replay-start").disabled=true}}catch(err){$("health").textContent="● 服务不可用："+err.message;$("health").classList.add("bad")}})();
