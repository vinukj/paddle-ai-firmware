const state = {
  roster: [],
  groups: [],
  feedback: [],
  selectedPlayerId: null,
  playerDashboard: null,
};

function esc(s) {
  return String(s ?? '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
}
function fmtNum(v, digits=1) {
  if (v === null || v === undefined || Number.isNaN(Number(v))) return '—';
  const n = Number(v);
  return digits === 0 ? String(Math.round(n)) : n.toFixed(digits);
}
function fmtPct01(v) {
  if (v === null || v === undefined) return '—';
  return (Number(v) * 100).toFixed(1) + '%';
}
function fmtDate(s) {
  if (!s) return '—';
  try { return new Date(s).toLocaleString(); } catch { return s; }
}
function shortId(s) {
  if (!s) return '—';
  return s.length > 14 ? s.slice(0, 8) + '…' + s.slice(-4) : s;
}
function toast(msg) {
  const el = document.getElementById('toast');
  el.textContent = msg;
  el.classList.remove('hidden');
  setTimeout(() => el.classList.add('hidden'), 2600);
}
async function api(path, opts={}) {
  const res = await fetch(path, { headers: {'Content-Type': 'application/json'}, ...opts });
  const data = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(data.error || `Request failed (${res.status})`);
  return data;
}

function setTab(tab) {
  document.querySelectorAll('.nav-btn').forEach(b => b.classList.toggle('active', b.dataset.tab === tab));
  document.querySelectorAll('.tab').forEach(t => t.classList.toggle('active', t.id === `tab-${tab}`));
  const titles = {overview:'Overview', groups:'Roster & Groups', player:'Player Detail', feedback:'Feedback'};
  document.getElementById('pageTitle').textContent = titles[tab] || tab;
}

function availabilityHtml() {
  const items = [
    ['Real imported session metrics', true, 'Session count, event counts, CRC/quality, duration (when mono timestamps present).'],
    ['HR / UWB telemetry', false, 'Not present in real exports. Shown as unavailable.'],
    ['ML stroke classification / timing model', false, 'Not present in real exports. No model labels fabricated.'],
    ['Injury risk panel', 'partial', 'Computed from real session volume/quality signals only; missing inputs marked unavailable.'],
    ['Nutrition panel', 'partial', 'Computed only when real body weight + real session duration exist; HR/sweat unavailable.'],
    ['Coach roster/groups/feedback/notes', true, 'Real user-entered records stored in local SQLite.'],
  ];
  return items.map(([name, ok, note]) => {
    const pill = ok === true ? '<span class="pill good">Real</span>' : ok === 'partial' ? '<span class="pill warn">Partial</span>' : '<span class="pill neutral">Unavailable</span>';
    return `<div class="avail-item"><div><div><strong>${esc(name)}</strong></div><div class="muted small">${esc(note)}</div></div><div>${pill}</div></div>`;
  }).join('');
}

function renderOverview() {
  const roster = state.roster;
  const totalPlayers = roster.length;
  const totalSessions = roster.reduce((a,p)=>a + (p.session_count||0), 0);
  const withSessions = roster.filter(p => (p.session_count||0) > 0).length;
  const activeFeedback = state.feedback.filter(f => f.status === 'active').length;
  const cards = [
    {label:'Players (real roster)', value: totalPlayers, meta: `${withSessions} with imported sessions`},
    {label:'Imported sessions', value: totalSessions, meta: 'From real mobile export JSON'},
    {label:'Groups', value: state.groups.length, meta: 'Coach-defined groups'},
    {label:'Active feedback', value: activeFeedback, meta: `${state.feedback.length} total feedback items`},
  ];
  document.getElementById('overviewCards').innerHTML = cards.map(c => `
    <div class="card"><div class="card-label">${esc(c.label)}</div><div class="card-value">${esc(c.value)}</div><div class="card-meta">${esc(c.meta)}</div></div>
  `).join('');

  document.getElementById('availabilityPanel').innerHTML = availabilityHtml();

  if (!roster.length) {
    document.getElementById('overviewRoster').innerHTML = '<div class="empty">No players yet. Add a real player in Roster & Groups, then import a real session export.</div>';
    return;
  }
  document.getElementById('overviewRoster').innerHTML = `
    <table><thead><tr><th>Player</th><th>Sport</th><th>Sessions</th><th>Latest session</th><th>CRC coverage</th><th>Usable events</th></tr></thead>
    <tbody>
      ${roster.map(p => {
        const s = p.latest_session;
        return `<tr>
          <td><strong>${esc(p.display_name)}</strong><div class="muted small">${esc(p.id)}</div></td>
          <td>${esc(p.primary_sport || '—')}</td>
          <td>${p.session_count || 0}</td>
          <td>${s ? `<div>${esc(shortId(s.id))}</div><div class="muted small">${esc(fmtDate(s.started_at || s.imported_at))}</div>` : '<span class="muted">No session imported</span>'}</td>
          <td>${s ? fmtPct01(s.crc_ok_coverage) : '—'}</td>
          <td>${s ? (s.usable_event_count ?? '—') : '—'}</td>
        </tr>`;
      }).join('')}
    </tbody></table>`;
}

function renderRoster() {
  const roster = state.roster;
  if (!roster.length) {
    document.getElementById('rosterTable').innerHTML = '<div class="empty">No players yet.</div>';
    return;
  }
  document.getElementById('rosterTable').innerHTML = `<table>
    <thead><tr><th>Name</th><th>Sport</th><th>Hand</th><th>Weight (kg)</th><th>Groups</th><th>Sessions</th><th>Actions</th></tr></thead>
    <tbody>${roster.map(p => `
      <tr>
        <td><strong>${esc(p.display_name)}</strong><div class="muted small">${esc(p.id)}</div></td>
        <td>${esc(p.primary_sport || '—')}</td>
        <td>${esc(p.dominant_hand || '—')}</td>
        <td>${p.body_weight_kg ?? '—'}</td>
        <td>${(p.groups||[]).map(g=>esc(g.name)).join(', ') || '<span class="muted">—</span>'}</td>
        <td>${p.session_count || 0}</td>
        <td><button class="btn" data-action="open-player" data-id="${esc(p.id)}">Open</button></td>
      </tr>`).join('')}
    </tbody></table>`;
  document.querySelectorAll('[data-action="open-player"]').forEach(btn => btn.addEventListener('click', () => {
    state.selectedPlayerId = btn.dataset.id;
    document.getElementById('playerSelect').value = state.selectedPlayerId;
    setTab('player');
    loadPlayerDashboard();
  }));
}

function renderGroups() {
  const el = document.getElementById('groupsList');
  if (!state.groups.length) {
    el.innerHTML = '<div class="empty">No groups yet. Create one above.</div>';
    return;
  }
  el.innerHTML = state.groups.map(g => `
    <div class="group-card">
      <h4>${esc(g.name)}</h4>
      <div class="group-meta">${esc(g.sport || 'mixed')} · ${esc(g.schedule || 'No schedule')} · ${g.member_count || 0} members</div>
      <div class="muted small" style="margin-bottom:8px;">${esc(g.focus || 'No focus set')}</div>
      <div class="member-list">${(g.members||[]).length ? g.members.map(m => `
        <span class="member-chip">${esc(m.display_name)} <button title="Remove" data-remove-member data-gid="${esc(g.id)}" data-pid="${esc(m.id)}">×</button></span>
      `).join('') : '<span class="muted small">No members</span>'}</div>
      <div class="assign-row">
        <select id="assign-${esc(g.id)}"><option value="">Select player…</option>${state.roster.map(p=>`<option value="${esc(p.id)}">${esc(p.display_name)}</option>`).join('')}</select>
        <button class="btn" data-assign data-gid="${esc(g.id)}">Add member</button>
      </div>
    </div>
  `).join('');

  el.querySelectorAll('[data-assign]').forEach(btn => btn.addEventListener('click', async () => {
    const gid = btn.dataset.gid;
    const sel = document.getElementById(`assign-${gid}`);
    const player_id = sel.value;
    if (!player_id) return;
    try {
      await api(`/api/groups/${encodeURIComponent(gid)}/members`, {method:'POST', body: JSON.stringify({player_id})});
      toast('Member added');
      await loadAll();
    } catch (e) { toast(e.message); }
  }));
  el.querySelectorAll('[data-remove-member]').forEach(btn => btn.addEventListener('click', async () => {
    try {
      await api(`/api/groups/${encodeURIComponent(btn.dataset.gid)}/members/${encodeURIComponent(btn.dataset.pid)}`, {method:'DELETE'});
      toast('Member removed');
      await loadAll();
    } catch (e) { toast(e.message); }
  }));
}

function fillPlayerSelects() {
  const opts = '<option value="">Select player…</option>' + state.roster.map(p => `<option value="${esc(p.id)}">${esc(p.display_name)} (${esc(p.id)})</option>`).join('');
  ['playerSelect','importPlayerSelect','feedbackPlayer'].forEach(id => {
    const el = document.getElementById(id);
    if (!el) return;
    const prev = el.value;
    el.innerHTML = opts;
    if (prev && state.roster.some(p=>p.id===prev)) el.value = prev;
  });
  const gopts = '<option value="">Select group…</option>' + state.groups.map(g => `<option value="${esc(g.id)}">${esc(g.name)}</option>`).join('');
  const fg = document.getElementById('feedbackGroup');
  if (fg) fg.innerHTML = gopts;
}

function renderPlayerDashboard() {
  const d = state.playerDashboard;
  const empty = document.getElementById('playerEmpty');
  const detail = document.getElementById('playerDetail');
  if (!d) { empty.classList.remove('hidden'); detail.classList.add('hidden'); return; }
  empty.classList.add('hidden'); detail.classList.remove('hidden');

  const p = d.player;
  const s = d.summary;
  const latest = s.latest_session;
  const cards = [
    {label:'Player', value: p.display_name, meta: `${p.primary_sport || 'sport unknown'} · ${p.id}`},
    {label:'Imported sessions', value: s.session_count, meta: latest ? `Latest: ${fmtDate(latest.started_at || latest.imported_at)}` : 'No sessions imported'},
    {label:'Avg usable events', value: s.avg_usable_event_count ?? '—', meta: 'Real metric from exports'},
    {label:'Avg CRC coverage', value: s.avg_crc_ok_coverage == null ? '—' : fmtPct01(s.avg_crc_ok_coverage), meta: 'Real metric from exports'},
  ];
  document.getElementById('playerCards').innerHTML = cards.map(c => `
    <div class="card"><div class="card-label">${esc(c.label)}</div><div class="card-value" style="font-size:${typeof c.value==='string' && c.value.length>16?'20px':'28px'}">${esc(c.value)}</div><div class="card-meta">${esc(c.meta)}</div></div>
  `).join('');

  renderTrendChart(s.trends || []);
  renderSessionsTable(d.sessions || []);
  renderInjury(d.injury_risk);
  renderNutrition(d.nutrition);
  renderNotes(d.notes || []);
}

function renderTrendChart(points) {
  const el = document.getElementById('trendChart');
  if (!points.length) { el.innerHTML = '<div class="empty">No session trend yet. Import real session exports.</div>'; document.getElementById('trendLegend').innerHTML=''; return; }
  // Build simple SVG line chart for usable_event_count and crc_ok_coverage (scaled) and quality flagged
  const w = 640, h = 220, pad = {l:40,r:10,t:10,b:28};
  const xs = points.map((_,i)=>i);
  const series = [
    {key:'usable_event_count', label:'Usable events', color:'#1f7a5c', scale:1},
    {key:'quality_flagged_event_count', label:'Quality-flagged events', color:'#d97706', scale:1},
  ];
  // crc coverage as percent in separate scale 0-100 mapped to right? Simpler: include as 0-100 and scale to max of counts.
  const maxCount = Math.max(1, ...points.flatMap(p => [p.usable_event_count||0, p.quality_flagged_event_count||0, p.candidate_event_count||0]));
  const allVals = series.flatMap(s => points.map(p => (p[s.key] == null ? null : Number(p[s.key]))).filter(v=>v!=null));
  const yMax = Math.max(1, maxCount);
  const x = i => pad.l + (xs.length === 1 ? (w-pad.l-pad.r)/2 : (i/(xs.length-1))*(w-pad.l-pad.r));
  const y = v => pad.t + (1 - (v/yMax)) * (h-pad.t-pad.b);
  const line = (vals) => vals.map((v,i)=> v==null ? null : `${i===0?'M':'L'} ${x(i).toFixed(1)} ${y(v).toFixed(1)}`).filter(Boolean).join(' ');
  const yTicks = [0, Math.round(yMax/2), yMax];
  const grid = yTicks.map(tv => `<line x1="${pad.l}" y1="${y(tv)}" x2="${w-pad.r}" y2="${y(tv)}" stroke="#edf0f3" /> <text x="${pad.l-6}" y="${y(tv)+4}" text-anchor="end" font-size="10" fill="#667085">${tv}</text>`).join('');
  const paths = series.map(s => {
    const vals = points.map(p => p[s.key] == null ? null : Number(p[s.key]));
    const dpath = line(vals);
    const dots = vals.map((v,i)=> v==null?'' : `<circle cx="${x(i).toFixed(1)}" cy="${y(v).toFixed(1)}" r="3" fill="${s.color}"/>`).join('');
    return dpath ? `<path d="${dpath}" fill="none" stroke="${s.color}" stroke-width="2"/>${dots}` : '';
  }).join('');
  // crc coverage line scaled to yMax
  const crcVals = points.map(p => p.crc_ok_coverage == null ? null : Number(p.crc_ok_coverage) * yMax);
  const crcPath = line(crcVals);
  const crcDots = crcVals.map((v,i)=> v==null?'' : `<circle cx="${x(i).toFixed(1)}" cy="${y(v).toFixed(1)}" r="3" fill="#2563eb"/>`).join('');
  const xLabels = points.map((p,i)=>`<text x="${x(i).toFixed(1)}" y="${h-6}" text-anchor="middle" font-size="10" fill="#667085">${i+1}</text>`).join('');
  el.innerHTML = `<svg viewBox="0 0 ${w} ${h}" width="100%" height="220" role="img" aria-label="Session trends">
    ${grid}
    ${paths}
    ${crcPath ? `<path d="${crcPath}" fill="none" stroke="#2563eb" stroke-width="2" stroke-dasharray="4 3"/>${crcDots}` : ''}
    ${xLabels}
  </svg>`;
  document.getElementById('trendLegend').innerHTML = `
    <span class="l1">Usable events</span>
    <span class="l3">Quality-flagged events</span>
    <span class="l2">CRC coverage (scaled)</span>
    <span class="muted">Session order (oldest → newest)</span>`;
}

function renderSessionsTable(sessions) {
  const el = document.getElementById('sessionTable');
  if (!sessions.length) { el.innerHTML = '<div class="empty">No sessions imported for this player.</div>'; return; }
  el.innerHTML = `<table>
    <thead><tr><th>Session</th><th>Started / Imported</th><th>Duration</th><th>Events</th><th>Usable</th><th>CRC</th><th>Quality flags</th><th>Status</th></tr></thead>
    <tbody>${sessions.map(s => `
      <tr>
        <td><div>${esc(shortId(s.id))}</div><div class="muted small">${esc(s.sport || '—')} · ${esc(s.source || '')}</div></td>
        <td><div>${esc(fmtDate(s.started_at))}</div><div class="muted small">imported ${esc(fmtDate(s.imported_at))}</div></td>
        <td>${s.duration_minutes == null ? '—' : fmtNum(s.duration_minutes,2) + ' min'}</td>
        <td>${s.candidate_event_count ?? s.event_count ?? '—'}</td>
        <td>${s.usable_event_count ?? '—'}</td>
        <td>${fmtPct01(s.crc_ok_coverage)}</td>
        <td>${s.quality_flagged_event_count ?? '—'}</td>
        <td><span class="pill ${(s.session_integrity_status||'').includes('ok') || (s.session_integrity_status||'').includes('verified') ? 'good':'neutral'}">${esc(s.session_integrity_status || s.sync_state || '—')}</span></td>
      </tr>`).join('')}</tbody></table>`;
}

function renderInjury(r) {
  const el = document.getElementById('injuryPanel');
  if (!r) { el.innerHTML = '<div class="empty">No injury snapshot.</div>'; return; }
  const level = r.risk_level;
  const pill = level === 'elevated' ? '<span class="pill bad">Elevated</span>' : level === 'monitor' ? '<span class="pill warn">Monitor</span>' : level === 'optimal' ? '<span class="pill good">Optimal</span>' : '<span class="pill neutral">Unavailable</span>';
  const inputs = r.input_summary_json ? JSON.parse(r.input_summary_json) : {};
  el.innerHTML = `
    <div style="margin-bottom:10px;">${pill} <span class="muted small">formula ${esc(r.formula_version)} · ${esc(fmtDate(r.computed_at))}</span></div>
    <div class="kv">
      <div class="k">Status</div><div>${esc(r.status)}${r.unavailable_reason ? ` — ${esc(r.unavailable_reason)}` : ''}</div>
      <div class="k">ACWR (load ratio)</div><div>${r.acwr_ratio ?? '—'} <span class="muted small">(real usable-event volume)</span></div>
      <div class="k">Primary driver</div><div>${esc(r.primary_driver || '—')}</div>
      <div class="k">Recommended action</div><div>${esc(r.recommended_action || '—')}</div>
      <div class="k">Recovery hours</div><div>${r.recovery_hours ?? '—'}</div>
      <div class="k">Overhead share %</div><div>${r.overhead_share_pct ?? 'Unavailable'} <span class="muted small">(needs ML)</span></div>
      <div class="k">High intensity %</div><div>${r.high_intensity_pct ?? 'Unavailable'} <span class="muted small">(needs intensity model)</span></div>
      <div class="k">Late-match fade %</div><div>${r.late_match_fade_pct ?? 'Unavailable'} <span class="muted small">(needs timeline)</span></div>
      <div class="k">Timing drift (ms)</div><div>${r.timing_drift_ms ?? 'Unavailable'} <span class="muted small">(needs timing model)</span></div>
      <div class="k">Unavailable inputs</div><div class="muted small">${esc((inputs.unavailable_inputs||[]).join(', ') || '—')}</div>
    </div>`;
}

function renderNutrition(n) {
  const el = document.getElementById('nutritionPanel');
  if (!n) { el.innerHTML = '<div class="empty">No nutrition snapshot.</div>'; return; }
  const pill = n.status === 'computed' ? '<span class="pill warn">Computed (limited)</span>' : '<span class="pill neutral">Unavailable</span>';
  const inputs = n.input_summary_json ? JSON.parse(n.input_summary_json) : {};
  el.innerHTML = `
    <div style="margin-bottom:10px;">${pill} <span class="muted small">formula ${esc(n.formula_version)} · ${esc(fmtDate(n.computed_at))}</span></div>
    ${n.status !== 'computed' ? `<div class="empty" style="margin-bottom:10px;">${esc(n.unavailable_reason || 'Unavailable')}</div>` : ''}
    <div class="kv">
      <div class="k">Pre-match carbs</div><div>${n.pre_match_carbs_g != null ? n.pre_match_carbs_g + ' g' : '—'}</div>
      <div class="k">Intra hydration</div><div>${n.intra_hydration_ml_per_hr != null ? n.intra_hydration_ml_per_hr + ' ml/hr' : '—'} <span class="muted small">(default, no HR/sweat)</span></div>
      <div class="k">Intra sodium</div><div>${n.intra_sodium_mg_per_hr != null ? n.intra_sodium_mg_per_hr + ' mg/hr' : '—'} <span class="muted small">(default)</span></div>
      <div class="k">Post-match protein</div><div>${n.post_match_protein_g != null ? n.post_match_protein_g + ' g' : '—'}</div>
      <div class="k">Post-match carbs</div><div>${n.post_match_carbs_g != null ? n.post_match_carbs_g + ' g' : '—'}</div>
      <div class="k">Estimated match energy</div><div>${n.estimated_match_kcal != null ? n.estimated_match_kcal + ' kcal' : '—'} <span class="muted small">(MET estimate, no HR)</span></div>
      <div class="k">Sweat loss tier</div><div>${esc(n.sweat_loss_tier || 'Unavailable')} <span class="muted small">(no telemetry)</span></div>
      <div class="k">Unavailable inputs</div><div class="muted small">${esc((inputs.unavailable_inputs||[]).join(', ') || '—')}</div>
    </div>
    ${inputs.assumptions ? `<div class="muted small" style="margin-top:10px;"><strong>Assumptions/provenance:</strong> ${esc(inputs.assumptions.join(' | '))}</div>` : ''}`;
}

function renderNotes(notes) {
  const el = document.getElementById('notesList');
  if (!notes.length) { el.innerHTML = '<div class="empty" style="margin-top:10px;">No notes yet.</div>'; return; }
  el.innerHTML = notes.map(n => `
    <div class="note"><div class="note-meta">${esc(fmtDate(n.created_at))} · ${esc(n.id)}</div><div>${esc(n.note)}</div></div>
  `).join('');
}

function renderFeedback() {
  const el = document.getElementById('feedbackList');
  if (!state.feedback.length) { el.innerHTML = '<div class="empty">No feedback yet.</div>'; return; }
  const playerById = Object.fromEntries(state.roster.map(p=>[p.id,p]));
  const groupById = Object.fromEntries(state.groups.map(g=>[g.id,g]));
  el.innerHTML = state.feedback.map(f => {
    const target = f.target_type === 'player' ? (playerById[f.player_id]?.display_name || f.player_id || 'Player') : (groupById[f.group_id]?.name || f.group_id || 'Group');
    const pill = f.priority === 'urgent' ? 'bad' : f.priority === 'focus' ? 'warn' : 'neutral';
    return `<div class="feedback-item">
      <div class="feedback-title">${esc(f.title)}</div>
      <div class="feedback-meta">
        <span class="pill ${pill}">${esc(f.priority)}</span>
        <span class="pill neutral">${esc(f.category)}</span>
        <span>${esc(f.target_type)}: ${esc(target)}</span>
        <span>${esc(fmtDate(f.created_at))}</span>
        <span class="pill ${f.status==='completed'?'good':'neutral'}">${esc(f.status)}</span>
      </div>
      <div style="font-size:13px; margin-bottom:6px;">${esc(f.message)}</div>
      ${f.action_protocol ? `<div class="muted small"><strong>Action:</strong> ${esc(f.action_protocol)}</div>` : ''}
      ${f.status !== 'completed' ? `<div style="margin-top:8px;"><button class="btn" data-complete-feedback="${esc(f.id)}">Mark completed</button></div>` : ''}
    </div>`;
  }).join('');
  el.querySelectorAll('[data-complete-feedback]').forEach(btn => btn.addEventListener('click', async () => {
    try {
      await api(`/api/feedback/${encodeURIComponent(btn.dataset.completeFeedback)}`, {method:'PATCH', body: JSON.stringify({status:'completed'})});
      toast('Feedback updated');
      await loadFeedback();
      renderOverview();
    } catch (e) { toast(e.message); }
  }));
}

async function loadAll() {
  const [r,g,f] = await Promise.all([api('/api/roster'), api('/api/groups'), api('/api/feedback')]);
  state.roster = r.roster || [];
  state.groups = g.groups || [];
  state.feedback = f.feedback || [];
  fillPlayerSelects();
  renderOverview();
  renderRoster();
  renderGroups();
  renderFeedback();
  document.getElementById('dbStatus').textContent = `DB connected · ${state.roster.length} players · ${state.groups.length} groups`;
}

async function loadFeedback() {
  const f = await api('/api/feedback');
  state.feedback = f.feedback || [];
  renderFeedback();
}

async function loadPlayerDashboard() {
  const id = document.getElementById('playerSelect').value || state.selectedPlayerId;
  if (!id) { state.playerDashboard = null; renderPlayerDashboard(); return; }
  state.selectedPlayerId = id;
  document.getElementById('importPlayerSelect').value = id;
  state.playerDashboard = await api(`/api/players/${encodeURIComponent(id)}/dashboard`);
  renderPlayerDashboard();
}

function bindForms() {
  document.getElementById('playerForm').addEventListener('submit', async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    const body = Object.fromEntries(fd.entries());
    if (body.body_weight_kg === '') delete body.body_weight_kg;
    try {
      await api('/api/players', {method:'POST', body: JSON.stringify(body)});
      e.target.reset();
      toast('Player created');
      await loadAll();
    } catch (err) { toast(err.message); }
  });

  document.getElementById('groupForm').addEventListener('submit', async (e) => {
    e.preventDefault();
    const body = Object.fromEntries(new FormData(e.target).entries());
    try {
      await api('/api/groups', {method:'POST', body: JSON.stringify(body)});
      e.target.reset();
      toast('Group created');
      await loadAll();
    } catch (err) { toast(err.message); }
  });

  document.getElementById('feedbackForm').addEventListener('submit', async (e) => {
    e.preventDefault();
    const body = Object.fromEntries(new FormData(e.target).entries());
    try {
      await api('/api/feedback', {method:'POST', body: JSON.stringify(body)});
      e.target.reset();
      toast('Feedback saved');
      await loadAll();
    } catch (err) { toast(err.message); }
  });

  document.getElementById('noteForm').addEventListener('submit', async (e) => {
    e.preventDefault();
    if (!state.selectedPlayerId) return toast('Select a player first');
    const body = { player_id: state.selectedPlayerId, note: new FormData(e.target).get('note') };
    try {
      await api('/api/notes', {method:'POST', body: JSON.stringify(body)});
      e.target.reset();
      toast('Note saved');
      await loadPlayerDashboard();
    } catch (err) { toast(err.message); }
  });

  document.getElementById('importForm').addEventListener('submit', async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    const playerId = fd.get('player_id') || state.selectedPlayerId;
    let payload;
    try { payload = JSON.parse(fd.get('payload')); } catch { return toast('Invalid JSON payload'); }
    try {
      await api('/api/import-session', {method:'POST', body: JSON.stringify({payload, player_id: playerId || null, source_file: 'pasted_via_dashboard'})});
      toast('Session imported');
      await loadAll();
      if (playerId) {
        document.getElementById('playerSelect').value = playerId;
        state.selectedPlayerId = playerId;
        await loadPlayerDashboard();
      }
    } catch (err) { toast(err.message); }
  });

  document.getElementById('refreshBtn').addEventListener('click', async () => {
    try { await loadAll(); if (state.selectedPlayerId) await loadPlayerDashboard(); toast('Refreshed'); }
    catch(e) { toast(e.message); }
  });
  document.getElementById('loadPlayerBtn').addEventListener('click', () => loadPlayerDashboard().catch(e=>toast(e.message)));
  document.getElementById('playerSelect').addEventListener('change', () => loadPlayerDashboard().catch(e=>toast(e.message)));
}

async function main() {
  document.querySelectorAll('.nav-btn').forEach(btn => btn.addEventListener('click', () => setTab(btn.dataset.tab)));
  bindForms();
  try {
    await loadAll();
  } catch (e) {
    document.getElementById('dbStatus').textContent = 'Error: ' + e.message;
    toast(e.message);
  }
}

main();
