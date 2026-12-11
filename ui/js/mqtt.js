document.getElementById('mqsave').onclick=function(){
  var ip=document.getElementById('mqip').value.trim();
  var pt=document.getElementById('mqpt').value.trim();
  var u=document.getElementById('mqu').value.trim();
  var p=document.getElementById('mqp').value.trim();
  var t=document.getElementById('mqt').value.trim()||'firelamp';
  var btn=document.getElementById('mqsave'), st=document.getElementById('mqst');
  btn.disabled=true;
  var body='ip='+encodeURIComponent(ip)+'&pt='+encodeURIComponent(pt)+
           '&u='+encodeURIComponent(u)+'&p='+encodeURIComponent(p)+
           '&t='+encodeURIComponent(t);
  
  fetch('/setmqtt',{method:'POST',headers:{'X-Requested-With':'firelamp','Content-Type':'application/x-www-form-urlencoded'},body:body})
  .then(r=>r.json()).then(function(x){
    if(x.ok){st.textContent=ru?'Сохранено ✓':'Saved ✓';st.style.color='#4ade80';}
    else{st.textContent=ru?'Ошибка':'Error';st.style.color='#f87171';}
    setTimeout(function(){st.textContent='';btn.disabled=false;},1500);
  }).catch(function(){
    st.textContent=ru?'Ошибка сети':'Network Error';st.style.color='#f87171';
    setTimeout(function(){st.textContent='';btn.disabled=false;},1500);
  });
};

// Save stays locked until the stored settings have loaded once: saving from an
// empty form would overwrite the broker, user and port with blanks.
document.getElementById('mqsave').disabled=true;
function loadMqtt(){
  if(mqLoaded||mqLoading)return;
  mqLoading=true;
  var st=document.getElementById('mqst');
  // Bounded like every other request: a hung one must not leave mqLoading set,
  // or opening Help could never retry and Save would stay locked until a reload.
  var ac=new AbortController(),to=setTimeout(function(){ac.abort();},8000);
  fetch('/getmqtt',{signal:ac.signal}).then(r=>r.json()).then(function(x){
    clearTimeout(to);
    if(x.ip) document.getElementById('mqip').value=x.ip;
    if(x.pt) document.getElementById('mqpt').value=x.pt;
    if(x.u) document.getElementById('mqu').value=x.u;
    // Password is write-only on the server; show a placeholder when one is saved.
    mqPwSet=!!x.p_set;
    mqLabels();
    if(x.t) document.getElementById('mqt').value=x.t;
    mqLoaded=true;mqLoading=false;
    document.getElementById('mqsave').disabled=false;
    st.textContent='';
  }).catch(function(){
    clearTimeout(to);
    mqLoading=false;
    st.textContent=ru?'Не удалось загрузить настройки — откройте справку ещё раз':'Could not load settings — reopen help to retry';st.style.color='#f87171';
  });
}
// First attempt shortly after boot; the help button retries until one succeeds.
setTimeout(loadMqtt, 500);
