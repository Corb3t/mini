import { html } from 'htm/preact'
import { platform } from './data/model.js'

const units = {
  mac: ['mini', 'Mac mini with Apple M4'],
  unraid: ['nas', 'Eight-bay NAS'],
  linux: ['tower', 'Linux workstation'],
  windows: ['tower', 'Desktop tower'],
  server: ['rack', 'Rack server']
}

const art = {
  mini: './assets/mini.svg',
  nas: './assets/nas.svg',
  tower: './assets/tower.svg',
  rack: './assets/rack.svg'
}

export const hardware = d => (d.id === 'studio' ? 'Mac Studio' : units[d.screen][1])

export function Hardware({ d }) {
  return html`<img class="hardware" width="45" height="35" src=${art[units[d.screen][0]]} alt="" draggable="false" />`
}

export function Platform({ d }) {
  return html`<span class="platform">
    ${d.screen === 'unraid' && html`<svg aria-hidden="true" width="14" height="12" viewBox="0 0 20 16" fill="none" stroke="currentColor" stroke-width="2.3" stroke-linecap="round"><path d="M2 6v4m4-7v10m4-12v14m4-12v10m4-7v4" /></svg>`}
    ${platform(d)}${d.screen === 'mac' && d.id !== 'studio' ? ' · M4' : ''}
  </span>`
}

export function Portrait({ d }) {
  return html`<div class="portrait">
    <${Hardware} d=${d} />
    <div>
      <strong>${hardware(d)}</strong>
      <${Platform} d=${d} />
      ${d.screen === 'unraid' && html`<small>Illustrative enclosure</small>`}
    </div>
  </div>`
}
