export const MAC_FACE_META = [
  { id: 'pulse', num: '01', name: 'Pulse', summary: 'CPU trace, RAM & Net', guide: 'CPU 60s trace, RAM meter, download/upload MB/s, and MCP agent steps.' },
  { id: 'twin_dials', num: '02', name: 'Twin Dials', summary: 'CPU & RAM arc gauges', guide: 'CPU and RAM 270-degree arc gauges over dual download/upload traces.' },
  { id: 'channels', num: '03', name: 'Channels', summary: 'Four 60s telemetry lanes', guide: 'Four aligned 60-second telemetry lanes for CPU, RAM, total network, and MCP.' },
  { id: 'traffic', num: '04', name: 'Traffic', summary: 'Up/down network bars', guide: 'Bi-directional download/upload bars over CPU, RAM, and MCP agent status.' },
  { id: 'agent_watch', num: '05', name: 'Agent Watch', summary: 'MCP bot & call histogram', guide: 'MCP agent bot, 60-second tool call histogram, CPU/RAM meters, and network.' },
  { id: 'mosaic', num: '06', name: 'Mosaic', summary: 'Four high-contrast tiles', guide: 'Four full-bleed color tiles with CPU bars, 50-cell RAM matrix, network, and MCP.' }
]

export const MAC_FACE_IDS = new Set(MAC_FACE_META.map(m => m.id))

export function isMacFaceLayout(layout) {
  return typeof layout === 'string' && MAC_FACE_IDS.has(layout)
}

export function normalizeMacFaceId(raw) {
  const clean = String(raw || '').trim().toLowerCase().replace(/^mac_/, '')
  return MAC_FACE_IDS.has(clean) ? clean : 'pulse'
}

export function macFaceMeta(layout) {
  return MAC_FACE_META.find(m => m.id === layout) || MAC_FACE_META[0]
}

const WHITE = '#f6f9fc'
const MUTE = '#a1b1bf'
const INK = '#11151c'

const fmt1 = n => Number(n || 0).toFixed(1)
const rect = (x, y, w, h, c, r = 0, opacity = 1) =>
  `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${r}" fill="${c}" opacity="${opacity}"/>`
const line = (x, y, X, Y, c, w = 1) =>
  `<path d="M${x} ${y}L${X} ${Y}" stroke="${c}" stroke-width="${w}" fill="none"/>`
const path = (d, c, w = 2, fill = 'none', cap = 'round') =>
  `<path d="${d}" stroke="${c}" stroke-width="${w}" fill="${fill}" stroke-linecap="${cap}" stroke-linejoin="round"/>`
const dot = (x, y, r, c) => `<circle cx="${x}" cy="${y}" r="${r}" fill="${c}"/>`
const text = (x, y, s, size, c = WHITE, weight = 650, align = 'start', spacing = 0) =>
  `<text x="${x}" y="${y}" font-size="${size}" fill="${c}" font-weight="${weight}" text-anchor="${align}" letter-spacing="${spacing}">${s}</text>`
const right = (x, y, s, size, c, w, ls) => text(x, y, s, size, c, w, 'end', ls)
const mid = (x, y, s, size, c, w, ls) => text(x, y, s, size, c, w, 'middle', ls)
const repeat = (n, f) => Array.from({ length: n }, (_, i) => f(i)).join('')
const plural = n => (Number(n) === 1 ? 'agent' : 'agents')
const agentLabel = n => `${Number(n || 0)} ${plural(n)}`

const GLYPHS = {
  cpu: 'M6 4h12q2 0 2 2v12q0 2-2 2H6q-2 0-2-2V6q0-2 2-2ZM9 9h6v6H9zM8 1v3m8-3v3M8 20v3m8-3v3M1 8h3m-3 8h3M20 8h3m-3 8h3',
  ram: 'M2 5h20v12H2zM5 17v3m4-3v3m6-3v3m4-3v3M7 9v4m5-4v4m5-4v4',
  net: 'M7 3v17m-5-5 5 5 5-5M17 21V4m-5 5 5-5 5 5',
  down: 'M12 2v19M4 13l8 8 8-8',
  up: 'M12 22V3m-8 8 8-8 8 8',
  mcp: 'M7 6h10q4 0 4 4v6q0 4-4 4H7q-4 0-4-4v-6q0-4 4-4ZM12 6V2h2M9 12v2m6-2v2M1 12v3m22-3v3',
  offline: 'M3 3l18 18M5 6a10 10 0 0 0-3 2m6-3a14 14 0 0 1 14 3M5 12a11 11 0 0 1 6-2m5 1 3 1M9 16a6 6 0 0 1 6 0M12 20h.1'
}

function glyphIcon(name, x, y, s, c = WHITE, stroke = 2.2) {
  return `<g transform="translate(${x} ${y}) scale(${s / 24})" color="${c}">${path(GLYPHS[name], 'currentColor', stroke)}</g>`
}

function meter(x, y, w, h, n, c, track, count = 14, gap = 2) {
  const step = (w + gap) / count
  return repeat(count, i => {
    const v = Math.min(1, Math.max(0, (n * count) / 100 - i))
    const left = x + step * i
    return rect(left, y, step - gap, h, track, 1) + (v ? rect(left, y, (step - gap) * v, h, c, 1) : '')
  })
}

function bins(arr, k, average = false) {
  const out = []
  for (let i = 0; i + k <= arr.length; i += k) {
    let sum = 0
    for (let j = 0; j < k; j++) sum += Number(arr[i + j] || 0)
    out.push(average ? sum / k : sum)
  }
  return out
}

function bars(a, x, y, w, h, c, max = Math.max(1, ...a), gap = 2, flip = false, r = 1) {
  if (!a.length) return ''
  const step = (w + gap) / a.length
  return repeat(a.length, i => {
    const v = Math.round((Number(a[i] || 0) * h) / Math.max(0.001, max))
    return !v ? '' : rect(x + i * step, flip ? y : y + h - v, step - gap, v, c, r)
  })
}

function trace(a, x, y, w, h, max, c, sw = 2, area = false, steps = false, end = false) {
  if (!a.length) return ''
  const denom = Math.max(1, a.length - 1)
  const scale = Math.max(0.001, max)
  const px = i => +((x + (w * i) / denom).toFixed(2))
  const py = v => +((y + h - (Math.max(0, Math.min(scale, Number(v || 0))) * h) / scale).toFixed(2))
  const points = a.map((v, i) => (!i ? 'M' + x + ' ' + py(v) : steps ? 'H' + px(i) + 'V' + py(v) : 'L' + px(i) + ' ' + py(v))).join('')
  return (area ? `<path d="${points}V${y + h}H${x}Z" fill="${c}" fill-opacity=".17"/>` : '') +
    path(points, c, sw) + (end ? dot(x + w, py(a.at(-1)), sw + 1.2, c) : '')
}

function missingFace(bg, accent, fg = WHITE) {
  const rows = ['cpu', 'ram', 'net', 'mcp'].map((key, i) => {
    const x = 13 + (i % 2) * 111
    const y = 133 + Math.floor(i / 2) * 49
    return glyphIcon(key, x, y, 20, accent) + text(x + 26, y + 16, key.toUpperCase(), 15, fg, 740) + right(x + 95, y + 16, '–', 19, fg)
  }).join('')
  return rect(0, 0, 240, 240, bg) +
    glyphIcon('offline', 102, 14, 36, accent) +
    mid(120, 77, 'No Mac data', 23, fg, 780, -0.8) +
    mid(120, 101, 'Reconnect the Mac mini', 15, fg, 550) +
    rows
}

function pad60(arr, fill) {
  const src = Array.isArray(arr) && arr.length ? arr.map(v => Number(v || 0)) : [Number(fill || 0)]
  if (src.length >= 60) return src.slice(-60)
  return [...Array(60 - src.length).fill(src[0]), ...src]
}

export function demoMacTelemetry(t = 0) {
  const clamp = (x, lo, hi) => Math.min(hi, Math.max(lo, x))
  const dec = x => +x.toFixed(1)
  const noise = i => { const n = Math.sin(i * 31.27 + 17.1) * 9931; return n - Math.floor(n) }
  const burst = (i, c, w) => Math.max(0, 1 - Math.abs(c - i) / w)
  const sample = tick => {
    if (!tick) return [42, 68, 12.4, 2.8, 2, 1]
    const i = ((tick % 60) + 60) % 60
    const rand = salt => noise(tick + salt + 21)
    const load = 0.6 * burst(i, 8, 4) + 0.95 * burst(i, 23, 7) + 0.7 * burst(i, 37, 3) + 0.75 * burst(i, 52, 7)
    const net = 0.6 * burst(i, 13, 8) + 0.9 * burst(i, 27, 6) + 0.8 * burst(i, 45, 6) + 0.57 * burst(i, 56, 5)
    const cpu = Math.round(clamp(13 + load * 65 + rand(4) * 24 - 5, 5, 100))
    const ram = Math.round(clamp(65 + Math.sin(tick / 8) * 3 + load * 6 + rand(6) * 2, 0, 100))
    const down = dec(clamp(1 + net * 16 + rand(5) * 5, 0, 119))
    const up = dec(clamp(0.5 + load * 7 + rand(8) * 2, 0, 116))
    const agents = Math.floor(clamp(1 + Math.floor((load + net) * 2) + Math.floor(1.2 * Math.sin(tick / 4)), 0, 12))
    const calls = Math.floor(rand(15) * 0.9 + load * 0.85 + net * 0.53)
    return [cpu, ram, down, up, agents, calls]
  }
  const series = Array.from({ length: 60 }, (_, i) => sample(t + i - 59))
  const [cpu, ram, down, up, agents] = series.at(-1)
  const ch = k => series.map(r => r[k])
  const hDown = ch(2)
  const hUp = ch(3)
  const hNet = series.map(r => dec(r[2] + r[3]))
  const hCalls = ch(5)
  const hAgents = ch(4)
  return {
    cpu,
    ram,
    down,
    up,
    net: dec(down + up),
    agents,
    calls: hCalls.reduce((s, x) => s + x, 0),
    tick: t,
    bound: Math.max(5, Math.ceil(Math.max(...hDown, ...hUp) / 5) * 5),
    netBound: Math.max(5, Math.ceil(Math.max(...hNet) / 5) * 5),
    agentBound: Math.max(4, ...hAgents),
    history: { cpu: ch(0), ram: ch(1), down: hDown, up: hUp, net: hNet, agents: hAgents, calls: hCalls }
  }
}

export function normalizeMacTelemetry(raw, fallbackTick = 0) {
  if (!raw || raw.missing) return null
  const cpu = Math.max(0, Math.min(100, Math.round(Number(raw.cpu ?? 0))))
  const ram = Math.max(0, Math.min(100, Math.round(Number(raw.ram ?? 0))))
  const down = Math.max(0, Number(raw.down ?? raw.netDown ?? 0))
  const up = Math.max(0, Number(raw.up ?? raw.netUp ?? 0))
  const net = Number(raw.net ?? raw.netTotal ?? +(down + up).toFixed(1))
  const agents = Math.max(0, Math.round(Number(raw.agents ?? 0)))
  const calls = Math.max(0, Math.round(Number(raw.calls ?? raw.mcpCalls ?? 0)))
  const h = raw.history || {}
  const hCpu = pad60(h.cpu, cpu)
  const hRam = pad60(h.ram, ram)
  const hDown = pad60(h.down || h.netDown, down)
  const hUp = pad60(h.up || h.netUp, up)
  const hNet = Array.isArray(h.net || h.netTotal) && (h.net || h.netTotal).length ? pad60(h.net || h.netTotal, net) : hDown.map((v, i) => +(v + hUp[i]).toFixed(1))
  const hAgents = pad60(h.agents || h.mcp, agents)
  const hCalls = pad60(h.calls || h.mcpCalls, 0)
  return {
    cpu,
    ram,
    down,
    up,
    net,
    agents,
    calls,
    tick: Number(raw.tick ?? fallbackTick),
    bound: Math.max(5, Number(raw.bound ?? Math.ceil(Math.max(0.1, ...hDown, ...hUp) / 5) * 5)),
    netBound: Math.max(5, Number(raw.netBound ?? raw.net_bound ?? Math.ceil(Math.max(0.1, ...hNet) / 5) * 5)),
    agentBound: Math.max(4, Number(raw.agentBound ?? raw.agent_bound ?? Math.max(4, ...hAgents))),
    history: { cpu: hCpu, ram: hRam, down: hDown, up: hUp, net: hNet, agents: hAgents, calls: hCalls }
  }
}

function dial(x, key, n, c) {
  const a = -225
  const cy = 61
  const r = 44
  const pt = (ang, rad) => [x + rad * Math.cos((ang * Math.PI) / 180), cy + rad * Math.sin((ang * Math.PI) / 180)]
  const arc = (amt, col) =>
    `<circle cx="${x}" cy="${cy}" r="${r}" fill="none" stroke="${col}" stroke-width="10" stroke-dasharray="${2 * Math.PI * r * amt * 0.75} ${2 * Math.PI * r}" stroke-linecap="round" transform="rotate(${a} ${x} ${cy})"/>`
  return arc(1, '#2d364e') + arc(n / 100, c) +
    repeat(11, i => line(...pt(a + i * 27, 33), ...pt(a + i * 27, 36), i * 10 <= n ? c : '#64718a', 1.5)) +
    glyphIcon(key, x - 10, 34, 20, c) +
    mid(x, 79, n + '%', n === 100 ? 21 : 26, WHITE, 760, -1.3) +
    mid(x, 108, key.toUpperCase(), 16, c, 750)
}

function bot(t, n) {
  const blink = t % 9 === 6 || !n
  return '<g transform="translate(13 11)">' +
    rect(27, 5, 4, 10, '#cea4ff') + rect(24, 1, 10, 8, '#ff90ca', 2) + rect(0, 24, 58, 15, '#cea4ff', 3) +
    rect(5, 12, 48, 35, '#cea4ff', 8) + rect(10, 18, 38, 23, '#1a1029', 5) +
    [17, 34].map(x => rect(x, blink ? 29 : 24, 7, blink ? 3 : 11, '#6de8f5', 2)).join('') +
    rect(15, 47, 7, 4, '#cea4ff') + rect(36, 47, 7, 4, '#cea4ff') + '</g>'
}

export function renderMacFaceInnerSvg(layout, rawData, tick = 0) {
  const d = normalizeMacTelemetry(rawData, tick)
  if (layout === 'twin_dials') {
    const bg = '#101525'
    if (!d) return missingFace(bg, '#50efd1')
    const net = trace(d.history.down, 14, 121, 212, 29, d.bound, '#6bbaff', 2.1, true) +
      trace(d.history.up, 14, 121, 212, 29, d.bound, '#ffcc65', 2.1) +
      glyphIcon('down', 11, 158, 19, '#6bbaff', 2.8) + text(35, 174, fmt1(d.down), 19, '#6bbaff', 740, 'start', -0.6) +
      glyphIcon('up', 99, 158, 19, '#ffcc65', 2.8) + text(122, 174, fmt1(d.up), 19, '#ffcc65', 740, 'start', -0.6) +
      right(228, 173, 'MB/s', 14, MUTE)
    const mcp = glyphIcon('mcp', 12, 200, 24, '#50efd1') + text(43, 219, 'MCP', 18, WHITE, 740) + right(228, 219, agentLabel(d.agents), 21, WHITE, 700, -0.7)
    return rect(0, 0, 240, 240, bg) + dial(63, 'cpu', d.cpu, '#50efd1') + dial(177, 'ram', d.ram, '#ff839b') + net + line(12, 187.5, 228, 187.5, '#34405a') + mcp
  }
  if (layout === 'channels') {
    const bg = '#172d83'
    if (!d) return missingFace(bg, '#a6f6ff')
    const rows = [
      ['cpu', 'CPU', d.cpu + '%', d.history.cpu, 100, '#82f5ff'],
      ['ram', 'RAM', d.ram + '%', d.history.ram, 100, '#ffe492'],
      ['net', 'NET TOTAL', fmt1(d.net) + ' MB/s', d.history.net, d.netBound, '#93ffbc'],
      ['mcp', 'MCP', agentLabel(d.agents), d.history.agents, d.agentBound, '#ffbaf0']
    ]
    return rect(0, 0, 240, 240, bg) + rows.map(([key, label, value, a, max, c], i) => {
      const y = 60 * i
      return (i ? line(12, y + 0.5, 228, y + 0.5, '#4054a1') : '') +
        glyphIcon(key, 12, y + 9, 18, c) + text(36, y + 24, label, i === 2 ? 12 : 15, c, 760) +
        text(12, y + 50, value, i < 2 ? 25 : i === 2 ? (d.net >= 100 ? 15 : 17) : 19, WHITE, 760, 'start', -0.6) +
        line(111, y + 46.5, 226, y + 46.5, '#5165ae') +
        trace(a, 112, y + 11, 113, 35, max, c, 2.1, true, i === 3, true)
    }).join('')
  }
  if (layout === 'traffic') {
    const bg = '#081b1d'
    if (!d) return missingFace(bg, '#68fbe0')
    const h = d.history
    const net = glyphIcon('down', 10, 13, 20, '#68fbe0', 3) + text(35, 31, fmt1(d.down), d.down >= 100 ? 20 : 24, '#68fbe0', 760, 'start', -0.8) +
      mid(120, 29, 'MB/s', 13, '#aac4c5', 660) + glyphIcon('up', 145, 13, 20, '#ffdc65', 3) + right(229, 31, fmt1(d.up), d.up >= 100 ? 20 : 24, '#ffdc65', 760, -0.8) +
      bars(bins(h.down, 2, true), 12, 41, 216, 45, '#68fbe0', d.bound, 2, false, 1.5) +
      line(12, 89, 228, 89, '#658888', 1) + bars(bins(h.up, 2, true), 12, 92, 216, 45, '#ffdc65', d.bound, 2, true, 1.5)
    const load = (x, key, n, col) =>
      glyphIcon(key, x, 148, 18, col) + text(x + 21, 163, key.toUpperCase(), 14, WHITE, 670) +
      right(x + 101, 164, n + '%', n === 100 ? 16 : 18, WHITE, 730, -0.9) + rect(x, 173, 100, 8, '#294448', 2) + rect(x, 173, n, 8, col, 2)
    const mcp = glyphIcon('mcp', 12, 201, 23, '#68fbe0') + text(41, 219, 'MCP', 17, WHITE, 720) + right(227, 219, agentLabel(d.agents), 20, WHITE, 710, -0.4)
    return rect(0, 0, 240, 240, bg) + net + load(12, 'cpu', d.cpu, '#a7c8ff') + load(128, 'ram', d.ram, '#eba4ff') + line(12, 193.5, 228, 193.5, '#2c494e') + mcp
  }
  if (layout === 'agent_watch') {
    const bg = '#1a1029'
    if (!d) return missingFace(bg, '#cea4ff')
    const h = d.history
    const mcp = bot(d.tick, d.agents) + text(85, 28, 'MCP', 16, '#cea4ff', 800) + right(228, 28, '60 s', 14, '#c5b2d6', 600) +
      text(83, 61, agentLabel(d.agents), d.agents >= 10 ? 27 : 30, WHITE, 760, 'start', -1.2) +
      text(13, 97, d.calls + ' calls', 20, '#ff90ca', 720, 'start', -0.5) + bars(bins(h.calls, 3), 115, 73, 112, 24, '#ff90ca', undefined, 2)
    const row = (y, key, value, c) =>
      glyphIcon(key, 12, y, 21, c) + text(41, y + 17, key.toUpperCase(), 16, WHITE, 700) + meter(87, y + 3, 75, 15, value, c, '#423157', 14, 2) + right(228, y + 19, value + '%', value === 100 ? 19 : 21, WHITE, 720, -0.9)
    const net = glyphIcon('down', 12, 201, 20, '#6de8f5', 3) + text(37, 218, fmt1(d.down), 19, '#6de8f5', 710, 'start', -0.7) +
      glyphIcon('up', 101, 201, 20, '#6de8f5', 3) + text(124, 218, fmt1(d.up), 19, '#6de8f5', 710, 'start', -0.7) + right(228, 217, 'MB/s', 14, '#d6c3e3')
    return rect(0, 0, 240, 240, bg) + mcp + rect(13, 111, 214, 1, '#493454') + row(124, 'cpu', d.cpu, '#ffe08d') + row(162, 'ram', d.ram, '#cea4ff') + net
  }
  if (layout === 'mosaic') {
    const colors = ['#e2ff75', '#c8bcff', '#88e6ff', '#ffb38a']
    if (!d) return missingFace(colors[0], INK, INK)
    const h = d.history
    const tile = (i, key, n, unit, plot) => {
      const x = (i % 2) * 121
      const y = i > 1 ? 121 : 0
      return `<g transform="translate(${x} ${y})">` + rect(0, 0, 119, 119, colors[i]) +
        glyphIcon(key, 11, 10, 19, INK, 2.5) + text(34, 26, i === 2 ? 'NET TOTAL' : key.toUpperCase(), i === 2 ? 13 : 16, INK, 780) +
        text(10, unit ? 59 : 66, n, unit ? (n.length >= 5 ? 30 : 34) : (n.length === 4 ? 35 : 40), INK, 800, 'start', -1.8) +
        (unit ? text(12, 76, unit, 14, INK, 650) : '') + plot + '</g>'
    }
    const ram = repeat(50, i => rect(12 + (i % 10) * 9.7, 75 + Math.floor(i / 10) * 6.8, 7.4, 4.8, INK, 0.8, i < Math.round(d.ram / 2) ? 1 : 0.2))
    return rect(0, 0, 240, 240, INK) +
      tile(0, 'cpu', d.cpu + '%', '', bars(bins(h.cpu, 3, true), 12, 73, 95, 34, INK, 100, 1.5)) +
      tile(1, 'ram', d.ram + '%', '', ram) +
      tile(2, 'net', fmt1(d.net), 'MB/s', trace(h.net, 12, 82, 95, 25, d.netBound, INK, 2.2, true)) +
      tile(3, 'mcp', String(d.agents), plural(d.agents), trace(h.agents, 12, 82, 95, 25, d.agentBound, INK, 2.4, true, true))
  }
  const bg = '#090e15'
  if (!d) return missingFace(bg, '#c4ff53')
  const h = d.history
  const cpu = glyphIcon('cpu', 12, 14, 21, '#c4ff53') + text(40, 31, 'CPU', 18, '#c4ff53', 760) + text(40, 50, '60 s', 13, MUTE, 600) +
    right(228, 51, d.cpu + '%', 48, WHITE, 760, -2.6) +
    repeat(3, i => line(13, 63 + i * 22, 227, 63 + i * 22, '#29323c')) +
    repeat(7, i => line(13 + i * 35.6, 63, 13 + i * 35.6, 107, '#1a2528')) +
    trace(h.cpu, 13, 60, 212, 48, 100, '#c4ff53', 2.5, true, false, true)
  const ram = glyphIcon('ram', 12, 119, 21, '#ffab78') + text(40, 136, 'RAM', 16, WHITE, 680) +
    meter(85, 123, 78, 13, d.ram, '#ffab78', '#392c29', 14, 2) + right(228, 138, d.ram + '%', d.ram === 100 ? 19 : 21, WHITE, 720, -0.7)
  const net = glyphIcon('down', 11, 160, 20, '#63dbff', 3) + text(35, 177, fmt1(d.down), d.down >= 100 ? 19 : 22, '#63dbff', 730, 'start', -0.6) +
    glyphIcon('up', 100, 160, 20, '#63dbff', 3) + text(124, 177, fmt1(d.up), d.up >= 100 ? 19 : 22, '#63dbff', 730, 'start', -0.6) + right(228, 176, 'MB/s', 14, MUTE)
  const mcp = glyphIcon('mcp', 11, 201, 23, '#c9a2ff') + text(40, 219, 'MCP', 16, WHITE, 680) +
    trace(h.agents, 84, 201, 44, 17, d.agentBound, '#c9a2ff', 1.6, true, true) + right(228, 219, agentLabel(d.agents), 18, '#c9a2ff', 710, -0.5)
  return rect(0, 0, 240, 240, bg) + cpu + ram + line(13, 148.5, 227, 148.5, '#29323c') + net + line(13, 189.5, 227, 189.5, '#29323c') + mcp
}
