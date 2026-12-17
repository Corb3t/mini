import { html } from 'htm/preact'
import { icon } from '../icons.js'
import { Indicator, Snapshot, Tools } from '../views.js'
import { Hardware, hardware } from '../hardware.js'
import { caption } from '../feeds.js'
import { platform } from '../data/model.js'
import { modKeyLabel } from '../bridge.js'

export function render(node, { rows, d, query }, go) {
  const found = rows.filter(x => [x.name, x.host, x.ip, x.lanIP, x.wifiSSID, x.macAddress, x.deviceID, x.ssh, platform(x), hardware(x), x.model].filter(Boolean).join(' ').toLowerCase().includes(query.trim().toLowerCase()))
  return html`<section class="switch">
    <label class="search">${icon('search', 16)}<input id="search" placeholder="Find by name, IP, SSID, or MAC" autocomplete="off" type="search" value=${query}
      aria-label="Find a KVM" onInput=${e => go('query', e.currentTarget.value)} /><kbd>${modKeyLabel() + 'F'}</kbd></label>
    <div class="scroll list">
      ${found.map(x => html`<button key=${x.id} class="row" data-unit=${x.id} aria-pressed=${x.id === d.id}
        onClick=${() => go('select', x.id)} onDblClick=${() => go('preview', x.id)}>
        ${x.id === d.id && html`<span class="row-highlight" aria-hidden="true"></span>`}
        <${Hardware} d=${x} /><${Indicator} d=${x} /> <strong>${x.name}</strong>
        <span class="meta">${x.isLive && x.lanIP ? x.lanIP + ' · ' + (x.fault || platform(x)) : (x.fault || platform(x))}</span> ${icon('right', 13)}
      </button>`)}
      ${!found.length && html`<p class="quiet">No matching KVM. Clear the search to see all devices.</p>`}
    </div></section>
    <div data-point="snapshot" class="film">
    ${found.length
      ? html`<button class="large-pick" title=${'Preview ' + d.name + ' (Space)'} onClick=${() => go('preview')}>
          <span class="sr">Preview ${d.name} · </span><${Snapshot} d=${d} tag=${false} onCycleLcd=${d.isLive ? id => go('lcd', id) : null} /><span class="stamp">${caption(d)} ${icon('expand', 14)}</span>
        </button>`
      : html`<p>Choose a matching device for a snapshot.</p>`}
    </div>
    <div data-point="target">${found.length ? html`<${Tools} d=${d} go=${go} />` : html`<p class="quiet">No target selected.</p>`}</div>`
}
