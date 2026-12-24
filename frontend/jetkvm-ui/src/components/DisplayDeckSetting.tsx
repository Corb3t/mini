import { useEffect, useRef, useState } from "react";
import {
  LuArrowDown,
  LuArrowUp,
  LuChevronDown,
  LuChevronLeft,
  LuChevronRight,
  LuEyeOff,
  LuGripVertical,
  LuPlus,
  LuSlidersHorizontal,
} from "react-icons/lu";

import { cx } from "@/cva.config";
import notifications from "@/notifications";
import {
  compatibleThemesForView,
  createDeckWriter,
  DECK_FAMILY_LABELS,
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
  deckMoveViewToIndex,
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
  "inline-flex min-h-[44px] shrink-0 items-center justify-center gap-x-1.5 rounded-md border px-3 text-[13px] font-medium md:min-h-[34px]",
  "border-slate-800/25 bg-white text-slate-900 shadow-2xs transition-colors",
  "hover:bg-blue-50/80 active:bg-blue-100/60",
  "dark:border-slate-300/20 dark:bg-slate-800 dark:text-white dark:hover:bg-slate-700",
  "focus-visible:ring-2 focus-visible:ring-blue-700 focus-visible:ring-offset-2 focus-visible:outline-hidden",
  "dark:focus-visible:ring-blue-400 dark:focus-visible:ring-offset-slate-800",
  "disabled:cursor-not-allowed disabled:opacity-40",
);

const ICON_BTN_CLASS = cx(
  "inline-flex min-h-[40px] min-w-[40px] items-center justify-center rounded-md border md:min-h-[30px] md:min-w-[30px]",
  "border-slate-800/20 bg-white text-slate-700 shadow-2xs transition-colors",
  "hover:bg-blue-50/80 hover:text-slate-950 active:bg-blue-100/60",
  "dark:border-slate-300/20 dark:bg-slate-800 dark:text-slate-200 dark:hover:bg-slate-700 dark:hover:text-white",
  "focus-visible:ring-2 focus-visible:ring-blue-700 focus-visible:ring-offset-1 focus-visible:outline-hidden",
  "dark:focus-visible:ring-blue-400 dark:focus-visible:ring-offset-slate-800",
  "disabled:cursor-not-allowed disabled:opacity-35",
);

const CHIP_BTN_CLASS = cx(
  "inline-flex min-h-[40px] min-w-[40px] items-center justify-center gap-x-1.5 rounded-md border px-2.5 text-xs font-medium md:min-h-[30px] md:min-w-0",
  "border-slate-800/20 bg-white text-slate-800 shadow-2xs transition-colors",
  "hover:bg-blue-50/80 active:bg-blue-100/60",
  "dark:border-slate-300/20 dark:bg-slate-800 dark:text-slate-100 dark:hover:bg-slate-700",
  "focus-visible:ring-2 focus-visible:ring-blue-700 focus-visible:ring-offset-1 focus-visible:outline-hidden",
  "dark:focus-visible:ring-blue-400 dark:focus-visible:ring-offset-slate-800",
  "disabled:cursor-not-allowed disabled:opacity-40",
);

interface ThemePalette {
  bg: string;
  surface: string;
  fg: string;
  muted: string;
  accent: string;
  sub: string;
}

const THEME_PALETTES: Record<DeckThemeId, ThemePalette> = {
  default: {
    bg: "#090e15",
    surface: "#121b27",
    fg: "#f6f9fc",
    muted: "#94a3b8",
    accent: "#63dbff",
    sub: "#c4ff53",
  },
  classic: {
    bg: "#090e15",
    surface: "#121b27",
    fg: "#f6f9fc",
    muted: "#94a3b8",
    accent: "#c4ff53",
    sub: "#63dbff",
  },
  swiftui: {
    bg: "#030407",
    surface: "#141820",
    fg: "#ffffff",
    muted: "#9aa4b2",
    accent: "#5ad6ff",
    sub: "#a6fb40",
  },
  material: {
    bg: "#faf4e6",
    surface: "#ede4d0",
    fg: "#272120",
    muted: "#6b5d57",
    accent: "#4e3584",
    sub: "#2c7a4b",
  },
  cyberpunk: {
    bg: "#0c0b17",
    surface: "#18152b",
    fg: "#f6f6ff",
    muted: "#a5a0c8",
    accent: "#faff12",
    sub: "#55fff3",
  },
  vice_coast: {
    bg: "#150e2b",
    surface: "#231942",
    fg: "#fff6e7",
    muted: "#cbbbe0",
    accent: "#71f7ec",
    sub: "#ff9bd6",
  },
  blueprint: {
    bg: "#073574",
    surface: "#0c4592",
    fg: "#f6fcff",
    muted: "#b8dcf8",
    accent: "#73ecff",
    sub: "#ffffff",
  },
  pixel_grove: {
    bg: "#121629",
    surface: "#1d2440",
    fg: "#fff7d6",
    muted: "#a7b4d4",
    accent: "#b9fa80",
    sub: "#75e4f2",
  },
};

function StatusStripSvg({
  style,
  pal,
}: {
  readonly style: DeckPortBarStyle;
  readonly pal: ThemePalette;
}) {
  const barBg = pal.bg === "#faf4e6" ? "#e5dac3" : "#05070b";
  const barBorder = pal.bg === "#faf4e6" ? "#cfc2a8" : "#242e3a";
  const barFg = pal.bg === "#faf4e6" ? "#272120" : "#e2e8f0";
  const okColor = pal.bg === "#faf4e6" ? "#15803d" : "#4ade80";

  return (
    <g>
      <rect x="0" y="0" width="240" height="34" fill={barBg} />
      <line x1="0" y1="34" x2="240" y2="34" stroke={barBorder} strokeWidth="1" />
      {style === "port_labels" && (
        <>
          <rect x="10" y="8" width="54" height="18" rx="4" fill={pal.surface} />
          <circle cx="20" cy="17" r="3.5" fill={okColor} />
          <text
            x="28"
            y="21"
            fill={barFg}
            fontSize="10"
            fontWeight="700"
            fontFamily="system-ui, sans-serif"
          >
            HDMI
          </text>
          <rect x="70" y="8" width="48" height="18" rx="4" fill={pal.surface} />
          <circle cx="80" cy="17" r="3.5" fill={okColor} />
          <text
            x="88"
            y="21"
            fill={barFg}
            fontSize="10"
            fontWeight="700"
            fontFamily="system-ui, sans-serif"
          >
            USB
          </text>
          <circle cx="222" cy="17" r="4" fill={pal.accent} />
        </>
      )}
      {style === "twin_ports" && (
        <>
          <rect x="10" y="7" width="96" height="20" rx="5" fill={pal.surface} />
          <rect x="14" y="11" width="4" height="12" rx="2" fill={okColor} />
          <text
            x="24"
            y="21"
            fill={barFg}
            fontSize="10"
            fontWeight="700"
            fontFamily="system-ui, sans-serif"
          >
            HDMI 1080p
          </text>
          <rect x="114" y="7" width="76" height="20" rx="5" fill={pal.surface} />
          <rect x="118" y="11" width="4" height="12" rx="2" fill={okColor} />
          <text
            x="128"
            y="21"
            fill={barFg}
            fontSize="10"
            fontWeight="700"
            fontFamily="system-ui, sans-serif"
          >
            USB HID
          </text>
          <circle cx="222" cy="17" r="4" fill={pal.accent} />
        </>
      )}
      {style === "smart_alert" && (
        <>
          <circle cx="18" cy="17" r="4" fill={okColor} />
          <text
            x="28"
            y="21"
            fill={barFg}
            fontSize="10.5"
            fontWeight="600"
            fontFamily="system-ui, sans-serif"
          >
            Ports OK
          </text>
          <text
            x="228"
            y="21"
            textAnchor="end"
            fill={pal.muted}
            fontSize="10"
            fontFamily="system-ui, sans-serif"
          >
            1080p
          </text>
        </>
      )}
      {style === "link_stats" && (
        <>
          <circle cx="16" cy="17" r="3.5" fill={okColor} />
          <text
            x="25"
            y="21"
            fill={barFg}
            fontSize="10.5"
            fontWeight="700"
            fontFamily="system-ui, sans-serif"
          >
            1080p · 30
          </text>
          <text
            x="228"
            y="21"
            textAnchor="end"
            fill={pal.accent}
            fontSize="10.5"
            fontWeight="600"
            fontFamily="system-ui, sans-serif"
          >
            18 ms
          </text>
        </>
      )}
    </g>
  );
}

function FaceBodySvg({
  slug,
  pal,
  topY,
  traceRange,
  traceScale,
  highContrast,
}: {
  readonly slug: string;
  readonly pal: ThemePalette;
  readonly topY: number;
  readonly traceRange: DeckTraceRangeMode;
  readonly traceScale: DeckTraceScaleMode;
  readonly highContrast: boolean;
}) {
  const mutedOpacity = highContrast ? 0.92 : 0.72;
  const label = deckViewLabel(slug);

  if (slug === "twin_dials" || slug === "bambu_time_dial" || slug === "unraid_load_rings") {
    const leftVal = slug === "bambu_time_dial" ? "68%" : "38%";
    const leftSub = slug === "bambu_time_dial" ? "DONE" : "CPU";
    const rightVal = slug === "bambu_time_dial" ? "1:42" : "62%";
    const rightSub = slug === "bambu_time_dial" ? "LEFT" : "MEM";
    return (
      <g>
        <text
          x="14"
          y={topY + 14}
          fill={pal.accent}
          fontSize="13"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {label}
        </text>
        <circle cx="64" cy={topY + 86} r="42" fill="none" stroke={pal.surface} strokeWidth="10" />
        <circle
          cx="64"
          cy={topY + 86}
          r="42"
          fill="none"
          stroke={pal.accent}
          strokeWidth="10"
          strokeDasharray="175 264"
          strokeLinecap="round"
          transform={`rotate(-90 64 ${topY + 86})`}
        />
        <text
          x="64"
          y={topY + 88}
          textAnchor="middle"
          fill={pal.fg}
          fontSize="20"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {leftVal}
        </text>
        <text
          x="64"
          y={topY + 105}
          textAnchor="middle"
          fill={pal.muted}
          opacity={mutedOpacity}
          fontSize="10"
          fontWeight="600"
          fontFamily="system-ui, sans-serif"
        >
          {leftSub}
        </text>
        <circle cx="176" cy={topY + 86} r="42" fill="none" stroke={pal.surface} strokeWidth="10" />
        <circle
          cx="176"
          cy={topY + 86}
          r="42"
          fill="none"
          stroke={pal.sub}
          strokeWidth="10"
          strokeDasharray="150 264"
          strokeLinecap="round"
          transform={`rotate(-90 176 ${topY + 86})`}
        />
        <text
          x="176"
          y={topY + 88}
          textAnchor="middle"
          fill={pal.fg}
          fontSize="20"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {rightVal}
        </text>
        <text
          x="176"
          y={topY + 105}
          textAnchor="middle"
          fill={pal.muted}
          opacity={mutedOpacity}
          fontSize="10"
          fontWeight="600"
          fontFamily="system-ui, sans-serif"
        >
          {rightSub}
        </text>
        <rect x="14" y={topY + 146} width="212" height="24" rx="6" fill={pal.surface} />
        <text
          x="24"
          y={topY + 162}
          fill={pal.muted}
          opacity={mutedOpacity}
          fontSize="10.5"
          fontFamily="system-ui, sans-serif"
        >
          {slug === "bambu_time_dial" ? "Layer 184 / 260" : "Load 1.42 · 48°C"}
        </text>
      </g>
    );
  }

  if (slug === "channels" || slug === "bambu_spool_rack" || slug === "unraid_array_bay") {
    const rows =
      slug === "bambu_spool_rack"
        ? [
            { name: "A1 PLA", pct: 0.82, val: "82%", col: pal.accent },
            { name: "A2 PETG", pct: 0.56, val: "56%", col: pal.sub },
            { name: "A3 ABS", pct: 0.34, val: "34%", col: pal.accent },
            { name: "A4 TPU", pct: 0.91, val: "91%", col: pal.sub },
          ]
        : slug === "unraid_array_bay"
          ? [
              { name: "Disk 1", pct: 0.74, val: "74%", col: pal.accent },
              { name: "Disk 2", pct: 0.61, val: "61%", col: pal.accent },
              { name: "Cache", pct: 0.43, val: "43%", col: pal.sub },
              { name: "Parity", pct: 1.0, val: "OK", col: "#4ade80" },
            ]
          : [
              { name: "CPU", pct: 0.42, val: "42%", col: pal.accent },
              { name: "MEM", pct: 0.64, val: "64%", col: pal.sub },
              { name: "GPU", pct: 0.28, val: "28%", col: pal.accent },
              { name: "DISK", pct: 0.51, val: "51%", col: pal.sub },
            ];
    return (
      <g>
        <text
          x="14"
          y={topY + 14}
          fill={pal.accent}
          fontSize="13"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {label}
        </text>
        {rows.map((r, i) => {
          const y = topY + 28 + i * 36;
          return (
            <g key={r.name}>
              <text
                x="14"
                y={y + 12}
                fill={pal.fg}
                fontSize="11.5"
                fontWeight="600"
                fontFamily="system-ui, sans-serif"
              >
                {r.name}
              </text>
              <text
                x="226"
                y={y + 12}
                textAnchor="end"
                fill={pal.muted}
                opacity={mutedOpacity}
                fontSize="11"
                fontFamily="system-ui, sans-serif"
              >
                {r.val}
              </text>
              <rect x="14" y={y + 18} width="212" height="8" rx="4" fill={pal.surface} />
              <rect
                x="14"
                y={y + 18}
                width={Math.round(212 * r.pct)}
                height="8"
                rx="4"
                fill={r.col}
              />
            </g>
          );
        })}
      </g>
    );
  }

  if (
    slug === "traffic" ||
    slug === "network" ||
    slug === "home_net_bands" ||
    slug === "unraid_strip_chart"
  ) {
    return (
      <g>
        <text
          x="14"
          y={topY + 14}
          fill={pal.accent}
          fontSize="13"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {label}
        </text>
        <text
          x="226"
          y={topY + 14}
          textAnchor="end"
          fill={pal.muted}
          opacity={mutedOpacity}
          fontSize="10.5"
          fontFamily="system-ui, sans-serif"
        >
          {traceScale === "peak" ? `${traceRange} · Peak` : traceRange}
        </text>
        <rect x="14" y={topY + 24} width="102" height="44" rx="6" fill={pal.surface} />
        <text
          x="22"
          y={topY + 40}
          fill={pal.muted}
          opacity={mutedOpacity}
          fontSize="10"
          fontFamily="system-ui, sans-serif"
        >
          DOWN
        </text>
        <text
          x="22"
          y={topY + 60}
          fill={pal.accent}
          fontSize="17"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          428 Mb/s
        </text>
        <rect x="124" y={topY + 24} width="102" height="44" rx="6" fill={pal.surface} />
        <text
          x="132"
          y={topY + 40}
          fill={pal.muted}
          opacity={mutedOpacity}
          fontSize="10"
          fontFamily="system-ui, sans-serif"
        >
          UP
        </text>
        <text
          x="132"
          y={topY + 60}
          fill={pal.sub}
          fontSize="17"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          112 Mb/s
        </text>
        <rect x="14" y={topY + 78} width="212" height="92" rx="8" fill={pal.surface} />
        <polyline
          fill="none"
          stroke={pal.accent}
          strokeWidth="2.5"
          points={`22,${topY + 148} 48,${topY + 132} 74,${topY + 138} 102,${topY + 104} 130,${topY + 116} 158,${topY + 96} 188,${topY + 108} 218,${topY + 98}`}
        />
        <polyline
          fill="none"
          stroke={pal.sub}
          strokeWidth="2"
          opacity="0.85"
          points={`22,${topY + 158} 48,${topY + 154} 74,${topY + 148} 102,${topY + 144} 130,${topY + 150} 158,${topY + 136} 188,${topY + 142} 218,${topY + 138}`}
        />
      </g>
    );
  }

  if (slug === "agent_watch" || slug === "ai_ops") {
    const items =
      slug === "agent_watch"
        ? [
            { name: "Claude Code", state: "ACTIVE", col: pal.accent },
            { name: "MCP Bridge", state: "READY", col: "#4ade80" },
            { name: "WebRTC Viewer", state: "1 LIVE", col: pal.sub },
          ]
        : [
            { name: "Tailscale", state: "ONLINE", col: "#4ade80" },
            { name: "API Tokens", state: "4 ACTIVE", col: pal.accent },
            { name: "Agent Gate", state: "OPEN", col: pal.sub },
          ];
    return (
      <g>
        <text
          x="14"
          y={topY + 14}
          fill={pal.accent}
          fontSize="13"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {label}
        </text>
        {items.map((item, i) => {
          const y = topY + 28 + i * 48;
          return (
            <g key={item.name}>
              <rect x="14" y={y} width="212" height="40" rx="7" fill={pal.surface} />
              <circle cx="28" cy={y + 20} r="4.5" fill={item.col} />
              <text
                x="40"
                y={y + 24}
                fill={pal.fg}
                fontSize="12.5"
                fontWeight="600"
                fontFamily="system-ui, sans-serif"
              >
                {item.name}
              </text>
              <text
                x="216"
                y={y + 24}
                textAnchor="end"
                fill={item.col}
                fontSize="10.5"
                fontWeight="700"
                fontFamily="system-ui, sans-serif"
              >
                {item.state}
              </text>
            </g>
          );
        })}
      </g>
    );
  }

  if (slug === "mosaic" || slug === "unraid_container_wall") {
    const tiles =
      slug === "unraid_container_wall"
        ? [
            { k: "plex", v: "UP", col: "#4ade80" },
            { k: "immich", v: "UP", col: "#4ade80" },
            { k: "caddy", v: "UP", col: "#4ade80" },
            { k: "mqtt", v: "UP", col: "#4ade80" },
            { k: "bambu", v: "UP", col: pal.accent },
            { k: "backup", v: "IDLE", col: pal.sub },
          ]
        : [
            { k: "CPU", v: "38%", col: pal.accent },
            { k: "MEM", v: "62%", col: pal.sub },
            { k: "NET", v: "42M", col: pal.accent },
            { k: "TEMP", v: "48°", col: "#4ade80" },
          ];
    const cols = slug === "unraid_container_wall" ? 2 : 2;
    const tileH = slug === "unraid_container_wall" ? 44 : 68;
    return (
      <g>
        <text
          x="14"
          y={topY + 14}
          fill={pal.accent}
          fontSize="13"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {label}
        </text>
        {tiles.map((t, i) => {
          const colIdx = i % cols;
          const rowIdx = Math.floor(i / cols);
          const x = 14 + colIdx * 110;
          const y = topY + 26 + rowIdx * (tileH + 8);
          return (
            <g key={t.k}>
              <rect x={x} y={y} width="102" height={tileH} rx="7" fill={pal.surface} />
              <text
                x={x + 10}
                y={y + 18}
                fill={pal.muted}
                opacity={mutedOpacity}
                fontSize="10.5"
                fontFamily="system-ui, sans-serif"
              >
                {t.k}
              </text>
              <text
                x={x + 10}
                y={y + (tileH > 50 ? 48 : 36)}
                fill={t.col}
                fontSize={tileH > 50 ? "20" : "13"}
                fontWeight="700"
                fontFamily="system-ui, sans-serif"
              >
                {t.v}
              </text>
            </g>
          );
        })}
      </g>
    );
  }

  if (slug === "bambu_build_plate" || slug === "bambu_layer_stack") {
    return (
      <g>
        <text
          x="14"
          y={topY + 14}
          fill={pal.accent}
          fontSize="13"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {label}
        </text>
        <text
          x="14"
          y={topY + 56}
          fill={pal.fg}
          fontSize="34"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          71%
        </text>
        <text
          x="226"
          y={topY + 52}
          textAnchor="end"
          fill={pal.sub}
          fontSize="13"
          fontWeight="600"
          fontFamily="system-ui, sans-serif"
        >
          184 / 260
        </text>
        <rect x="14" y={topY + 72} width="212" height="12" rx="6" fill={pal.surface} />
        <rect x="14" y={topY + 72} width="150" height="12" rx="6" fill={pal.accent} />
        <rect x="14" y={topY + 100} width="212" height="64" rx="8" fill={pal.surface} />
        <text
          x="24"
          y={topY + 124}
          fill={pal.fg}
          fontSize="12"
          fontWeight="600"
          fontFamily="system-ui, sans-serif"
        >
          bracket_v4.3mf
        </text>
        <text
          x="24"
          y={topY + 146}
          fill={pal.muted}
          opacity={mutedOpacity}
          fontSize="11"
          fontFamily="system-ui, sans-serif"
        >
          A1 PLA · 215°C · 42m left
        </text>
      </g>
    );
  }

  if (slug === "bambu_thermals") {
    return (
      <g>
        <text
          x="14"
          y={topY + 14}
          fill={pal.accent}
          fontSize="13"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {label}
        </text>
        <rect x="14" y={topY + 26} width="102" height="90" rx="8" fill={pal.surface} />
        <text
          x="24"
          y={topY + 46}
          fill={pal.muted}
          opacity={mutedOpacity}
          fontSize="11"
          fontFamily="system-ui, sans-serif"
        >
          NOZZLE
        </text>
        <text
          x="24"
          y={topY + 84}
          fill={pal.accent}
          fontSize="26"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          215°
        </text>
        <text
          x="24"
          y={topY + 104}
          fill={pal.muted}
          opacity={mutedOpacity}
          fontSize="10"
          fontFamily="system-ui, sans-serif"
        >
          Target 215°C
        </text>
        <rect x="124" y={topY + 26} width="102" height="90" rx="8" fill={pal.surface} />
        <text
          x="134"
          y={topY + 46}
          fill={pal.muted}
          opacity={mutedOpacity}
          fontSize="11"
          fontFamily="system-ui, sans-serif"
        >
          BED
        </text>
        <text
          x="134"
          y={topY + 84}
          fill={pal.sub}
          fontSize="26"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          60°
        </text>
        <text
          x="134"
          y={topY + 104}
          fill={pal.muted}
          opacity={mutedOpacity}
          fontSize="10"
          fontFamily="system-ui, sans-serif"
        >
          Target 60°C
        </text>
        <rect x="14" y={topY + 126} width="212" height="36" rx="7" fill={pal.surface} />
        <text
          x="24"
          y={topY + 148}
          fill={pal.fg}
          fontSize="11.5"
          fontFamily="system-ui, sans-serif"
        >
          Chamber 34°C · Fan 80%
        </text>
      </g>
    );
  }

  if (
    slug === "overview" ||
    slug === "desk_card" ||
    slug === "bambu_job_ticket" ||
    slug === "home_net_overview"
  ) {
    const rows =
      slug === "bambu_job_ticket"
        ? [
            ["Job", "bracket_v4.3mf"],
            ["Material", "A1 Matte PLA"],
            ["Layer", "184 / 260"],
            ["Remaining", "42 min"],
          ]
        : slug === "home_net_overview"
          ? [
              ["WAN", "Online · 12 ms"],
              ["Down", "428 Mb/s"],
              ["Clients", "24 active"],
              ["Wi-Fi", "5 GHz · -58 dBm"],
            ]
          : [
              ["Host", "mac-mini"],
              ["Tailscale", "100.64.x.x"],
              ["Video", "1920×1080@30"],
              ["Deck", "Synced"],
            ];
    return (
      <g>
        <text
          x="14"
          y={topY + 14}
          fill={pal.accent}
          fontSize="13"
          fontWeight="700"
          fontFamily="system-ui, sans-serif"
        >
          {label}
        </text>
        <rect x="14" y={topY + 26} width="212" height="142" rx="8" fill={pal.surface} />
        {rows.map(([k, v], i) => {
          const y = topY + 52 + i * 32;
          return (
            <g key={k}>
              <text
                x="24"
                y={y}
                fill={pal.muted}
                opacity={mutedOpacity}
                fontSize="11.5"
                fontFamily="system-ui, sans-serif"
              >
                {k}
              </text>
              <text
                x="216"
                y={y}
                textAnchor="end"
                fill={pal.fg}
                fontSize="12"
                fontWeight="600"
                fontFamily="system-ui, sans-serif"
              >
                {v}
              </text>
            </g>
          );
        })}
      </g>
    );
  }

  return (
    <g>
      <text
        x="14"
        y={topY + 14}
        fill={pal.accent}
        fontSize="13"
        fontWeight="700"
        fontFamily="system-ui, sans-serif"
      >
        {label}
      </text>
      <text
        x="226"
        y={topY + 14}
        textAnchor="end"
        fill={pal.muted}
        opacity={mutedOpacity}
        fontSize="10.5"
        fontFamily="system-ui, sans-serif"
      >
        {traceRange}
      </text>
      <text
        x="14"
        y={topY + 56}
        fill={pal.fg}
        fontSize="34"
        fontWeight="700"
        fontFamily="system-ui, sans-serif"
      >
        38%
      </text>
      <text
        x="98"
        y={topY + 52}
        fill={pal.sub}
        fontSize="13"
        fontWeight="600"
        fontFamily="system-ui, sans-serif"
      >
        CPU
      </text>
      <rect x="14" y={topY + 72} width="212" height="62" rx="8" fill={pal.surface} />
      <polyline
        fill="none"
        stroke={pal.accent}
        strokeWidth="2.5"
        points={`22,${topY + 118} 52,${topY + 110} 82,${topY + 114} 112,${topY + 92} 142,${topY + 100} 172,${topY + 86} 218,${topY + 94}`}
      />
      <rect x="14" y={topY + 144} width="212" height="24" rx="6" fill={pal.surface} />
      <text
        x="24"
        y={topY + 160}
        fill={pal.muted}
        opacity={mutedOpacity}
        fontSize="10.5"
        fontFamily="system-ui, sans-serif"
      >
        MEM 62% · 48°C
      </text>
    </g>
  );
}

function MiniDeckPreview({
  deck,
  viewSlug,
}: {
  readonly deck: DisplayDeck;
  readonly viewSlug: string;
}) {
  const theme = effectiveThemeForView(deck, viewSlug);
  const pal = THEME_PALETTES[theme] ?? THEME_PALETTES.classic;
  const showStrip = deck.options.portBar !== "hidden";
  const topY = showStrip ? 46 : 16;
  const highContrast = deck.options.contrast === "high";
  const isNight = deck.options.contrast === "night";

  return (
    <div className="relative inline-flex items-center rounded-2xl border border-slate-700/80 bg-slate-950 p-2.5 shadow-md">
      <svg
        width="164"
        height="164"
        viewBox="0 0 240 240"
        role="img"
        aria-label={`Simulated preview of ${deckViewLabel(viewSlug)} in ${DECK_THEME_LABELS[theme]} theme`}
        className="block shrink-0 rounded-lg border border-white/10"
      >
        <rect x="0" y="0" width="240" height="240" fill={pal.bg} />
        {showStrip && <StatusStripSvg style={deck.options.portBarStyle} pal={pal} />}
        <FaceBodySvg
          slug={viewSlug}
          pal={pal}
          topY={topY}
          traceRange={deck.options.traceRange}
          traceScale={deck.options.traceScale}
          highContrast={highContrast}
        />
        {isNight && <rect x="0" y="0" width="240" height="240" fill="#090604" opacity="0.38" />}
      </svg>
      <div aria-hidden="true" className="ml-1.5 flex flex-col justify-between self-stretch py-6">
        <span className="h-5 w-1 rounded-full bg-slate-600" />
        <span className="h-5 w-1 rounded-full bg-slate-600" />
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
  const [selectedSlug, setSelectedSlug] = useState<string | null>(null);
  const [optionsOpen, setOptionsOpen] = useState(false);
  const [confirmReset, setConfirmReset] = useState(false);
  const [dragIndex, setDragIndex] = useState<number | null>(null);
  const [dropIndex, setDropIndex] = useState<number | null>(null);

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
    setSelectedSlug(null);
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

  const liveSlug = deck.transientView ?? deck.activeView;
  const focusedSlug = selectedSlug && deck.views.includes(selectedSlug) ? selectedSlug : liveSlug;
  const focusedSlot = deck.views.indexOf(focusedSlug);
  const focusedIsLive = focusedSlug === liveSlug;
  const focusedLabel = deckViewLabel(focusedSlug);
  const focusedFamily = DECK_FAMILY_LABELS[deckViewFamily(focusedSlug)];
  const focusedOverrideTheme = deck.themes[focusedSlug] ?? "default";
  const focusedInheritedTheme = effectiveThemeForView({ ...deck, themes: {} }, focusedSlug);
  const compatThemes = compatibleThemesForView(focusedSlug);
  const hiddenGroups = hiddenViewsByFamily(deck);
  const canHide = deck.views.length > 1;

  const stepPreview = (delta: -1 | 1) => {
    if (deck.views.length === 0) return;
    const base = focusedSlot >= 0 ? focusedSlot : 0;
    const nextIdx = (base + delta + deck.views.length) % deck.views.length;
    setSelectedSlug(deck.views[nextIdx]);
  };

  return (
    <div className="space-y-5">
      <div className="h-px w-full bg-slate-800/10 dark:bg-slate-300/20" />
      <SettingsSectionHeader
        title="Physical Dashboard Deck"
        description="Arrange the dashboards that cycle on the Mini's 240×240 screen, pick per-view themes, and tune display options directly from this device."
      />

      {deck.transientView && (
        <div className="flex flex-wrap items-center justify-between gap-2 rounded-md border border-blue-500/30 bg-blue-500/10 px-3 py-2 text-xs text-blue-900 dark:text-blue-200">
          <span>
            Activity auto-switch is currently showing{" "}
            <strong className="font-semibold">{deckViewLabel(deck.transientView)}</strong> on the
            Mini.
          </span>
          <button
            type="button"
            disabled={disconnected}
            className={CHIP_BTN_CLASS}
            onClick={() => writer.writeDeck(deckSelectActive(deck, deck.activeView))}
          >
            Return to {deckViewLabel(deck.activeView)}
          </button>
        </div>
      )}

      <div className="rounded-lg border border-slate-800/15 bg-slate-50/80 p-4 dark:border-slate-300/15 dark:bg-slate-900/50">
        <div className="flex flex-col gap-5 sm:flex-row sm:items-start">
          <div className="flex flex-col items-center gap-2.5">
            <MiniDeckPreview deck={deck} viewSlug={focusedSlug} />
            <div className="flex items-center gap-1.5">
              <button
                type="button"
                className={ICON_BTN_CLASS}
                disabled={deck.views.length < 2}
                aria-label="Preview previous dashboard"
                title="Preview previous dashboard"
                onClick={() => stepPreview(-1)}
              >
                <LuChevronLeft className="h-4 w-4" aria-hidden="true" />
              </button>
              <span className="min-w-[4.5rem] text-center text-xs font-medium text-slate-700 tabular-nums dark:text-slate-300">
                {focusedSlot >= 0 ? `Slot ${focusedSlot + 1} / ${deck.views.length}` : "Auto view"}
              </span>
              <button
                type="button"
                className={ICON_BTN_CLASS}
                disabled={deck.views.length < 2}
                aria-label="Preview next dashboard"
                title="Preview next dashboard"
                onClick={() => stepPreview(1)}
              >
                <LuChevronRight className="h-4 w-4" aria-hidden="true" />
              </button>
            </div>
            <p className="max-w-[180px] text-center text-[11px] text-slate-500 dark:text-slate-400">
              Simulated layout. Live telemetry renders on the Mini.
            </p>
          </div>

          <div className="min-w-0 flex-1 space-y-4">
            <div className="flex flex-wrap items-start justify-between gap-2">
              <div className="min-w-0 space-y-0.5">
                <div className="flex flex-wrap items-center gap-2">
                  <h4 className="text-base font-semibold text-black dark:text-white">
                    {focusedLabel}
                  </h4>
                  <span className="rounded-full bg-slate-200/80 px-2 py-0.5 text-[11px] font-medium text-slate-700 dark:bg-slate-800 dark:text-slate-300">
                    {focusedFamily}
                  </span>
                  {focusedIsLive && (
                    <span className="rounded-full bg-blue-600/15 px-2 py-0.5 text-[11px] font-semibold text-blue-700 dark:bg-blue-400/20 dark:text-blue-300">
                      On Mini
                    </span>
                  )}
                </div>
                <p className="text-xs text-slate-600 dark:text-slate-400">
                  Tap the Mini&apos;s bottom button to cycle enabled views, or hold it to edit
                  on-device.
                </p>
              </div>
              {!focusedIsLive && focusedSlot >= 0 && (
                <button
                  type="button"
                  disabled={disconnected}
                  className={cx(
                    ACTION_BTN_CLASS,
                    "border-blue-600/40 bg-blue-600 text-white hover:bg-blue-700 active:bg-blue-800 dark:border-blue-400/40 dark:bg-blue-500 dark:text-slate-950 dark:hover:bg-blue-400",
                  )}
                  onClick={() => writer.writeDeck(deckSelectActive(deck, focusedSlug))}
                >
                  Show on Mini
                </button>
              )}
            </div>

            <div className="space-y-1.5">
              <div className="text-xs font-semibold text-slate-800 dark:text-slate-200">
                Theme for {focusedLabel}
              </div>
              <div
                className="flex flex-wrap gap-1.5"
                role="group"
                aria-label={`Theme for ${focusedLabel}`}
              >
                <button
                  type="button"
                  disabled={disconnected}
                  aria-pressed={focusedOverrideTheme === "default"}
                  className={cx(
                    "inline-flex items-center gap-1.5 rounded-md border px-2.5 py-1.5 text-xs font-medium transition-colors",
                    focusedOverrideTheme === "default"
                      ? "border-blue-600 bg-blue-600/10 text-blue-800 dark:border-blue-400 dark:bg-blue-400/15 dark:text-blue-200"
                      : "border-slate-800/20 bg-white text-slate-700 hover:bg-slate-100 dark:border-slate-300/15 dark:bg-slate-800 dark:text-slate-200 dark:hover:bg-slate-700",
                    "disabled:cursor-not-allowed disabled:opacity-40",
                  )}
                  onClick={() => writer.writeDeck(deckSetViewTheme(deck, focusedSlug, "default"))}
                >
                  <span
                    aria-hidden="true"
                    className="h-3 w-3 rounded-full border border-slate-500/40"
                    style={{
                      background: `linear-gradient(135deg, ${THEME_PALETTES[focusedInheritedTheme].bg} 50%, ${THEME_PALETTES[focusedInheritedTheme].accent} 50%)`,
                    }}
                  />
                  <span>Default ({DECK_THEME_LABELS[focusedInheritedTheme]})</span>
                </button>
                {compatThemes.map(t => {
                  const pal = THEME_PALETTES[t];
                  const selected = focusedOverrideTheme === t;
                  return (
                    <button
                      key={t}
                      type="button"
                      disabled={disconnected}
                      aria-pressed={selected}
                      className={cx(
                        "inline-flex items-center gap-1.5 rounded-md border px-2.5 py-1.5 text-xs font-medium transition-colors",
                        selected
                          ? "border-blue-600 bg-blue-600/10 text-blue-800 dark:border-blue-400 dark:bg-blue-400/15 dark:text-blue-200"
                          : "border-slate-800/20 bg-white text-slate-700 hover:bg-slate-100 dark:border-slate-300/15 dark:bg-slate-800 dark:text-slate-200 dark:hover:bg-slate-700",
                        "disabled:cursor-not-allowed disabled:opacity-40",
                      )}
                      onClick={() => writer.writeDeck(deckSetViewTheme(deck, focusedSlug, t))}
                    >
                      <span
                        aria-hidden="true"
                        className="h-3 w-3 rounded-full border border-slate-500/40"
                        style={{
                          background: `linear-gradient(135deg, ${pal.bg} 50%, ${pal.accent} 50%)`,
                        }}
                      />
                      <span>{DECK_THEME_LABELS[t]}</span>
                    </button>
                  );
                })}
              </div>
            </div>
          </div>
        </div>
      </div>

      <div className="space-y-2.5">
        <div className="flex flex-wrap items-center justify-between gap-2">
          <div>
            <div className="text-sm font-semibold text-black dark:text-white">
              Enabled Cycle ({deck.views.length} of {DECK_VIEW_CATALOG.length})
            </div>
            <div className="text-xs text-slate-600 dark:text-slate-400">
              Select a dashboard to preview or theme it. Drag rows or use arrows to reorder.
            </div>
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
                Confirm reset
              </button>
            </div>
          )}
        </div>

        <ul className="divide-y divide-slate-800/10 rounded-lg border border-slate-800/15 bg-white dark:divide-slate-300/10 dark:border-slate-300/15 dark:bg-slate-900/40">
          {deck.views.map((slug, index) => {
            const label = deckViewLabel(slug);
            const famLabel = DECK_FAMILY_LABELS[deckViewFamily(slug)];
            const isLive = !deck.transientView && slug === deck.activeView;
            const isSelected = slug === focusedSlug;
            const overrideTheme = deck.themes[slug] ?? "default";
            const effTheme = effectiveThemeForView(deck, slug);
            const pal = THEME_PALETTES[effTheme] ?? THEME_PALETTES.classic;
            const isDropTarget = dropIndex === index && dragIndex !== null && dragIndex !== index;

            return (
              <li
                key={slug}
                draggable={!disconnected && deck.views.length > 1}
                onDragStart={e => {
                  setDragIndex(index);
                  e.dataTransfer.effectAllowed = "move";
                  e.dataTransfer.setData("text/plain", String(index));
                }}
                onDragOver={e => {
                  if (dragIndex === null) return;
                  e.preventDefault();
                  e.dataTransfer.dropEffect = "move";
                  if (dropIndex !== index) setDropIndex(index);
                }}
                onDragLeave={() => {
                  if (dropIndex === index) setDropIndex(null);
                }}
                onDrop={e => {
                  e.preventDefault();
                  const from = dragIndex;
                  setDragIndex(null);
                  setDropIndex(null);
                  if (from !== null && from !== index) {
                    writer.writeDeck(deckMoveViewToIndex(deck, from, index));
                  }
                }}
                onDragEnd={() => {
                  setDragIndex(null);
                  setDropIndex(null);
                }}
                className={cx(
                  "flex flex-wrap items-center justify-between gap-2 px-2.5 py-2 transition-colors",
                  isSelected && "bg-blue-600/[0.06] dark:bg-blue-400/10",
                  isDropTarget && "ring-2 ring-blue-500 ring-inset",
                  dragIndex === index && "opacity-50",
                )}
              >
                <div className="flex min-w-0 flex-1 items-center gap-2">
                  <span
                    aria-hidden="true"
                    className="cursor-grab text-slate-400 active:cursor-grabbing dark:text-slate-500"
                    title="Drag to reorder"
                  >
                    <LuGripVertical className="h-4 w-4" />
                  </span>
                  <span className="w-4 text-right text-xs font-medium text-slate-500 tabular-nums dark:text-slate-400">
                    {index + 1}
                  </span>
                  <button
                    type="button"
                    className="flex min-w-0 flex-1 items-center gap-2 rounded px-1 py-0.5 text-left focus-visible:ring-2 focus-visible:ring-blue-600 focus-visible:outline-hidden"
                    onClick={() => setSelectedSlug(slug)}
                  >
                    <span className="truncate text-sm font-medium text-black dark:text-white">
                      {label}
                    </span>
                    <span className="shrink-0 text-xs text-slate-500 dark:text-slate-400">
                      {famLabel}
                    </span>
                    <span className="ml-auto hidden items-center gap-1 rounded bg-slate-100 px-1.5 py-0.5 text-[11px] text-slate-600 sm:inline-flex dark:bg-slate-800 dark:text-slate-300">
                      <span
                        aria-hidden="true"
                        className="h-2.5 w-2.5 rounded-full border border-slate-500/40"
                        style={{
                          background: `linear-gradient(135deg, ${pal.bg} 50%, ${pal.accent} 50%)`,
                        }}
                      />
                      <span>
                        {overrideTheme === "default" ? "Default" : DECK_THEME_LABELS[overrideTheme]}
                      </span>
                    </span>
                  </button>
                </div>

                <div className="flex shrink-0 items-center gap-1">
                  {isLive ? (
                    <span className="px-2 text-xs font-semibold text-blue-700 dark:text-blue-400">
                      On Mini
                    </span>
                  ) : (
                    <button
                      type="button"
                      disabled={disconnected}
                      className={CHIP_BTN_CLASS}
                      onClick={() => {
                        setSelectedSlug(slug);
                        writer.writeDeck(deckSelectActive(deck, slug));
                      }}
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
                    title={canHide ? `Hide ${label}` : "Keep at least 1 dashboard enabled"}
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
          <div className="text-sm font-semibold text-black dark:text-white">Add Dashboards</div>
          <div className="space-y-2">
            {hiddenGroups.map(group => (
              <div key={group.family} className="space-y-1">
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
                      onClick={() => {
                        setSelectedSlug(entry.slug);
                        writer.writeDeck(deckShowView(deck, entry.slug));
                      }}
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
        </div>
      )}

      <div className="space-y-3">
        <button
          type="button"
          className="flex w-full items-center justify-between rounded-lg border border-slate-800/15 bg-white px-3.5 py-2.5 text-left transition-colors hover:bg-slate-50 focus-visible:ring-2 focus-visible:ring-blue-600 focus-visible:outline-hidden dark:border-slate-300/15 dark:bg-slate-900/40 dark:hover:bg-slate-800/60"
          aria-expanded={optionsOpen}
          aria-controls="display-deck-options"
          onClick={() => setOptionsOpen(prev => !prev)}
        >
          <span className="flex items-center gap-2">
            <LuSlidersHorizontal
              className="h-4 w-4 text-slate-500 dark:text-slate-400"
              aria-hidden="true"
            />
            <span className="text-sm font-semibold text-black dark:text-white">
              Display, Strip &amp; Cycling Options
            </span>
          </span>
          <span className="flex items-center gap-2 text-xs text-slate-600 dark:text-slate-400">
            <span>{`${DECK_THEME_LABELS[deck.defaultTheme]} · ${deck.options.autoCycleSec === 0 ? "Manual cycle" : `${deck.options.autoCycleSec}s cycle`}`}</span>
            <LuChevronDown
              className={cx("h-4 w-4 transition-transform", optionsOpen && "rotate-180")}
              aria-hidden="true"
            />
          </span>
        </button>

        {optionsOpen && (
          <NestedSettingsGroup className="space-y-5">
            <div id="display-deck-options" className="space-y-5">
              <div className="space-y-3">
                <div className="text-xs font-semibold tracking-wide text-slate-600 uppercase dark:text-slate-400">
                  Appearance &amp; Status Strip
                </div>
                <SettingsItem
                  className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                  size="SM"
                  title="Default Theme"
                  description="Inherited by dashboards set to Default"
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
                  description="Visual layout for HDMI, USB, and viewer indicators"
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
                  description="Show always, only on port/link alerts, or hide for full-bleed views"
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

              <div className="h-px w-full bg-slate-800/10 dark:bg-slate-300/15" />

              <div className="space-y-3">
                <div className="text-xs font-semibold tracking-wide text-slate-600 uppercase dark:text-slate-400">
                  Switching &amp; Charts
                </div>
                <SettingsItem
                  className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                  size="SM"
                  title="Activity Auto-Switch"
                  description="Switch temporarily for 3D prints, homelab alerts, and viewers"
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
                      writer.writeDeck(
                        deckSetOptions(deck, { autoSwitch: e.target.value === "on" }),
                      );
                    }}
                  />
                </SettingsItem>
                <SettingsItem
                  className="flex-col items-stretch gap-y-2 sm:flex-row sm:items-center"
                  size="SM"
                  title="Auto-Cycle"
                  description="Advance enabled views while idle (pauses during active KVM)"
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
              </div>
            </div>
          </NestedSettingsGroup>
        )}
      </div>
    </div>
  );
}
