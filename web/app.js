const labels = {off: 'Kapalı', manual: 'Manuel', auto: 'Otomatik'};
const zones = document.getElementById('zones');
const message = document.getElementById('message');
const connection = document.getElementById('connection');
let latest = null;
let pending = new Set();
let timers = {};

for (let id = 1; id <= 3; id++) {
  const card = document.createElement('section');
  card.className = 'zone-card';
  card.dataset.channel = String(id);
  card.innerHTML = `<div class="card-head"><span class="lamp-icon" aria-hidden="true">◉</span><div><h2>Bölge ${id}</h2><small>Lamba ${id}</small></div></div>
    <div class="card-body"><div class="status-row"><span class="label">Çalışma durumu</span><span class="state" data-field="state">Kapalı</span></div>
    <div class="segmented" role="group" aria-label="Bölge ${id} çalışma modu">
      <button type="button" data-mode="off">KAPALI</button><button type="button" data-mode="manual">MANUEL</button><button type="button" data-mode="auto">OTOMATİK</button></div>
    <div class="control"><div class="control-head"><span class="label">Manuel RMS komutu</span><strong data-field="manualLabel">0%</strong></div><input aria-label="Bölge ${id} manuel komut" data-setting="manualPercent" type="range" min="0" max="100" value="0"></div>
    <div class="control"><div class="control-head"><span class="label">Hedef bağıl aydınlık</span><strong data-field="targetLabel">50%</strong></div><input aria-label="Bölge ${id} hedef aydınlık" data-setting="targetPercent" type="range" min="0" max="100" value="50"></div>
    <div class="sensor"><div class="sensor-line"><span class="label">Ölçülen bağıl LDR seviyesi</span><strong data-field="ldr">0%</strong></div><div class="sensor-bar"><span data-field="ldrBar"></span></div></div>
    <div class="metrics"><div class="metric"><span>Teorik tetikleme açısı</span><strong data-field="angle">180°</strong></div><div class="metric"><span>Teorik RMS gerilim</span><strong data-field="rms">0,0 V</strong></div></div><p class="physical-limit" data-field="physicalLimit" hidden></p><p class="physical-limit" data-field="measuredStatus" hidden></p></div>`;
  zones.append(card);
}

function field(card, name) { return card.querySelector(`[data-field="${name}"]`); }
function format(value, digits = 1) { return Number(value).toLocaleString('tr-TR', {minimumFractionDigits: digits, maximumFractionDigits: digits}); }
function setConnection(ok) {
  connection.classList.toggle('offline', !ok);
  connection.lastElementChild.textContent = ok ? 'Yerel bağlantı aktif' : 'Bağlantı yok';
}
function render(data) {
  latest = data;
  document.getElementById('system-status').textContent = data.physicalGateEnabled ? 'Fiziksel çıkış izni açık' : 'Fiziksel çıkış kilitli';
  document.getElementById('system-detail').textContent =
    (data.zeroCrossSynchronized ? 'Sıfır geçiş senkron' : 'Sıfır geçiş bekleniyor') +
    (data.actualAcZeroOffsetUs === null ? ' · Gerçek AC sıfır ofseti ölçülmedi' : '');
  for (const channel of data.channels) {
    const card = zones.querySelector(`[data-channel="${channel.id}"]`);
    if (!card) continue;
    const state = field(card, 'state');
    state.textContent = labels[channel.mode];
    state.classList.toggle('on', channel.mode !== 'off');
    card.querySelectorAll('[data-mode]').forEach(button => {
      const active = button.dataset.mode === channel.mode;
      button.classList.toggle('active', active);
      button.setAttribute('aria-pressed', String(active));
    });
    for (const setting of ['manualPercent', 'targetPercent']) {
      const slider = card.querySelector(`[data-setting="${setting}"]`);
      const label = field(card, setting === 'manualPercent' ? 'manualLabel' : 'targetLabel');
      if (document.activeElement !== slider && !pending.has(`${channel.id}:${setting}`)) {
        slider.value = channel[setting];
        label.textContent = `${channel[setting]}%`;
      }
      slider.disabled = channel.mode !== (setting === 'manualPercent' ? 'manual' : 'auto');
    }
    field(card, 'ldr').textContent = `${channel.ldrPercent}%`;
    field(card, 'ldrBar').style.width = `${channel.ldrPercent}%`;
    field(card, 'angle').textContent = `${format(channel.phaseAngleDegrees)}°`;
    field(card, 'rms').textContent = `${format(channel.idealRmsVolts)} V`;
    const limit = field(card, 'physicalLimit');
    limit.hidden = channel.physicalMaxIdealRmsPercent === undefined;
    if (!limit.hidden) {
      limit.textContent = `Teorik fiziksel zamanlama sınırı: en çok ≈${format(channel.physicalMaxIdealRmsPercent)}% ideal RMS komutu. ` +
        (channel.physicalLimited ? `İstek sınırlandı; uygulanabilir gecikme ${channel.physicalAppliedDelayUs} µs.` :
          `Uygulanabilir gecikme ${channel.physicalAppliedDelayUs} µs (izin verildiğinde).`);
    }
    const measured = field(card, 'measuredStatus');
    measured.hidden = channel.ldrAdcRaw === undefined;
    if (!measured.hidden) {
      measured.textContent = `Ölçülen ADC: ${channel.ldrAdcRaw}. ` +
        (channel.ldrCalibrated ? `Bağıl kalibrasyon: karanlık ${channel.ldrAdcDark}, aydınlık ${channel.ldrAdcBright}. ` :
          'LDR uç değerleri kalibre edilmedi. ') +
        (channel.actualRmsVolts === null ? 'Gerçek lamba RMS gerilimi ölçülmedi.' :
          `Ölçülen lamba RMS gerilimi: ${format(channel.actualRmsVolts)} V.`);
    }
  }
}

async function poll() {
  try {
    const response = await fetch('/api/status', {cache: 'no-store'});
    if (!response.ok) throw new Error('Durum alınamadı');
    render(await response.json());
    setConnection(true);
  } catch (_) {
    setConnection(false);
    message.textContent = 'Bağlantı kesildi. Denetleyici son ayarlarla çalışmaya devam eder.';
  }
}

async function send(channel, setting, value) {
  pending.add(`${channel}:${setting}`);
  try {
    const response = await fetch(`/api/channels/${channel}`, {
      method: 'POST', headers: {'Content-Type': 'application/x-www-form-urlencoded'},
      body: new URLSearchParams({[setting]: String(value)})
    });
    if (!response.ok) throw new Error('Komut reddedildi');
    message.textContent = '';
    setConnection(true);
    render(await response.json());
  } catch (_) {
    message.textContent = 'Komut uygulanamadı. Bağlantıyı ve değeri kontrol edin.';
    setConnection(false);
  } finally {
    pending.delete(`${channel}:${setting}`);
  }
}

zones.addEventListener('click', event => {
  const button = event.target.closest('[data-mode]');
  if (button) send(button.closest('[data-channel]').dataset.channel, 'mode', button.dataset.mode);
});
zones.addEventListener('input', event => {
  const slider = event.target.closest('[data-setting]');
  if (!slider) return;
  const card = slider.closest('[data-channel]');
  const label = field(card, slider.dataset.setting === 'manualPercent' ? 'manualLabel' : 'targetLabel');
  label.textContent = `${slider.value}%`;
  const key = `${card.dataset.channel}:${slider.dataset.setting}`;
  clearTimeout(timers[key]);
  timers[key] = setTimeout(() => send(card.dataset.channel, slider.dataset.setting, slider.value), 150);
});
poll();
setInterval(poll, 1000);
