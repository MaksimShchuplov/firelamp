function ps(lo,hi,ve,se,n){n=Math.max(lo,Math.min(hi,n|0));ve.textContent=n;se.value=n;dynDesc(se.id,n);return n;}
function pb(n){n=ps(0,100,vb,sb,n);R.style.setProperty('--b',n);document.body.classList.toggle('off',n===0);}
function pc(n){ps(0,100,vc,sc,n);}
function pco(n){ps(20,150,vco,sco,n);}
function psp(n){ps(0,255,vsp,ssp,n);}
function pbl(n){ps(0,255,vbl,sbl,n);}
function pfx(n){n=(n===1||n===2||n===3)?n:0;for(var i=0;i<4;i++){var fb=document.getElementById('fx'+i);fb.classList.toggle('act',i===n);fb.setAttribute('aria-pressed',i===n);}document.body.classList.toggle('nofire',n!==0);}
// per theme: ambient[r,g,b, r2,g2,b2], track[tc1..tc5], thumb[th2,th3,th4]
var kAmb=[
  [255,120,20, 180,40,8,  '#2a0d04','#7a1f06','#d6510c','#ff8a1f','#ffe7b8', '#ffae45','#ff5e10','#7a1f00'],
  [180,30,10,  80,10,3,   '#1a0402','#4a0d04','#8a2010','#c04030','#e8a090', '#e08060','#c03020','#5a1008'],
  [160,20,240, 80,8,140,  '#180220','#4a0870','#8a20c0','#c040e0','#e8b0ff', '#d080ff','#9020d0','#3a0860'],
  [20,100,230, 8,50,170,  '#020810','#083060','#1060b0','#20a0e0','#b0e0ff', '#80c8ff','#1080d0','#043060']
];
function pth(n){
  for(var i=0;i<4;i++){var tb=document.getElementById('tb'+i);tb.classList.toggle('act',i===n);tb.setAttribute('aria-pressed',i===n);}
  var t=kAmb[n]||kAmb[0],s=R.style;
  s.setProperty('--ar',t[0]);s.setProperty('--ag',t[1]);s.setProperty('--ab',t[2]);
  s.setProperty('--ar2',t[3]);s.setProperty('--ag2',t[4]);s.setProperty('--ab2',t[5]);
  s.setProperty('--tc1',t[6]);s.setProperty('--tc2',t[7]);s.setProperty('--tc3',t[8]);
  s.setProperty('--tc4',t[9]);s.setProperty('--tc5',t[10]);
  s.setProperty('--th2',t[11]);s.setProperty('--th3',t[12]);s.setProperty('--th4',t[13]);
}
// fromPoll: the periodic /state poll must not rewrite a slider the user may be
// holding. Direct responses (/loadpreset, /reset, /settheme, /setfx) are the answer
// to the user's own action and always apply, even if a slider still has focus.
function applyState(x,fromPoll){
  pullFails=0;hideOffline();
  var ae=fromPoll?document.activeElement:null;
  if(x.b!==undefined&&ae!==sb)pb(x.b);
  if(x.c!==undefined&&ae!==sc)pc(x.c);
  if(x.co!==undefined&&ae!==sco)pco(x.co);
  if(x.sp!==undefined&&ae!==ssp)psp(x.sp);
  if(x.bl!==undefined&&ae!==sbl)pbl(x.bl);
  if(x.th!==undefined)pth(x.th);
  if(x.fx!==undefined)pfx(x.fx);
  if(x.w!=null)document.getElementById('vw').textContent=x.w.toFixed(1);
  if(x.upd&&!document.getElementById('chk').disabled){var vi=document.getElementById('vinfo');if(!vi.textContent){vi.style.color='#fbbf24';vi.textContent=ru?'● Доступно обновление':'● Update available';}}
}
// The one pause/resume path for polling. OTA blocks the lamp for tens of
// seconds; a poll in that window would fail 3x and raise a
// false offline banner. pullSeq++ in pausePoll() also discards any poll
// already in flight. pollTid is assigned ONLY here, so the interval exists
// exactly while polling is not paused — its callback needs no pause check.
// visibilitychange is not an interval and does need one (see below).
function pausePoll(){pollPaused=true;pullSeq++;clearInterval(pollTid);}
function resumePoll(){clearInterval(pollTid);pollPaused=false;pollTid=setInterval(function(){if(!document.hidden)pull();},5000);}
// Timeout MUST stay below the 5000 ms poll interval: a rejection that settles
// after the next tick is swallowed by the seq<pullSeq guard, and pullFails
// would never reach 3. Without it a stalled TCP connection (lamp unplugged
// while the AP still holds the station entry) leaves fetch hanging for the
// kernel retransmit window and the offline banner never appears.
// A response is discarded if a slider moved while the request was in flight
// (lastIn changed) or within the last second (a poll sent inside the 120 ms
// debounce): applying it would rewrite the value under the user's finger, and
// activeElement is no guard — WebKit does not focus range inputs. Gated here,
// not in applyState: /loadpreset, /reset and /settheme apply their
// own responses and must never be suppressed. A discarded response still
// counts as the lamp answering, so the offline banner logic runs first.
function pull(){var seq=++pullSeq,li=lastIn,ac=new AbortController(),to=setTimeout(function(){ac.abort();},4000);
 fetch('/state',{signal:ac.signal}).then(r=>r.json()).then(x=>{clearTimeout(to);pullFails=0;hideOffline();if(seq<pullSeq||lastIn!==li||Date.now()-lastIn<1000)return;applyState(x,true);})
 .catch(()=>{clearTimeout(to);if(seq<pullSeq)return;pullFails++;if(pullFails>=3)showOffline();});}
document.addEventListener('visibilitychange',function(){if(!document.hidden&&!pollPaused)pull();});
