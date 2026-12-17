import { html } from 'htm/preact'

// Each plot and readout samples the same simulated second, even across previews.
function area(samples, width, height, line, fill = line) {
  const points = samples
    .map((value, i) => (width * i / (samples.length - 1)).toFixed(1) + ',' + (height * (1 - value / 100)).toFixed(1))
    .join(' ')
  return html`<g>
    <polygon points=${'0,' + height + ' ' + points + ' ' + width + ',' + height} fill=${fill} fill-opacity=${fill === line ? 0.14 : 0.8} />
    <polyline points=${points} fill="none" stroke=${line} stroke-width="2" stroke-linejoin="round" />
  </g>`
}

function gauge(x, value, label, color) {
  return html`<g transform=${'translate(' + x + ',129)'} text-anchor="middle">
    <g fill="none" stroke-width="12">
      <circle r="55" stroke="#3c4048" />
      <circle r="55" stroke=${color} stroke-linecap="round" transform="rotate(-90)"
        stroke-dasharray=${(Math.PI * 1.1 * value).toFixed(1) + ' 900'} />
    </g>
    <text y="4" font-size="27" fill="#f4f4f6" font-weight="650">${value}%</text>
    <text y="24" font-size="13" fill="#b3b7bf" font-weight="500">${label}</text>
  </g>`
}

function unraid(t) {
  const { sin, round } = Math
  const orange = '#ff7437'
  const mint = '#5ccbb9'
  const load = s => 24 + 7 * sin(s * 0.53) + 5 * sin(s * 1.93) + 28 * Math.max(0, sin(s * 0.32)) ** 8
  const inbound = s => 24.8 + 11 * sin(s * 0.44) + 5 * sin(s * 1.42) + 3 * sin(s * 2.18)
  const outbound = s => 6.4 + 2 * sin(s * 0.9) + 1.5 * sin(s * 2.4) + 8 * Math.max(0, sin(s * 0.59)) ** 6
  const history = (read, scale = 1) => Array.from({ length: 49 }, (_, i) => scale * read(t + i - 48))
  const memory = round(48 + 2.2 * sin(t * 0.14) + 0.7 * sin(t * 0.38))
  const temperature = round(45 + 1.6 * sin(t * 0.3) + 0.8 * sin(t * 0.54))
  return html`<g>
    <g transform="translate(16,342)">
      <rect x="16" y="54" width="364" height="147" fill="#25282e" />
      ${gauge(89, round(load(t)), 'CPU', orange)}
      ${gauge(272, memory, 'Memory', mint)}
      <rect x="295" y="206" width="85" height="25" fill="#25282e" />
      <text x="375" y="223" fill="#b3b7bf" font-weight="500" font-size="15" text-anchor="end">${temperature} °C</text>
      <rect x="15" y="238" width="364" height="76" fill="#25282e" />
      <path d="M18 243H375 M18 265H375 M18 287H375 M18 309H375" stroke="#3d4049" />
      <g transform="translate(18,242)">${area(history(load), 357, 67, orange)}</g>
    </g>
    <g transform="translate(860,484)" font-size="18" font-weight="620">
      <rect x="12" y="50" width="380" height="122" fill="#25282e" />
      <text x="18" y="78" fill=${mint}>↓  ${inbound(t).toFixed(1)} Mb/s</text>
      <text x="386" y="78" fill=${orange} text-anchor="end">↑  ${outbound(t).toFixed(1)} Mb/s</text>
      <path d="M18 95H386 M18 119H386 M18 143H386 M18 167H386" stroke="#3d4049" />
      <g transform="translate(18,95)">
        ${area(history(inbound, 2), 368, 72, mint)}
        ${area(history(outbound, 2), 368, 72, orange)}
      </g>
    </g>
  </g>`
}

function two(n) {
  return String(Math.floor(n)).padStart(2, '0')
}

function proxmox(t) {
  const { sin, floor } = Math
  const seconds = 4 * 3600 + 38 * 60 + 12 + t
  const uptime = (12 + floor(seconds / 86400)) + ' days ' + two((seconds / 3600) % 24) + ':' + two((seconds / 60) % 60) + ':' + two(seconds % 60)
  const cpu = s => 34.5 + 7 * sin(s * 0.51) + 6 * sin(s * 0.018) + 4 * sin(s * 2.13) + 27 * Math.max(0, sin(s * 0.037)) ** 14
  const memory = s => 68.1 + 4 * sin(s * 0.004) + 0.7 * sin(s * 0.31) + Math.max(-31, Math.min(0, s * 0.008))
  function panel(barX, graphX, read, unit, line, fill) {
    const value = read(t)
    const history = Array.from({ length: 181 }, (_, i) => (i === 180 ? value : read((floor(t / 20) + i - 180) * 20)))
    return html`<g>
      <g transform=${'translate(' + barX + ',175)'}>
        <rect x="-2" y="-2" width="247" height="42" fill="white" />
        <rect width="243" height="11" rx="2" fill="#e8edf0" />
        <rect width=${value * 2.43} height="11" rx="2" fill="#3988bf" />
        <text y="33" fill="#26313a">${value.toFixed(1)}% of ${unit}</text>
      </g>
      <g transform=${'translate(' + graphX + ',297)'}>
        <rect x="-3" y="-3" width="351" height="199" fill="white" />
        <path d="M0 0H346 M0 48H346 M0 96H346 M0 144H346 M0 192H346" stroke="#dbe2e8" />
        <path d="M0 0V192 M86 0V192 M172 0V192 M258 0V192 M344 0V192" stroke="#e8ebee" />
        ${area(history, 344, 192, line, fill)}
        <rect x="-19" y="198" width="382" height="19" fill="white" />
        ${[0, 1, 2, 3, 4].map(i => {
          const minutes = 11 * 60 + 8 + floor(t / 60) + i * 15
          return html`<text key=${i} x=${i * 86} y="212" text-anchor="middle" font-size="12" fill="#54606d">${two((minutes / 60) % 24)}:${two(minutes % 60)}</text>`
        })}
      </g>
    </g>`
  }
  return html`<g font-size="14">
    <rect x="1020" y="107" width="240" height="26" fill="white" />
    <text x="1254" y="126" text-anchor="end" fill="#45515a">Uptime  ${uptime}</text>
    ${panel(441, 480, cpu, '16 CPUs', '#1d7cb5', '#88c4eb')}
    ${panel(720, 907, memory, '64 GiB', '#df751b', '#f6bb74')}
  </g>`
}

export function Metrics({ d, t }) {
  if (d.screen !== 'unraid' && d.screen !== 'server') return null
  return html`<svg class="feed-layer" viewBox="0 0 1280 720" aria-hidden="true"
    font-family="Helvetica Neue, Arial, sans-serif" style="font-variant-numeric:tabular-nums">
    ${d.screen === 'unraid' ? unraid(t) : proxmox(t)}
  </svg>`
}
