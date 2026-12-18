export interface AuditEventRecord {
  seq: number;
  ageMs?: number;
  unixSec: number;
  active?: boolean;
  inFlight?: boolean;
  persisted?: boolean;
  kind?: string;
  actorType?: string;
  outcome?: string;
  status?: number;
  durMs?: number;
  reqBytes?: number;
  respBytes?: number;
  dropped?: number;
  token: string;
  agent: string;
  model: string;
  client: string;
  mcpClient: string;
  role: string;
  source: string;
  peer: string;
  tool?: string;
  target?: string;
  input: boolean;
  action: string;
  prevHash?: string;
  hash?: string;
}

const HEX64_RE = /^[0-9a-f]{64}$/i;

export interface ClientChainVerification {
  checked: number;
  total: number;
  hasGaps: boolean;
  verified: boolean;
  intact: boolean;
  brokenSeq: number;
}

export function verifyEventsChainClient(
  eventsNewestFirst: AuditEventRecord[],
  options?: { allowGaps?: boolean },
): ClientChainVerification {
  const list = Array.isArray(eventsNewestFirst) ? eventsNewestFirst : [];
  const total = list.length;
  const allowGaps = Boolean(options?.allowGaps);
  const chained: AuditEventRecord[] = [];
  for (const ev of list) {
    const hasHashField = ev.hash !== undefined && ev.hash !== "";
    const hasPrevField = ev.prevHash !== undefined && ev.prevHash !== "";
    if (!hasHashField && !hasPrevField) {
      continue;
    }
    if (
      !Number.isInteger(ev.seq) ||
      ev.seq <= 0 ||
      typeof ev.hash !== "string" ||
      !HEX64_RE.test(ev.hash) ||
      typeof ev.prevHash !== "string" ||
      !HEX64_RE.test(ev.prevHash)
    ) {
      return {
        checked: 0,
        total,
        hasGaps: false,
        verified: false,
        intact: false,
        brokenSeq: Number.isInteger(ev?.seq) && ev.seq > 0 ? ev.seq : 1,
      };
    }
    chained.push(ev);
  }
  const ordered = chained.sort((a, b) => a.seq - b.seq);
  let prev: string | null = null;
  let prevSeq = 0;
  let checked = 0;
  let hasGaps = false;
  for (const ev of ordered) {
    if (prev !== null) {
      if (ev.seq <= prevSeq) {
        return { checked, total, hasGaps, verified: false, intact: false, brokenSeq: ev.seq };
      }
      if (ev.seq > prevSeq + 1) {
        hasGaps = true;
        if (!allowGaps) {
          return {
            checked,
            total,
            hasGaps: true,
            verified: false,
            intact: false,
            brokenSeq: ev.seq,
          };
        }
      } else if ((ev.prevHash ?? "").toLowerCase() !== prev.toLowerCase()) {
        return { checked, total, hasGaps, verified: false, intact: false, brokenSeq: ev.seq };
      }
    }
    prev = ev.hash ?? null;
    prevSeq = ev.seq;
    checked++;
  }
  return {
    checked,
    total,
    hasGaps,
    verified: checked > 0 && !hasGaps,
    intact: true,
    brokenSeq: 0,
  };
}

function csvCell(val: string | number | boolean | undefined): string {
  const raw = val === undefined ? "" : String(val);
  const s = /^[=+\-@\t\r]/.test(raw) ? `'${raw}` : raw;
  if (s.includes(",") || s.includes('"') || s.includes("\n") || s.includes("\r")) {
    return `"${s.replaceAll('"', '""')}"`;
  }
  return s;
}

export function eventsToCsv(events: AuditEventRecord[]): string {
  const header = [
    "seq",
    "unixSec",
    "isoTime",
    "kind",
    "actorType",
    "agent",
    "model",
    "token",
    "role",
    "source",
    "peer",
    "input",
    "tool",
    "target",
    "action",
    "outcome",
    "status",
    "durMs",
    "reqBytes",
    "respBytes",
    "dropped",
    "prevHash",
    "hash",
  ].join(",");
  const rows = events.map(ev =>
    [
      ev.seq,
      ev.unixSec,
      ev.unixSec > 1_700_000_000 ? new Date(ev.unixSec * 1000).toISOString() : "",
      ev.kind ?? "",
      ev.actorType ?? "",
      ev.agent,
      ev.model,
      ev.token,
      ev.role,
      ev.source,
      ev.peer,
      ev.input,
      ev.tool ?? "",
      ev.target ?? "",
      ev.action,
      ev.outcome ?? "ok",
      ev.status ?? 200,
      ev.durMs ?? 0,
      ev.reqBytes ?? 0,
      ev.respBytes ?? 0,
      ev.dropped ?? 0,
      ev.prevHash ?? "",
      ev.hash ?? "",
    ]
      .map(csvCell)
      .join(","),
  );
  return [header, ...rows].join("\n") + "\n";
}

export function triggerTextDownload(filename: string, mime: string, content: string): void {
  const blob = new Blob([content], { type: mime });
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  URL.revokeObjectURL(url);
}
