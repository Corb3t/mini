import { device } from './model.js'

export default {
  devices: [
    device('mini', 'Mac mini', 'mac', 12, 5, { agent: 'Codex', role: 'View', latency: 7 }),
    device('alex', 'Alexandria', 'unraid', 24, 12, { agent: 'Claude Code', role: 'View', viewers: 1, latency: 3 }),
    device('win', 'Windows PC', 'windows', 36, 18, { viewers: 1, latency: 14 }),
    device('pve', 'Proxmox', 'server', 48, 25, { latency: 5 })
  ],
  audit: [
    { id: 'ev-1', actorKind: 'agent', actor: 'Codex', hostName: 'Mac mini', detail: 'screenshot(region: terminal_tests)', when: '5s ago' },
    { id: 'ev-2', actorKind: 'agent', actor: 'Claude Code', hostName: 'Alexandria', detail: 'zoom(region: array_disks)', when: '12s ago' },
    { id: 'ev-3', actorKind: 'person', actor: 'Operator', hostName: 'Windows PC', detail: 'Mounted virtio-win-0.1.266.iso', when: '2m ago' }
  ],
  discovered: [
    { id: 'lab-mini', name: 'Lab Mac mini', screen: 'mac', model: 'JetKVM Mini', ipSuffix: 84, bonjour: 'jetkvm-mini-lab.local' }
  ]
}
