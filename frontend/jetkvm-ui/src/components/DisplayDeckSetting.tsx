import { useEffect, useRef, useState } from "react";
import { LuArrowDown, LuArrowUp, LuEyeOff, LuPlus } from "react-icons/lu";

import { cx } from "@/cva.config";
import notifications from "@/notifications";
import {
  compatibleThemesForView,
  createDeckWriter,
  DECK_FAMILY_LABELS,
  DECK_PORT_STYLE_LABELS,
  DECK_THEME_LABELS,
  DECK_VIEW_CATALOG,
  DeckAutoCycleSec,
  DeckContrastMode,
  DeckPortBarMode,
  DeckPortBarStyle,
  DeckThemeId,
  DeckTraceRangeMode,
  DeckTraceScaleMode,
  deckHideView,
  deckMoveView,
  deckSelectActive,
  deckSetDefaultTheme,
  deckSetOptions,
  deckSetViewTheme,
  deckShowView,
  deckViewFamily,
  deckViewLabel,
  DisplayDeck,
  effectiveThemeForView,
  hiddenViewsByFamily,
} from "@/utils/displayDeck";
import { NestedSettingsGroup } from "@components/NestedSettingsGroup";
import { SelectMenuBasic } from "@components/SelectMenuBasic";
import { SettingsItem } from "@components/SettingsItem";
import { SettingsSectionHeader } from "@components/SettingsSectionHeader";
import { useRTCStore } from "@hooks/stores";
import { JsonRpcResponse, useJsonRpc } from "@hooks/useJsonRpc";

const ACTION_BTN_CLASS = cx(
  "inline-flex min-h-[44px] shrink-0 items-center justify-center rounded-sm border px-3 text-[13px] font-medium md:min-h-[36px]",
  "border-slate-800/30 bg-white text-black shadow-xs transition-colors",
  "hover:bg-blue-50/80 active:bg-blue-100/60",
  "dark:border-slate-300/20 dark:bg-slate-800 dark:text-white dark:hover:bg-slate-700",
  "focus-visible:ring-2 focus-visible:ring-blue-700 focus-visible:ring-offset-2 focus-visible:outline-hidden",
  "dark:focus-visible:ring-blue-400 dark:focus-visible:ring-offset-slate-800",
  "disabled:cursor-not-allowed disabled:opacity-40",
);

const ICON_BTN_CLASS = cx(
  "inline-flex min-h-[44px] min-w-[44px] items-center justify-center rounded-sm border md:min-h-[32px] md:min-w-[32px]",
  "border-slate-800/25 bg-white text-slate-800 shadow-2xs transition-colors",
  "hover:bg-blue-50/80 active:bg-blue-100/60",
  "dark:border-slate-300/20 dark:bg-slate-800 dark:text-slate-100 dark:hover:bg-slate-700",
  "focus-visible:ring-2 focus-visible:ring-blue-700 focus-visible:ring-offset-1 focus-visible:outline-hidden",
  "dark:focus-visible:ring-blue-400 dark:focus-visible:ring-offset-slate-800",
  "disabled:cursor-not-allowed disabled:opacity-40",
);

const CHIP_BTN_CLASS = cx(
  "inline-flex min-h-[44px] min-w-[44px] items-center justify-center gap-x-1.5 rounded-sm border px-2.5 text-xs font-medium md:min-h-[32px] md:min-w-0",
  "border-slate-800/25 bg-white text-slate-800 shadow-2xs transition-colors",
  "hover:bg-blue-50/80 active:bg-blue-100/60",
  "dark:border-slate-300/20 dark:bg-slate-800 dark:text-slate-100 dark:hover:bg-slate-700",
  "focus-visible:ring-2 focus-visible:ring-blue-700 focus-visible:ring-offset-1 focus-visible:outline-hidden",
  "dark:focus-visible:ring-blue-400 dark:focus-visible:ring-offset-slate-800",
  "disabled:cursor-not-allowed disabled:opacity-40",
);

const THEME_PREVIEW_STYLE: Record<DeckThemeId, { bg: string; fg: string; accent: string }> = {
  default: { bg: "#090e15", fg: "#f6f9fc", accent: "#63dbff" },
  classic: { bg: "#090e15", fg: "#f6f9fc", accent: "#c4ff53" },
  swiftui: { bg: "#030407", fg: "#ffffff", accent: "#5ad6ff" },
  material: { bg: "#faf4e6", fg: "#272120", accent: "#4e3584" },
  cyberpunk: { bg: "#0c0b17", fg: "#f6f6ff", accent: "#faff12" },
  vice_coast: { bg: "#150e2b", fg: "#fff6e7", accent: "#71f7ec" },
  blueprint: { bg: "#073574", fg: "#f6fcff", accent: "#73ecff" },
  pixel_grove: { bg: "#121629", fg: "#fff7d6", accent: "#b9fa80" },
  meticulous: { bg: "#f5f4ef", fg: "#181819", accent: "#12644b" },
};

function MiniSimulatedPreview({ deck }: { readonly deck: DisplayDeck }) {
  const viewSlug = deck.transientView ?? deck.activeView;
  const theme = effectiveThemeForView(deck, viewSlug);
  const pal = THEME_PREVIEW_STYLE[theme] ?? THEME_PREVIEW_STYLE.classic;
  const showStrip = deck.options.portBar !== "hidden";
  const stripLabel = DECK_PORT_STYLE_LABELS[deck.options.portBarStyle];

  return (
    <div className="flex flex-col items-start gap-2 sm:flex-row sm:items-center">
      <svg
        width="120"
        height="120"
        viewBox="0 0 240 240"
        role="img"
        aria-label={`Simulated preview of ${deckViewLabel(viewSlug)} in ${DECK_THEME_LABELS[theme]} theme`}
        className="shrink-0 rounded-md border border-slate-700/40 shadow-xs"
      >
        <rect x="0" y="0" width="240" height="240" fill={pal.bg} />
        {showStrip && (
          <>
            <rect x="0" y="0" width="240" height="36" fill="#05070b" />
            <line x1="0" y1="35" x2="240" y2="35" stroke="#29323c" strokeWidth="1" />
            <text x="14" y="23" fill="#e2e8f0" fontSize="13" fontFamily="system-ui, sans-serif">
              {stripLabel}
            </text>
            <circle cx="218" cy="18" r="5" fill="#4ade80" />
          </>
        )}
        <text
          x="16"
          y={showStrip ? 64 : 42}
          fill={pal.accent}
          fontSize="16"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {deckViewLabel(viewSlug)}
        </text>
        <text
          x="16"
          y={showStrip ? 116 : 98}
          fill={pal.fg}
          fontSize="36"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {deckViewFamily(viewSlug) === "meticulous" ? "93.2°C" : "42%"}
        </text>
        <rect
          x="16"
          y={showStrip ? 132 : 116}
          width="208"
          height="10"
          rx="5"
          fill={pal.accent}
          opacity="0.25"
        />
        <rect x="16" y={showStrip ? 132 : 116} width="128" height="10" rx="5" fill={pal.accent} />
        <text
          x="16"
          y="214"
          fill={pal.fg}
          opacity="0.78"
          fontSize="14"
          fontFamily="system-ui, sans-serif"
        >
          {`${DECK_THEME_LABELS[theme]} · Simulated`}
        </text>
      </svg>
      <div className="space-y-1 text-xs text-slate-600 dark:text-slate-300">
        <div className="font-semibold text-black dark:text-white">
          Simulated preview ({DECK_THEME_LABELS[theme]})
        </div>
        <div>
          Live readings stay on the Mini. Hold Bottom on the device to preview themes on real
          telemetry.
        </div>
      </div>
    </div>
  );
}

export function DisplayDeckSetting({ supported }: { readonly supported: boolean }) {
  const { send } = useJsonRpc();
  const { rpcDataChannel } = useRTCStore();
  const disconnected = rpcDataChannel?.readyState !== "open";
  const [deck, setDeck] = useState<DisplayDeck | null>(null);
  const [loadError, setLoadError] = useState<string | null>(null);
  const [expanded, setExpanded] = useState(false);
  const [confirmReset, setConfirmReset] = useState(false);

  const sendNow = useRef(send);
  useEffect(() => {
    sendNow.current = send;
  }, [send]);

  const [writer] = useState(() =>
    createDeckWriter({
      send: payload =>
        new Promise(resolve => {
          void sendNow
            .current("setDisplayDeck", payload, (resp: JsonRpcResponse) => {
              if ("error" in resp) {
                resolve({
                  ok: false,
                  conflict: resp.error.code === -32009,
                  error:
                    typeof resp.error.data === "string"
                      ? resp.error.data
                      : resp.error.message || "Failed to update dashboard deck",
                });
                return;
              }
              resolve({ ok: true, deck: resp.result as DisplayDeck });
            })
            .then(sent => {
              if (!sent) {
                resolve({ ok: false, conflict: false, error: "Device disconnected" });
              }
            });
        }),
      reload: () =>
        new Promise(resolve => {
          void sendNow
            .current("getDisplayDeck", {}, (resp: JsonRpcResponse) => {
              if ("error" in resp) {
                resolve(null);
                return;
              }
              resolve(resp.result as DisplayDeck);
            })
            .then(sent => {
              if (!sent) resolve(null);
            });
        }),
      show: setDeck,
      succeeded: msg => {
        if (msg) notifications.success(msg);
      },
      failed: err => notifications.error(err),
    }),
  );

  useEffect(() => {
    setDeck(null);
    setLoadError(null);
    if (!supported) return;
    writer.resetChannel();
    send("getDisplayDeck", {}, (resp: JsonRpcResponse) => {
      if ("error" in resp) {
        const msg = resp.error?.message || "Failed to read display deck";
        console.error("Failed to read display deck:", resp.error);
        setLoadError(msg);
        return;
      }
      setLoadError(null);
      writer.read(resp.result as DisplayDeck);
    });
  }, [send, supported, writer]);

  if (!supported) return null;
  if (deck === null) {
    return loadError ? (
      <div className="rounded border border-red-500/40 bg-red-500/10 px-3 py-2 text-xs text-red-700 dark:text-red-300">
        {loadError}
      </div>
    ) : null;
  }

  const hiddenGroups = hiddenViewsByFamily(deck);
  const canHide = deck.views.length > 1;

  return (
    <div className="space-y-4">
      <div className="h-px w-full bg-slate-800/10 dark:bg-slate-300/20" />
      <SettingsSectionHeader
        title="Physical Dashboard Deck"
        description="Choose which dashboards cycle on the Mini's 240×240 display, set per-dashboard themes, and configure the status strip."
      />
      <MiniSimulatedPreview deck={deck} />
      <SettingsItem
        className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
        title="Active Dashboard"
        description={
          deck.transientView
            ? `Activity auto-switch is currently showing ${deckViewLabel(deck.transientView)}. Tap the Mini's bottom button or choose a view to override.`
            : "Tap the bottom button on JetKVM Mini to cycle enabled views, or hold it to edit on-device."
        }
      >
        <SelectMenuBasic
          size="SM"
          label=""
          fullWidth
          className="shrink-0 sm:min-w-[12rem] [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
          disabled={disconnected}
          value={deck.transientView ?? deck.activeView}
          options={[
            ...(deck.transientView && !deck.views.includes(deck.transientView)
              ? [
                  {
                    value: deck.transientView,
                    label: `Auto: ${deckViewLabel(deck.transientView)}`,
                  },
                ]
              : []),
            ...deck.views.map((slug, index) => ({
              value: slug,
              label: `${index + 1}. ${deckViewLabel(slug)}`,
            })),
          ]}
          onChange={e => {
            if (e.target.value === deck.transientView) return;
            writer.writeDeck(deckSelectActive(deck, e.target.value));
          }}
        />
      </SettingsItem>
      <div className="flex items-center justify-between gap-x-8 rounded">
        <div className="space-y-0.5">
          <div className="text-base font-semibold text-black dark:text-white">
            Deck Views, Themes & Display Options
          </div>
          <div className="text-sm text-slate-700 dark:text-slate-300">
            {`${deck.views.length} of ${DECK_VIEW_CATALOG.length} views enabled · ${DECK_THEME_LABELS[deck.activeTheme]} theme · ${deck.customized ? "Custom order" : "Host default"}`}
          </div>
        </div>
        <button
          type="button"
          className={ACTION_BTN_CLASS}
          aria-expanded={expanded}
          aria-controls="display-deck-editor"
          onClick={() => setExpanded(prev => !prev)}
        >
          {expanded ? "Done" : "Customize"}
        </button>
      </div>

      {expanded && (
        <NestedSettingsGroup className="space-y-4">
          <div id="display-deck-editor" className="space-y-4">
            <div className="space-y-2">
              <div className="flex items-center justify-between gap-x-4">
                <div className="text-sm font-semibold text-black dark:text-white">
                  Enabled Cycle ({deck.views.length})
                </div>
                {deck.customized && !confirmReset && (
                  <button
                    type="button"
                    disabled={disconnected}
                    className={CHIP_BTN_CLASS}
                    onClick={() => setConfirmReset(true)}
                  >
                    Reset defaults
                  </button>
                )}
                {confirmReset && (
                  <div className="flex items-center gap-1.5">
                    <button
                      type="button"
                      className={CHIP_BTN_CLASS}
                      onClick={() => setConfirmReset(false)}
                    >
                      Keep current
                    </button>
                    <button
                      type="button"
                      disabled={disconnected}
                      className={cx(
                        CHIP_BTN_CLASS,
                        "border-amber-500 text-amber-700 dark:text-amber-300",
                      )}
                      onClick={() => {
                        setConfirmReset(false);
                        writer.resetDefaults();
                      }}
                    >
                      Confirm deck reset
                    </button>
                  </div>
                )}
              </div>
              <ul className="divide-y divide-slate-800/10 border-y border-slate-800/10 dark:divide-slate-300/15 dark:border-slate-300/15">
                {deck.views.map((slug, index) => {
                  const label = deckViewLabel(slug);
                  const famLabel = DECK_FAMILY_LABELS[deckViewFamily(slug)];
                  const isActive = !deck.transientView && slug === deck.activeView;
                  const compatThemes = compatibleThemesForView(slug);
                  const currentTheme = deck.themes[slug] ?? "default";
                  return (
                    <li
                      key={slug}
                      className="flex flex-wrap items-center justify-between gap-2 py-2"
                    >
                      <div className="flex min-w-0 items-center gap-x-2.5">
                        <span className="w-5 text-right text-xs font-medium text-slate-500 tabular-nums dark:text-slate-400">
                          {index + 1}
                        </span>
                        <span className="text-sm font-medium text-black dark:text-white">
                          {label}
                        </span>
                        <span className="text-xs text-slate-500 dark:text-slate-400">
                          {famLabel}
                        </span>
                      </div>
                      <div className="flex flex-wrap items-center gap-1.5">
                        <select
                          aria-label={`Theme for ${label}`}
                          disabled={disconnected}
                          value={currentTheme}
                          onChange={e =>
                            writer.writeDeck(
                              deckSetViewTheme(deck, slug, e.target.value as DeckThemeId),
                            )
                          }
                          className="h-8 rounded-sm border border-slate-800/25 bg-white px-2 text-xs text-slate-800 dark:border-slate-300/20 dark:bg-slate-800 dark:text-slate-100"
                        >
                          <option value="default">{`Default (${DECK_THEME_LABELS[effectiveThemeForView({ ...deck, themes: {} }, slug)]})`}</option>
                          {compatThemes.map(t => (
                            <option key={t} value={t}>
                              {DECK_THEME_LABELS[t]}
                            </option>
                          ))}
                        </select>
                        {isActive ? (
                          <span className="px-2 text-xs font-semibold text-blue-700 dark:text-blue-400">
                            Showing
                          </span>
                        ) : (
                          <button
                            type="button"
                            disabled={disconnected}
                            className={CHIP_BTN_CLASS}
                            onClick={() => writer.writeDeck(deckSelectActive(deck, slug))}
                          >
                            <span>Show</span>
                            <span className="sr-only">{` ${label}`}</span>
                          </button>
                        )}
                        <button
                          type="button"
                          className={ICON_BTN_CLASS}
                          disabled={disconnected || index === 0}
                          aria-label={`Move ${label} up`}
                          title={`Move ${label} up`}
                          onClick={() => writer.writeDeck(deckMoveView(deck, index, -1))}
                        >
                          <LuArrowUp className="h-3.5 w-3.5" aria-hidden="true" />
                        </button>
                        <button
                          type="button"
                          className={ICON_BTN_CLASS}
                          disabled={disconnected || index === deck.views.length - 1}
                          aria-label={`Move ${label} down`}
                          title={`Move ${label} down`}
                          onClick={() => writer.writeDeck(deckMoveView(deck, index, 1))}
                        >
                          <LuArrowDown className="h-3.5 w-3.5" aria-hidden="true" />
                        </button>
                        <button
                          type="button"
                          className={ICON_BTN_CLASS}
                          disabled={disconnected || !canHide}
                          aria-label={`Hide ${label}`}
                          title={`Hide ${label}`}
                          onClick={() => writer.writeDeck(deckHideView(deck, slug))}
                        >
                          <LuEyeOff className="h-3.5 w-3.5" aria-hidden="true" />
                        </button>
                      </div>
                    </li>
                  );
                })}
              </ul>
            </div>

            {hiddenGroups.length > 0 && (
              <div className="space-y-2.5">
                <div className="text-sm font-semibold text-black dark:text-white">
                  Hidden Dashboards
                </div>
                {hiddenGroups.map(group => (
                  <div key={group.family} className="space-y-1.5">
                    <div className="text-xs font-medium text-slate-600 dark:text-slate-400">
                      {group.label}
                    </div>
                    <div className="flex flex-wrap gap-1.5">
                      {group.entries.map(entry => (
                        <button
                          key={entry.slug}
                          type="button"
                          disabled={disconnected}
                          className={CHIP_BTN_CLASS}
                          onClick={() => writer.writeDeck(deckShowView(deck, entry.slug))}
                        >
                          <LuPlus className="h-3.5 w-3.5" aria-hidden="true" />
                          <span className="sr-only">Add </span>
                          <span>{entry.label}</span>
                          <span className="sr-only"> to deck</span>
                        </button>
                      ))}
                    </div>
                  </div>
                ))}
              </div>
            )}

            <div className="space-y-3 pt-1">
              <div className="text-sm font-semibold text-black dark:text-white">
                Display-Wide Options
              </div>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Default Theme"
                description="Inherited by newly enabled dashboards unless overridden per view"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="shrink-0 sm:min-w-[11rem] [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={deck.defaultTheme}
                  options={[
                    { value: "classic", label: "Classic" },
                    { value: "swiftui", label: "SwiftUI" },
                    { value: "material", label: "Material" },
                    { value: "cyberpunk", label: "Cyberpunk" },
                    { value: "vice_coast", label: "Vice Coast" },
                    { value: "blueprint", label: "Blueprint" },
                    { value: "pixel_grove", label: "Pixel Grove" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(deckSetDefaultTheme(deck, e.target.value as DeckThemeId));
                  }}
                />
              </SettingsItem>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Status Strip Style"
                description="Visual treatment for HDMI, USB, and viewer connection indicators"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="shrink-0 sm:min-w-[11rem] [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={deck.options.portBarStyle}
                  options={[
                    { value: "port_labels", label: "Port Labels" },
                    { value: "twin_ports", label: "Twin Ports" },
                    { value: "smart_alert", label: "Smart Alert" },
                    { value: "link_stats", label: "Link Stats" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(
                      deckSetOptions(deck, { portBarStyle: e.target.value as DeckPortBarStyle }),
                    );
                  }}
                />
              </SettingsItem>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Status Strip Visibility"
                description="Show always, only on port/link alerts, or hide for full-bleed themes"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="shrink-0 sm:min-w-[11rem] [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={deck.options.portBar}
                  options={[
                    { value: "always", label: "Always visible" },
                    { value: "auto", label: "Auto on alert" },
                    { value: "hidden", label: "Hidden" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(
                      deckSetOptions(deck, { portBar: e.target.value as DeckPortBarMode }),
                    );
                  }}
                />
              </SettingsItem>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Activity Auto-Switch"
                description="Switch temporarily for espresso readiness, 3D prints, homelab alerts, and viewers"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="shrink-0 sm:min-w-[11rem] [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={deck.options.autoSwitch ? "on" : "off"}
                  options={[
                    { value: "on", label: "Automatic" },
                    { value: "off", label: "Off (manual only)" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(deckSetOptions(deck, { autoSwitch: e.target.value === "on" }));
                  }}
                />
              </SettingsItem>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Auto-Cycle"
                description="Advance enabled views while idle (pauses during customization and active KVM)"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="shrink-0 sm:min-w-[11rem] [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={String(deck.options.autoCycleSec)}
                  options={[
                    { value: "0", label: "Off" },
                    { value: "10", label: "Every 10 seconds" },
                    { value: "30", label: "Every 30 seconds" },
                    { value: "60", label: "Every 60 seconds" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(
                      deckSetOptions(deck, {
                        autoCycleSec: Number.parseInt(e.target.value, 10) as DeckAutoCycleSec,
                      }),
                    );
                  }}
                />
              </SettingsItem>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Chart Time Range"
                description="History window shown in sparklines and throughput charts"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="shrink-0 sm:min-w-[11rem] [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={deck.options.traceRange}
                  options={[
                    { value: "60s", label: "60 seconds" },
                    { value: "30s", label: "30 seconds" },
                    { value: "15s", label: "15 seconds" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(
                      deckSetOptions(deck, {
                        traceRange: e.target.value as DeckTraceRangeMode,
                      }),
                    );
                  }}
                />
              </SettingsItem>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Chart Scaling"
                description="Vertical range for sparklines and throughput charts"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="shrink-0 sm:min-w-[11rem] [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={deck.options.traceScale}
                  options={[
                    { value: "60s", label: "Fixed full scale" },
                    { value: "peak", label: "Auto-range to peak" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(
                      deckSetOptions(deck, {
                        traceScale: e.target.value as DeckTraceScaleMode,
                      }),
                    );
                  }}
                />
              </SettingsItem>
              <SettingsItem
                className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                size="SM"
                title="Contrast & Night Mode"
                description="Readability preset for bright desks or dark rooms"
              >
                <SelectMenuBasic
                  size="SM"
                  label=""
                  fullWidth
                  className="shrink-0 sm:min-w-[11rem] [&_select]:min-h-[44px] md:[&_select]:min-h-[36px]"
                  disabled={disconnected}
                  value={deck.options.contrast}
                  options={[
                    { value: "standard", label: "Standard" },
                    { value: "high", label: "High contrast" },
                    { value: "night", label: "Night dim" },
                  ]}
                  onChange={e => {
                    writer.writeDeck(
                      deckSetOptions(deck, { contrast: e.target.value as DeckContrastMode }),
                    );
                  }}
                />
              </SettingsItem>
            </div>
          </div>
        </NestedSettingsGroup>
      )}
    </div>
  );
}
