import { device } from './model.js'

export default {
  devices: [
    device('west', 'West rack · Engineering workstation 04', 'linux', 30, 3060, { fault: 'Offline', latency: null, agent: 'Claude Code', role: 'View', expired: true }),
    device('studio', 'Mac Studio', 'mac', 37, 128, {
      fault: 'Busy',
      agent: 'Codex',
      role: 'Control',
      pendingApproval: 'Requested press_key("ctrl+alt+del") via USB HID'
    }),
    device('build', 'Builder', 'server', 51, null, {
      fault: 'No HDMI',
      ssh: null,
      model: 'JetKVM Mini',
      sku: 'jetkvm-mini-ethernet',
      tokenRole: 'View'
    }),
    device('pc', 'Windows lab', 'windows', 68, 4, { latency: 185, role: 'View', agent: 'Claude Code' }),
    device('alex', 'Alexandria', 'unraid', 73, 18, { relay: true, latency: 46, viewers: 1 }),
    device('mini', 'Mac mini', 'mac', 75, 30),
    device('pve', 'Virtualization cluster', 'server', 76, 8, { agent: 'Antigravity', role: 'View' }),
    device('lab', 'QA desktop', 'windows', 77, 15)
  ],
  audit: [
    { id: 'ed-1', actorKind: 'agent', actor: 'Codex', hostName: 'Mac Studio', detail: 'Requested press_key("ctrl+alt+del") — awaiting approval', when: '9s ago' },
    { id: 'ed-2', actorKind: 'agent', actor: 'Claude Code', hostName: 'Windows lab', detail: 'screenshot() · high WireGuard RTT (185 ms)', when: '4s ago' },
    { id: 'ed-3', actorKind: 'person', actor: 'Operator', hostName: 'Alexandria', detail: 'Inspected DERP relay fallback route (nyc)', when: '3m ago' }
  ],
  discovered: [
    { id: 'rack-kvm', name: 'Rack Bench KVM', screen: 'server', model: 'JetKVM', ipSuffix: 91, bonjour: 'jetkvm-bench.local' }
  ]
}
