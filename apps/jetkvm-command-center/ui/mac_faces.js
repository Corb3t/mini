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
  offline: 'M3 3l18 18M5 6a10 10 0 0 0-3 2m6-3a14 14 0 0 1 14 3M5 12a11 11 0 0 1 6-2m5 1 3 1M9 16a6 6 0 0 1 6 0M12 20h.1',
  check: 'M4 12.5l5.5 5.5L20 6.5',
  cross: 'M5.5 5.5l13 13M18.5 5.5l-13 13',
  user: 'M12 4.5a3.7 3.7 0 1 1 0 7.4a3.7 3.7 0 0 1 0-7.4ZM4.5 20c.8-3.8 3.6-5.7 7.5-5.7s6.7 1.9 7.5 5.7',
  clock: 'M12 3a9 9 0 1 1 0 18a9 9 0 0 1 0-18ZM12 7.5v5l3.5 2',
  pulse: 'M2 12h4.5l2.5-6.5l4.2 13l2.6-6.5H22'
}

export function renderMiniPortBarSvg(portStatus, offsetX = 0) {
  const s = portStatus || {}
  const barInk = '#f6f8ff'
  const okCol = '#64f5ba'
  const badCol = '#ff9374'
  const actCol = '#7cd8ff'
  const muteCol = '#a6b2c6'

  const video = s.video === true ? 1 : s.video === false ? 0 : -1
  const usb = s.usb === true ? 1 : s.usb === false ? 0 : -1
  const sessions = s.sessions == null ? -1 : Math.max(0, Math.min(99, Math.round(Number(s.sessions))))
  const issue = s.issue === 'offline' ? 'offline' : s.issue === 'stale' ? 'stale' : null

  const hdmiW = 40
  const usbW = 31
  const badgeW = 14
  const sessTxt = sessions < 0 ? '?' : String(sessions)
  const sessW = 15 + 4 + (sessTxt.length > 1 ? 16 : 9)
  const gap = issue ? 9 : 12
  const issueW = issue ? 16 : 0
  const totalW = (hdmiW + 4 + badgeW) + gap + (usbW + 4 + badgeW) + gap + sessW + (issue ? 8 + issueW : 0)
  let x = Math.max(12, Math.round((240 - totalW) / 2) + offsetX)

  const badge = (bx, state) => {
    if (state === 1) return glyphIcon('check', bx, 11, 14, okCol, 2.8)
    if (state === 0) return glyphIcon('cross', bx, 11, 14, badCol, 2.8)
    return mid(bx + 6, 23, '?', 15, muteCol, 760)
  }

  let out = rect(0, 0, 240, 36, '#1b2330') + rect(0, 35, 240, 1, '#3d4a57')
  out += text(x, 23, 'HDMI', 14.5, barInk, 700, 'start', 0.2)
  out += badge(x + hdmiW + 4, video)
  x += hdmiW + 4 + badgeW + gap

  out += text(x, 23, 'USB', 14.5, barInk, 700, 'start', 0.2)
  out += badge(x + usbW + 4, usb)
  x += usbW + 4 + badgeW + gap

  const sessCol = sessions < 0 ? muteCol : sessions > 0 ? actCol : barInk
  out += glyphIcon('user', x, 10, 15, sessCol, 2.3)
  out += text(x + 19, 23, sessTxt, 14.5, sessCol, 700)
  x += sessW

  if (issue === 'stale') {
    out += glyphIcon('clock', x + 10, 10, 15, muteCol, 2.2)
  } else if (issue === 'offline') {
    out += glyphIcon('offline', x + 10, 10, 15, muteCol, 2.2)
  }
  return out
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

function missingFace(bg, portBar, fg = WHITE, stale = false) {
  return rect(0, 0, 240, 240, bg) +
    portBar +
    glyphIcon('pulse', 102, 66, 36, '#a6b2c6', 2.2) +
    mid(120, 128, 'Mac data unavailable', 19.5, fg, 760, -0.5) +
    mid(120, 156, stale ? 'Last update stale' : 'No current reading', 15, '#a6b2c6', 540) +
    mid(120, 194, 'Check the network', 15, '#e8bc6a', 600)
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

function scaleNetBound(peak) {
  if (peak <= 0.8) return 1
  if (peak <= 1.8) return 2
  return Math.max(5, Math.ceil(peak / 5) * 5)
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
    bound: Number(raw.bound ?? scaleNetBound(Math.max(0.1, ...hDown, ...hUp))),
    netBound: Number(raw.netBound ?? raw.net_bound ?? scaleNetBound(Math.max(0.1, ...hNet))),
    agentBound: Math.max(4, Number(raw.agentBound ?? raw.agent_bound ?? Math.max(4, ...hAgents))),
    history: { cpu: hCpu, ram: hRam, down: hDown, up: hUp, net: hNet, agents: hAgents, calls: hCalls }
  }
}

function dial(x, key, n, c) {
  const a = -225
  const cy = 84
  const r = 36
  const pt = (ang, rad) => [x + rad * Math.cos((ang * Math.PI) / 180), cy + rad * Math.sin((ang * Math.PI) / 180)]
  const arc = (amt, col) =>
    `<circle cx="${x}" cy="${cy}" r="${r}" fill="none" stroke="${col}" stroke-width="8.5" stroke-dasharray="${2 * Math.PI * r * amt * 0.75} ${2 * Math.PI * r}" stroke-linecap="round" transform="rotate(${a} ${x} ${cy})"/>`
  return arc(1, '#2d364e') + arc(n / 100, c) +
    repeat(11, i => line(...pt(a + i * 27, 26), ...pt(a + i * 27, 29), i * 10 <= n ? c : '#64718a', 1.4)) +
    glyphIcon(key, x - 9, 62, 18, c) +
    mid(x, 100, n + '%', n === 100 ? 19 : 22, WHITE, 760, -1.1) +
    mid(x, 125, key.toUpperCase(), 14.5, c, 750)
}

function bot(t, n) {
  const blink = t % 9 === 6 || !n
  return '<g transform="translate(13 44) scale(0.84)">' +
    rect(27, 5, 4, 10, '#cea4ff') + rect(24, 1, 10, 8, '#ff90ca', 2) + rect(0, 24, 58, 15, '#cea4ff', 3) +
    rect(5, 12, 48, 35, '#cea4ff', 8) + rect(10, 18, 38, 23, '#1a1029', 5) +
    [17, 34].map(x => rect(x, blink ? 29 : 24, 7, blink ? 3 : 11, '#6de8f5', 2)).join('') +
    rect(15, 47, 7, 4, '#cea4ff') + rect(36, 47, 7, 4, '#cea4ff') + '</g>'
}

export function renderMacFaceInnerSvg(layout, rawData, tick = 0, portStatus = null) {
  const stale = portStatus?.issue === 'stale' || !!rawData?.stale
  const d = normalizeMacTelemetry(rawData, tick)
  const portBar = renderMiniPortBarSvg(portStatus)
  if (layout === 'twin_dials') {
    const bg = '#101525'
    if (!d) return missingFace(bg, portBar, WHITE, stale)
    const net = trace(d.history.down, 14, 134, 212, 24, d.bound, '#6bbaff', 2.0, true) +
      trace(d.history.up, 14, 134, 212, 24, d.bound, '#ffcc65', 2.0) +
      glyphIcon('down', 11, 166, 18, '#6bbaff', 2.8) + text(34, 181, fmt1(d.down), 18, '#6bbaff', 740, 'start', -0.6) +
      glyphIcon('up', 99, 166, 18, '#ffcc65', 2.8) + text(121, 181, fmt1(d.up), 18, '#ffcc65', 740, 'start', -0.6) +
      right(228, 180, 'MB/s', 13.5, MUTE)
    const mcp = glyphIcon('mcp', 12, 204, 22, '#50efd1') + text(41, 221, 'MCP', 17, WHITE, 740) + right(228, 221, agentLabel(d.agents), 20, WHITE, 700, -0.7)
    return rect(0, 0, 240, 240, bg) + portBar + dial(63, 'cpu', d.cpu, '#50efd1') + dial(177, 'ram', d.ram, '#ff839b') + net + line(12, 193.5, 228, 193.5, '#34405a') + mcp
  }
  if (layout === 'channels') {
    const bg = '#172d83'
    if (!d) return missingFace(bg, portBar, WHITE, stale)
    const rows = [
      ['cpu', 'CPU', d.cpu + '%', d.history.cpu, 100, '#82f5ff'],
      ['ram', 'RAM', d.ram + '%', d.history.ram, 100, '#ffe492'],
      ['net', 'NET TOTAL', fmt1(d.net) + ' MB/s', d.history.net, d.netBound, '#93ffbc'],
      ['mcp', 'MCP', agentLabel(d.agents), d.history.agents, d.agentBound, '#ffbaf0']
    ]
    return rect(0, 0, 240, 240, bg) + portBar + rows.map(([key, label, value, a, max, c], i) => {
      const y = 36 + 50 * i
      return (i ? line(12, y + 0.5, 228, y + 0.5, '#4054a1') : '') +
        glyphIcon(key, 12, y + 6, 16, c) + text(33, y + 20, label, i === 2 ? 11.5 : 14, c, 760) +
        text(12, y + 40, value, i < 2 ? 21 : i === 2 ? (d.net >= 100 ? 14 : 15.5) : 17.5, WHITE, 760, 'start', -0.6) +
        line(111, y + 38.5, 225, y + 38.5, '#5165ae') +
        trace(a, 112, y + 7, 113, 30, max, c, 2.0, true, i === 3, true)
    }).join('')
  }
  if (layout === 'traffic') {
    const bg = '#081b1d'
    if (!d) return missingFace(bg, portBar, WHITE, stale)
    const h = d.history
    const net = glyphIcon('down', 10, 44, 18, '#68fbe0', 3) + text(33, 60, fmt1(d.down), d.down >= 100 ? 19 : 22, '#68fbe0', 760, 'start', -0.8) +
      mid(120, 58, 'MB/s', 13, '#aac4c5', 660) + glyphIcon('up', 145, 44, 18, '#ffdc65', 3) + right(229, 60, fmt1(d.up), d.up >= 100 ? 19 : 22, '#ffdc65', 760, -0.8) +
      bars(bins(h.down, 2, true), 12, 68, 216, 36, '#68fbe0', d.bound, 2, false, 1.5) +
      line(12, 107, 228, 107, '#658888', 1) + bars(bins(h.up, 2, true), 12, 110, 216, 35, '#ffdc65', d.bound, 2, true, 1.5)
    const load = (x, key, n, col) =>
      glyphIcon(key, x, 155, 17, col) + text(x + 20, 169, key.toUpperCase(), 13.5, WHITE, 670) +
      right(x + 101, 170, n + '%', n === 100 ? 15.5 : 17.5, WHITE, 730, -0.9) + rect(x, 178, 100, 7, '#294448', 2) + rect(x, 178, n, 7, col, 2)
    const mcp = glyphIcon('mcp', 12, 205, 21, '#68fbe0') + text(40, 222, 'MCP', 16.5, WHITE, 720) + right(227, 222, agentLabel(d.agents), 19.5, WHITE, 710, -0.4)
    return rect(0, 0, 240, 240, bg) + portBar + net + load(12, 'cpu', d.cpu, '#a7c8ff') + load(128, 'ram', d.ram, '#eba4ff') + line(12, 195.5, 228, 195.5, '#2c494e') + mcp
  }
  if (layout === 'agent_watch') {
    const bg = '#1a1029'
    if (!d) return missingFace(bg, portBar, WHITE, stale)
    const h = d.history
    const mcp = bot(d.tick, d.agents) + text(75, 57, 'MCP', 15, '#cea4ff', 800) + right(228, 57, '60 s', 13.5, '#c5b2d6', 600) +
      text(74, 83, agentLabel(d.agents), d.agents >= 10 ? 24 : 27, WHITE, 760, 'start', -1.0) +
      text(13, 113, d.calls + ' calls', 18.5, '#ff90ca', 720, 'start', -0.5) +
      line(115, 112.5, 227, 112.5, '#493454') + bars(bins(h.calls, 3), 115, 93, 112, 20, '#ff90ca', undefined, 2)
    const row = (y, key, value, c) =>
      glyphIcon(key, 12, y, 19, c) + text(38, y + 15, key.toUpperCase(), 15, WHITE, 700) + meter(86, y + 2, 76, 13, value, c, '#423157', 14, 2) + right(228, y + 16, value + '%', value === 100 ? 18 : 20, WHITE, 720, -0.9)
    const net = glyphIcon('down', 12, 206, 18, '#6de8f5', 3) + text(35, 221, fmt1(d.down), 18, '#6de8f5', 710, 'start', -0.7) +
      glyphIcon('up', 101, 206, 18, '#6de8f5', 3) + text(123, 221, fmt1(d.up), 18, '#6de8f5', 710, 'start', -0.7) + right(228, 220, 'MB/s', 13.5, '#d6c3e3')
    return rect(0, 0, 240, 240, bg) + portBar + mcp + rect(13, 126, 214, 1, '#493454') + row(138, 'cpu', d.cpu, '#ffe08d') + row(172, 'ram', d.ram, '#cea4ff') + net
  }
  if (layout === 'mosaic') {
    const colors = ['#d8ff5e', '#b9abff', '#6ce0ff', '#ff9e64']
    if (!d) return missingFace('#090e15', portBar, WHITE, stale)
    const h = d.history
    const tile = (i, key, n, unit, plot) => {
      const x = (i % 2) * 121
      const y = 36 + (i > 1 ? 103 : 0)
      return `<g transform="translate(${x} ${y})">` + rect(0, 0, 119, 101, colors[i]) +
        glyphIcon(key, 11, 7, 17, INK, 2.5) + text(32, 21, i === 2 ? 'NET TOTAL' : key.toUpperCase(), i === 2 ? 12 : 14.5, INK, 780) +
        text(10, unit ? 48 : 54, n, unit ? (n.length >= 5 ? 25 : 28) : (n.length === 4 ? 30 : 34), INK, 800, 'start', -1.6) +
        (unit ? text(11, 63, unit, 13, INK, 650) : '') + plot + '</g>'
    }
    const ram = repeat(50, i => rect(10 + (i % 10) * 9.5, 63 + Math.floor(i / 10) * 5.8, 7.2, 4.1, INK, 0.8, i < Math.round(d.ram / 2) ? 1 : 0.2))
    const baseRule = `<path d="M10 87.5L105 87.5" stroke="${INK}" stroke-opacity=".24" stroke-width="1"/>`
    return rect(0, 0, 240, 240, INK) + portBar +
      tile(0, 'cpu', d.cpu + '%', '', bars(bins(h.cpu, 3, true), 12, 62, 95, 29, INK, 100, 1.5)) +
      tile(1, 'ram', d.ram + '%', '', ram) +
      tile(2, 'net', fmt1(d.net), 'MB/s', baseRule + trace(h.net, 10, 68, 95, 20, d.netBound, INK, 2.1, true)) +
      tile(3, 'mcp', String(d.agents), plural(d.agents), baseRule + trace(h.agents, 10, 68, 95, 20, d.agentBound, INK, 2.2, true, true))
  }
  const bg = '#090e15'
  if (!d) return missingFace(bg, portBar, WHITE, stale)
  const h = d.history
  const cpu = glyphIcon('cpu', 12, 46, 19, '#c4ff53') + text(37, 61, 'CPU', 17, '#c4ff53', 760) + text(78, 60, '60 s', 12.5, MUTE, 600) +
    right(228, 68, d.cpu + '%', 38, WHITE, 760, -2.0) +
    repeat(3, i => line(13, 78 + i * 19, 227, 78 + i * 19, '#29323c')) +
    repeat(7, i => line(13 + i * 35.6, 78, 13 + i * 35.6, 116, '#1a2528')) +
    trace(h.cpu, 13, 76, 212, 40, 100, '#c4ff53', 2.3, true, false, true)
  const ram = glyphIcon('ram', 12, 127, 19, '#ffab78') + text(37, 142, 'RAM', 15, WHITE, 680) +
    meter(85, 130, 78, 12, d.ram, '#ffab78', '#392c29', 14, 2) + right(228, 143, d.ram + '%', d.ram === 100 ? 18 : 20, WHITE, 720, -0.7)
  const net = glyphIcon('down', 11, 166, 18, '#63dbff', 3) + text(34, 181, fmt1(d.down), d.down >= 100 ? 18 : 20, '#63dbff', 730, 'start', -0.6) +
    glyphIcon('up', 100, 166, 18, '#63dbff', 3) + text(123, 181, fmt1(d.up), d.up >= 100 ? 18 : 20, '#63dbff', 730, 'start', -0.6) + right(228, 180, 'MB/s', 13.5, MUTE)
  const mcp = glyphIcon('mcp', 11, 206, 21, '#c9a2ff') + text(38, 222, 'MCP', 15.5, WHITE, 680) +
    line(84, 220.5, 128, 220.5, '#3d3154') +
    trace(h.agents, 84, 206, 44, 15, d.agentBound, '#c9a2ff', 1.6, true, true) + right(228, 222, agentLabel(d.agents), 17.5, '#c9a2ff', 710, -0.5)
  return rect(0, 0, 240, 240, bg) + portBar + cpu + ram + line(13, 154.5, 227, 154.5, '#29323c') + net + line(13, 194.5, 227, 194.5, '#29323c') + mcp
}
