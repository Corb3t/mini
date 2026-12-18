import { html } from 'htm/preact'
import { icon } from '../icons.js'
import { EyeBadge } from '../eyes.js'
import { Indicator, Snapshot, Tools } from '../views.js'
import { Hardware, hardware } from '../hardware.js'
import { caption } from '../feeds.js'
import { platform, matchesQuery, activeViewerEyes, viewerSummaryText } from '../data/model.js'
import { modKeyLabel } from '../bridge.js'

export function render(node, { rows, d, query, pendingOps, opErrors }, go) {
  const found = rows.filter(x => matchesQuery(x, query, hardware))
  return html`<section class="switch">
    <label class="search">${icon('search', 16)}<input id="search" placeholder="Find by name, IP, SSID, or MAC" autocomplete="off" type="search" value=${query}
      aria-label="Find a KVM" onInput=${e => go('query', e.currentTarget.value)} /><kbd>${modKeyLabel() + 'F'}</kbd></label>
    <div class="scroll list">
      ${found.map(x => {
        const eyes = activeViewerEyes(x)
        const vSum = viewerSummaryText(x)
        return html`<button key=${x.id} class="row" data-unit=${x.id} aria-pressed=${x.id === d.id}
          title=${vSum ? x.name + ' · ' + vSum : x.name}
          onClick=${() => go('select', x.id)} onDblClick=${() => go('console', x.id)}>
          ${x.id === d.id && html`<span class="row-highlight" aria-hidden="true"></span>`}
          <${Hardware} d=${x} /><${Indicator} d=${x} /> <strong>${x.name}</strong>
          ${eyes.length > 0 && html`<span class="row-eyes" aria-hidden="true">${eyes.slice(0, 2).map(item => html`<${EyeBadge} key=${item.key} kind=${item.kind} size=${16} />`)}</span>`}
          <span class="meta">${x.isLive && x.lanIP ? x.lanIP + ' · ' + (x.fault || platform(x)) : (x.fault || platform(x))}</span> ${icon('right', 13)}
        </button>`
      })}
      ${!found.length && html`<p class="quiet">No matching KVM. Clear the search to see all devices.</p>`}
    </div></section>
    <div data-point="snapshot" class="film">
    ${found.length
      ? html`<button class="large-pick" title=${'Open ' + d.name + ' KVM console (Space)'} onClick=${() => go('console')}>
          <span class="sr">${'Open ' + d.name + ' KVM console · '}</span>
          <${Snapshot} d=${d} tag=${false} onCycleLcd=${d.isLive ? id => go('lcd', id) : null} /><span class="stamp">${caption(d)} ${icon('expand', 14)}</span>
        </button>`
      : html`<p>Choose a matching device for a snapshot.</p>`}
    </div>
    <div data-point="target">${found.length ? html`<${Tools} d=${d} go=${go} pendingOps=${pendingOps} opErrors=${opErrors} />` : html`<p class="quiet">No target selected.</p>`}</div>`
}
