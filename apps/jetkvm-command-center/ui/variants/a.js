import { html } from 'htm/preact'
import { icon } from '../icons.js'
import { Indicator, Snapshot, Tools } from '../views.js'
import { Hardware, hardware } from '../hardware.js'
import { connected, platform } from '../data/model.js'

export function render(node, { rows, d, pendingOps, opErrors }, go) {
  return html`<div class="scroll grid pairs" data-point="snapshot" aria-label="KVM snapshots">
    ${rows.map(x => html`<div class="tile" key=${x.id}>
      <button class="pick" data-unit=${x.id} aria-label=${'Select ' + x.name} title=${x.name + ' · ' + hardware(x) + ' · ' + platform(x) + ' · ' + x.model} aria-description=${hardware(x) + ' · ' + platform(x) + ' · ' + x.model + ' · ' + (x.fault || 'Online')} aria-pressed=${x.id === d.id}
        onClick=${() => go('select', x.id)} onDblClick=${() => go('preview', x.id)}>
        <${Snapshot} d=${x} onCycleLcd=${x.isLive ? id => go('lcd', id) : null} lcdHint="Click to inspect live JetKVM display snapshot (V)" />
        ${x.id === d.id && html`<span class="bezel" aria-hidden="true"></span>`}
        <span class="identity">
          <span class="identity-text">
            <span class="name"><${Indicator} d=${x} /><span>${x.name}</span>${connected(x) && icon('mcp', 14)}</span>
            <span class="machine"><${Hardware} d=${x} /><span class="platform">${platform(x)}</span></span>
          </span>
        </span>
      </button>
      <button class="enlarge" title=${'Preview ' + x.name + ' (Space)'} aria-label=${'Preview ' + x.name} onClick=${() => go('preview', x.id)}>${icon('expand', 15)}</button>
    </div>`)}
  </div>
  <div data-point="target"><${Tools} d=${d} go=${go} pendingOps=${pendingOps} opErrors=${opErrors} /></div>`
}
