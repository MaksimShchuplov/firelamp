const SLIDER_DESC = {
  sb: {
    en: [[0, 0, 'Off'], [1, 25, 'Very dim'], [26, 50, 'Dim'], [51, 75, 'Medium'], [76, 95, 'Bright'], [96, 100, 'Full brightness']],
    ru: [[0, 0, 'Выключено'], [1, 25, 'Очень тускло'], [26, 50, 'Тускло'], [51, 75, 'Средняя'], [76, 95, 'Ярко'], [96, 100, 'Максимум яркости']],
  },
  sc: {
    en: [[0, 25, 'Yellows and whites'], [26, 55, 'Warm balanced'], [56, 80, 'Saturated oranges'], [81, 100, 'Deep reds only']],
    ru: [[0, 25, 'Жёлтые и белые тона'], [26, 55, 'Тёплые сбалансированные'], [56, 80, 'Насыщенные оранжевые'], [81, 100, 'Только глубокий красный']],
  },
  sco: {
    en: [[20, 40, 'Very tall flames'], [41, 70, 'Tall flames'], [71, 105, 'Medium flames'], [106, 135, 'Short sparks'], [136, 150, 'Quick embers']],
    ru: [[20, 40, 'Очень высокое пламя'], [41, 70, 'Высокое пламя'], [71, 105, 'Среднее пламя'], [106, 135, 'Короткие искры'], [136, 150, 'Быстрое тление']],
  },
  ssp: {
    en: [[0, 40, 'Calm smoldering'], [41, 90, 'Steady flame'], [91, 160, 'Active fire'], [161, 220, 'Hot inferno'], [221, 255, 'Raging maximum']],
    ru: [[0, 40, 'Тихое тление'], [41, 90, 'Ровное пламя'], [91, 160, 'Активный огонь'], [161, 220, 'Жаркое пламя'], [221, 255, 'Бушующий максимум']],
  },
  sbl: {
    en: [[0, 20, 'Frozen glow'], [21, 60, 'Slow motion'], [61, 120, 'Soft glow'], [121, 200, 'Natural fire'], [201, 255, 'Sharp flicker']],
    ru: [[0, 20, 'Застывшее свечение'], [21, 60, 'Замедленное движение'], [61, 120, 'Мягкое свечение'], [121, 200, 'Естественный огонь'], [201, 255, 'Резкое мерцание']],
  },
};
const TEXT = {
  lb: ['Brightness', 'Яркость'],
  lc: ['Contrast', 'Контрастность'],
  lco: ['Cooling', 'Охлаждение'],
  lsp: ['Sparking', 'Искры'],
  rst: ['Reset to Default', 'По умолчанию'],
  rwifi: ['Reset WiFi', 'Сменить сеть Wi-Fi'],
  lbl: ['Blend', 'Плавность'],
  lth: ['Theme', 'Тема'],
  lfx: ['Effect', 'Эффект'],
  fx0: ['Flames', 'Пламя'],
  fx1: ['Lava', 'Лава'],
  fx2: ['Aurora', 'Сияние'],
  fx3: ['Fireflies', 'Светлячки'],
  fx4: ['Tongues', 'Языки'],
  lpr: ['Presets', 'Пресеты'],
  prexp: ['⬇ Export', '⬇ Экспорт'],
  primp: ['⬆ Import', '⬆ Импорт'],
  tb0: ['Fire', 'Огонь'],
  tb1: ['Ember', 'Тление'],
  tb2: ['Plasma', 'Плазма'],
  tb3: ['Ice', 'Лёд'],
  lw: ['Power:', 'Потребление:'],
  mt1: ['Brightness (Scale)', 'Яркость (Масштаб)'],
  md1: ['Controls the overall light output. A gamma-2.2 curve makes the slider feel perceptually even across its range. Does not change the flame physics.', 'Управляет общей яркостью лампы. Гамма-коррекция 2.2 обеспечивает равномерное восприятие по всей шкале. Не меняет физику пламени.'],
  mt2: ['Contrast (Palette)', 'Контрастность (Цвет)'],
  md2: ['Does not affect physics. Shifts the colors: low contrast allows more yellow/white, high contrast forces deep reds.', 'Не влияет на физику. Сдвигает цвета: низкая контрастность даёт больше жёлтого/белого, высокая оставляет только глубокий красный.'],
  mt3: ['Cooling (Height)', 'Охлаждение (Высота)'],
  md3: ['Dictates how quickly sparks die out as they travel up. Lower = taller flames. Higher = short embers.', 'Управляет скоростью затухания искр по мере подъёма. Меньше = выше пламя. Больше = короткие искры.'],
  mt4: ['Sparking (Ignition)', 'Искры (Зажигание)'],
  md4: ['Dictates chaos at the base. Higher = a solid roaring inferno. Lower = calm smoldering. On Tongues, Sparking also feeds the ember bed and acts more steeply.', 'Управляет хаосом у основания. Высокое = сплошной ревущий жар. Низкое = спокойное тление. В Языках искры ещё и питают слой углей и действуют круче.'],
  mt5: ['Reset to Default', 'По умолчанию'],
  md5: ['Restores all parameters to factory defaults: brightness 100, contrast 50, cooling 46, sparking 26, blend 50, theme Fire, effect Flames.', 'Восстанавливает все параметры к заводским значениям: яркость 100, контрастность 50, охлаждение 46, искры 26, плавность 50, тема Огонь, эффект Пламя.'],
  mt6: ['Check for Update', 'Проверить обновления'],
  md6: ['Compares current firmware with the latest build on GitHub. If an update is available you can install it — the lamp reboots automatically.', 'Сравнивает текущую прошивку с последней сборкой на GitHub. При наличии обновления предложит установить его — лампа перезагрузится автоматически.'],
  mt7: ['Reset WiFi', 'Сменить сеть Wi-Fi'],
  md7: ['Clears saved Wi-Fi credentials and reboots into setup mode. Connect to "FireLamp-Setup" and open 192.168.4.1 to choose a new network.', 'Удаляет сохранённые данные сети и перезагружает лампу в режим настройки. Подключитесь к "FireLamp-Setup" и откройте 192.168.4.1 чтобы выбрать новую сеть.'],
  mt8: ['Power', 'Потребление'],
  md8: ['Estimated power draw in watts based on the current colour and brightness of each LED. Updates every 5 seconds.', 'Расчётное потребление в ваттах на основе текущего цвета и яркости каждого светодиода. Обновляется каждые 5 секунд.'],
  mt9: ['Blend', 'Плавность'],
  md9: ['Temporal blend per frame. 0 = frozen glow, 255 = sharp flicker. Sweet spot 30–80.', 'Временное сглаживание кадров. 0 = застывшее свечение, 255 = резкое мерцание. Оптимальный диапазон 30–80.'],
  mt10: ['Color Theme', 'Тема цвета'],
  md10: ['Color theme for every effect. Flames and Tongues: Fire (red/orange/white), Ember (deep dark red), Plasma (purple/magenta/white), Ice (blue/cyan/white). Aurora, lava and fireflies have their own palette per theme.', 'Цветовая тема для всех эффектов. Пламя и Языки: Огонь (красный/оранжевый/белый), Тление (тёмно-красный), Плазма (пурпурный/малиновый/белый), Лёд (синий/голубой/белый). У северного сияния, лавы и светлячков своя палитра для каждой темы.'],
  mt14: ['Effect', 'Эффект'],
  md14: ['Flames simulates fire. Tongues is a separate fire: flames rise as distinct tongues from a glowing ember bed, no vertical stripes; softer and redder at the base than Flames; the tongues sway from side to side. Lava: wax blobs slowly rise, merge and sink. Aurora: northern-light curtains drift around the lamp under faint stars. Fireflies: glowing points wander around the lamp and softly flash. The theme sets the colours. Lava, aurora and fireflies use brightness and theme; the flame sliders are hidden.', 'Пламя — симуляция огня. Языки — отдельный огонь: пламя поднимается отдельными языками от светящегося слоя углей, без вертикальных полос; у основания мягче и краснее, чем Пламя; языки покачиваются из стороны в сторону. Лава — капли воска медленно всплывают, сливаются и опускаются. Сияние — занавеси северного сияния плывут вокруг лампы под звёздами. Светлячки — огоньки летают вокруг лампы и мягко вспыхивают. Цвет задаёт тема. В лаве, сиянии и светлячках работают яркость и тема, ползунки пламени скрыты.'],
  mt11: ['Presets', 'Пресеты'],
  md11: ['Up to 8 parameter sets. Tap + to save. Tap a filled slot to load. Long-press to save or delete.', 'До 8 наборов параметров. Нажмите + чтобы сохранить. Нажмите на заполненный слот чтобы загрузить. Удерживайте чтобы сохранить в слот или удалить.'],
  mt13: ['MQTT Server', 'MQTT Сервер'],
  md13: ['Connect to Smart Home broker (e.g. Home Assistant). Lamp publishes to [Base Topic]/state and listens to [Base Topic]/set. Changing the broker address or port drops the saved password: enter it again.', 'Подключение к брокеру умного дома (например, Home Assistant). Лампа публикует статус в топик [Base Topic]/state и слушает [Base Topic]/set. При смене адреса или порта брокера сохранённый пароль удаляется: введите его заново.'],
  mqsave: ['Save MQTT', 'Сохранить MQTT'],
};
const PHRASES = {
  checkUpdate: ['Check for Update', 'Проверить обновления'],
  installUpdate: ['Install Update ↑', 'Установить обновление ↑'],
  refreshPage: ['Refresh page', 'Обновить страницу'],
  updateAvailable: ['● Update available', '● Доступно обновление'],
  lampOffline: ['⚠ Lamp not responding', '⚠ Лампа не отвечает'],
};
// Placeholders alone are not accessible names, so each field also gets an aria-label.
function labelField(id, text) {
  const el = $(id);
  el.placeholder = text;
  el.setAttribute('aria-label', text);
}
function labelMqttFields() {
  labelField('mqip', tr('Broker IP (e.g. 192.168.1.10)', 'IP брокера (например, 192.168.1.10)'));
  labelField('mqpt', tr('Port (1883)', 'Порт (1883)'));
  labelField('mqu', tr('Username (optional)', 'Имя пользователя (необязательно)'));
  // The lamp drops the saved password when the broker address or port changes,
  // so "Saved" would promise something a Save is about to undo.
  const savedHint = mqttBrokerEdited
    ? tr('New broker: re-enter password', 'Новый брокер: введите пароль заново')
    : tr('Saved (enter to replace, - to clear)', 'Сохранён (введите для замены, - для удаления)');
  labelField('mqp', mqttPwSaved
    ? savedHint
    : tr('Password (optional)', 'Пароль (необязательно)'));
  labelField('mqt', tr('Base Topic (e.g. firelamp)', 'Базовый топик (например, firelamp)'));
}
function applyLanguage() {
  document.documentElement.lang = lang;
  $('len').classList.toggle('act', lang === 'en');
  $('lru').classList.toggle('act', lang === 'ru');
  for (const [id, pair] of Object.entries(TEXT)) $(id).textContent = tr(...pair);
  const chk = $('chk');
  if (!chk.disabled) {
    if (chk.dataset.mode === 'install') chk.textContent = tr(...PHRASES.installUpdate);
    else if (chk.dataset.mode === 'reload') chk.textContent = tr(...PHRASES.refreshPage);
    else {
      chk.textContent = tr(...PHRASES.checkUpdate);
      colorButton(chk, '#1e3a8a', '#60a5fa');
    }
  }
  labelMqttFields();
  const help = tr('Help', 'Справка');
  $('ibtn').setAttribute('aria-label', help);
  $('mod').setAttribute('aria-label', help);
  $('mcls').setAttribute('aria-label', tr('Close', 'Закрыть'));
  const info = $('vinfo');
  if (PHRASES.updateAvailable.includes(info.textContent)) info.textContent = tr(...PHRASES.updateAvailable);
  const banner = $('offb');
  if (banner.classList.contains('show')) banner.textContent = tr(...PHRASES.lampOffline);
  describeAllSliders();
}
function setLang(next) {
  lang = next;
  writeStorage('lang', next);
  applyLanguage();
}
$('len').onclick = () => setLang('en');
$('lru').onclick = () => setLang('ru');
applyLanguage();
