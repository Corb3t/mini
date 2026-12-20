import { renderMiniPortBarSvg } from './mac_faces.js'

export const BAMBU_FACE_META = [
  { id: 'bambu_build_plate', num: '01', name: 'Build Plate', summary: 'Vase wireframe + progress', guide: 'Isometric build plate with live progress, layer, and nozzle/bed temps.' },
  { id: 'bambu_time_dial', num: '02', name: 'Time Dial', summary: '270° ETA arc + layers', guide: 'Radial 270-degree completion dial with ETA, layer count, and temps.' },
  { id: 'bambu_thermals', num: '03', name: 'Thermals', summary: 'Dual nozzle + bed + chamber', guide: '60-sample thermal traces for left/right nozzles, bed, and chamber.' },
  { id: 'bambu_spool_rack', num: '04', name: 'Spool Rack', summary: 'AMS 2 Pro 4-slot reels', guide: 'Four AMS 2 Pro filament reels with true spool colors and remaining %.' },
  { id: 'bambu_layer_stack', num: '05', name: 'Layer Stack', summary: '20-slice Z-height stack', guide: 'Isometric layer stack with current layer, Z height, and ETA.' },
  { id: 'bambu_job_ticket', num: '06', name: 'Job Ticket', summary: 'High-contrast print ticket', guide: 'Warm-paper job ticket with elapsed time, layers, material, and temps.' }
]

export const UNRAID_FACE_META = [
  { id: 'unraid_array_bay', num: '01', name: 'Array Bay', summary: '4 storage pools + Docker + LAN', guide: 'Array capacity and four storage pool meters with CPU, RAM, Docker, and LAN.' },
  { id: 'unraid_container_wall', num: '02', name: 'Container Wall', summary: '16-cell Docker fleet wall', guide: 'Docker running/total wall with 16 status cells, array bar, host load, and LAN.' },
  { id: 'unraid_airwaves', num: '03', name: 'Airwaves', summary: 'Network rx/tx trace + array', guide: '60-sample LAN or Wi-Fi AP throughput trace with host CPU/RAM, array, and Docker.' },
  { id: 'unraid_load_rings', num: '04', name: 'Load Rings', summary: 'CPU / RAM / Array rings', guide: 'Concentric rings for CPU, RAM, and array usage over Docker and network rows.' },
  { id: 'unraid_topology', num: '05', name: 'Topology', summary: 'Server -> Docker & LAN tree', guide: 'Homelab node topology branching from Unraid to Docker and network.' },
  { id: 'unraid_strip_chart', num: '06', name: 'Strip Chart', summary: 'Light 60s CPU/RAM/LAN traces', guide: 'High-contrast light strip chart of CPU, RAM, and network traces plus array and Docker.' }
]

export const BAMBU_FACE_IDS = new Set(BAMBU_FACE_META.map(m => m.id))
export const UNRAID_FACE_IDS = new Set(UNRAID_FACE_META.map(m => m.id))

export function isBambuFaceLayout(layout) {
  return typeof layout === 'string' && BAMBU_FACE_IDS.has(layout)
}

export function isUnraidFaceLayout(layout) {
  return typeof layout === 'string' && UNRAID_FACE_IDS.has(layout)
}

export function isHomelabFaceLayout(layout) {
  return isBambuFaceLayout(layout) || isUnraidFaceLayout(layout)
}

export function normalizeBambuFaceId(id) {
  const clean = String(id || '').trim().toLowerCase()
  return BAMBU_FACE_IDS.has(clean) ? clean : 'bambu_build_plate'
}

export function normalizeUnraidFaceId(id) {
  const clean = String(id || '').trim().toLowerCase()
  return UNRAID_FACE_IDS.has(clean) ? clean : 'unraid_array_bay'
}

const WHITE = '#f6f9fc'
const INK = '#11151c'

function esc(s) {
  return String(s ?? '').replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;')
}

const rect = (x, y, w, h, c, r = 0, op = 1) =>
  `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${r}" fill="${c}" opacity="${op}"/>`
const line = (x, y, X, Y, c, w = 1) =>
  `<path d="M${x} ${y}L${X} ${Y}" stroke="${c}" stroke-width="${w}" fill="none"/>`
const path = (d, c, w = 2, fill = 'none') =>
  `<path d="${d}" stroke="${c}" stroke-width="${w}" fill="${fill}" stroke-linecap="round" stroke-linejoin="round"/>`
const dot = (x, y, r, c) => `<circle cx="${x}" cy="${y}" r="${r}" fill="${c}"/>`
const txt = (x, y, s, size, c = WHITE, weight = 650, align = 'start', ls = 0) =>
  `<text x="${x}" y="${y}" font-size="${size}" fill="${c}" font-weight="${weight}" text-anchor="${align}" letter-spacing="${ls}">${esc(s)}</text>`
const right = (x, y, s, size, c, w = 650, ls = 0) => txt(x, y, s, size, c, w, 'end', ls)
const mid = (x, y, s, size, c, w = 650, ls = 0) => txt(x, y, s, size, c, w, 'middle', ls)

const GLYPHS = {
  nozzle: 'M6 2h12v5H6zM4 10h16v5H4zM8 15l3 5h2l3-5m-4 6v1',
  bed: 'M2 19h20M4 15h16M6 11c-4-4 4-5 0-9m6 9c-4-4 4-5 0-9m6 9c-4-4 4-5 0-9',
  chamber: 'M14 12V5a3 3 0 0 0-6 0v7a5 5 0 1 0 6 0ZM11 9v8m6-12h4m-4 4h3',
  layer: 'M2 7l10-5 10 5-10 5zM2 12l10 5 10-5M2 17l10 5 10-5',
  spool: 'M21 12a9 9 0 1 1-18 0 9 9 0 1 1 18 0ZM15 12a3 3 0 1 1-6 0 3 3 0 1 1 6 0ZM12 21h10',
  clock: 'M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0ZM12 6v6l4 2',
  print: 'M4 20V4h16v16M1 21h22M9 4v5l3 3 3-3V4M8 17h8M10 14h4',
  wifi: 'M2 8a16 16 0 0 1 20 0M5.5 12a11 11 0 0 1 13 0M9 16a5 5 0 0 1 6 0M12 20h.1',
  docker: 'M2 7 12 2l10 5v10l-10 5-10-5zM2 7l10 5 10-5M12 12v10M7 4.5l10 5',
  array: 'M4 3h16l2 10v7H2v-7L4 3ZM2 13h20M6 16.5h1m4 0h.1',
  tower: 'M3 3h18v7H3zM3 14h18v7H3zM6 6.5h.1m3 0h.1m-3 11h.1m3 0h.1',
  cpu: 'M6 4h12q2 0 2 2v12q0 2-2 2H6q-2 0-2-2V6q0-2 2-2ZM9 9h6v6H9zM8 1v3m8-3v3M8 20v3m8-3v3M1 8h3m-3 8h3M20 8h3m-3 8h3',
  ram: 'M2 5h20v12H2zM5 17v3m4-3v3m6-3v3m4-3v3M7 9v4m5-4v4m5-4v4',
  net: 'M7 3v17m-5-5 5 5 5-5M17 21V4m-5 5 5-5 5 5',
  down: 'M12 2v19M4 13l8 8 8-8',
  up: 'M12 22V3m-8 8 8-8 8 8',
  offline: 'M3 3l18 18M5 6a10 10 0 0 0-3 2m6-3a14 14 0 0 1 14 3M5 12a11 11 0 0 1 6-2m5 1 3 1M9 16a6 6 0 0 1 6 0M12 20h.1'
}

function glyph(name, x, y, s, c = WHITE, sw = 2.2) {
  return `<g transform="translate(${x} ${y}) scale(${(s / 24).toFixed(4)})" color="${c}">${path(GLYPHS[name] || '', 'currentColor', sw)}</g>`
}

function meter(x, y, w, h, n, c, track, count = 24, gap = 1.8) {
  const step = (w + gap) / count
  let out = ''
  for (let i = 0; i < count; i++) {
    const v = Math.min(1, Math.max(0, (n * count) / 100 - i))
    const left = x + step * i
    out += rect(left.toFixed(1), y, (step - gap).toFixed(1), h, track, 1)
    if (v > 0) out += rect(left.toFixed(1), y, ((step - gap) * v).toFixed(1), h, c, 1)
  }
  return out
}

function trace(a, x, y, w, h, max, c, sw = 2, area = false, end = false) {
  if (!Array.isArray(a) || a.length < 2 || max <= 0) return ''
  const px = i => +(x + (w * i) / (a.length - 1)).toFixed(1)
  const py = v => +(y + h - (Math.max(0, Math.min(max, v)) * h) / max).toFixed(1)
  const pts = a.map((v, i) => (i ? 'L' : 'M') + px(i) + ' ' + py(v)).join('')
  return (area ? `<path d="${pts}V${y + h}H${x}Z" fill="${c}" fill-opacity=".18"/>` : '') +
    path(pts, c, sw) + (end ? dot(x + w, py(a[a.length - 1]), sw + 1.1, c) : '')
}

function arc(x, y, r, c, w, pct, start = -90) {
  const circ = 2 * Math.PI * r
  return `<circle cx="${x}" cy="${y}" r="${r}" fill="none" stroke="${c}" stroke-width="${w}" stroke-dasharray="${((circ * pct) / 100).toFixed(2)} ${circ.toFixed(2)}" transform="rotate(${start} ${x} ${y})"/>`
}

function padSeries(arr, fill) {
  const src = Array.isArray(arr) ? arr.map(v => Number(v) || 0) : []
  if (!src.length) return Array(60).fill(fill)
  if (src.length < 60) return Array(60 - src.length).fill(src[0]).concat(src)
  return src.slice(-60)
}

export function demoBambuTelemetry(t = 0) {
  const hot = Array.from({ length: 60 }, (_, i) => Math.round(219 + Math.sin((t + i) * 0.35) * 2.5))
  const aux = Array.from({ length: 60 }, (_, i) => Math.round(37 + Math.cos((t + i) * 0.25) * 1.8))
  const plate = Array.from({ length: 60 }, (_, i) => Math.round(60 + Math.sin((t + i) * 0.2) * 1.1))
  const air = Array.from({ length: 60 }, (_, i) => Math.round(34 + Math.cos((t + i) * 0.18) * 1.0))
  return {
    missing: false,
    printer_name: 'Mother Mary',
    model: 'X2D',
    gcode_state: 'RUNNING',
    idle: false,
    held: false,
    done: false,
    job: 'Ribbed vase',
    phase: 'Printing',
    eta: '41m left',
    time: '41m',
    elapsed: '2h 26m',
    pct: 68,
    layer: 272,
    total: 400,
    z: 54.4,
    nozzle: 220,
    right: 38,
    bed: 60,
    chamber: 34,
    material: 'PLA',
    source: 'A2',
    active_spool: 1,
    humidity: 15,
    spools: [
      { slot: 'A1', material: 'PLA', color: '#b699ff', level: 57, empty: false, has_level: true },
      { slot: 'A2', material: 'PLA', color: '#56db84', level: 74, empty: false, has_level: true },
      { slot: 'A3', material: 'PLA', color: '#fb644a', level: 83, empty: false, has_level: true },
      { slot: 'A4', material: 'PLA', color: '#fbefcf', level: 28, empty: false, has_level: true }
    ],
    hot,
    aux,
    plate,
    air,
    tick: t
  }
}

export function demoUnraidTelemetry(t = 0) {
  const cpu = Array.from({ length: 60 }, (_, i) => Math.round(14 + 10 * Math.sin((t + i) * 0.28) + 6 * Math.cos((t + i) * 0.6)))
  const ram = Array.from({ length: 60 }, (_, i) => Math.round(56 + 2 * Math.sin((t + i) * 0.14)))
  const rx = Array.from({ length: 60 }, (_, i) => +(18 + 12 * Math.sin((t + i) * 0.24) + 5 * Math.cos((t + i) * 0.5)).toFixed(1))
  const tx = Array.from({ length: 60 }, (_, i) => +(8 + 5 * Math.cos((t + i) * 0.22)).toFixed(1))
  return {
    missing: false,
    host: 'Alexandria',
    cpu: cpu[59],
    ram: ram[59],
    used_tb: 89.8,
    total_tb: 109.1,
    capacity: 82,
    disks: [
      { label: 'ARR', pct: 82, fault: false },
      { label: 'SCR', pct: 49, fault: false },
      { label: 'SYS', pct: 45, fault: false },
      { label: 'USB', pct: 14, fault: false }
    ],
    running: 47,
    total: 82,
    problem: false,
    problem_label: '',
    cells: Array.from({ length: 16 }, (_, i) => (i < 9 ? 1 : 0)),
    wlan: null,
    lan: { iface: 'LAN', down: rx[59], up: tx[59], bound: 50, rx, tx },
    history: { cpu, ram },
    tick: t
  }
}

export function normalizeBambuTelemetry(raw) {
  if (!raw || typeof raw !== 'object' || raw.missing) return null
  const nozzle = Math.round(Number(raw.nozzle ?? 0))
  const right = Math.round(Number(raw.right ?? nozzle))
  const bed = Math.round(Number(raw.bed ?? 0))
  const chamber = Math.round(Number(raw.chamber ?? 0))
  const spools = Array.isArray(raw.spools) ? raw.spools.slice(0, 4) : []
  while (spools.length < 4) {
    spools.push({ slot: 'A' + (spools.length + 1), material: 'Empty', color: '#475569', level: 0, empty: true, has_level: false })
  }
  return {
    missing: false,
    printer_name: String(raw.printer_name || 'Bambu X2D'),
    model: String(raw.model || 'X2D'),
    gcode_state: String(raw.gcode_state || 'IDLE'),
    idle: !!raw.idle,
    held: !!raw.held,
    done: !!raw.done,
    job: String(raw.job || 'Ready'),
    phase: String(raw.phase || (raw.idle ? 'Idle' : 'Printing')),
    eta: String(raw.eta || 'Ready'),
    time: String(raw.time || 'Ready'),
    elapsed: String(raw.elapsed || '0m'),
    pct: Math.max(0, Math.min(100, Math.round(Number(raw.pct ?? 0)))),
    layer: Math.max(0, Math.round(Number(raw.layer ?? 0))),
    total: Math.max(0, Math.round(Number(raw.total ?? 0))),
    z: Number(raw.z ?? 0),
    nozzle,
    right,
    bed,
    chamber,
    material: String(raw.material || 'PLA'),
    source: String(raw.source || 'AMS'),
    active_spool: Number.isFinite(Number(raw.active_spool)) ? Number(raw.active_spool) : -1,
    humidity: raw.humidity != null ? Number(raw.humidity) : null,
    spools,
    hot: padSeries(raw.hot, nozzle),
    aux: padSeries(raw.aux, right),
    plate: padSeries(raw.plate, bed),
    air: padSeries(raw.air, chamber),
    ttl_sec: Number(raw.ttl_sec ?? raw.ttlSec ?? 0) || undefined,
    tick: Number(raw.tick || 0)
  }
}

export function normalizeUnraidTelemetry(raw) {
  if (!raw || typeof raw !== 'object' || raw.missing) return null
  const cpu = Math.max(0, Math.min(100, Math.round(Number(raw.cpu ?? 0))))
  const ram = Math.max(0, Math.min(100, Math.round(Number(raw.ram ?? 0))))
  const running = Math.max(0, Math.round(Number(raw.running ?? 0)))
  const total = Math.max(0, Math.round(Number(raw.total ?? 0)))
  const disks = Array.isArray(raw.disks) && raw.disks.length
    ? raw.disks.slice(0, 4)
    : [{ label: 'ARR', pct: Math.round(Number(raw.capacity ?? 0)), fault: !!raw.problem }]
  const cells = Array.isArray(raw.cells) && raw.cells.length === 16
    ? raw.cells
    : Array.from({ length: 16 }, (_, i) => (i < Math.round((running * 16) / Math.max(1, total)) ? 1 : 0))
  return {
    missing: false,
    host: String(raw.host || 'Alexandria'),
    cpu,
    ram,
    used_tb: Number(raw.used_tb ?? 0),
    total_tb: Number(raw.total_tb ?? 0),
    capacity: Math.max(0, Math.min(100, Math.round(Number(raw.capacity ?? 0)))),
    disks,
    running,
    total,
    problem: !!raw.problem,
    problem_label: String(raw.problem_label || ''),
    cells,
    wlan: raw.wlan && typeof raw.wlan === 'object' ? raw.wlan : null,
    lan: raw.lan && typeof raw.lan === 'object' ? raw.lan : null,
    history: {
      cpu: padSeries(raw.history?.cpu, cpu),
      ram: padSeries(raw.history?.ram, ram)
    },
    ttl_sec: Number(raw.ttl_sec ?? raw.ttlSec ?? 0) || undefined,
    tick: Number(raw.tick || 0)
  }
}

function renderMissing(printer, bg, accent, fg = WHITE, stale = false) {
  const chips = printer
    ? [['print', 'Job'], ['layer', 'Layer'], ['chamber', 'Temp'], ['spool', 'AMS']]
    : [['cpu', 'Host'], ['array', 'Array'], ['docker', 'Docker'], ['wifi', 'Net']]
  const title = stale
    ? (printer ? 'Printer data stale' : 'Server data stale')
    : (printer ? 'No printer data' : 'No server data')
  const subtitle = stale
    ? (printer ? 'Waiting for Bambu update' : 'Waiting for Unraid update')
    : (printer ? 'Start Bambu collector' : 'Start Unraid collector')
  return rect(0, 0, 240, 240, bg) +
    glyph(stale ? 'clock' : 'offline', 105, 44, 30, accent) +
    mid(120, 93, title, 19, fg, 760) +
    mid(120, 114, subtitle, 13.5, accent, 580) +
    rect(13, 126, 214, 1, fg, 0, 0.22) +
    chips.map(([ic, lbl], i) => {
      const x = 14 + (i % 2) * 112
      const y = 144 + Math.floor(i / 2) * 38
      return glyph(ic, x, y, 18, accent) + txt(x + 23, y + 14, lbl, 13.5, fg, 640) + right(x + 98, y + 15, '–', 17, fg, 700)
    }).join('')
}

function heatPair(d, x, y, c1, c2, fg = WHITE, wide = 0) {
  return glyph('nozzle', x, y, 18, c1) + txt(x + 22, y + 14, d.nozzle + '°C', 14.5, fg, 720) +
    glyph('bed', x + 76 + wide, y, 18, c2) + txt(x + 98 + wide, y + 14, d.bed + '°C', 14.5, fg, 720)
}

function hostRow(u, y, c1, c2, fg = WHITE) {
  return glyph('cpu', 12, y, 17, c1) + txt(33, y + 14, 'CPU', 13.5, fg, 640) + right(111, y + 15, u.cpu + '%', 16.5, fg, 760, -0.5) +
    glyph('ram', 126, y, 17, c2) + txt(147, y + 14, 'RAM', 13.5, fg, 640) + right(227, y + 15, u.ram + '%', 16.5, fg, 760, -0.5)
}

function docksRow(u, y, c, fg = WHITE) {
  const lbl = u.problem && u.problem_label ? u.problem_label : 'Docker'
  return glyph('docker', 12, y, 18, c) + txt(36, y + 15, lbl, 14.5, fg, 680) + right(227, y + 16, u.running + '/' + u.total, 18, c, 750, -0.5)
}

function fmtMbps(v) {
  const n = Number(v || 0)
  return n >= 100 ? String(Math.round(n)) : n.toFixed(1)
}

function netRow(u, y, c, fg = WHITE) {
  if (u.wlan) {
    const w = u.wlan
    return glyph('wifi', 12, y, 18, c) + mid(48, y + 9, w.clients, 14.5, fg, 740) + mid(48, y + 21, 'cli', 10.5, fg, 560) +
      glyph('down', 72, y + 1, 15, c, 2.6) + txt(90, y + 15, fmtMbps(w.down), 14.5, fg, 710) +
      glyph('up', 134, y + 1, 15, c, 2.6) + txt(152, y + 15, fmtMbps(w.up), 14.5, fg, 710) +
      right(227, y + 15, 'Mb/s', 12.5, c, 620)
  }
  if (u.lan) {
    const l = u.lan
    return glyph('net', 12, y, 18, c) + txt(34, y + 15, 'LAN', 13.5, fg, 680) +
      glyph('down', 74, y + 1, 15, c, 2.6) + txt(92, y + 15, fmtMbps(l.down), 14.5, fg, 710) +
      glyph('up', 134, y + 1, 15, c, 2.6) + txt(152, y + 15, fmtMbps(l.up), 14.5, fg, 710) +
      right(227, y + 15, 'Mb/s', 12.5, c, 620)
  }
  return glyph('offline', 12, y, 18, c) + txt(38, y + 15, 'Check AP feed', 14.5, fg, 660)
}

function renderBambuBody(layout, d, stale = false) {
  if (layout === 'bambu_build_plate') {
    const bg = '#081914', mint = '#6dfbb3', muted = '#afccc3'
    if (!d) return renderMissing(true, bg, mint, WHITE, stale)
    const c = d.held ? '#ffb964' : mint
    const top = d.total > 0 ? Math.round((d.layer / d.total) * 40) : Math.round((d.pct / 100) * 40)
    const cx = 62, py = 140
    let vase = path(`M${cx - 46} ${py}L${cx} ${py - 18}L${cx + 46} ${py}L${cx} ${py + 18}Z`, '#4c7d74', 1.3, '#12352e')
    for (let i = 1; i <= 4; i++) {
      const j = i / 5
      vase += line(cx - 46 + 46 * j, py - 18 * j, cx + 46 * j, py + 18 - 18 * j, '#266052', 1) +
        line(cx - 46 + 46 * j, py + 18 * j, cx + 46 * j, py - 18 + 18 * j, '#266052', 1)
    }
    const wOf = i => 14 + 7.5 * Math.sin(i * 0.19) + 3 * Math.cos(i * 0.3)
    for (let i = top + 1; i <= 40; i += 4) {
      const w = wOf(i)
      vase += `<ellipse cx="${cx}" cy="${(py - 1 - i * 1.45).toFixed(1)}" rx="${w.toFixed(1)}" ry="${(w * 0.34).toFixed(1)}" stroke="#326554" stroke-width="1.1" fill="none"/>`
    }
    for (let i = 0; i <= top; i++) {
      if (top === 0 && d.idle) break
      const w = wOf(i)
      const sc = i === top ? '#a8ffd1' : i % 3 === 0 ? '#65f0aa' : '#39c88d'
      const fc = i === top ? '#0b523c' : '#1c986e'
      vase += `<ellipse cx="${cx}" cy="${(py - 1 - i * 1.45).toFixed(1)}" rx="${w.toFixed(1)}" ry="${(w * 0.34).toFixed(1)}" stroke="${sc}" stroke-width="1.2" fill="${fc}"/>`
    }
    if (!d.done) {
      const ty = py - 1 - top * 1.45
      const tx = cx + (d.held || d.idle ? 0 : Math.sin(d.tick * 0.7) * wOf(top) * 0.7)
      vase += rect(tx - 7, ty - 19, 14, 8, '#e0eae9', 2) +
        `<polygon points="${tx - 5},${ty - 10} ${tx + 5},${ty - 10} ${tx},${ty - 4}" fill="#ffd88c"/>` +
        line(tx, ty - 4, tx, ty, d.held ? '#ff9c68' : '#6dffb6', 1.8)
    }
    return rect(0, 0, 240, 240, bg) +
      glyph('print', 12, 41, 18, c) + txt(35, 56, d.job.slice(0, 12), 14.5, WHITE, 690) + right(227, 56, d.phase, 14, c, 740) +
      vase +
      right(227, 118, d.pct + '%', d.pct >= 100 ? 34 : 42, c, 780, -2) +
      right(227, 140, d.eta, 14.5, WHITE, 660) +
      meter(13, 164, 214, 8, d.pct, mint, '#2a463c', 28, 2) +
      glyph('layer', 13, 180, 16, muted) + txt(35, 194, `Layer ${d.layer}/${d.total}`, 14, WHITE, 640) +
      right(227, 194, `${d.source} ${d.material}`, 14, mint, 740) +
      heatPair(d, 13, 205, '#ffac7d', '#7cd8ff') + right(227, 220, 'X2D', 14, muted, 740)
  }

  if (layout === 'bambu_time_dial') {
    const bg = '#1f1221', sun = '#ffaf65', pink = '#ff92bd', cool = '#e9ccee'
    if (!d) return renderMissing(true, bg, sun, WHITE, stale)
    let ticks = ''
    for (let i = 0; i < 31; i++) {
      const a = ((135 + i * 9) * Math.PI) / 180
      const r0 = i % 5 === 0 ? 50 : 53
      const tc = (i * 100) / 30 <= d.pct && d.pct > 0 ? '#ffe8ac' : '#925572'
      ticks += line(120 + r0 * Math.cos(a), 112 + r0 * Math.sin(a), 120 + 56 * Math.cos(a), 112 + 56 * Math.sin(a), tc, i % 5 === 0 ? 1.8 : 1.2)
    }
    const lbl = d.held ? 'PAUSED' : d.done ? 'COMPLETE' : d.idle ? 'IDLE' : 'TIME LEFT'
    const big = d.held ? d.phase : d.done ? d.elapsed : d.time
    return rect(0, 0, 240, 240, bg) +
      arc(120, 112, 64, '#503041', 11, 75, 135) +
      arc(120, 112, 64, sun, 11, 0.75 * d.pct, 135) +
      ticks +
      mid(120, 88, lbl, 13, cool, 730) +
      mid(120, 118, big, big.length > 7 ? 20 : 26, WHITE, 760, -0.8) +
      mid(120, 141, d.pct + '% done', 15, sun, 730) +
      glyph('layer', 64, 162, 17, pink) + txt(86, 177, `${d.layer} / ${d.total}`, 16, WHITE, 700) +
      rect(13, 190, 214, 1, '#513648') +
      heatPair(d, 12, 203, sun, pink) +
      glyph('spool', 168, 204, 16, '#80edb6') + txt(189, 218, d.material, 14.5, '#80edb6', 720)
  }

  if (layout === 'bambu_thermals') {
    const bg = '#0b1428', ice = '#78e3ff', lime = '#adf790'
    if (!d) return renderMissing(true, bg, ice, WHITE, stale)
    const rows = [
      ['Left', d.hot, '#ff9b77', 'nozzle', d.nozzle],
      ['Right', d.aux, '#f7ce77', 'nozzle', d.right],
      ['Bed', d.plate, ice, 'bed', d.bed],
      ['Air', d.air, '#c4a3ff', 'chamber', d.chamber]
    ]
    const body = rows.map(([nm, arr, col, ic, cur], i) => {
      const y = 88 + i * 28
      const lo = Math.min(...arr, cur - 5)
      const hi = Math.max(...arr, lo + 8)
      return glyph(ic, 12, y + 2, 16, col) + txt(32, y + 16, nm, 13, col, 680) +
        right(118, y + 16, cur + '°C', 14.5, WHITE, 740) +
        trace(arr.map(v => v - lo), 126, y + 2, 100, 18, hi - lo, col, 2, true, true)
    }).join('')
    return rect(0, 0, 240, 240, bg) +
      txt(12, 66, d.pct + '%', 29, WHITE, 760, 'start', -1.2) +
      right(227, 54, d.eta, 14.5, WHITE, 700) +
      right(227, 70, d.phase, 13, d.held ? '#ffb964' : lime, 720) +
      rect(12, 76, 216, 5, '#263652', 2) + rect(12, 76, 2.16 * d.pct, 5, ice, 2) +
      body +
      rect(13, 200, 214, 1, '#32435d') +
      glyph('layer', 12, 207, 16, ice) + txt(34, 221, `${d.layer} / ${d.total}`, 14.5, WHITE, 680) +
      right(227, 221, `${d.source} · ${d.material}`, 14.5, lime, 710)
  }

  if (layout === 'bambu_spool_rack') {
    const bg = '#15151b', fg = '#fcfaf6', mint = '#75f6ae'
    if (!d) return renderMissing(true, bg, mint, WHITE, stale)
    const c = d.held ? '#ffb862' : mint
    const topRight = d.held ? d.phase : (d.idle && d.humidity != null ? `RH ${d.humidity}%` : `${d.source} · ${d.material}`)
    const reels = d.spools.slice(0, 4).map((sp, i) => {
      const x = 39 + i * 54
      const active = i === d.active_spool
      const rawCol = String(sp.color || '#38bdf8')
      const drawCol = rawCol.toLowerCase() === '#000000' ? '#64748b' : rawCol
      const lvlTxt = sp.empty ? '--' : (sp.has_level ? sp.level + '%' : 'OK')
      return (active ? rect(x - 25, 64, 50, 80, '#274132', 8) + arc(x, 90, 21, c, 2, 100) : '') +
        dot(x, 90, 17.5, '#3c3c44') +
        (!sp.empty && sp.level > 0 ? arc(x, 90, 14, drawCol, 7, sp.level) : '') +
        dot(x, 90, 8, bg) + dot(x, 90, 4, '#64636b') +
        mid(x, 123, sp.slot || ('A' + (i + 1)), 13, active ? c : fg, 720) +
        mid(x, 139, lvlTxt, 13, active ? c : '#d4d3d7', 640)
    }).join('')
    return rect(0, 0, 240, 240, bg) +
      glyph('spool', 12, 41, 18, c) + txt(35, 57, 'AMS 2 Pro', 16.5, WHITE, 740) + right(227, 56, topRight, 14.5, c, 730) +
      reels +
      txt(12, 177, d.pct + '%', 32, fg, 770, 'start', -1.5) +
      right(227, 161, d.phase, 14, c, 720) + right(227, 178, d.eta, 14.5, fg, 690) +
      glyph('layer', 12, 184, 16, '#bea3ff') + txt(34, 198, `Layer ${d.layer}/${d.total}`, 14, fg, 640) +
      heatPair(d, 12, 206, '#ffbb82', '#7eeaff', fg) + right(227, 221, 'X2D', 14, '#aaaab8', 720)
  }

  if (layout === 'bambu_layer_stack') {
    const bg = '#162b89', blue = '#77eeff', lemon = '#fff788'
    if (!d) return renderMissing(true, bg, blue, WHITE, stale)
    const filledN = d.total > 0 ? Math.floor((d.layer * 20) / d.total) : Math.floor((d.pct * 20) / 100)
    let stack = ''
    for (let i = 0; i < 20; i++) {
      const y = 166 - i * 4.6
      const filled = i < filledN
      const fill = filled ? (i + 1 === filledN ? lemon : blue) : 'none'
      stack += path(`M14 ${y.toFixed(1)}l34 -12 34 12-34 12Z`, filled ? '#142c75' : '#5e83df', 1.3, fill)
    }
    return rect(0, 0, 240, 240, bg) +
      glyph('print', 12, 41, 18, lemon) + txt(36, 57, 'X2D', 16.5, WHITE, 740) + right(227, 56, d.phase, 14.5, d.held ? '#ffb964' : lemon, 730) +
      stack +
      txt(98, 82, 'LAYER', 13.5, blue, 720) +
      txt(97, 112, String(d.layer), 30, WHITE, 780, 'start', -1.2) +
      txt(166, 110, '/ ' + d.total, 15, '#c0c9fc', 700) +
      txt(98, 134, d.z.toFixed(1) + ' mm', 16, blue, 670) +
      txt(97, 168, d.pct + '%', 29, lemon, 790, 'start', -1.2) +
      txt(12, 193, d.eta, 15, WHITE, 690) + right(227, 193, `${d.source} ${d.material}`, 14.5, blue, 750) +
      rect(12, 200, 216, 1, '#4660b4') +
      heatPair(d, 12, 206, lemon, blue, WHITE, 56)
  }

  const bg = '#fff6df', accent = '#a32f0a'
  if (!d) return renderMissing(true, bg, accent, INK, stale)
  let perf = ''
  for (let i = 0; i < 24; i++) perf += rect(12 + i * 9, 198, 5, 1.5, '#a39a89')
  return rect(0, 0, 240, 240, bg) +
    rect(0, 36, 240, 32, '#ff9342') +
    glyph('print', 12, 43, 18, INK) + txt(36, 59, d.job.slice(0, 13), 16, INK, 780) + right(227, 58, 'X2D', 14, INK, 740) +
    txt(12, 104, d.pct + '%', 35, INK, 800, 'start', -1.6) +
    right(227, 86, d.phase, 14.5, accent, 760) + right(227, 105, d.eta, 14.5, INK, 720) +
    meter(12, 113, 216, 10, d.pct, INK, '#d9cfbb', 36, 2) +
    glyph('clock', 12, 130, 16, INK) + txt(35, 144, 'Elapsed', 14, INK, 640) + right(227, 144, d.elapsed, 15, INK, 740) +
    glyph('layer', 12, 152, 16, INK) + txt(35, 166, 'Layer', 14, INK, 640) + right(227, 166, `${d.layer} / ${d.total}`, 15, INK, 740) +
    glyph('spool', 12, 174, 16, accent) + txt(35, 188, 'Material', 14, INK, 640) + right(227, 188, `${d.source} · ${d.material}`, 14.5, accent, 750) +
    perf +
    heatPair(d, 12, 206, accent, accent, INK, 56)
}

function renderUnraidBody(layout, u, stale = false) {
  const tbStr = u ? `${u.used_tb.toFixed(1)}/${u.total_tb.toFixed(1)} TB` : '--'

  if (layout === 'unraid_array_bay') {
    const bg = '#15161a', gold = '#ffb565', aqua = '#79dcec', lime = '#b4f184'
    if (!u) return renderMissing(false, bg, gold, WHITE, stale)
    const bays = u.disks.slice(0, 4).map((dk, i) => {
      const y = 64 + i * 20
      const pct = Math.max(0, Math.min(100, Math.round(Number(dk.pct || 0))))
      return rect(12, y, 216, 17, '#2b2d33', 4) +
        txt(17, y + 13, String(dk.label || ('D' + (i + 1))).slice(0, 4), 12.5, WHITE, 740) +
        meter(54, y + 4, 116, 9, pct, dk.fault ? '#ff7b6b' : gold, '#494646', 24, 1.5) +
        right(212, y + 13, pct + '%', 13, WHITE, 710) +
        dot(221, y + 8.5, 2.2, dk.fault ? '#ff7b6b' : '#e4bf85')
    }).join('')
    return rect(0, 0, 240, 240, bg) +
      glyph('array', 12, 41, 18, gold) + txt(36, 57, 'Array', 16.5, WHITE, 740) + right(227, 56, tbStr, 15, gold, 720, -0.4) +
      bays +
      hostRow(u, 150, aqua, '#d6a9ff') +
      rect(12, 172, 216, 1, '#37373c') +
      docksRow(u, 178, u.problem ? '#ff9874' : lime) +
      netRow(u, 204, aqua)
  }

  if (layout === 'unraid_container_wall') {
    const bg = '#0a1c23', mint = '#63f4c7', warn = '#ffa575', cyan = '#75dafa'
    if (!u) return renderMissing(false, bg, mint, WHITE, stale)
    const st = u.problem ? warn : mint
    const sub = u.problem && u.problem_label
      ? u.problem_label
      : u.total > u.running
      ? `${u.running} active, ${u.total - u.running} idle`
      : 'All running'
    const grid = u.cells.slice(0, 16).map((cs, i) => {
      const x = 12 + (i % 8) * 27.5
      const y = 86 + Math.floor(i / 8) * 24
      const fill = cs === 2 ? warn : cs === 1 ? mint : '#1d3840'
      const inner = cs === 2
        ? path(`M${x + 7.5} ${y + 6}l8 8m0-8-8 8`, bg, 2.2)
        : cs === 1
        ? `<polygon points="${x + 9},${y + 5.5} ${x + 9},${y + 14.5} ${x + 16},${y + 10}" fill="${bg}"/>`
        : rect(x + 8.5, y + 7, 2.2, 6, '#4f7882', 0.8) + rect(x + 12.5, y + 7, 2.2, 6, '#4f7882', 0.8)
      return rect(x, y, 23, 20, fill, 4) + inner
    }).join('')
    return rect(0, 0, 240, 240, bg) +
      glyph('docker', 12, 41, 20, st) + txt(38, 58, 'Docker', 17.5, WHITE, 740) +
      right(227, 63, `${u.running}/${u.total}`, 26, st, 770, -1) +
      txt(13, 79, sub, 14, st, 660) +
      grid +
      glyph('array', 12, 141, 18, '#f4ce73') + txt(36, 155, 'Array', 14.5, WHITE, 660) +
      rect(92, 145, 78, 9, '#2a4445', 3) + rect(92, 145, 0.78 * u.capacity, 9, '#f4ce73', 3) +
      right(227, 157, u.capacity + '%', 17.5, WHITE, 750) +
      hostRow(u, 166, cyan, '#d8a6ff') +
      rect(12, 191, 216, 1, '#324a4c') +
      netRow(u, 200, cyan)
  }

  if (layout === 'unraid_airwaves') {
    const bg = '#121435', blue = '#78d9ff', pink = '#ff9cb7', yellow = '#ffdb83'
    if (!u) return renderMissing(false, bg, blue, WHITE, stale)
    let topBlock
    if (u.wlan) {
      const w = u.wlan
      const tot = Math.max(1, Number(w.clients || 1))
      const bands = (w.bands || [0, 0, 0]).slice(0, 3).map((cnt, i) => {
        const bx = 12 + i * 74
        const col = [pink, blue, yellow][i]
        return txt(bx, 78, ['2.4G', '5G', '6G'][i], 12, col, 700) + right(bx + 66, 78, cnt, 13, WHITE, 750) +
          rect(bx, 82, 66, 4, '#394062', 2) + rect(bx, 82, (66 * cnt) / tot, 4, col, 2)
      }).join('')
      topBlock = glyph('wifi', 12, 40, 22, blue, 2.3) + txt(40, 58, `${w.clients} clients`, 18.5, WHITE, 750) + right(227, 57, 'Wi-Fi', 14, blue, 720) +
        bands +
        trace(w.rx, 13, 92, 213, 32, w.bound || 50, blue, 2.2, true) +
        trace(w.tx, 13, 92, 213, 32, w.bound || 50, pink, 2.2, true) +
        glyph('down', 12, 131, 17, blue, 2.8) + txt(33, 146, fmtMbps(w.down), 18, blue, 770) +
        glyph('up', 96, 131, 17, pink, 2.8) + txt(117, 146, fmtMbps(w.up), 18, pink, 770) +
        right(227, 145, 'Mbps', 13, '#c8c9eb')
    } else if (u.lan) {
      const l = u.lan
      topBlock = glyph('net', 12, 40, 22, blue, 2.3) + txt(40, 58, 'Unraid LAN', 18.5, WHITE, 750) + right(227, 57, 'Live', 14, blue, 720) +
        txt(13, 77, 'No Wi-Fi AP feed', 13, '#c8c9eb', 580) +
        trace(l.rx, 13, 86, 213, 38, l.bound || 50, blue, 2.2, true) +
        trace(l.tx, 13, 86, 213, 38, l.bound || 50, pink, 2.2, true) +
        glyph('down', 12, 131, 17, blue, 2.8) + txt(33, 146, fmtMbps(l.down), 18, blue, 770) +
        glyph('up', 96, 131, 17, pink, 2.8) + txt(117, 146, fmtMbps(l.up), 18, pink, 770) +
        right(227, 145, 'Mbps', 13, '#c8c9eb')
    } else {
      topBlock = glyph('offline', 102, 48, 34, pink) + mid(120, 106, 'No Wi-Fi data', 19, WHITE, 720) + mid(120, 130, 'Check the AP feed', 14.5, blue, 590)
    }
    return rect(0, 0, 240, 240, bg) + topBlock +
      rect(12, 155, 216, 1, '#393c65') +
      hostRow(u, 161, blue, pink) +
      glyph('array', 12, 184, 17, yellow) + txt(35, 198, 'Array', 14.5, WHITE, 650) + right(227, 198, tbStr, 14.5, yellow, 700) +
      docksRow(u, 206, u.problem ? pink : blue)
  }

  if (layout === 'unraid_load_rings') {
    const bg = '#080e16'
    const cols = ['#94f756', '#ff878e', '#61dfff']
    const tracks = ['#253921', '#421f2b', '#142d43']
    const vals = [u?.cpu || 0, u?.ram || 0, u?.capacity || 0]
    const keys = ['cpu', 'ram', 'array']
    const lbls = ['CPU', 'RAM', 'Array']
    if (!u) return renderMissing(false, bg, cols[0], WHITE, stale)
    const rings = [0, 1, 2].map(i => {
      const r = 46 - i * 12.5
      const y = 44 + i * 39
      const rad = (vals[i] * 2 * Math.PI) / 100
      return arc(68, 102, r, tracks[i], 9, 100) + arc(68, 102, r, cols[i], 9, vals[i]) +
        dot(68 + r * Math.sin(rad), 102 - r * Math.cos(rad), 2.5, bg) +
        glyph(keys[i], 138, y, 16, cols[i]) + txt(159, y + 14, lbls[i], 13.5, cols[i], 720) +
        txt(138, y + 34, vals[i] + '%', 19.5, WHITE, 760, 'start', -0.5)
    }).join('')
    return rect(0, 0, 240, 240, bg) + rings +
      glyph('tower', 59, 93, 18, WHITE) +
      rect(13, 165, 214, 1, '#273242') +
      docksRow(u, 174, u.problem ? '#ffb677' : cols[0]) +
      netRow(u, 203, cols[2])
  }

  if (layout === 'unraid_topology') {
    const bg = '#1d1331', violet = '#cbabff', gold = '#ffda7d', mint = '#68f2c7', warn = '#ff9b86'
    if (!u) return renderMissing(false, bg, violet, WHITE, stale)
    const c = u.problem ? warn : mint
    const blades = [0, 1, 2].map(i => {
      const y = 42 + i * 15
      return rect(13, y, 48, 12, violet, 3) + dot(19, y + 6, 2.2, bg) + rect(27, y + 4, 28, 4, bg, 1)
    }).join('')
    const hasNet = !!(u.wlan || u.lan)
    const rightWire = hasNet
      ? path('M120 128H180V141', violet, 2)
      : '<path d="M120 128H180V141" fill="none" stroke="#c5bcd2" stroke-dasharray="4 4" stroke-width="1.8"/>'
    const rightNode = u.wlan
      ? glyph('wifi', 168, 142, 24, violet) + mid(180, 182, 'Wi-Fi', 14, violet, 720) +
        mid(180, 203, u.wlan.clients + ' cli', 18, WHITE, 750) + mid(180, 222, fmtMbps(u.wlan.down) + ' Mb/s', 13.5, violet, 660)
      : u.lan
      ? glyph('net', 168, 142, 24, violet) + mid(180, 182, 'LAN', 14, violet, 720) +
        mid(180, 203, fmtMbps(u.lan.down), 18, WHITE, 750) + mid(180, 222, 'rx Mb/s', 13.5, violet, 660)
      : glyph('offline', 168, 142, 24, violet) + mid(180, 182, 'Wi-Fi', 14, violet, 720) +
        mid(180, 203, 'No data', 16, WHITE, 680) + mid(180, 222, 'Check AP', 13.5, violet, 620)
    return rect(0, 0, 240, 240, bg) +
      blades +
      txt(74, 58, u.host, 18, WHITE, 740) +
      txt(74, 80, `CPU ${u.cpu}%`, 13.5, violet, 720) + right(227, 80, `RAM ${u.ram}%`, 13.5, violet, 720) +
      glyph('array', 12, 94, 18, gold) + txt(36, 109, 'Array', 15, WHITE, 660) + right(227, 109, tbStr, 15, gold, 720) +
      path('M120 117V128H60V141', c, 2) + rightWire + dot(120, 128, 3.8, WHITE) +
      glyph('docker', 48, 142, 24, c) + mid(60, 182, 'Docker', 14, c, 720) +
      mid(60, 203, `${u.running}/${u.total}`, 18.5, WHITE, 770) +
      mid(60, 222, u.problem && u.problem_label ? u.problem_label : 'running', 13.5, c, 650) +
      rightNode
  }

  const bg = '#f1f4ea', teal = '#006550', blue = '#1b4baf', red = '#a9370f'
  if (!u) return renderMissing(false, bg, teal, INK, stale)
  const net = u.wlan || u.lan
  const netBlock = net
    ? glyph(u.wlan ? 'wifi' : 'net', 12, 117, 18, teal) +
      txt(35, 132, u.wlan ? `${u.wlan.clients} cli` : 'LAN', 14, INK, 720) +
      trace(net.rx, 121, 113, 104, 24, net.bound || 50, teal, 2, true) +
      trace(net.tx, 121, 113, 104, 24, net.bound || 50, red, 1.9, false) +
      glyph('down', 12, 147, 16, teal, 2.8) + txt(32, 162, fmtMbps(net.down), 17, teal, 770) +
      glyph('up', 94, 147, 16, red, 2.8) + txt(114, 162, fmtMbps(net.up), 17, red, 770) +
      right(227, 161, 'Mbps', 13.5, INK, 640)
    : glyph('offline', 12, 132, 18, red) + txt(38, 147, 'Check Wi-Fi feed', 14.5, INK, 660)
  return rect(0, 0, 240, 240, bg) +
    glyph('cpu', 12, 47, 17, teal) + txt(33, 61, 'CPU', 13.5, teal, 750) + right(111, 62, u.cpu + '%', 17, INK, 790) +
    rect(120, 67, 107, 1, '#b7c5be') + trace(u.history.cpu, 121, 42, 104, 24, 100, teal, 2, true, true) +
    glyph('ram', 12, 82, 17, blue) + txt(33, 96, 'RAM', 13.5, blue, 750) + right(111, 97, u.ram + '%', 17, INK, 790) +
    rect(120, 102, 107, 1, '#b7c5be') + trace(u.history.ram, 121, 77, 104, 24, 100, blue, 2, true, true) +
    netBlock +
    rect(12, 173, 216, 1, '#afbbb7') +
    glyph('array', 12, 181, 17, INK) + txt(35, 195, 'Array', 14, INK, 700) + right(227, 195, tbStr, 14.5, INK, 740) +
    glyph('docker', 12, 206, 17, u.problem ? red : INK) +
    txt(35, 220, u.problem && u.problem_label ? u.problem_label : 'Docker', 14, u.problem ? red : INK, 700) +
    right(227, 221, `${u.running}/${u.total}`, 17, INK, 750)
}

export function renderHomelabFaceInnerSvg(layout, telemetry, portStatus = null) {
  const stale = portStatus?.issue === 'stale' || !!telemetry?.stale
  let body = ''
  if (isBambuFaceLayout(layout)) {
    const d = normalizeBambuTelemetry(telemetry)
    body = renderBambuBody(layout, d, stale)
  } else {
    const u = normalizeUnraidTelemetry(telemetry)
    body = renderUnraidBody(layout, u, stale)
  }
  return body + renderMiniPortBarSvg(portStatus)
}
