const BANDS = [31, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000];
const LABELS = ['31', '63', '125', '250', '500', '1k', '2k', '4k', '8k', '16k'];

const eqSliders = [];
const eqValues = [];
const reverbSliders = {};
const reverbValues = {};
const canvas = document.getElementById('spectrum');
const ctx = canvas.getContext('2d');
const bypassBtn = document.getElementById('bypass');
const presetSel = document.getElementById('presets');

let prevFFT = [];
let peakHold = [];

function send(obj) {
  fetch('/api', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(obj),
  }).catch(() => {});
}

function buildEQ() {
  const container = document.getElementById('eq-sliders');
  BANDS.forEach((freq, i) => {
    const band = document.createElement('div');
    band.className = 'eq-band';
    const val = document.createElement('span');
    val.className = 'gain-val';
    val.textContent = '0';
    const input = document.createElement('input');
    input.type = 'range';
    input.min = -12;
    input.max = 12;
    input.step = 0.5;
    input.value = 0;
    const label = document.createElement('span');
    label.className = 'freq-label';
    label.textContent = LABELS[i];
    const nudge = (d) => { input.value = Math.max(-12, Math.min(12, parseFloat(input.value) + d)); input.dispatchEvent(new Event('input')); };
    input.addEventListener('input', () => {
      val.textContent = input.value;
      send({ cmd: 'set_eq', band: i, freq, gain: parseFloat(input.value), q: 1.4 });
    });
    const plus = document.createElement('button');
    plus.className = 'nudge'; plus.textContent = '+'; plus.onclick = () => nudge(0.5);
    const minus = document.createElement('button');
    minus.className = 'nudge'; minus.textContent = '−'; minus.onclick = () => nudge(-0.5);
    band.append(plus, val, input, label, minus);
    container.appendChild(band);
    eqSliders[i] = input;
    eqValues[i] = val;
  });
}

function buildReverb() {
  const container = document.getElementById('reverb-sliders');
  ['room', 'damp', 'wet'].forEach(name => {
    const row = document.createElement('div');
    row.className = 'reverb-param';
    const label = document.createElement('label');
    label.textContent = name;
    const input = document.createElement('input');
    input.type = 'range';
    input.min = 0;
    input.max = 1;
    input.step = 0.01;
    input.value = 0;
    const val = document.createElement('span');
    val.className = 'reverb-val';
    val.textContent = '0';
    const nudge = (d) => { input.value = Math.max(0, Math.min(1, parseFloat(input.value) + d)).toFixed(2); input.dispatchEvent(new Event('input')); };
    input.addEventListener('input', () => {
      val.textContent = parseFloat(input.value).toFixed(2);
      send({
        cmd: 'set_reverb',
        room: parseFloat(reverbSliders.room.value),
        damp: parseFloat(reverbSliders.damp.value),
        wet: parseFloat(reverbSliders.wet.value),
      });
    });
    const minus = document.createElement('button');
    minus.className = 'nudge-h'; minus.textContent = '−'; minus.onclick = () => nudge(-0.01);
    const plus = document.createElement('button');
    plus.className = 'nudge-h'; plus.textContent = '+'; plus.onclick = () => nudge(0.01);
    row.append(label, minus, input, plus, val);
    container.appendChild(row);
    reverbSliders[name] = input;
    reverbValues[name] = val;
  });
}

function syncState(state) {
  if (state.eq) {
    state.eq.forEach((band, i) => {
      if (eqSliders[i]) {
        eqSliders[i].value = band.gain;
        eqValues[i].textContent = band.gain;
      }
    });
  }
  if (state.reverb) {
    for (const k of ['room', 'damp', 'wet']) {
      if (state.reverb[k] != null && reverbSliders[k]) {
        reverbSliders[k].value = state.reverb[k];
        reverbValues[k].textContent = parseFloat(state.reverb[k]).toFixed(2);
      }
    }
  }
  if (state.bypass != null) {
    bypassBtn.classList.toggle('active', state.bypass);
  }
}

function populatePresets(list) {
  presetSel.innerHTML = '<option value="">— preset —</option>';
  list.forEach(name => {
    const opt = document.createElement('option');
    opt.value = name;
    opt.textContent = name;
    presetSel.appendChild(opt);
  });
}

function css(v) { return getComputedStyle(document.documentElement).getPropertyValue(v).trim(); }

function drawFFT(data) {
  if (!data || !data.length) return;

  const w = canvas.width;
  const h = canvas.height;
  const n = data.length;
  const accent = css('--accent');
  const peak = css('--peak');
  const bg = css('--panel');
  const grid = css('--border');

  const dbData = [];
  for (let i = 0; i < n; i++) {
    const raw = data[i] > 0.00001 ? 20 * Math.log10(data[i]) + 60 : 0;
    const val = Math.max(0, Math.min(raw, 60));
    const prev = prevFFT[i] || 0;
    dbData[i] = prev * 0.6 + val * 0.4;
  }
  prevFFT = dbData;

  for (let i = 0; i < n; i++) {
    if (!peakHold[i] || dbData[i] > peakHold[i]) peakHold[i] = dbData[i];
    else peakHold[i] *= 0.995;
  }

  ctx.fillStyle = bg;
  ctx.fillRect(0, 0, w, h);

  const barW = w / n;
  const gap = Math.max(1, barW * 0.15);

  for (let i = 0; i < n; i++) {
    const barH = (dbData[i] / 60) * h;
    const x = i * barW;
    ctx.fillStyle = accent;
    ctx.fillRect(x, h - barH, Math.max(barW - gap, 1), barH);

    const peakY = h - (peakHold[i] / 60) * h;
    ctx.fillStyle = peak;
    ctx.fillRect(x, peakY, Math.max(barW - gap, 1), 2);
  }

  ctx.strokeStyle = grid;
  ctx.lineWidth = 0.5;
  for (let db = 10; db <= 50; db += 10) {
    const y = h - (db / 60) * h;
    ctx.beginPath();
    ctx.moveTo(0, y);
    ctx.lineTo(w, y);
    ctx.stroke();
  }
}

function connect() {
  const es = new EventSource('/events');
  es.onmessage = (e) => {
    try {
      const msg = JSON.parse(e.data);
      if (msg.type === 'state') syncState(msg);
      else if (msg.type === 'fft') drawFFT(msg.data);
      else if (msg.presets) populatePresets(msg.presets);
    } catch (err) { /* ignore parse errors */ }
  };
  es.onerror = () => {
    es.close();
    setTimeout(connect, 2000);
  };
}

bypassBtn.addEventListener('click', () => {
  bypassBtn.classList.toggle('active');
  send({ cmd: 'bypass' });
});

presetSel.addEventListener('change', () => {
  if (presetSel.value) send({ cmd: 'load_preset', name: presetSel.value });
});

const themeSel = document.getElementById('theme');
themeSel.value = localStorage.getItem('eq-ane-theme') || '';
document.documentElement.dataset.theme = themeSel.value;
themeSel.addEventListener('change', () => {
  document.documentElement.dataset.theme = themeSel.value;
  localStorage.setItem('eq-ane-theme', themeSel.value);
});

buildEQ();
buildReverb();
connect();
send({ cmd: 'get_state' });
send({ cmd: 'list_presets' });
