import { html } from 'htm/preact'
import { signal } from '@preact/signals'
import { available, age, isAuthFault, isStaleLiveFrame, hostSurfaceVisible } from './data/model.js'
import { Display, lcdReady } from './displays.js'
import { Metrics } from './metrics.js'
import { icon } from './icons.js'
import { route } from './route.js'
import { setLivePollPaused } from './bridge.js'

const motion = matchMedia('(prefers-reduced-motion: reduce)')
export const captureIds = signal([])
let badgeTimer

export function flash(ids) {
  clearTimeout(badgeTimer)
  captureIds.value = ids
  badgeTimer = setTimeout(() => {
    captureIds.value = []
  }, 2300)
}

export const live = signal(!motion.matches)
const tick = signal(0)
const steps = signal({})
const frame = d => tick.value + (steps.value[d.id] || 0)
let visible = true
let timer

function watch() {
  clearInterval(timer)
  if (visible && !document.hidden && hostSurfaceVisible.peek() && live.peek()) {
    timer = setInterval(() => {
      if (!document.hidden && hostSurfaceVisible.peek()) {
        tick.value = tick.peek() + 1
      }
    }, 1000)
  }
}

export function wake(value) {
  visible = value
  watch()
}

document.addEventListener('visibilitychange', watch)
window.addEventListener('hostSurfaceVisibilityChanged', watch)
motion.addEventListener('change', e => {
  if (e.matches && route.peek().data !== 'live') pause()
})

export function pause() {
  live.value = false
  if (route.peek().data === 'live') setLivePollPaused(true)
  watch()
}

export function toggle() {
  if (live.peek()) {
    pause()
    window.dispatchEvent(new Event('freezeFrames'))
  } else {
    live.value = true
    if (route.peek().data === 'live') setLivePollPaused(false)
    tick.value = tick.peek() + 1
    watch()
  }
}

export function sample(id) {
  if (id) steps.value = { ...steps.peek(), [id]: (steps.peek()[id] || 0) + 1 }
  else tick.value = tick.peek() + 1
}

export function caption(d) {
  if (d.waking) return 'Waking via USB…'
  if (d.isLive) {
    if (isAuthFault(d)) return d.fault
    if (d.webUIControlActive && !d.fault) return 'Web UI in control'
    if (d.liveImage) {
      if (isStaleLiveFrame(d)) return 'Last frame · ' + age(d)
      return (live.value ? 'Live · ' : 'Paused · ') + age(d)
    }
    if (d.fault) return d.fault
    return 'Awaiting capture…'
  }
  if (d.age == null) return 'No HDMI'
  return lcdReady(d) && live.value ? 'Live demo' : age(d)
}

export function Playback() {
  const playing = live.value
  const isLiveMode = route.value.data === 'live'
  const activeText = isLiveMode ? 'Live poll' : 'Live demo'
  const pausedText = isLiveMode ? 'Poll paused' : 'Play demo'
  return html`<button class="playback" data-playing=${playing ? 'true' : 'false'} title=${playing ? 'Pause updates (L)' : 'Resume updates (L)'} onClick=${toggle}>
    ${playing && html`<span class="light"></span>`}${playing ? activeText : pausedText}<span class="sr">${playing ? ' (pause feeds)' : ' (resume feeds)'}</span>${icon(playing ? 'pause' : 'play', 13)}
  </button>`
}

const fmt = n => String(n).padStart(2, '0')

function Build({ t }) {
  const names = ['MenuBar', 'Snapshot', 'Devices', 'Search', 'Activity', 'Preview', 'Shortcuts', 'Settings', 'HostList', 'Console', 'Keyboard', 'Detail']
  const count = 1 + ((t + 5) % 24)
  return html`<g transform="translate(182 126)" font-family="ui-monospace,Menlo,monospace">
    <rect x="-4" y="10" width="686" height="326" rx="22" fill="#130815" opacity=".23" />
    <rect width="678" height="324" rx="20" fill="#1d1925" fill-opacity=".95" stroke="#b3a7ab" stroke-width="1.4" />
    <path d="M0 20Q0 0 20 0H658Q678 0 678 20V47H0Z" fill="#393843" />
    <circle cx="25" cy="24" r="9" fill="#ff6059" /><circle cx="53" cy="24" r="9" fill="#ffbe2e" /><circle cx="81" cy="24" r="9" fill="#28c941" />
    <text x="339" y="32" font-size="22" font-family="system-ui" font-weight="560" text-anchor="middle" fill="#ebebee">Mac mini   —   Terminal</text>
    <text x="24" y="92" fill="#acddfa" font-size="24">~/Developer   % swift test</text>
    ${[0, 1, 2].map(n => {
      const step = (t + n + 3) % 24
      return html`<g key=${n} transform=${'translate(24 ' + (139 + n * 39) + ')'} font-size="23">
        <text fill="#78dfa8">✓</text>
        <text x="33" fill=${n === 2 ? '#fff' : '#cbc8d1'}>${names[step % 12]}Tests · ${step < 12 ? 'render' : 'state'} passed</text></g>`
    })}
    <text x="24" y="278" fill="#dedfe2" font-size="23">${fmt(count)} / 24</text>
    <rect x="171" y="260" width="472" height="17" rx="8" fill="#56545f" />
    <rect class="progress-fill" x="171" y="260" width=${(472 * count) / 24} height="17" rx="8" fill="#72d7b4" />
  </g>`
}

function CopyWindow({ t }) {
  const pct = (t * 3 + 46) % 101
  return html`<g transform="translate(350 175)" font-family="system-ui" fill="#272d31">
    <rect x="-4" y="9" width="591" height="312" rx="16" fill="#021545" opacity=".3" />
    <rect width="584" height="313" rx="14" fill="#fafbff" stroke="#dedfe3" />
    <path d="M20 16h13l5 5h17v21H20Z" fill="#efb02c" /><path d="M20 24h35v18H20Z" fill="#ffd457" />
    <text x="72" y="38" font-size="22">${pct}% complete</text><path d="M540 18l18 18m-18 0 18-18" stroke="currentColor" stroke-width="2" />
    <text x="30" y="96" font-size="23">Copying 842 items to <tspan fill="#1969c2">Archive</tspan></text>
    <text x="30" y="148" font-size="32">${pct}% complete</text>
    <rect x="30" y="178" width="524" height="44" fill="#dcf4dc" />
    <rect class="progress-fill" x="30" y="178" width=${(524 * pct) / 100} height="44" fill="#45ba62" />
    <text x="31" y="272" font-size="23">${842 - Math.floor((842 * pct) / 100)} items remaining</text>
  </g>`
}

export function Feed({ d, lcd }) {
  const t = (lcd ? lcdReady(d) : available(d)) ? frame(d) : 0
  if (lcd) return html`<${Display} d=${d} t=${t} />`
  if (d.isLive) return null
  if (!available(d) || d.locked) return null
  if (['server', 'unraid'].includes(d.screen)) return html`<${Metrics} d=${d} t=${t} />`
  return html`<svg class="feed-layer" aria-hidden="true" viewBox="0 0 1280 720">
    ${d.screen === 'windows' ? html`<${CopyWindow} t=${t} />` : d.screen === 'mac' ? html`<${Build} t=${t} />` :
      html`<text x="900" y="170" font-size="24" fill="white">${fmt(t % 60)} s</text>`}
  </svg>`
}
