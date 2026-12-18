import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import {
  LuArrowDown,
  LuArrowUp,
  LuDownload,
  LuRefreshCw,
  LuSearch,
  LuShieldAlert,
  LuShieldCheck,
  LuX,
} from "react-icons/lu";

import { cx } from "@/cva.config";
import {
  AuditEventRecord,
  eventsToCsv,
  triggerTextDownload,
  verifyEventsChainClient,
} from "@/utils/auditChain";
import { ModelAgentIcon, ViewerSourceIcon } from "@components/ModelAgentIcon";
import { useUiStore } from "@hooks/stores";
import { JsonRpcResponse, useJsonRpc } from "@hooks/useJsonRpc";

export interface ActivityTotals {
  personSessions: number;
  personControlTakes: number;
  agentCalls: number;
  agentViewCalls: number;
  agentInputCalls: number;
  deniedCalls: number;
  busyCalls: number;
  errorCalls: number;
  authDeniedTotal: number;
  droppedAuditLines: number;
}

export interface ActivityActorRollup {
  actorType: string;
  agent: string;
  model: string;
  token: string;
  role: string;
  source: string;
  calls: number;
  ok: number;
  denied: number;
  errors: number;
  inputCalls: number;
  viewCalls: number;
  reqBytes: number;
  respBytes: number;
  avgDurMs: number;
  maxDurMs: number;
  lastUnixSec: number;
}

export interface ActivityMinuteBucket {
  ts: number;
  udpTxBytes: number;
  udpRxBytes: number;
  apiTxBytes: number;
  apiRxBytes: number;
  mcpCalls: number;
  deniedCalls: number;
  peakTxBps: number;
  peakRxBps: number;
}

interface AuditChainInfo {
  cardAvailable: boolean;
  readError?: boolean;
  chainIntact: boolean;
  verifiedLines: number;
  v1Lines?: number;
  brokenSeq: number;
  firstSeq?: number;
  headSeq?: number;
  headHash?: string;
  fileBytes?: number;
  segments?: number;
  droppedLines?: number;
  authDeniedTotal?: number;
}

interface AuditLedgerResult {
  chain: AuditChainInfo;
  hasMore: boolean;
  nextBeforeSeq: number;
  events: AuditEventRecord[];
}

interface AuditConsoleModalProps {
  readonly open: boolean;
  readonly onClose: () => void;
  readonly network: {
    txBps: number;
    rxBps: number;
    udpTxBytes?: number;
    udpRxBytes?: number;
    apiTxBytes?: number;
    apiRxBytes?: number;
  } | null;
  readonly totals: ActivityTotals | null;
  readonly actors: ActivityActorRollup[];
  readonly series60s: [number, number, number, number][];
  readonly series60m: ActivityMinuteBucket[];
}

function fmtRate(bps: number): string {
  if (!Number.isFinite(bps) || bps <= 0) return "0 bps";
  if (bps >= 1_000_000) return `${(bps / 1_000_000).toFixed(1)} Mbps`;
  if (bps >= 1_000) return `${Math.round(bps / 1_000)} kbps`;
  return `${Math.round(bps)} bps`;
}

function fmtBytes(bytes: number | undefined): string {
  if (!bytes || !Number.isFinite(bytes) || bytes <= 0) return "0 B";
  if (bytes >= 1_073_741_824) return `${(bytes / 1_073_741_824).toFixed(2)} GB`;
  if (bytes >= 1_048_576) return `${(bytes / 1_048_576).toFixed(1)} MB`;
  if (bytes >= 1_024) return `${(bytes / 1_024).toFixed(1)} KB`;
  return `${Math.round(bytes)} B`;
}

function fmtTime(unixSec: number): string {
  if (!unixSec || unixSec < 1_700_000_000) return "uptime";
  return new Date(unixSec * 1000).toLocaleTimeString([], {
    hour: "2-digit",
    minute: "2-digit",
    second: "2-digit",
  });
}

function DualSparkline({
  txValues,
  rxValues,
}: {
  readonly txValues: number[];
  readonly rxValues: number[];
}) {
  const count = Math.max(txValues.length, rxValues.length);
  if (count < 2) {
    return (
      <div className="flex h-14 items-center justify-center rounded-sm bg-slate-100 text-[11px] text-slate-500 dark:bg-slate-800/70 dark:text-slate-400">
        Collecting traffic samples...
      </div>
    );
  }
  const maxVal = Math.max(1, ...txValues, ...rxValues);
  const w = 240;
  const h = 52;
  const toPath = (vals: number[]) =>
    vals
      .map((v, idx) => {
        const x = (idx / (count - 1)) * w;
        const y = h - 3 - (v / maxVal) * (h - 6);
        return `${idx === 0 ? "M" : "L"}${x.toFixed(1)},${y.toFixed(1)}`;
      })
      .join(" ");

  return (
    <svg
      viewBox={`0 0 ${w} ${h}`}
      className="h-14 w-full rounded-sm bg-slate-100 dark:bg-slate-800/70"
    >
      <path d={toPath(txValues)} fill="none" stroke="#10b981" strokeWidth="1.75" />
      <path d={toPath(rxValues)} fill="none" stroke="#38bdf8" strokeWidth="1.75" />
    </svg>
  );
}

export default function AuditConsoleModal({
  open,
  onClose,
  network,
  totals,
  actors,
  series60s,
  series60m,
}: AuditConsoleModalProps) {
  const { send } = useJsonRpc();
  const setDisableVideoFocusTrap = useUiStore(s => s.setDisableVideoFocusTrap);
  const reqIdRef = useRef(0);
  const modalRef = useRef<HTMLDivElement>(null);
  const [actorFilter, setActorFilter] = useState<"all" | "person" | "agent" | "system">("all");
  const [outcomeFilter, setOutcomeFilter] = useState<"all" | "ok" | "denied" | "busy" | "error">(
    "all",
  );
  const [modeFilter, setModeFilter] = useState<"all" | "input" | "view">("all");
  const [query, setQuery] = useState("");
  const [debouncedQuery, setDebouncedQuery] = useState("");
  const [seriesMode, setSeriesMode] = useState<"60s" | "60m">("60s");
  const [loading, setLoading] = useState(false);
  const [rpcError, setRpcError] = useState<string | null>(null);
  const [ledger, setLedger] = useState<AuditLedgerResult | null>(null);
  const [events, setEvents] = useState<AuditEventRecord[]>([]);
  const [expandedSeq, setExpandedSeq] = useState<number | null>(null);

  useEffect(() => {
    if (!open) return;
    setDisableVideoFocusTrap(true);
    const el = modalRef.current;
    el?.focus();
    const onCaptureKey = (e: KeyboardEvent) => {
      if (e.key === "Escape") {
        e.stopPropagation();
        onClose();
        return;
      }
      if (!el || !el.contains(e.target as Node)) {
        e.stopPropagation();
      }
    };
    const onBubbleKey = (e: KeyboardEvent) => {
      e.stopPropagation();
    };
    window.addEventListener("keydown", onCaptureKey, true);
    window.addEventListener("keyup", onCaptureKey, true);
    el?.addEventListener("keydown", onBubbleKey);
    el?.addEventListener("keyup", onBubbleKey);
    return () => {
      window.removeEventListener("keydown", onCaptureKey, true);
      window.removeEventListener("keyup", onCaptureKey, true);
      el?.removeEventListener("keydown", onBubbleKey);
      el?.removeEventListener("keyup", onBubbleKey);
      if (useUiStore.getState().terminalType === "none") {
        setDisableVideoFocusTrap(false);
      }
    };
  }, [open, onClose, setDisableVideoFocusTrap]);

  useEffect(() => {
    const t = setTimeout(() => setDebouncedQuery(query.trim()), 250);
    return () => clearTimeout(t);
  }, [query]);

  const fetchLedger = useCallback(
    (beforeSeq = 0, append = false, verifyChain = false) => {
      const myReqId = ++reqIdRef.current;
      setLoading(true);
      setRpcError(null);
      send(
        "getAuditLedger",
        {
          actorType: actorFilter,
          outcome: outcomeFilter,
          mode: modeFilter,
          query: debouncedQuery,
          beforeSeq,
          limit: 80,
          verifyChain,
        },
        (resp: JsonRpcResponse) => {
          if (myReqId !== reqIdRef.current) return;
          setLoading(false);
          if ("error" in resp) {
            setRpcError(resp.error.message || "Failed to load audit ledger.");
            return;
          }
          if (!resp.result || typeof resp.result !== "object") {
            setRpcError("Invalid audit ledger response.");
            return;
          }
          const res = resp.result as AuditLedgerResult;
          if (res.chain.readError) {
            setRpcError("MicroSD audit storage read failed. Retry when storage is idle.");
          }
          setLedger(prev =>
            !verifyChain && prev
              ? {
                  ...res,
                  chain: {
                    ...res.chain,
                    chainIntact: res.chain.readError ? false : prev.chain.chainIntact,
                    verifiedLines: prev.chain.verifiedLines || res.chain.verifiedLines,
                    brokenSeq: prev.chain.chainIntact ? 0 : prev.chain.brokenSeq,
                  },
                }
              : res,
          );
          setEvents(prev => (append ? [...prev, ...res.events] : res.events));
        },
      );
    },
    [send, actorFilter, outcomeFilter, modeFilter, debouncedQuery],
  );

  const hasFilter =
    actorFilter !== "all" ||
    outcomeFilter !== "all" ||
    modeFilter !== "all" ||
    debouncedQuery.length > 0;

  useEffect(() => {
    if (open) {
      fetchLedger(0, false, !hasFilter);
    }
  }, [open, fetchLedger, hasFilter]);

  const clientCheck = useMemo(
    () => verifyEventsChainClient(events, { allowGaps: hasFilter }),
    [events, hasFilter],
  );

  if (!open) return null;

  const personTotal = (totals?.personSessions ?? 0) + (totals?.personControlTakes ?? 0);
  const agentTotal = totals?.agentCalls ?? 0;
  const splitSum = Math.max(1, personTotal + agentTotal);
  const personPct = Math.round((personTotal / splitSum) * 100);

  const txVals =
    seriesMode === "60s"
      ? series60s.map(p => p[0])
      : series60m.map(m => m.udpTxBytes + m.apiTxBytes);
  const rxVals =
    seriesMode === "60s"
      ? series60s.map(p => p[1])
      : series60m.map(m => m.udpRxBytes + m.apiRxBytes);

  const sdReadError = Boolean(ledger?.chain.readError);
  const rpcFailure = Boolean(rpcError && !sdReadError);
  const cardAvail = ledger?.chain.cardAvailable ?? false;
  const chainIntact = Boolean(ledger?.chain.chainIntact) && clientCheck.intact;
  const isInitialLoading = !ledger && loading;

  let badgeTone = "bg-slate-100 text-slate-800 dark:bg-slate-800 dark:text-slate-200";
  let badgeIcon: "ok" | "alert" | "neutral" = "neutral";
  let badgeText = "No verified records yet";
  if (isInitialLoading) {
    badgeText = "Loading audit ledger…";
  } else if (sdReadError) {
    badgeTone = "bg-rose-100 text-rose-900 dark:bg-rose-900/40 dark:text-rose-200";
    badgeIcon = "alert";
    badgeText = "MicroSD Read Error";
  } else if (rpcFailure && !ledger) {
    badgeTone = "bg-rose-100 text-rose-900 dark:bg-rose-900/40 dark:text-rose-200";
    badgeIcon = "alert";
    badgeText = "Audit RPC Error";
  } else if (!ledger) {
    badgeText = "Ledger unavailable";
  } else if (!cardAvail) {
    badgeTone = "bg-amber-100 text-amber-900 dark:bg-amber-900/40 dark:text-amber-200";
    badgeIcon = "alert";
    badgeText = "RAM Only (No MicroSD)";
  } else if (!chainIntact) {
    badgeTone = "bg-rose-100 text-rose-900 dark:bg-rose-900/40 dark:text-rose-200";
    badgeIcon = "alert";
    badgeText = `Chain break at #${ledger.chain.brokenSeq || clientCheck.brokenSeq}`;
  } else if (hasFilter) {
    badgeTone = "bg-sky-100 text-sky-900 dark:bg-sky-900/40 dark:text-sky-200";
    badgeIcon = "neutral";
    badgeText = `Filtered subset (${events.length} shown · tail ${ledger.chain.verifiedLines} verified)`;
  } else if (ledger.chain.verifiedLines > 0 && clientCheck.verified) {
    badgeTone = "bg-emerald-100 text-emerald-900 dark:bg-emerald-900/40 dark:text-emerald-200";
    badgeIcon = "ok";
    badgeText = `Tail SHA-256 Verified · ${ledger.chain.verifiedLines} records (32 KiB tail)${(ledger.chain.v1Lines ?? 0) > 0 ? ` · ${ledger.chain.v1Lines} legacy` : ""}`;
  }

  const exportJsonl = () => {
    const content = events.map(ev => JSON.stringify(ev)).join("\n") + "\n";
    triggerTextDownload("jetkvm-audit-ledger.jsonl", "application/x-ndjson", content);
  };

  const exportCsv = () => {
    triggerTextDownload("jetkvm-audit-ledger.csv", "text/csv;charset=utf-8", eventsToCsv(events));
  };

  return (
    <div
      ref={modalRef}
      tabIndex={-1}
      className="fixed inset-0 z-50 flex items-center justify-center bg-slate-950/60 p-4 backdrop-blur-[1px] outline-none"
      onKeyDown={e => e.stopPropagation()}
      onKeyUp={e => e.stopPropagation()}
      onMouseDown={e => {
        if (e.target === e.currentTarget) onClose();
      }}
    >
      <div
        role="dialog"
        aria-modal="true"
        aria-labelledby="audit-console-title"
        className="flex max-h-[90vh] w-full max-w-5xl flex-col overflow-hidden rounded-lg border border-slate-800/20 bg-white text-xs text-slate-800 shadow-2xl dark:border-slate-300/20 dark:bg-slate-900 dark:text-slate-200"
      >
        <div className="flex shrink-0 flex-wrap items-center justify-between gap-2 border-b border-slate-800/15 px-4 py-2.5 dark:border-slate-300/15">
          <div className="flex flex-wrap items-center gap-x-2.5 gap-y-1">
            <span id="audit-console-title" className="text-sm font-semibold">
              Network & MCP Audit Ledger
            </span>
            <span
              className={cx(
                "inline-flex items-center gap-x-1 rounded-xs px-2 py-0.5 text-[11px] font-medium",
                badgeTone,
              )}
            >
              {badgeIcon === "ok" ? (
                <LuShieldCheck className="h-3.5 w-3.5 shrink-0" />
              ) : badgeIcon === "alert" ? (
                <LuShieldAlert className="h-3.5 w-3.5 shrink-0" />
              ) : null}
              {badgeText}
            </span>
            {ledger?.chain.headHash && (
              <span className="hidden font-mono text-[10px] text-slate-600 sm:inline dark:text-slate-400">
                head {ledger.chain.headHash.slice(0, 12)}
              </span>
            )}
          </div>
          <div className="flex items-center gap-x-1.5">
            <button
              type="button"
              onClick={() => fetchLedger(0, false, true)}
              disabled={loading}
              className="inline-flex cursor-pointer items-center gap-x-1 rounded-xs border border-slate-300 px-2 py-1 font-medium hover:bg-slate-100 focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 max-sm:px-3 dark:border-slate-700 dark:hover:bg-slate-800"
            >
              <LuRefreshCw className={cx("h-3 w-3", loading && "animate-spin")} />
              Verify
            </button>
            <button
              type="button"
              onClick={exportJsonl}
              className="inline-flex cursor-pointer items-center gap-x-1 rounded-xs border border-slate-300 px-2 py-1 font-medium hover:bg-slate-100 focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 max-sm:px-3 dark:border-slate-700 dark:hover:bg-slate-800"
            >
              <LuDownload className="h-3 w-3" />
              JSONL
            </button>
            <button
              type="button"
              onClick={exportCsv}
              className="inline-flex cursor-pointer items-center gap-x-1 rounded-xs border border-slate-300 px-2 py-1 font-medium hover:bg-slate-100 focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 max-sm:px-3 dark:border-slate-700 dark:hover:bg-slate-800"
            >
              <LuDownload className="h-3 w-3" />
              CSV
            </button>
            <button
              type="button"
              onClick={onClose}
              aria-label="Close audit console"
              className="ml-1 inline-flex cursor-pointer items-center justify-center rounded-xs p-1.5 text-slate-600 hover:bg-slate-100 hover:text-slate-900 focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 max-sm:min-w-11 dark:text-slate-300 dark:hover:bg-slate-800 dark:hover:text-slate-100"
            >
              <LuX className="h-4 w-4" />
            </button>
          </div>
        </div>

        <div className="min-h-0 flex-1 overflow-y-auto">
          {rpcError && (
            <div className="flex items-center justify-between gap-2 border-b border-rose-500/25 bg-rose-50 px-4 py-2 text-[11px] text-rose-900 dark:bg-rose-950/50 dark:text-rose-200">
              <span className="flex items-center gap-x-1.5 font-medium">
                <LuShieldAlert className="h-3.5 w-3.5 shrink-0" />
                {rpcError}
              </span>
              <button
                type="button"
                onClick={() => fetchLedger(0, false, true)}
                disabled={loading}
                className="shrink-0 cursor-pointer rounded-xs border border-rose-400/50 px-2 py-0.5 font-medium hover:bg-rose-100 focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 max-sm:px-3 dark:hover:bg-rose-900/60"
              >
                Retry
              </button>
            </div>
          )}

          <div className="grid grid-cols-1 gap-3 border-b border-slate-800/15 bg-slate-50/70 p-3 md:grid-cols-4 dark:border-slate-300/15 dark:bg-slate-950/40">
            <div className="rounded-md border border-slate-800/10 bg-white p-2.5 dark:border-slate-300/10 dark:bg-slate-900">
              <div className="text-[11px] font-medium text-slate-600 dark:text-slate-400">
                Person vs Agent Split
              </div>
              <div className="mt-1 flex items-baseline justify-between tabular-nums">
                <span className="font-semibold text-emerald-700 dark:text-emerald-400">
                  Person: {personTotal}
                </span>
                <span className="font-semibold text-sky-700 dark:text-sky-400">
                  Agent: {agentTotal}
                </span>
              </div>
              <div className="mt-1.5 flex h-1.5 overflow-hidden rounded-full bg-sky-500/30">
                <div className="bg-emerald-500" style={{ width: `${personPct}%` }} />
              </div>
              <div className="mt-1.5 flex justify-between text-[10px] text-slate-600 dark:text-slate-400">
                <span>Takeovers: {totals?.personControlTakes ?? 0}</span>
                <span>
                  View {totals?.agentViewCalls ?? 0} · Input {totals?.agentInputCalls ?? 0}
                </span>
              </div>
            </div>

            <div className="rounded-md border border-slate-800/10 bg-white p-2.5 dark:border-slate-300/10 dark:bg-slate-900">
              <div className="mb-1 flex items-center justify-between">
                <span className="text-[11px] font-medium text-slate-600 dark:text-slate-400">
                  Traffic ({seriesMode})
                </span>
                <div className="flex gap-x-1 text-[10px]">
                  <button
                    type="button"
                    onClick={() => setSeriesMode("60s")}
                    className={cx(
                      "cursor-pointer rounded-xs px-1.5 py-0.5 focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 max-sm:min-w-11",
                      seriesMode === "60s" && "bg-slate-200 font-semibold dark:bg-slate-700",
                    )}
                  >
                    60s
                  </button>
                  <button
                    type="button"
                    onClick={() => setSeriesMode("60m")}
                    className={cx(
                      "cursor-pointer rounded-xs px-1.5 py-0.5 focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 max-sm:min-w-11",
                      seriesMode === "60m" && "bg-slate-200 font-semibold dark:bg-slate-700",
                    )}
                  >
                    60m
                  </button>
                </div>
              </div>
              <DualSparkline txValues={txVals} rxValues={rxVals} />
              <div className="mt-1 flex justify-between text-[10px] text-slate-600 tabular-nums dark:text-slate-400">
                <span className="inline-flex items-center gap-x-0.5 text-emerald-700 dark:text-emerald-400">
                  <LuArrowUp className="h-2.5 w-2.5" />
                  {fmtRate(network?.txBps ?? 0)}
                </span>
                <span className="inline-flex items-center gap-x-0.5 text-sky-700 dark:text-sky-400">
                  <LuArrowDown className="h-2.5 w-2.5" />
                  {fmtRate(network?.rxBps ?? 0)}
                </span>
              </div>
            </div>

            <div className="rounded-md border border-slate-800/10 bg-white p-2.5 dark:border-slate-300/10 dark:bg-slate-900">
              <div className="text-[11px] font-medium text-slate-600 dark:text-slate-400">
                Model & Actor Rollups
              </div>
              <div className="mt-1 max-h-20 space-y-1 overflow-y-auto pr-0.5">
                {actors.length > 0 ? (
                  actors.slice(0, 4).map(a => (
                    <div
                      key={`${a.actorType}-${a.agent}-${a.model}-${a.token}`}
                      className="flex items-center justify-between gap-x-1.5 text-[11px] tabular-nums"
                    >
                      <span className="flex min-w-0 items-center gap-x-1">
                        {a.actorType === "person" ? (
                          <ViewerSourceIcon source={a.source} className="h-3.5 w-3.5 shrink-0" />
                        ) : (
                          <ModelAgentIcon
                            model={a.model}
                            agent={a.agent}
                            className="h-3.5 w-3.5 shrink-0"
                          />
                        )}
                        <span className="truncate font-medium">{a.model || a.agent}</span>
                      </span>
                      <span className="shrink-0 text-[10px] text-slate-600 dark:text-slate-400">
                        {a.calls}x · {fmtBytes(a.reqBytes + a.respBytes)}
                      </span>
                    </div>
                  ))
                ) : (
                  <div className="text-[11px] text-slate-600 dark:text-slate-400">
                    No rollups yet
                  </div>
                )}
              </div>
            </div>

            <div className="rounded-md border border-slate-800/10 bg-white p-2.5 tabular-nums dark:border-slate-300/10 dark:bg-slate-900">
              <div className="text-[11px] font-medium text-slate-600 dark:text-slate-400">
                Security & MicroSD Health
              </div>
              <div className="mt-1 grid grid-cols-2 gap-x-2 gap-y-0.5 text-[11px]">
                <span className="text-slate-600 dark:text-slate-400">Denied (401/403)</span>
                <span className="text-right font-semibold text-rose-700 dark:text-rose-400">
                  {totals?.deniedCalls ?? 0}
                </span>
                <span className="text-slate-600 dark:text-slate-400">Busy (503)</span>
                <span className="text-right font-medium text-amber-700 dark:text-amber-400">
                  {totals?.busyCalls ?? 0}
                </span>
                <span className="text-slate-600 dark:text-slate-400">Dropped Lines</span>
                <span className="text-right font-medium">{totals?.droppedAuditLines ?? 0}</span>
                <span className="text-slate-600 dark:text-slate-400">MicroSD Ledger</span>
                <span className="text-right font-medium">
                  {fmtBytes(ledger?.chain.fileBytes)} ({ledger?.chain.segments ?? 0} seg)
                </span>
              </div>
            </div>
          </div>

          <div className="flex flex-wrap items-center gap-2 border-b border-slate-800/15 px-4 py-2 dark:border-slate-300/15">
            <div className="flex flex-wrap items-center gap-1">
              {(["all", "person", "agent", "system"] as const).map(val => (
                <button
                  key={val}
                  type="button"
                  onClick={() => setActorFilter(val)}
                  className={cx(
                    "cursor-pointer rounded-xs px-2 py-0.5 capitalize focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 max-sm:px-3",
                    actorFilter === val
                      ? "bg-slate-800 text-white dark:bg-slate-200 dark:text-slate-900"
                      : "bg-slate-100 text-slate-700 hover:bg-slate-200 dark:bg-slate-800 dark:text-slate-300",
                  )}
                >
                  {val}
                </button>
              ))}
            </div>
            <div className="flex flex-wrap items-center gap-1">
              {(["all", "ok", "denied", "busy", "error"] as const).map(val => (
                <button
                  key={val}
                  type="button"
                  onClick={() => setOutcomeFilter(val)}
                  className={cx(
                    "cursor-pointer rounded-xs px-2 py-0.5 uppercase focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 max-sm:px-3",
                    outcomeFilter === val
                      ? "bg-slate-800 text-white dark:bg-slate-200 dark:text-slate-900"
                      : "bg-slate-100 text-slate-700 hover:bg-slate-200 dark:bg-slate-800 dark:text-slate-300",
                  )}
                >
                  {val}
                </button>
              ))}
            </div>
            <div className="flex flex-wrap items-center gap-1">
              {(["all", "input", "view"] as const).map(val => (
                <button
                  key={val}
                  type="button"
                  onClick={() => setModeFilter(val)}
                  className={cx(
                    "cursor-pointer rounded-xs px-2 py-0.5 capitalize focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 max-sm:px-3",
                    modeFilter === val
                      ? "bg-slate-800 text-white dark:bg-slate-200 dark:text-slate-900"
                      : "bg-slate-100 text-slate-700 hover:bg-slate-200 dark:bg-slate-800 dark:text-slate-300",
                  )}
                >
                  {val}
                </button>
              ))}
            </div>
            <div className="relative ml-auto min-w-[180px] flex-1 sm:max-w-xs">
              <LuSearch className="pointer-events-none absolute top-1/2 left-2 h-3.5 w-3.5 -translate-y-1/2 text-slate-500 dark:text-slate-400" />
              <input
                type="text"
                aria-label="Filter audit events"
                value={query}
                onChange={e => setQuery(e.target.value)}
                placeholder="Filter model, agent, peer, tool..."
                className="w-full rounded-xs border border-slate-300 bg-white py-1 pr-2 pl-7 text-xs placeholder:text-slate-500 focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 dark:border-slate-700 dark:bg-slate-950 dark:placeholder:text-slate-400"
              />
            </div>
          </div>

          <div className="overflow-x-auto px-4 py-2">
            <table className="w-full border-collapse text-left text-[11px]">
              <thead>
                <tr className="border-b border-slate-800/15 text-slate-500 dark:border-slate-300/15 dark:text-slate-400">
                  <th className="py-1.5 pr-2 font-medium">#</th>
                  <th className="py-1.5 pr-2 font-medium">Time</th>
                  <th className="py-1.5 pr-2 font-medium">Actor / Model</th>
                  <th className="py-1.5 pr-2 font-medium">Action & Target</th>
                  <th className="py-1.5 pr-2 font-medium">Source / Peer</th>
                  <th className="py-1.5 pr-2 font-medium">Status</th>
                  <th className="py-1.5 text-right font-medium">Latency / Bytes</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-slate-800/10 tabular-nums dark:divide-slate-300/10">
                {events.map(ev => {
                  const isExpanded = expandedSeq === ev.seq;
                  const outcome = ev.outcome || "ok";
                  return (
                    <tr
                      key={`${ev.seq}-${ev.unixSec}-${ev.action}`}
                      onClick={() => setExpandedSeq(isExpanded ? null : ev.seq)}
                      className="cursor-pointer hover:bg-slate-100/70 dark:hover:bg-slate-800/60"
                    >
                      <td className="py-1.5 pr-2 align-top font-mono text-slate-500">{ev.seq}</td>
                      <td className="py-1.5 pr-2 align-top whitespace-nowrap text-slate-500">
                        {fmtTime(ev.unixSec)}
                      </td>
                      <td className="py-1.5 pr-2 align-top">
                        <div className="flex items-center gap-x-1.5">
                          {ev.actorType === "person" ? (
                            <ViewerSourceIcon source={ev.source} className="h-3.5 w-3.5 shrink-0" />
                          ) : (
                            <ModelAgentIcon
                              model={ev.model}
                              agent={ev.agent || ev.token}
                              className="h-3.5 w-3.5 shrink-0"
                            />
                          )}
                          <span className="font-semibold">{ev.agent || ev.token || "System"}</span>
                          {ev.model && (
                            <span className="inline-flex items-center gap-x-1 rounded-xs bg-slate-200 px-1 text-[10px] text-slate-700 dark:bg-slate-700 dark:text-slate-200">
                              <ModelAgentIcon model={ev.model} className="h-3 w-3 shrink-0" />
                              <span>{ev.model}</span>
                            </span>
                          )}
                        </div>
                        {isExpanded && ev.hash && (
                          <div className="mt-1 font-mono text-[10px] text-slate-500 dark:text-slate-400">
                            <div>prev: {ev.prevHash}</div>
                            <div>hash: {ev.hash}</div>
                          </div>
                        )}
                      </td>
                      <td className="py-1.5 pr-2 align-top">
                        <div className="font-medium">{ev.action}</div>
                        {(ev.tool || ev.target) && (
                          <div className="font-mono text-[10px] text-slate-500 dark:text-slate-400">
                            {ev.tool}
                            {ev.target ? ` · ${ev.target}` : ""}
                          </div>
                        )}
                      </td>
                      <td className="py-1.5 pr-2 align-top whitespace-nowrap">
                        <span className="uppercase">{ev.source || "-"}</span>
                        {ev.peer ? (
                          <span className="ml-1 font-mono text-slate-500 dark:text-slate-400">
                            {ev.peer}
                          </span>
                        ) : null}
                      </td>
                      <td className="py-1.5 pr-2 align-top whitespace-nowrap">
                        <span
                          className={cx(
                            "rounded-xs px-1.5 py-0.5 text-[10px] font-semibold uppercase",
                            outcome === "ok"
                              ? "bg-emerald-100 text-emerald-800 dark:bg-emerald-900/40 dark:text-emerald-200"
                              : outcome === "denied"
                                ? "bg-rose-100 text-rose-800 dark:bg-rose-900/40 dark:text-rose-200"
                                : outcome === "busy"
                                  ? "bg-amber-100 text-amber-800 dark:bg-amber-900/40 dark:text-amber-200"
                                  : "bg-slate-200 text-slate-800 dark:bg-slate-700 dark:text-slate-200",
                          )}
                        >
                          {ev.status ?? 200} {outcome}
                        </span>
                      </td>
                      <td className="py-1.5 text-right align-top whitespace-nowrap text-slate-600 dark:text-slate-300">
                        {ev.durMs ? `${ev.durMs}ms` : "-"} · ↑{fmtBytes(ev.respBytes)} ↓
                        {fmtBytes(ev.reqBytes)}
                      </td>
                    </tr>
                  );
                })}
                {events.length === 0 && (
                  <tr>
                    <td colSpan={7} className="py-8 text-center text-slate-500 dark:text-slate-400">
                      No matching audit records
                    </td>
                  </tr>
                )}
              </tbody>
            </table>
            {ledger?.hasMore && (
              <div className="mt-3 flex justify-center">
                <button
                  type="button"
                  disabled={loading}
                  onClick={() => fetchLedger(ledger.nextBeforeSeq, true)}
                  className="cursor-pointer rounded-xs border border-slate-300 px-3 py-1 text-xs font-medium hover:bg-slate-100 focus-visible:outline-2 focus-visible:outline-offset-2 focus-visible:outline-sky-600 max-sm:min-h-11 dark:border-slate-700 dark:hover:bg-slate-800"
                >
                  Load older from MicroSD
                </button>
              </div>
            )}
          </div>
        </div>
      </div>
    </div>
  );
}
