// Placeholders alone are not accessible names, so each field also gets an aria-label.
function mqLabel(id,text){var e=document.getElementById(id);e.placeholder=text;e.setAttribute('aria-label',text);}
function mqLabels(){
 mqLabel('mqip',ru?'IP брокера (например, 192.168.1.10)':'Broker IP (e.g. 192.168.1.10)');
 mqLabel('mqpt',ru?'Порт (1883)':'Port (1883)');
 mqLabel('mqu',ru?'Имя пользователя (необязательно)':'Username (optional)');
 mqLabel('mqp',mqPwSet?(ru?'Сохранён (введите для замены, - для удаления)':'Saved (enter to replace, - to clear)')
                       :(ru?'Пароль (необязательно)':'Password (optional)'));
 mqLabel('mqt',ru?'Базовый топик (например, firelamp)':'Base Topic (e.g. firelamp)');
}
function ul(){
 document.documentElement.lang=ru?'ru':'en';
 document.getElementById('len').classList.toggle('act',!ru);
 document.getElementById('lru').classList.toggle('act',ru);
 document.getElementById('lb').textContent=ru?'Яркость':'Brightness';
 document.getElementById('lc').textContent=ru?'Контрастность':'Contrast';
 document.getElementById('lco').textContent=ru?'Охлаждение':'Cooling';
 document.getElementById('lsp').textContent=ru?'Искры':'Sparking';
 document.getElementById('rst').textContent=ru?'По умолчанию':'Reset to Default';
 var ck=document.getElementById('chk');if(!ck.disabled){if(ck.dataset.mode==='install')ck.textContent=ru?'Установить обновление ↑':'Install Update ↑';else if(ck.dataset.mode==='reload')ck.textContent=ru?'Обновить страницу':'Refresh page';else{ck.textContent=ru?'Проверить обновления':'Check for Update';ck.style.borderColor='#1e3a8a';ck.style.color='#60a5fa';}}
 document.getElementById('rwifi').textContent=ru?'Сменить сеть Wi-Fi':'Reset WiFi';
 document.getElementById('lbl').textContent=ru?'Плавность':'Blend';
 document.getElementById('lth').textContent=ru?'Тема':'Theme';
 document.getElementById('lfx').textContent=ru?'Эффект':'Effect';
 document.getElementById('fx0').textContent=ru?'Пламя':'Flames';
 document.getElementById('fx1').textContent=ru?'Лава':'Lava';
 document.getElementById('fx2').textContent=ru?'Сияние':'Aurora';
 document.getElementById('fx3').textContent=ru?'Светлячки':'Fireflies';
 document.getElementById('lpr').textContent=ru?'Пресеты':'Presets';
 document.getElementById('prexp').textContent=ru?'⬇ Экспорт':'⬇ Export';
 document.getElementById('primp').textContent=ru?'⬆ Импорт':'⬆ Import';
 document.getElementById('tb0').textContent=ru?'Огонь':'Fire';
 document.getElementById('tb1').textContent=ru?'Тление':'Ember';
 document.getElementById('tb2').textContent=ru?'Плазма':'Plasma';
 document.getElementById('tb3').textContent=ru?'Лёд':'Ice';
 document.getElementById('lw').textContent=ru?'Потребление:':'Power:';
 document.getElementById('mt1').textContent=ru?'Яркость (Масштаб)':'Brightness (Scale)';
 document.getElementById('md1').textContent=ru?'Управляет общей яркостью лампы. Гамма-коррекция 2.2 обеспечивает равномерное восприятие по всей шкале. Не меняет физику пламени.':'Controls the overall light output. A gamma-2.2 curve makes the slider feel perceptually even across its range. Does not change the flame physics.';
 document.getElementById('mt2').textContent=ru?'Контрастность (Цвет)':'Contrast (Palette)';
 document.getElementById('md2').textContent=ru?'Не влияет на физику. Сдвигает цвета: низкая контрастность даёт больше жёлтого/белого, высокая оставляет только глубокий красный.':'Does not affect physics. Shifts the colors: low contrast allows more yellow/white, high contrast forces deep reds.';
 document.getElementById('mt3').textContent=ru?'Охлаждение (Высота)':'Cooling (Height)';
 document.getElementById('md3').textContent=ru?'Управляет скоростью затухания искр по мере подъёма. Меньше = выше пламя. Больше = короткие искры.':'Dictates how quickly sparks die out as they travel up. Lower = taller flames. Higher = short embers.';
 document.getElementById('mt4').textContent=ru?'Искры (Зажигание)':'Sparking (Ignition)';
 document.getElementById('md4').textContent=ru?'Управляет хаосом у основания. Высокое = сплошной ревущий жар. Низкое = спокойное тление.':'Dictates chaos at the base. Higher = a solid roaring inferno. Lower = calm smoldering.';
 document.getElementById('mt5').textContent=ru?'По умолчанию':'Reset to Default';
 document.getElementById('md5').textContent=ru?'Восстанавливает все параметры к заводским значениям: яркость 100, контрастность 50, охлаждение 46, искры 26, плавность 50, тема Огонь, эффект Пламя.':'Restores all parameters to factory defaults: brightness 100, contrast 50, cooling 46, sparking 26, blend 50, theme Fire, effect Flames.';
 document.getElementById('mt6').textContent=ru?'Проверить обновления':'Check for Update';
 document.getElementById('md6').textContent=ru?'Сравнивает текущую прошивку с последней сборкой на GitHub. При наличии обновления предложит установить его — лампа перезагрузится автоматически.':'Compares current firmware with the latest build on GitHub. If an update is available you can install it — the lamp reboots automatically.';
 document.getElementById('mt7').textContent=ru?'Сменить сеть Wi-Fi':'Reset WiFi';
 document.getElementById('md7').textContent=ru?'Удаляет сохранённые данные сети и перезагружает лампу в режим настройки. Подключитесь к "FireLamp-Setup" и откройте 192.168.4.1 чтобы выбрать новую сеть.':'Clears saved Wi-Fi credentials and reboots into setup mode. Connect to "FireLamp-Setup" and open 192.168.4.1 to choose a new network.';
 document.getElementById('mt8').textContent=ru?'Потребление':'Power';
 document.getElementById('md8').textContent=ru?'Расчётное потребление в ваттах на основе текущего цвета и яркости каждого светодиода. Обновляется каждые 5 секунд.':'Estimated power draw in watts based on the current colour and brightness of each LED. Updates every 5 seconds.';
 document.getElementById('mt9').textContent=ru?'Плавность':'Blend';
 document.getElementById('md9').textContent=ru?'Временное сглаживание кадров. 0 = застывшее свечение, 255 = резкое мерцание. Оптимальный диапазон 30–80.':'Temporal blend per frame. 0 = frozen glow, 255 = sharp flicker. Sweet spot 30–80.';
 document.getElementById('mt10').textContent=ru?'Тема цвета':'Color Theme';
 document.getElementById('md10').textContent=ru?'Цветовая палитра пламени: Огонь (красно-оранжевый), Тление (тёмно-красный), Плазма (пурпурный), Лёд (синий).':'Color palette: Fire (red/orange/white), Ember (deep dark red), Plasma (purple/magenta/white), Ice (blue/cyan/white).';
 document.getElementById('mt14').textContent=ru?'Эффект':'Effect';
 document.getElementById('md14').textContent=ru?'Пламя — симуляция огня. Лава-лампа — капли воска медленно всплывают, сливаются и опускаются. Сияние — занавеси северного сияния плывут вокруг лампы под звёздами. Светлячки — огоньки летают вокруг лампы и мягко вспыхивают. Цвет задаёт тема. В этих эффектах работают яркость и тема, ползунки пламени скрыты.':'Flames simulates fire. Lava lamp: wax blobs slowly rise, merge and sink. Aurora: northern-light curtains drift around the lamp under faint stars. Fireflies: glowing points wander around the lamp and softly flash. The theme sets the colours. These effects use brightness and theme; the flame sliders are hidden.';
 document.getElementById('mt11').textContent=ru?'Пресеты':'Presets';
 document.getElementById('md11').textContent=ru?'До 8 наборов параметров. Нажмите + чтобы сохранить. Нажмите на заполненный слот чтобы загрузить. Удерживайте чтобы сохранить в слот или удалить.':'Up to 8 parameter sets. Tap + to save. Tap a filled slot to load. Long-press to save or delete.';
 document.getElementById('mt13').textContent=ru?'MQTT Сервер':'MQTT Server';
 document.getElementById('md13').textContent=ru?'Подключение к брокеру умного дома (например, Home Assistant). Лампа публикует статус в топик [Base Topic]/state и слушает [Base Topic]/set':'Connect to Smart Home broker (e.g. Home Assistant). Lamp publishes to [Base Topic]/state and listens to [Base Topic]/set';
 document.getElementById('mqsave').textContent=ru?'Сохранить MQTT':'Save MQTT';
 mqLabels();
 var hp=ru?'Справка':'Help';
 document.getElementById('ibtn').setAttribute('aria-label',hp);
 document.getElementById('mod').setAttribute('aria-label',hp);
 document.getElementById('mcls').setAttribute('aria-label',ru?'Закрыть':'Close');
 var vi=document.getElementById('vinfo');if(vi.textContent==='● Доступно обновление'||vi.textContent==='● Update available'){vi.textContent=ru?'● Доступно обновление':'● Update available';}
 var ob=document.getElementById('offb');if(ob.classList.contains('show'))ob.textContent=ru?'⚠ Лампа не отвечает':'⚠ Lamp not responding';
 dynAll();
}
ul();
document.addEventListener('keydown',function(e){if(e.key==='Escape'&&document.getElementById('mod').classList.contains('show')){document.getElementById('mcls').click();}});
document.getElementById('ibtn').onclick=function(){
  document.getElementById('mod').classList.add('show');
  document.getElementById('mcls').focus();
  if(!mqLoaded)loadMqtt();
};
document.getElementById('mcls').onclick=function(){document.getElementById('mod').classList.remove('show')};
document.getElementById('len').onclick=function(){ru=false;lsSet('lang','en');ul();};
document.getElementById('lru').onclick=function(){ru=true;lsSet('lang','ru');ul();};
